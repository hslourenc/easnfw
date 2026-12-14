#include "fw_upgrade/fw_upgrade.h"

#include <errno.h>
#include <stdint.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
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

bool boot_is_img_confirmed(void)
{
	return confirmed;
}

int mcuboot_swap_type(void)
{
	return swap_type;
}

int boot_write_img_confirmed(void)
{
	return 0;
}

int boot_request_upgrade(int permanent)
{
	zassert_equal(permanent, BOOT_UPGRADE_TEST);
	swap_type = BOOT_SWAP_TYPE_TEST;
	return 0;
}

ssize_t boot_get_area_trailer_status_offset(uint8_t area_id)
{
	zassert_equal(area_id, PARTITION_ID(slot1_partition));
	return PARTITION_SIZE(slot1_partition) - 256;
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
	zassert_equal(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_AUTOMATIC), -EBUSY);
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
