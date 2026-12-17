/**
 * @file fw_upgrade.c
 * @brief Test firmware upgrade initialization and bootloader calls.
 */
#include "fw_upgrade/fw_upgrade.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

int real_fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
			  size_t length);
int real_fw_upgrade_request(enum fw_upgrade_owner owner);
int real_fw_upgrade_cancel(enum fw_upgrade_owner owner);

#define test_write(offset, data, length) \
	real_fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, offset, data, length)
#define test_request() real_fw_upgrade_request(FW_UPGRADE_OWNER_VERIFICATION)

static bool confirmed = true;
static int swap_type = BOOT_SWAP_TYPE_NONE;
static uint8_t secondary_major = 1;
static int upgrade_request_error;

/** @brief Set the upgrade request error condition for the test. */
void test_set_upgrade_request_error(int error)
{
	upgrade_request_error = error;
}

/** @brief Set the secondary major condition for the test. */
void test_set_secondary_major(uint8_t major)
{
	secondary_major = major;
}

/** @brief Set the image confirmed condition for the test. */
void test_set_image_confirmed(bool value)
{
	confirmed = value;
}

/** @brief Provide the test wrapper for boot read bank header. */
int __wrap_boot_read_bank_header(uint8_t area_id, struct mcuboot_img_header *header,
				 size_t header_size)
{
	if (header == NULL || header_size < sizeof(*header)) {
		return -EINVAL;
	}
	*header = (struct mcuboot_img_header) {
		.mcuboot_version = 1,
		.h.v1.sem_ver = {.major = area_id == PARTITION_ID(slot1_partition) ?
					 secondary_major : 1},
	};
	return 0;
}

/** @brief Provide the test wrapper for boot fetch active slot. */
uint8_t __wrap_boot_fetch_active_slot(void)
{
	return PARTITION_ID(slot1_partition);
}

/** @brief Configure release automatic pending for the test. */
void test_release_automatic_pending(void)
{
	swap_type = BOOT_SWAP_TYPE_NONE;
	zassert_ok(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_AUTOMATIC));
}

/** @brief Provide the boot is img confirmed test fixture. */
bool boot_is_img_confirmed(void)
{
	return confirmed;
}

/** @brief Provide the mcuboot swap type test fixture. */
int mcuboot_swap_type(void)
{
	return swap_type;
}

/** @brief Provide the boot write img confirmed test fixture. */
int boot_write_img_confirmed(void)
{
	return 0;
}

/** @brief Provide the boot request upgrade test fixture. */
int boot_request_upgrade(int permanent)
{
	zassert_equal(permanent, BOOT_UPGRADE_TEST);
	if (upgrade_request_error != 0) {
		return upgrade_request_error;
	}
	swap_type = BOOT_SWAP_TYPE_TEST;
	return 0;
}

/** @brief Provide the boot get area trailer status offset test fixture. */
ssize_t boot_get_area_trailer_status_offset(uint8_t area_id)
{
	zassert_equal(area_id, PARTITION_ID(slot1_partition));
	return PARTITION_SIZE(slot1_partition) - 256;
}

ZTEST(fw_upgrade, test_swap_image_version_uses_primary_slot_header)
{
	struct fw_image_version version;

	test_set_secondary_major(2);
	zassert_ok(fw_upgrade_image_version(false, &version));
	zassert_equal(version.major, 1);
	zassert_ok(fw_upgrade_image_version(true, &version));
	zassert_equal(version.major, 2);
	test_set_secondary_major(1);
}

/** @brief Replace a simulated image slot for contract parsing tests. */
static void write_contract_slot(uint8_t area_id, const uint8_t *image, size_t length)
{
	const struct flash_area *area;

	zassert_ok(flash_area_open(area_id, &area));
	zassert_ok(flash_area_erase(area, 0, area->fa_size));
	zassert_ok(flash_area_write(area, 0, image, length));
	flash_area_close(area);
}

