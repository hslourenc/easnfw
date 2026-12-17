/**
 * @file reset_store.c
 * @brief Test persistent reset-history initialization.
 */
#include "error_handling/reset_store.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <zephyr/drivers/flash/flash_simulator.h>
#include <zephyr/ztest.h>

/** @brief Force flash write to fail in the test. */
static int fail_flash_write(const struct device *dev, off_t offset, uint8_t data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(offset);
	ARG_UNUSED(data);
	return -EIO;
}

ZTEST(reset_store, test_persistence_limit_and_corruption)
{
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_flash_write};
	struct reset_history history;
	uint8_t corrupt[RESET_HISTORY_ENCODED_SIZE] = {0};
	bool allowed = true;
	int err;

	zassert_ok(nvs_store_init());
	err = reset_store_read(&history);
	zassert_equal(err, -ENOENT, "unexpected initial history result: %d", err);
	for (uint32_t i = 1; i <= RESET_HISTORY_CAPACITY; i++) {
		zassert_ok(reset_store_prepare(i, 100, i, &allowed));
		zassert_true(allowed);
	}
	zassert_ok(reset_store_read(&history));
	zassert_equal(history.last_error, 5);
	zassert_equal(history.count, RESET_HISTORY_CAPACITY);

	zassert_ok(reset_store_prepare(86, 100, 6, &allowed));
	zassert_false(allowed);
	zassert_ok(reset_store_read(&history));
	zassert_equal(history.last_error, 5);

	zassert_ok(reset_store_prepare(87, 100, 6, &allowed));
	zassert_true(allowed);
	zassert_ok(reset_store_read(&history));
	zassert_equal(history.last_error, 6);
	zassert_equal(history.uptimes_ms[0], 87);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	zassert_equal(reset_store_verification_read(&history), -ENOENT);
	zassert_ok(reset_store_verification_prepare(12, 100, 42, &allowed));
	zassert_true(allowed);
	zassert_ok(reset_store_verification_read(&history));
	zassert_equal(history.count, 1);
	zassert_equal(history.last_error, 42);
	zassert_ok(reset_store_read(&history));
	zassert_equal(history.last_error, 6);
	zassert_ok(nvs_store_clear_verification_reset_history());
	zassert_equal(reset_store_verification_read(&history), -ENOENT);
#endif

	flash_simulator_set_callbacks(flash, &fail_write);
	err = reset_store_prepare(1000, 100, 7, &allowed);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_equal(err, -EIO);
	zassert_false(allowed);
	zassert_ok(reset_store_read(&history));
	zassert_equal(history.last_error, 6);

	zassert_ok(nvs_store_write(NVS_STORE_RESET_HISTORY, corrupt, sizeof(corrupt)));
	zassert_equal(reset_store_prepare(1000, 100, 7, &allowed), -EBADMSG);
	zassert_false(allowed);
}

ZTEST_SUITE(reset_store, NULL, NULL, NULL, NULL, NULL);
