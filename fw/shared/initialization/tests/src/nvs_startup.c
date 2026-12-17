/**
 * @file nvs_startup.c
 * @brief Test non-volatile storage startup initialization.
 */
#include "initialization/initialization.h"

#include <errno.h>
#include <string.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/drivers/flash/flash_simulator.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/ztest.h>

extern unsigned int nvs_failure_reports;

ZTEST(aa_nvs_startup, test_failed_mount_reports_error_and_allows_later_retry)
{
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const size_t offset = PARTITION_OFFSET(storage_partition);
	const size_t length = PARTITION_SIZE(storage_partition);
	size_t flash_size;
	uint8_t *memory = flash_simulator_get_memory(flash, &flash_size);

	zassert_not_null(memory);
	zassert_true(offset <= flash_size && length <= flash_size - offset);
	memset(memory + offset, 0, length);
	nvs_failure_reports = 0;
	zassert_equal(init_run(INIT_COMPONENT_SENSOR), -EDEADLK);
	zassert_equal(nvs_failure_reports, 1);
	zassert_ok(flash_erase(flash, offset, length));
}

ZTEST_SUITE(aa_nvs_startup, NULL, NULL, NULL, NULL, NULL);
