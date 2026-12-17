/**
 * @file fw_upgrade.c
 * @brief Manage firmware image upgrades and MCUboot requests.
 */
#include "fw_upgrade.h"

#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
#include "trial.h"
#endif

#include <errno.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

/** MCUboot image and protected TLV markers, encoded little-endian in flash. */
#define FW_IMAGE_MAGIC 0x96f3b83dU
#define FW_IMAGE_HEADER_SIZE 32U
#define FW_IMAGE_PROTECTED_TLV_MAGIC 0x6908U
#define FW_IMAGE_TLV_HEADER_SIZE 4U
/** Version and encoded length of the watchdog contract. */
#define FW_WATCHDOG_CONTRACT_VERSION 1U
#define FW_WATCHDOG_CONTRACT_SIZE 8U

K_MUTEX_DEFINE(fw_upgrade_mutex);
static size_t next_offset;
static enum fw_upgrade_owner active_owner;
static bool owner_valid;

/** @brief Select the MCUboot slot whose signed header identifies the image. */
static uint8_t image_area_id(bool secondary)
{
#if defined(CONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_MOVE)
	/* In swap mode the signed header precedes any non-secure code partition. */
	return secondary ? PARTITION_ID(slot1_partition) : PARTITION_ID(slot0_partition);
#else
	return secondary ? PARTITION_ID(slot1_partition) : boot_fetch_active_slot();
#endif
}

/** @brief Keep the secondary slot intact while it may be needed for rollback. */
static int secondary_slot_available(void)
{
	int swap_type;

	if (!boot_is_img_confirmed()) {
		return -EBUSY;
	}
	swap_type = mcuboot_swap_type();
	if (swap_type == BOOT_SWAP_TYPE_NONE) {
		return 0;
	}
	if (swap_type == BOOT_SWAP_TYPE_TEST || swap_type == BOOT_SWAP_TYPE_PERM ||
	    swap_type == BOOT_SWAP_TYPE_REVERT) {
		return -EBUSY;
	}
	return -EIO;
}

int fw_upgrade_confirm(void)
{
	return boot_write_img_confirmed();
}

bool fw_upgrade_is_confirmed(void)
{
	return boot_is_img_confirmed();
}

int fw_upgrade_image_version(bool secondary, struct fw_image_version *version)
{
	struct mcuboot_img_header header;
	int err;

	if (version == NULL) {
		return -EINVAL;
	}
	err = boot_read_bank_header(image_area_id(secondary), &header, sizeof(header));
	if (err != 0) {
		return err;
	}
	if (header.mcuboot_version != 1U) {
		return -ENOTSUP;
	}
	*version = (struct fw_image_version) {
		.major = header.h.v1.sem_ver.major,
		.minor = header.h.v1.sem_ver.minor,
		.revision = header.h.v1.sem_ver.revision,
		.build = header.h.v1.sem_ver.build_num,
	};
	return 0;
}

int fw_upgrade_watchdog_contract_read(bool secondary,
				      struct fw_upgrade_watchdog_contract *contract)
{
	const struct flash_area *area;
	struct fw_upgrade_watchdog_contract decoded;
	uint8_t header[FW_IMAGE_HEADER_SIZE];
	uint8_t tlv[FW_IMAGE_TLV_HEADER_SIZE];
	uint8_t value[FW_WATCHDOG_CONTRACT_SIZE];
	uint32_t offset;
	uint32_t end;
	uint16_t protected_size;
	uint16_t length;
	bool found = false;
	int err;

	if (contract == NULL) {
		return -EINVAL;
	}
	err = flash_area_open(image_area_id(secondary), &area);
	if (err != 0) {
		return err;
	}
	err = flash_area_read(area, 0, header, sizeof(header));
	if (err != 0) {
		goto out;
	}
	protected_size = sys_get_le16(header + 10U);
	offset = sys_get_le16(header + 8U);
	if (sys_get_le32(header) != FW_IMAGE_MAGIC || offset < sizeof(header) ||
	    offset > area->fa_size || sys_get_le32(header + 12U) > area->fa_size - offset) {
		err = -EBADMSG;
		goto out;
	}
	offset += sys_get_le32(header + 12U);
	if (protected_size == 0) {
		err = -ENOENT;
		goto out;
	}
	if (protected_size < sizeof(tlv) || protected_size > area->fa_size - offset) {
		err = -EBADMSG;
		goto out;
	}
	end = offset + protected_size;
	err = flash_area_read(area, offset, tlv, sizeof(tlv));
	if (err != 0) {
		goto out;
	}
	if (sys_get_le16(tlv) != FW_IMAGE_PROTECTED_TLV_MAGIC ||
	    sys_get_le16(tlv + 2U) != protected_size) {
		err = -EBADMSG;
		goto out;
	}
	offset += sizeof(tlv);
	while (offset < end) {
		if (end - offset < sizeof(tlv)) {
			err = -EBADMSG;
			goto out;
		}
		err = flash_area_read(area, offset, tlv, sizeof(tlv));
		if (err != 0) {
			goto out;
		}
		offset += sizeof(tlv);
		length = sys_get_le16(tlv + 2U);
		if (length > end - offset) {
			err = -EBADMSG;
			goto out;
		}
		if (sys_get_le16(tlv) == FW_UPGRADE_WATCHDOG_CONTRACT_TLV) {
			if (found || length != sizeof(value)) {
				err = -EBADMSG;
				goto out;
			}
			err = flash_area_read(area, offset, value, sizeof(value));
			if (err != 0) {
				goto out;
			}
			if (value[0] != FW_WATCHDOG_CONTRACT_VERSION) {
				err = -ENOTSUP;
				goto out;
			}
			if ((value[1] != FW_UPGRADE_CONTRACT_SENSOR &&
			     value[1] != FW_UPGRADE_CONTRACT_CLOUD) ||
			    value[2] != 0 || value[3] != 0) {
				err = -EBADMSG;
				goto out;
			}
			decoded.component = value[1];
			decoded.timeout_ms = sys_get_le32(value + 4U);
			found = true;
		}
		offset += length;
	}
	err = found ? 0 : -ENOENT;
	if (err == 0) {
		*contract = decoded;
	}
out:
	flash_area_close(area);
	return err;
}

