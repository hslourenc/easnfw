/**
 * @file cloud_connectivity.c
 * @brief Test EASNFW-CLOUD connectivity initialization.
 */
#include "connectivity.h"
#include "error_handling/diagnostic_store.h"
#include "initialization/initialization.h"
#include "initialization/power_on_payload.h"
#include "mock_delivery_service.h"
#include "nvs/nvs_store.h"
#include "power_on.h"
#include "verification/verification.h"

#include <app_version.h>
#include <date_time.h>
#include <errno.h>
#include <modem/lte_lc.h>
#include <modem/nrf_modem_lib.h>
#include <nrf_errno.h>
#include <string.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

K_SEM_DEFINE(first_attempt, 0, 1);
K_SEM_DEFINE(connected_setup, 0, 1);
K_SEM_DEFINE(utc_requested, 0, 1);
K_SEM_DEFINE(modem_attempted, 0, 1);
K_SEM_DEFINE(modem_fatal_reported, 0, 1);
static lte_lc_evt_handler_t event_handler;
static date_time_evt_handler_t time_handler;
static atomic_t attempts;
static atomic_t modem_attempts;
static atomic_t modem_fatals;
static int64_t modem_attempt_times[3];
static struct diagnostic_context modem_failure_context;
static atomic_t utc_available;
static int utc_error;
static atomic_t polled_registration = ATOMIC_INIT(LTE_LC_NW_REG_REGISTERED_HOME);
static bool observe_power_on;
static uint8_t observed_payload[MOCK_DELIVERY_BLOCK_MAX];
static size_t observed_length;
extern atomic_t test_confirmation_calls;
extern struct k_sem test_confirmation_attempted;

int __real_cloud_backend_delivery_request(const uint8_t *request, size_t length, uint8_t *response);

/** @brief Provide the test wrapper for cloud backend delivery request. */
int __wrap_cloud_backend_delivery_request(const uint8_t *request, size_t length, uint8_t *response)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE + 4U;
	int err = __real_cloud_backend_delivery_request(request, length, response);

	if (observe_power_on && err == 0 && request[0] == MOCK_DELIVERY_APPEND) {
		zassert_true(length >= header && length - header <= sizeof(observed_payload));
		observed_length = length - header;
		memcpy(observed_payload, request + header, observed_length);
	}
	return err;
}

void cloud_diagnostic_context_get(struct diagnostic_context *context);

/** @brief Provide the diagnostic context get test fixture. */
void diagnostic_context_get(struct diagnostic_context *context)
{
	cloud_diagnostic_context_get(context);
}

/** @brief Provide the nrf modem lib init test fixture. */
int nrf_modem_lib_init(void)
{
	int attempt = atomic_inc(&modem_attempts);

	if (attempt < ARRAY_SIZE(modem_attempt_times)) {
		modem_attempt_times[attempt] = k_uptime_get();
	}
	k_sem_give(&modem_attempted);
	if (CONFIG_EASNFW_TEST_MODEM_INIT_ERROR != 0) {
		return CONFIG_EASNFW_TEST_MODEM_INIT_ERROR;
	}
	if (attempt == 0) {
		return -NRF_ETIMEDOUT;
	}
	if (attempt == 1) {
		return -NRF_EAGAIN;
	}
	return 0;
}

/** @brief Snapshot the modem status at the terminal fatal-report boundary. */
int test_modem_init_failure_report(void)
{
	cloud_diagnostic_context_get(&modem_failure_context);
	atomic_inc(&modem_fatals);
	k_sem_give(&modem_fatal_reported);
	return 0;
}

/** @brief Check that a transient modem failure delays all dependent startup. */
static void assert_modem_retry(int expected_error)
{
	struct cloud_connectivity_status status;

	zassert_ok(k_sem_take(&modem_attempted, K_SECONDS(3)));
	for (int i = 0; i < 50; ++i) {
		zassert_ok(cloud_connectivity_get(&status));
		if (status.state == CLOUD_CONNECTIVITY_MODEM_ERROR &&
		    status.error == expected_error) {
			break;
		}
		k_sleep(K_MSEC(10));
	}
	zassert_equal(status.state, CLOUD_CONNECTIVITY_MODEM_ERROR);
	zassert_equal(status.error, expected_error);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_NOT_QUEUED);
	zassert_equal(atomic_get(&attempts), 0);
	zassert_equal(atomic_get(&test_confirmation_calls), 0);
	zassert_equal(atomic_get(&modem_fatals), 0);
}

