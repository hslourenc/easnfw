/**
 * @file mass_storage.c
 * @brief Test mass-storage initialization.
 */
#include "mass_storage.h"

#include <errno.h>
#include <string.h>
#include <zephyr/fs/fs.h>
#include <zephyr/ztest.h>

static int mount_result;
static unsigned int mount_calls;

/** @brief Provide the test wrapper for fs mount. */
int __wrap_fs_mount(struct fs_mount_t *mount)
{
	zassert_equal(mount->type, FS_FATFS);
	zassert_equal(strcmp(mount->mnt_point, "/SD:"), 0);
	zassert_true((mount->flags & FS_MOUNT_FLAG_NO_FORMAT) != 0);
	mount_calls++;
	return mount_result;
}

ZTEST(mass_storage, test_failure_does_not_retry_and_mount_disallows_format)
{
	zassert_equal(mass_storage_state_get(), MASS_STORAGE_PENDING);
	mount_result = -ENODEV;
	zassert_equal(mass_storage_init(), -ENODEV);
	zassert_equal(mass_storage_state_get(), MASS_STORAGE_FAILED);
	zassert_equal(mount_calls, 1);
	mount_result = 0;
	zassert_equal(mass_storage_init(), -ENODEV);
	zassert_equal(mount_calls, 1);
}

ZTEST_SUITE(mass_storage, NULL, NULL, NULL, NULL, NULL);
