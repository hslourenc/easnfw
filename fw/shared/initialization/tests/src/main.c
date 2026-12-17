/**
 * @file main.c
 * @brief Run shared initialization tests.
 */
#include "initialization/initialization.h"
#include "nvs/nvs_store.h"

#include <app_version.h>
#include <errno.h>
#include <string.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

static int hwinfo_result;
static uint32_t hwinfo_cause;
static int nvs_status_at_error_init;
atomic_t test_confirmation_calls;
atomic_t test_confirmation_result;
atomic_t test_watchdog_result;
K_SEM_DEFINE(test_confirmation_attempted, 0, 1);

/** @brief Provide the trial watchdog check test fixture. */
int trial_watchdog_check(void)
{
	return (int)atomic_get(&test_watchdog_result);
}

/** @brief Set the hwinfo result condition for the test. */
void test_set_hwinfo_result(int result)
{
	hwinfo_result = result;
}

/** @brief Provide the z impl hwinfo get reset cause test fixture. */
int z_impl_hwinfo_get_reset_cause(uint32_t *cause)
{
	*cause = hwinfo_cause;
	return hwinfo_result;
}

/** @brief Provide the error handling init test fixture. */
int error_handling_init(void)
{
	uint32_t value;

	nvs_status_at_error_init = nvs_store_read(NVS_STORE_RESET_HISTORY, &value,
						 sizeof(value));
	return 0;
}

/** @brief Provide the error handling is ready test fixture. */
bool error_handling_is_ready(void)
{
	return true;
}

/** @brief Provide the fw upgrade confirm test fixture. */
int fw_upgrade_confirm(void)
{
	atomic_inc(&test_confirmation_calls);
	k_sem_give(&test_confirmation_attempted);
	return (int)atomic_get(&test_confirmation_result);
}

/** @brief Provide the reset test test fixture. */
static void reset_test(void *fixture)
{
	ARG_UNUSED(fixture);
	hwinfo_result = 0;
	hwinfo_cause = RESET_SOFTWARE;
	init_peer_info_reset();
}

ZTEST(initialization, test_newer_peer_snapshot_wins)
{
	static const uint8_t first[] = "first";
	static const uint8_t newer[] = "newer";
	struct ifl_fw_info info = {
		.version = first, .version_len = sizeof(first) - 1, .reset_cause = 1,
	};
	struct init_peer_info snapshot;

	zassert_ok(init_peer_info_get(&snapshot));
	zassert_false(snapshot.valid);
	zassert_ok(init_peer_info_update(&info, 2));
	info.version = newer;
	info.reset_cause = 2;
	zassert_ok(init_peer_info_update(&info, 1));
	zassert_ok(init_peer_info_update(&info, 2));
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_mem_equal(snapshot.version, first, sizeof(first) - 1);
	zassert_equal(snapshot.reset_cause, 1);
	zassert_equal(snapshot.receive_order, 2);

	zassert_ok(init_peer_info_update(&info, 3));
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_true(snapshot.valid);
	zassert_mem_equal(snapshot.version, newer, sizeof(newer) - 1);
	zassert_equal(snapshot.reset_cause, 2);
	zassert_equal(snapshot.receive_order, 3);
	init_peer_info_reset();
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_false(snapshot.valid);
}

ZTEST(initialization, test_nvs_is_mounted_before_error_handling)
{
	nvs_status_at_error_init = -ENODEV;
	/* This native target has no IFL UART, after NVS and error handling start. */
	zassert_equal(init_run(INIT_COMPONENT_SENSOR), -ENODEV);
	zassert_equal(nvs_status_at_error_init, -ENOENT);
}

ZTEST(initialization, test_ifl_unavailable_on_uart_initialization_failure)
{
	zassert_equal(ifl_init(NULL), -ENODEV);
	zassert_equal(ifl_init_status_get(), IFL_INIT_STATUS_UART_INIT_FAILED);
	zassert_equal(ifl_transmit_async(NULL), IFL_TX_REQ_STATUS_UNAVAILABLE);
}

ZTEST(initialization, test_fw_info_handler_and_hwinfo_failure)
{
	static const uint8_t version[] = "peer";
	const struct ifl_fw_info peer = {
		.version = version, .version_len = sizeof(version) - 1, .reset_cause = 17,
	};
	struct init_peer_info snapshot;
	struct ifl_fw_info response_info;
	uint8_t response[IFL_FW_INFO_MAX_SIZE];
	size_t response_len = 0;

	zassert_ok(init_handle_fw_info(&peer, 1, response, sizeof(response), &response_len));
	zassert_ok(ifl_fw_info_decode(response, response_len, &response_info));
	zassert_equal(response_info.version_len, strlen(APP_VERSION_STRING));
	zassert_mem_equal(response_info.version, APP_VERSION_STRING, response_info.version_len);
	zassert_equal(response_info.reset_cause, RESET_SOFTWARE);
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_true(snapshot.valid);
	zassert_mem_equal(snapshot.version, version, sizeof(version) - 1);
	zassert_equal(snapshot.reset_cause, 17);
	zassert_equal(snapshot.receive_order, 1);

	hwinfo_result = -EIO;
	response_len = sizeof(response);
	zassert_equal(init_handle_fw_info(&peer, 2, response, sizeof(response),
					 &response_len), -EIO);
	zassert_equal(response_len, 0);
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_equal(snapshot.receive_order, 2);
}

ZTEST_SUITE(initialization, NULL, NULL, reset_test, NULL, NULL);
