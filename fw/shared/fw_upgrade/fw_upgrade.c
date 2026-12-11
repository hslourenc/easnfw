#include "fw_upgrade.h"

#include <errno.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/util.h>

int fw_upgrade_confirm(void)
{
	return boot_write_img_confirmed();
}

static size_t next_offset;

int fw_upgrade_write(size_t offset, const uint8_t *data, size_t length)
{
	const struct flash_area *area;
	int err = flash_area_open(FIXED_PARTITION_ID(slot1_partition), &area);
	ssize_t trailer;

	if (err != 0) {
		return err;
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
	return err;
}

int fw_upgrade_request(void)
{
	if (next_offset == 0) {
		return -EINVAL;
	}
	return boot_request_upgrade(BOOT_UPGRADE_TEST);
}