int fw_upgrade_watchdog_contract_check(enum fw_upgrade_contract_component component,
				       uint32_t timeout_ms)
{
	struct fw_upgrade_watchdog_contract running;
	struct fw_upgrade_watchdog_contract candidate;
	int err;

	if ((component != FW_UPGRADE_CONTRACT_SENSOR &&
	     component != FW_UPGRADE_CONTRACT_CLOUD) || timeout_ms == 0) {
		return -EINVAL;
	}
	err = fw_upgrade_watchdog_contract_read(false, &running);
	if (err != 0) {
		return err;
	}
	err = fw_upgrade_watchdog_contract_read(true, &candidate);
	if (err != 0) {
		return err;
	}
	if (running.component != component || candidate.component != component ||
	    running.timeout_ms != timeout_ms || candidate.timeout_ms != timeout_ms) {
		return -ENOTSUP;
	}
	return 0;
}

int fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
		     size_t length)
{
	const struct flash_area *area;
	int err;
	ssize_t trailer;

	k_mutex_lock(&fw_upgrade_mutex, K_FOREVER);
	if (owner != FW_UPGRADE_OWNER_VERIFICATION && owner != FW_UPGRADE_OWNER_AUTOMATIC) {
		err = -EINVAL;
		goto unlock;
	}
	if (owner_valid && active_owner != owner) {
		err = -EBUSY;
		goto unlock;
	}
	if (!owner_valid && offset != 0) {
		err = -EINVAL;
		goto unlock;
	}
	err = flash_area_open(PARTITION_ID(slot1_partition), &area);
	if (err != 0) {
		goto unlock;
	}
	/* Use a shared exit to close the flash area on every subsequent path. */
	trailer = boot_get_area_trailer_status_offset(area->fa_id);
	if (trailer < 0 || data == NULL || length == 0 ||
	    offset > (size_t)trailer || length > (size_t)trailer - offset ||
	    offset % flash_area_align(area) != 0 ||
	    length % flash_area_align(area) != 0) {
		err = -EINVAL;
		goto out;
	}
	err = secondary_slot_available();
	if (err != 0) {
		goto out;
	}
	active_owner = owner;
	owner_valid = true;
	if (offset == 0) {
		next_offset = 0;
		err = flash_area_erase(area, 0, area->fa_size);
		if (err != 0) {
			goto out;
		}
	}
	if (offset != next_offset) {
		err = -EINVAL;
		goto out;
	}
	err = flash_area_write(area, offset, data, length);
	if (err == 0) {
		next_offset += length;
	}
out:
	flash_area_close(area);
unlock:
	k_mutex_unlock(&fw_upgrade_mutex);
	return err;
}

int fw_upgrade_request(enum fw_upgrade_owner owner)
{
	int err;

	k_mutex_lock(&fw_upgrade_mutex, K_FOREVER);
	if (owner != FW_UPGRADE_OWNER_VERIFICATION && owner != FW_UPGRADE_OWNER_AUTOMATIC) {
		err = -EINVAL;
	} else if (owner_valid && active_owner != owner) {
		err = -EBUSY;
	} else if (!owner_valid || next_offset == 0) {
		err = -EINVAL;
	} else {
		err = secondary_slot_available();
		if (err == 0) {
			err = boot_request_upgrade(BOOT_UPGRADE_TEST);
		}
	}
	k_mutex_unlock(&fw_upgrade_mutex);
	return err;
}

int fw_upgrade_cancel(enum fw_upgrade_owner owner)
{
	int err = 0;

	k_mutex_lock(&fw_upgrade_mutex, K_FOREVER);
	if (owner != FW_UPGRADE_OWNER_VERIFICATION && owner != FW_UPGRADE_OWNER_AUTOMATIC) {
		err = -EINVAL;
	} else if (!owner_valid || active_owner != owner) {
		err = -ENOENT;
	} else {
		err = secondary_slot_available();
		if (err == 0) {
			owner_valid = false;
			next_offset = 0;
		}
	}
	k_mutex_unlock(&fw_upgrade_mutex);
	return err;
}

#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
int fw_upgrade_cancel_trial(const uint8_t *session_id)
{
	int err;

	if (session_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&fw_upgrade_mutex, K_FOREVER);
	if (!owner_valid || active_owner != FW_UPGRADE_OWNER_AUTOMATIC) {
		err = -ENOENT;
	} else {
		err = secondary_slot_available();
		if (err == 0) {
			err = fw_trial_cancel(session_id);
		}
		if (err == 0) {
			owner_valid = false;
			next_offset = 0;
		}
	}
	k_mutex_unlock(&fw_upgrade_mutex);
	return err;
}
#endif