/** @brief Provide the write contract image test fixture. */
static void write_contract_image(const uint8_t *image, size_t length)
{
	write_contract_slot(PARTITION_ID(slot1_partition), image, length);
}

/** @brief Construct an image header and one protected watchdog contract. */
static void make_contract_image(uint8_t image[80])
{
	memset(image, 0, 80);
	sys_put_le32(0x96f3b83dU, image);
	sys_put_le16(32, image + 8);
	sys_put_le16(16, image + 10);
	sys_put_le32(16, image + 12);
	sys_put_le16(0x6908, image + 48);
	sys_put_le16(16, image + 50);
	sys_put_le16(FW_UPGRADE_WATCHDOG_CONTRACT_TLV, image + 52);
	sys_put_le16(8, image + 54);
	image[56] = 1;
	image[57] = FW_UPGRADE_CONTRACT_SENSOR;
	sys_put_le32(180000, image + 60);
}

ZTEST(fw_upgrade, test_watchdog_contract_requires_protected_valid_metadata)
{
	struct fw_upgrade_watchdog_contract contract = {
		.component = FW_UPGRADE_CONTRACT_CLOUD, .timeout_ms = 42,
	};
	uint8_t image[80];

	zassert_equal(fw_upgrade_watchdog_contract_read(true, NULL), -EINVAL);
	make_contract_image(image);
	write_contract_image(image, sizeof(image));
	zassert_ok(fw_upgrade_watchdog_contract_read(true, &contract));
	zassert_equal(contract.component, FW_UPGRADE_CONTRACT_SENSOR);
	zassert_equal(contract.timeout_ms, 180000);

	/* A similarly shaped unprotected TLV must not be accepted. */
	sys_put_le16(0, image + 10);
	sys_put_le16(0x6907, image + 48);
	write_contract_image(image, sizeof(image));
	contract.timeout_ms = 42;
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -ENOENT);
	zassert_equal(contract.timeout_ms, 42);

	make_contract_image(image);
	sys_put_le16(0x6907, image + 48);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);

	make_contract_image(image);
	sys_put_le16(9, image + 54);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);

	make_contract_image(image);
	image[56] = 2;
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -ENOTSUP);

	make_contract_image(image);
	image[58] = 1;
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);

	make_contract_image(image);
	sys_put_le32(UINT32_MAX, image + 12);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);
}

ZTEST(fw_upgrade, test_watchdog_contract_rejects_duplicate_and_missing_tlvs)
{
	struct fw_upgrade_watchdog_contract contract;
	uint8_t image[80];

	make_contract_image(image);
	sys_put_le16(20, image + 10);
	sys_put_le16(20, image + 50);
	memmove(image + 56, image + 52, 12);
	sys_put_le16(0x00a1, image + 52);
	sys_put_le16(0, image + 54);
	write_contract_image(image, sizeof(image));
	zassert_ok(fw_upgrade_watchdog_contract_read(true, &contract));
	zassert_equal(contract.timeout_ms, 180000);

	make_contract_image(image);
	sys_put_le16(28, image + 10);
	sys_put_le16(28, image + 50);
	memcpy(image + 64, image + 52, 12);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);

	make_contract_image(image);
	sys_put_le16(0x00a1, image + 52);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -ENOENT);

	make_contract_image(image);
	sys_put_le16(15, image + 10);
	sys_put_le16(15, image + 50);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_read(true, &contract), -EBADMSG);
}