/** @brief Provide the lte lc connect async test fixture. */
int lte_lc_connect_async(lte_lc_evt_handler_t handler)
{
	event_handler = handler;
	if (atomic_inc(&attempts) == 0) {
		k_sem_give(&first_attempt);
		return -EIO;
	}
	k_sem_give(&connected_setup);
	return 0;
}

/** @brief Provide the lte lc nw reg status get test fixture. */
int lte_lc_nw_reg_status_get(enum lte_lc_nw_reg_status *status)
{
	*status = (enum lte_lc_nw_reg_status)atomic_get(&polled_registration);
	return 0;
}

/** @brief Provide the date time is valid test fixture. */
bool date_time_is_valid(void)
{
	return atomic_get(&utc_available);
}

/** @brief Provide the date time now test fixture. */
int date_time_now(int64_t *unix_time_ms)
{
	*unix_time_ms = 1700000000000LL;
	return utc_error;
}

/** @brief Provide the date time update async test fixture. */
int date_time_update_async(date_time_evt_handler_t handler)
{
	ARG_UNUSED(handler);
	k_sem_give(&utc_requested);
	return 0;
}

/** @brief Provide the date time register handler test fixture. */
void date_time_register_handler(date_time_evt_handler_t handler)
{
	time_handler = handler;
}

ZTEST(cloud_connectivity, test_sensor_power_on_payload_encoding)
{
	const struct init_fw_info info = {.version = "1.2.3-official", .reset_cause = 0x12345678};
	uint8_t payload[POWER_ON_PAYLOAD_MAX_SIZE];
	size_t length = 0;

	zassert_ok(power_on_payload_encode(INIT_COMPONENT_SENSOR, &info, payload,
					   sizeof(payload), &length));
	zassert_equal(length, POWER_ON_PAYLOAD_HEADER_SIZE + strlen(info.version));
	zassert_equal(payload[0], 1U);
	zassert_equal(payload[1], INIT_COMPONENT_SENSOR);
	zassert_equal(payload[2], strlen(info.version));
	zassert_equal(sys_get_le32(payload + 3), info.reset_cause);
	zassert_mem_equal(payload + POWER_ON_PAYLOAD_HEADER_SIZE, info.version, strlen(info.version));
	zassert_equal(power_on_payload_encode(INIT_COMPONENT_SENSOR, &info, payload, length - 1,
					      &length), -EMSGSIZE);
	zassert_equal(power_on_payload_encode((enum init_component)2, &info, payload,
					      sizeof(payload), &length), -EINVAL);
}

ZTEST(cloud_connectivity, test_status_wire_validation)
{
	const struct cloud_connectivity_status input = {
		.state = CLOUD_CONNECTIVITY_MODEM_ERROR,
		.error = -EIO,
		.utc_valid = true,
		.utc_ms = 1700000000000LL,
		.utc_source = IFL_UTC_SOURCE_NTP,
	};
	struct cloud_connectivity_status output;
	uint8_t bytes[IFL_CLOUD_STATUS_SIZE];

	zassert_ok(ifl_cloud_status_encode(&input, bytes, sizeof(bytes)));
	zassert_ok(ifl_cloud_status_decode(bytes, sizeof(bytes), &output));
	zassert_equal(output.state, input.state);
	zassert_equal(output.error, input.error);
	zassert_equal(output.utc_valid, input.utc_valid);
	zassert_equal(output.utc_ms, input.utc_ms);
	zassert_equal(output.utc_source, input.utc_source);
	zassert_equal(ifl_cloud_status_decode(bytes, sizeof(bytes) - 1, &output), -EBADMSG);
	bytes[15] = IFL_UTC_SOURCE_EXTERNAL + 1U;
	zassert_equal(ifl_cloud_status_decode(bytes, sizeof(bytes), &output), -EBADMSG);
	bytes[15] = IFL_UTC_SOURCE_NTP;
	bytes[2] = 2;
	zassert_equal(ifl_cloud_status_decode(bytes, sizeof(bytes), &output), -EBADMSG);
	bytes[2] = 0;
	zassert_equal(ifl_cloud_status_decode(bytes, sizeof(bytes), &output), -EBADMSG);
}

