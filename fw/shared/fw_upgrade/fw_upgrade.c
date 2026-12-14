#include "fw_upgrade.h"

#include <errno.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/util.h>

K_MUTEX_DEFINE(fw_upgrade_mutex);
static size_t next_offset;
static enum fw_upgrade_owner active_owner;
static bool owner_valid;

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
	} else if (!owner_valid) {
		err = -ENOENT;
	} else if (active_owner != owner) {
		err = -EBUSY;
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