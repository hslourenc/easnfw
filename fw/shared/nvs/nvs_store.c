/**
 * @file nvs_store.c
 * @brief Manage shared non-volatile settings storage.
 */
#include "nvs_store.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kernel.h>
#include <zephyr/kvss/nvs.h>
#include <zephyr/storage/flash_map.h>

static struct nvs_fs store;
K_MUTEX_DEFINE(nvs_store_mutex);

int nvs_store_init(void)
{
	const struct flash_area *area;
	struct flash_pages_info page;
	int err;

	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	if (store.ready) {
		err = 0;
		goto out;
	}
	err = flash_area_open(PARTITION_ID(storage_partition), &area);
	if (err != 0) {
		goto out;
	}
	if (!device_is_ready(flash_area_get_device(area))) {
		err = -ENODEV;
		goto close;
	}
	err = flash_get_page_info_by_offs(flash_area_get_device(area), area->fa_off, &page);
	if (err != 0) {
		goto close;
	}
	if (page.size == 0 || page.start_offset != area->fa_off ||
	    area->fa_size % page.size != 0 ||
	    area->fa_size / page.size < 2 || area->fa_size / page.size > UINT16_MAX) {
		err = -EINVAL;
		goto close;
	}
	for (size_t offset = page.size; offset < area->fa_size; offset += page.size) {
		struct flash_pages_info next_page;

		err = flash_get_page_info_by_offs(flash_area_get_device(area),
						  area->fa_off + offset, &next_page);
		if (err != 0) {
			goto close;
		}
		if (next_page.size != page.size || next_page.start_offset != area->fa_off + offset) {
			err = -EINVAL;
			goto close;
		}
	}
	store.flash_device = flash_area_get_device(area);
	store.offset = area->fa_off;
	store.sector_size = page.size;
	store.sector_count = area->fa_size / page.size;
	err = nvs_mount(&store);
close:
	flash_area_close(area);
out:
	k_mutex_unlock(&nvs_store_mutex);
	return err;
}

bool nvs_store_is_ready(void)
{
	bool ready;

	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	ready = store.ready;
	k_mutex_unlock(&nvs_store_mutex);
	return ready;
}

int nvs_store_read(enum nvs_store_entry id, void *data, size_t length)
{
	ssize_t result;

	if (data == NULL || length == 0) {
		return -EINVAL;
	}
	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	result = store.ready ? nvs_read(&store, id, data, length) : -ENODEV;
	k_mutex_unlock(&nvs_store_mutex);
	if (result < 0) {
		return result;
	}
	return (size_t)result == length ? 0 : -EBADMSG;
}

int nvs_store_write(enum nvs_store_entry id, const void *data, size_t length)
{
	ssize_t result;

	if (data == NULL || length == 0) {
		return -EINVAL;
	}
	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	result = store.ready ? nvs_write(&store, id, data, length) : -ENODEV;
	k_mutex_unlock(&nvs_store_mutex);
	if (result < 0) {
		return result;
	}
	return result == 0 || (size_t)result == length ? 0 : -EIO;
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
int nvs_store_clear_verification_diagnostic(void)
{
	int err;

	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	err = store.ready ? nvs_delete(&store, NVS_STORE_VERIFICATION_DIAGNOSTIC) : -ENODEV;
	k_mutex_unlock(&nvs_store_mutex);
	return err;
}

int nvs_store_clear_verification_reset_history(void)
{
	int err;

	k_mutex_lock(&nvs_store_mutex, K_FOREVER);
	err = store.ready ? nvs_delete(&store, NVS_STORE_VERIFICATION_RESET_HISTORY) : -ENODEV;
	k_mutex_unlock(&nvs_store_mutex);
	return err;
}
#endif