ZTEST(cloud_connectivity, test_diagnostic_context)
{
	struct diagnostic_context context = {0};
	struct cloud_connectivity_status status;

	zassert_ok(cloud_connectivity_get(&status));
	cloud_diagnostic_context_get(&context);
	zassert_equal(context.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_equal(context.cloud.connectivity_state, status.state);
	zassert_equal(context.cloud.connectivity_error, status.error);
	zassert_equal(context.cloud.utc_valid, status.utc_valid);
	zassert_equal(context.cloud.status_error, 0);
	atomic_set(&utc_available, 1);
	utc_error = -EIO;
	cloud_diagnostic_context_get(&context);
	zassert_equal(context.cloud.status_error, -EIO);
	zassert_false(context.cloud.utc_valid);
	utc_error = 0;
	atomic_set(&utc_available, 0);
}

ZTEST(cloud_connectivity, test_setup_retry_registration_and_utc)
{
	struct cloud_connectivity_status status;
	struct lte_lc_evt event = {
		.type = LTE_LC_EVT_NW_REG_STATUS,
		.nw_reg_status = LTE_LC_NW_REG_REGISTERED_HOME,
	};
	uint8_t response[2];
	size_t response_len;
	uint32_t reset_cause;

	if (CONFIG_EASNFW_TEST_MODEM_INIT_ERROR != 0) {
		ztest_test_skip();
		return;
	}
	zassert_ok(nvs_store_init());
	zassert_equal(cloud_connectivity_get(NULL), -EINVAL);
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.state, CLOUD_CONNECTIVITY_NOT_STARTED);
	zassert_false(status.utc_valid);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_NOT_QUEUED);
	observe_power_on = true;
	atomic_clear(&test_confirmation_calls);
	k_sem_reset(&test_confirmation_attempted);
	atomic_set(&polled_registration, LTE_LC_NW_REG_SEARCHING);
	zassert_ok(cloud_connectivity_start(true));
	zassert_equal(cloud_connectivity_start(true), -EALREADY);
	assert_modem_retry(-NRF_ETIMEDOUT);
	assert_modem_retry(-NRF_EAGAIN);
	zassert_ok(k_sem_take(&first_attempt, K_SECONDS(2)));
	zassert_equal(atomic_get(&modem_attempts), 3);
	for (int i = 1; i < ARRAY_SIZE(modem_attempt_times); ++i) {
		zassert_true(modem_attempt_times[i] - modem_attempt_times[i - 1] >=
			     CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS * 1000);
	}
	zassert_equal(atomic_get(&test_confirmation_calls), 0);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_PENDING);
	for (int i = 0; i < 50; ++i) {
		zassert_ok(cloud_connectivity_get(&status));
		if (status.state == CLOUD_CONNECTIVITY_MODEM_ERROR && status.error == -EIO) {
			break;
		}
		k_sleep(K_MSEC(10));
	}
	zassert_equal(status.state, CLOUD_CONNECTIVITY_MODEM_ERROR);
	zassert_equal(status.error, -EIO);
	zassert_ok(k_sem_take(&connected_setup, K_SECONDS(3)));
	zassert_ok(k_sem_take(&test_confirmation_attempted, K_SECONDS(2)));
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_PENDING);
	zassert_equal(cloud_power_on_poll(), -EAGAIN);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_PENDING);
	atomic_set(&polled_registration, LTE_LC_NW_REG_REGISTERED_HOME);
	event_handler(&event);
	for (int i = 0; i < 50; ++i) {
		zassert_ok(cloud_connectivity_get(&status));
		if (status.state == CLOUD_CONNECTIVITY_REGISTERED && status.error == 0) {
			break;
		}
		k_sleep(K_MSEC(10));
	}
	zassert_equal(status.state, CLOUD_CONNECTIVITY_REGISTERED);
	zassert_equal(status.error, 0);
	zassert_false(status.utc_valid);
	zassert_ok(k_sem_take(&utc_requested, K_SECONDS(3)));
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_ACKNOWLEDGED);
	observe_power_on = false;
	zassert_ok(hwinfo_get_reset_cause(&reset_cause));
	zassert_equal(observed_length, 7U + strlen(APP_VERSION_STRING));
	zassert_equal(observed_payload[0], 1);
	zassert_equal(observed_payload[1], INIT_COMPONENT_CLOUD);
	zassert_equal(observed_payload[2], strlen(APP_VERSION_STRING));
	zassert_equal(sys_get_le32(observed_payload + 3), reset_cause);
	zassert_mem_equal(observed_payload + 7, APP_VERSION_STRING, strlen(APP_VERSION_STRING));
	zassert_equal(verification_handle(VERIFICATION_CLOUD_POWER_ON, response,
					  sizeof(response), &response_len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_CLOUD_POWER_ON, response,
						 response_len));
	zassert_equal(response[1], CLOUD_POWER_ON_ACKNOWLEDGED);
	response[1] = CLOUD_POWER_ON_ACKNOWLEDGED + 1U;
	zassert_false(verification_response_valid(VERIFICATION_CLOUD_POWER_ON, response,
						  response_len));
	atomic_set(&utc_available, 1);
	zassert_ok(cloud_connectivity_get(&status));
	zassert_true(status.utc_valid);
	zassert_equal(status.utc_ms, 1700000000000LL);
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_UNKNOWN);
	zassert_not_null(time_handler);
	time_handler(&(struct date_time_evt){.type = DATE_TIME_OBTAINED_MODEM});
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_MODEM);
	time_handler(&(struct date_time_evt){.type = DATE_TIME_NOT_OBTAINED});
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_MODEM);
	time_handler(&(struct date_time_evt){.type = DATE_TIME_OBTAINED_NTP});
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_NTP);
	time_handler(&(struct date_time_evt){.type = DATE_TIME_OBTAINED_EXT});
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_EXTERNAL);
	atomic_set(&utc_available, 0);
	time_handler(&(struct date_time_evt){.type = DATE_TIME_NOT_OBTAINED});
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.utc_source, IFL_UTC_SOURCE_UNKNOWN);
	atomic_set(&utc_available, 1);
	event.nw_reg_status = LTE_LC_NW_REG_SEARCHING;
	atomic_set(&polled_registration, event.nw_reg_status);
	event_handler(&event);
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.state, CLOUD_CONNECTIVITY_SEARCHING);
	zassert_true(status.utc_valid);
	event.nw_reg_status = LTE_LC_NW_REG_REGISTRATION_DENIED;
	atomic_set(&polled_registration, event.nw_reg_status);
	event_handler(&event);
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.state, CLOUD_CONNECTIVITY_DENIED);
	event.nw_reg_status = LTE_LC_NW_REG_REGISTERED_ROAMING;
	atomic_set(&polled_registration, event.nw_reg_status);
	event_handler(&event);
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.state, CLOUD_CONNECTIVITY_REGISTERED);
}

