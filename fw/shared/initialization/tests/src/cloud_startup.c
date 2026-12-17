/**
 * @file cloud_startup.c
 * @brief Test EASNFW-CLOUD startup initialization.
 */
#include "connectivity.h"
#include "debug_payload.h"

#include <errno.h>
#include <zephyr/ztest.h>

int cloud_app_main(void);
int __real_cloud_debug_start(void);
int __real_cloud_connectivity_start(bool confirm_image);

bool cloud_startup_test;
int cloud_startup_init_result;
static int debug_result;
static int connectivity_result;
static bool confirmation_allowed;

/** @brief Provide the test wrapper for cloud debug start. */
int __wrap_cloud_debug_start(void)
{
	return cloud_startup_test ? debug_result : __real_cloud_debug_start();
}

/** @brief Provide the test wrapper for cloud connectivity start. */
int __wrap_cloud_connectivity_start(bool confirm_image)
{
	if (!cloud_startup_test) {
		return __real_cloud_connectivity_start(confirm_image);
	}
	confirmation_allowed = confirm_image;
	return connectivity_result;
}

ZTEST(cloud_startup, test_confirmation_requires_common_and_debug_initialization)
{
	cloud_startup_test = true;
	cloud_startup_init_result = -EIO;
	zassert_equal(cloud_app_main(), -EIO);
	zassert_false(confirmation_allowed);
	cloud_startup_init_result = 0;
	debug_result = -ENOMEM;
	zassert_equal(cloud_app_main(), -ENOMEM);
	zassert_false(confirmation_allowed);
	debug_result = 0;
	zassert_ok(cloud_app_main());
	zassert_true(confirmation_allowed);
	connectivity_result = -EALREADY;
	zassert_equal(cloud_app_main(), -EALREADY);
	cloud_startup_test = false;
}

ZTEST_SUITE(cloud_startup, NULL, NULL, NULL, NULL, NULL);