ZTEST(fw_upgrade, test_watchdog_contract_checks_both_slots_against_expected_settings)
{
	uint8_t image[80];

	zassert_equal(fw_upgrade_watchdog_contract_check(0, 180000), -EINVAL);
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 0), -EINVAL);
	make_contract_image(image);
	write_contract_slot(PARTITION_ID(slot0_partition), image, sizeof(image));
	write_contract_image(image, sizeof(image));
	zassert_ok(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_CLOUD, 180000),
		      -ENOTSUP);
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 30000),
		      -ENOTSUP);

	image[57] = FW_UPGRADE_CONTRACT_CLOUD;
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000),
		      -ENOTSUP);
	image[57] = FW_UPGRADE_CONTRACT_SENSOR;
	sys_put_le32(30000, image + 60);
	write_contract_slot(PARTITION_ID(slot0_partition), image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000),
		      -ENOTSUP);

	sys_put_le16(0, image + 10);
	write_contract_slot(PARTITION_ID(slot0_partition), image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000),
		      -ENOENT);
	make_contract_image(image);
	write_contract_slot(PARTITION_ID(slot0_partition), image, sizeof(image));
	sys_put_le16(0, image + 10);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000),
		      -ENOENT);
	make_contract_image(image);
	sys_put_le16(7, image + 54);
	write_contract_image(image, sizeof(image));
	zassert_equal(fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR, 180000),
		      -EBADMSG);
}

ZTEST(fw_upgrade, test_pending_and_unconfirmed_images_preserve_secondary_slot)
{
	const uint8_t original[16] = {1, 2, 3, 4};
	const uint8_t replacement[16] = {5, 6, 7, 8};
	uint8_t actual[sizeof(original)];
	const struct flash_area *area;

	zassert_equal(test_request(), -EINVAL);
	zassert_ok(test_write(0, original, sizeof(original)));
	zassert_equal(real_fw_upgrade_write(FW_UPGRADE_OWNER_AUTOMATIC, 0, replacement,
					    sizeof(replacement)), -EBUSY);
	zassert_equal(real_fw_upgrade_request(FW_UPGRADE_OWNER_AUTOMATIC), -EBUSY);
	zassert_equal(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_AUTOMATIC), -ENOENT);
	zassert_ok(test_request());
	zassert_equal(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_VERIFICATION), -EBUSY);
	zassert_equal(test_write(0, replacement, sizeof(replacement)), -EBUSY);
	zassert_equal(test_write(sizeof(original), replacement, sizeof(replacement)),
		      -EBUSY);
	zassert_equal(test_request(), -EBUSY);
	zassert_ok(flash_area_open(PARTITION_ID(slot1_partition), &area));
	zassert_ok(flash_area_read(area, 0, actual, sizeof(actual)));
	zassert_mem_equal(actual, original, sizeof(actual));
	flash_area_close(area);

	swap_type = BOOT_SWAP_TYPE_NONE;
	confirmed = false;
	zassert_equal(test_write(0, replacement, sizeof(replacement)), -EBUSY);
	zassert_equal(test_request(), -EBUSY);
	confirmed = true;
	swap_type = BOOT_SWAP_TYPE_REVERT;
	zassert_equal(test_write(0, replacement, sizeof(replacement)), -EBUSY);
	swap_type = BOOT_SWAP_TYPE_PERM;
	zassert_equal(test_request(), -EBUSY);
	swap_type = BOOT_SWAP_TYPE_FAIL;
	zassert_equal(test_write(0, replacement, sizeof(replacement)), -EIO);
	zassert_ok(flash_area_open(PARTITION_ID(slot1_partition), &area));
	zassert_ok(flash_area_read(area, 0, actual, sizeof(actual)));
	zassert_mem_equal(actual, original, sizeof(actual));
	flash_area_close(area);
	swap_type = BOOT_SWAP_TYPE_NONE;
	zassert_ok(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_VERIFICATION));
	zassert_ok(flash_area_open(PARTITION_ID(slot1_partition), &area));
	zassert_ok(flash_area_read(area, 0, actual, sizeof(actual)));
	zassert_mem_equal(actual, original, sizeof(actual));
	flash_area_close(area);
	zassert_ok(real_fw_upgrade_write(FW_UPGRADE_OWNER_AUTOMATIC, 0, replacement,
					sizeof(replacement)));
	zassert_equal(test_write(0, original, sizeof(original)), -EBUSY);
	zassert_ok(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_AUTOMATIC));
}

ZTEST_SUITE(fw_upgrade, NULL, NULL, NULL, NULL, NULL);