ZTEST(cloud_connectivity, test_modem_init_terminal_failure)
{
	struct cloud_connectivity_status status;

	if (CONFIG_EASNFW_TEST_MODEM_INIT_ERROR == 0) {
		ztest_test_skip();
		return;
	}
	atomic_clear(&test_confirmation_calls);
	zassert_ok(cloud_connectivity_start(true));
	zassert_ok(k_sem_take(&modem_fatal_reported, K_SECONDS(2)));
	zassert_equal(modem_failure_context.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_equal(modem_failure_context.cloud.connectivity_state,
		      CLOUD_CONNECTIVITY_MODEM_ERROR);
	zassert_equal(modem_failure_context.cloud.connectivity_error,
		      CONFIG_EASNFW_TEST_MODEM_INIT_ERROR);
	k_sleep(K_SECONDS(2 * CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
	zassert_ok(cloud_connectivity_get(&status));
	zassert_equal(status.state, CLOUD_CONNECTIVITY_MODEM_ERROR);
	zassert_equal(status.error, CONFIG_EASNFW_TEST_MODEM_INIT_ERROR);
	zassert_equal(atomic_get(&modem_attempts),
		      IS_ENABLED(CONFIG_EASNFW_VERIF_FAIL_MODEM_INIT) ? 0 : 1);
	zassert_equal(atomic_get(&modem_fatals), 1);
	zassert_equal(atomic_get(&attempts), 0);
	zassert_equal(atomic_get(&test_confirmation_calls), 0);
	zassert_equal(cloud_power_on_get(), CLOUD_POWER_ON_NOT_QUEUED);
	zassert_equal(cloud_connectivity_start(true), -EALREADY);
}

ZTEST_SUITE(cloud_connectivity, NULL, NULL, NULL, NULL, NULL);
