/**
 * @file mass_storage.c
 * @brief Initialize and report EASNFW-SENSOR mass-storage state.
 */
#include "mass_storage.h"

#include <errno.h>
#include <ff.h>
#include <zephyr/fs/fs.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(easnfw_mass_storage, LOG_LEVEL_INF);

/** Audio DK SD filesystem mount point. */
#define MASS_STORAGE_MOUNT_POINT "/SD:"

static FATFS filesystem;
static struct fs_mount_t mount_point = {
	.type = FS_FATFS,
	.fs_data = &filesystem,
	.mnt_point = MASS_STORAGE_MOUNT_POINT,
	.flags = FS_MOUNT_FLAG_NO_FORMAT,
};
static atomic_t state = ATOMIC_INIT(MASS_STORAGE_PENDING);
static int mount_error;

int mass_storage_init(void)
{
	int err;

	if (atomic_get(&state) == MASS_STORAGE_READY) {
		return 0;
	}
	/* A failed FAT mount may leave a disk reference; do not accumulate retries. */
	if (atomic_get(&state) == MASS_STORAGE_FAILED) {
		return mount_error;
	}
	atomic_set(&state, MASS_STORAGE_PENDING);
	err = fs_mount(&mount_point);
	if (err != 0) {
		LOG_ERR("SD filesystem mount failed: %d", err);
		err = err < 0 ? err : -EIO;
		mount_error = err;
		atomic_set(&state, MASS_STORAGE_FAILED);
		return err;
	}
	atomic_set(&state, MASS_STORAGE_READY);
	return 0;
}

enum mass_storage_state mass_storage_state_get(void)
{
	return (enum mass_storage_state)atomic_get(&state);
}

