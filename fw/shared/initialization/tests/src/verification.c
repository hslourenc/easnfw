#include "initialization/initialization.h"
#include "error_handling/diagnostic_message.h"
#include "error_handling/diagnostic_store.h"
#include "error_handling/reset_store.h"
#include "verification/verification.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

extern struct k_msgq debug_queue;
static int verification_fatal_result = -ENOENT;
static bool verification_fatal_latched;
static int fatal_query_error;
K_SEM_DEFINE(reset_fatal_reported, 0, 1);

void test_set_fatal_latched(bool latched)
{
	verification_fatal_latched = latched;
}

void test_set_fatal_query_error(int error)
{
	fatal_query_error = error;
}

int error_handling_fatal_get(enum easnfw_error *error)
{
	if (fatal_query_error != 0) {
		return fatal_query_error;
	}
	if (!verification_fatal_latched) {
		return -ENOENT;
	}
	*error = ERR_ACQUISITION_BLOCKED;
	return 0;
}

int error_handling_report_verification(enum easnfw_error error)
{
	zassert_equal(error, ERR_ACQUISITION_BLOCKED);
	if (verification_fatal_latched) {
		return -EALREADY;
	}
	verification_fatal_latched = true;
	verification_fatal_result = -EINPROGRESS;
	return 0;
}

int error_handling_report_verification_reset(void)
{
	verification_fatal_latched = true;
	verification_fatal_result = -EINPROGRESS;
	k_sem_give(&reset_fatal_reported);
	return 0;
}

int error_handling_verification_result(void)
{
	return verification_fatal_result;
}

ZTEST(verification, test_isolated_reset_fatal_controls)
{
	uint8_t response[VERIFICATION_RESET_FATAL_STATUS_SIZE];
	bool allowed;
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET_FATAL_STATUS, response, len));
	zassert_equal(response[1], 0);
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_INJECT, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_INJECT, response,
					  sizeof(response), &len), IFL_STAT__BUSY);
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_CLEAR, response,
					  sizeof(response), &len), IFL_STAT__BUSY);
	verification_response_sent(VERIFICATION_RESET_FATAL_INJECT);
	zassert_ok(k_sem_take(&reset_fatal_reported, K_SECONDS(2)));
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(response[1], 2);
	zassert_ok(reset_store_verification_prepare(12, 100, ERR_SENSORS_INIT_FAILED, &allowed));
	zassert_true(allowed);
	verification_fatal_result = -EIO;
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(response[1], 3);
	zassert_equal((int32_t)sys_get_le32(response + 3 + VERIFICATION_RESET_TOKEN_SIZE), -EIO);
	zassert_equal(verification_handle(VERIFICATION_RESET_FATAL_CLEAR, response,
					  sizeof(response), &len), IFL_STAT__OK);
	verification_fatal_latched = false;
	verification_fatal_result = -ENOENT;
}

ZTEST(verification, test_isolated_fatal_controls)
{
	struct error_diagnostic snapshot = {
		.error = ERR_ACQUISITION_BLOCKED,
		.uptime_ms = 456,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context = {
			.component = DIAGNOSTIC_COMPONENT_SENSOR,
			.sensor = {.mass_storage_state = 1, .sensors_state = 1,
				   .acquisition_stopped = 1},
		},
	};
	struct error_diagnostic product = snapshot;
	struct error_diagnostic stored;
	uint8_t response[VERIFICATION_FATAL_STATUS_SIZE];
	size_t len;

	product.error = ERR_NVS_INIT_FAILED;
	zassert_ok(diagnostic_store_write(&product));
	zassert_equal(verification_handle(VERIFICATION_FATAL_INJECT, response, sizeof(response),
					  &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_FATAL_INJECT, response, len));
	zassert_equal(verification_handle(VERIFICATION_FATAL_INJECT, response, sizeof(response),
					  &len), IFL_STAT__BUSY);
	zassert_equal(verification_handle(VERIFICATION_FATAL_STATUS, response, sizeof(response),
					  &len), IFL_STAT__OK);
	zassert_equal(response[1], 1);
	zassert_equal(verification_handle(VERIFICATION_FATAL_CLEAR, response, sizeof(response),
					  &len), IFL_STAT__BUSY);
	zassert_ok(diagnostic_store_write_verification(&snapshot));
	verification_fatal_result = 0;
	zassert_equal(verification_handle(VERIFICATION_FATAL_STATUS, response, sizeof(response),
					  &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_FATAL_STATUS, response, len));
	zassert_false(verification_response_valid(VERIFICATION_FATAL_STATUS, response, len - 1));
	zassert_equal(verification_handle(VERIFICATION_FATAL_CLEAR, response, sizeof(response),
					  &len), IFL_STAT__OK);
	zassert_equal(diagnostic_store_read_verification(&stored), -ENOENT);
	zassert_ok(diagnostic_store_read(&stored));
	zassert_equal(stored.error, product.error);
	verification_fatal_latched = false;
	verification_fatal_result = -ENOENT;
}

ZTEST(verification, test_peer_snapshot_and_response_validation)
{
	static const uint8_t version[] = "1.2.3-test";
	const struct ifl_fw_info info = {
		.version = version,
		.version_len = sizeof(version) - 1,
		.reset_cause = 0x12345678,
	};
	uint8_t response[IFL_FW_INFO_MAX_SIZE + 10];
	size_t len;

	init_peer_info_reset();
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(len, 2);
	zassert_true(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_ok(init_peer_info_update(&info, 0x0102030405060708ULL));
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(len, 15 + sizeof(version) - 1);
	zassert_true(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_mem_equal(response + 2, ((uint8_t[]){8, 7, 6, 5, 4, 3, 2, 1}), 8);
	zassert_mem_equal(response + 10, ((uint8_t[]){0x78, 0x56, 0x34, 0x12}), 4);
	zassert_mem_equal(response + 15, version, sizeof(version) - 1);
	zassert_false(verification_response_valid(VERIFICATION_PEER_INFO, response, len - 1));
	response[15] = 0xff;
	zassert_false(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response, 15, &len),
		      IFL_STAT__INTERNAL_ERR);
	zassert_equal(len, 0);
}

ZTEST(verification, test_peer_diagnostic_response_validation)
{
	const struct diagnostic_context context = {
		.component = DIAGNOSTIC_COMPONENT_SENSOR,
		.sensor = {.mass_storage_state = 1, .sensors_state = 1},
	};
	uint8_t response[1 + DIAGNOSTIC_CONTEXT_WIRE_SIZE] = {
		VERIFICATION_DIAGNOSTIC_PEER,
	};

	zassert_ok(diagnostic_context_encode(&context, response + 1, sizeof(response) - 1));
	zassert_true(verification_response_valid(VERIFICATION_DIAGNOSTIC_PEER, response,
						 sizeof(response)));
	response[1] = 2;
	zassert_false(verification_response_valid(VERIFICATION_DIAGNOSTIC_PEER, response,
						  sizeof(response)));
}

ZTEST(verification, test_synthetic_debug_request_and_status_validation)
{
	struct error_diagnostic sentinel = {
		.error = ERR_NVS_INIT_FAILED,
		.uptime_ms = 456,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context.component = DIAGNOSTIC_COMPONENT_CLOUD,
	};
	struct error_diagnostic stored = {0};
	uint8_t request[1 + DIAGNOSTIC_MESSAGE_ID_SIZE] = {VERIFICATION_DEBUG_INJECT, 0x7c};
	uint8_t response[VERIFICATION_DEBUG_STATUS_SIZE] = {0};
	size_t len;

	k_msgq_purge(&debug_queue);
	zassert_ok(diagnostic_store_write(&sentinel));
	zassert_equal(verification_handle_request(request, sizeof(request) - 1, response,
						  sizeof(response), &len), IFL_STAT__BAD_LEN);
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_DEBUG_INJECT, response, len));
	zassert_ok(diagnostic_store_read(&stored));
	zassert_equal(stored.error, sentinel.error);
	zassert_equal(stored.uptime_ms, sentinel.uptime_ms);
	zassert_equal(stored.context.component, sentinel.context.component);
	k_msgq_purge(&debug_queue);

	zassert_equal(verification_handle(VERIFICATION_DEBUG_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_DEBUG_STATUS, response, len));
	zassert_equal(len, 2);
	response[1] = 1;
	response[18] = DIAGNOSTIC_COMPONENT_SENSOR;
	response[19] = 1;
	sys_put_le32(ERR_ACQUISITION_BLOCKED, response + 20);
	zassert_true(verification_response_valid(VERIFICATION_DEBUG_STATUS, response,
						 sizeof(response)));
	zassert_false(verification_response_valid(VERIFICATION_DEBUG_STATUS, response,
						  sizeof(response) - 1));
	sys_put_le32((uint32_t)-EIO, response + 36);
	zassert_false(verification_response_valid(VERIFICATION_DEBUG_STATUS, response,
						  sizeof(response)));
	response[19] = 0;
	zassert_true(verification_response_valid(VERIFICATION_DEBUG_STATUS, response,
						 sizeof(response)));
}

ZTEST(verification, test_status_and_invalid_requests)
{
	uint8_t response[9];
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_ERROR_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_ERROR_STATUS, response, len));
	response[1] = 2;
	zassert_false(verification_response_valid(VERIFICATION_ERROR_STATUS, response, len));
	zassert_equal(verification_handle(VERIFICATION_NVS_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_NVS_STATUS, response, len));
	zassert_equal(response[1], 1);
	response[1] = 2;
	zassert_false(verification_response_valid(VERIFICATION_NVS_STATUS, response, len));
	zassert_equal(verification_handle(VERIFICATION_RESET_POLICY_TEST, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET_POLICY_TEST, response, len));
	zassert_equal(response[1], 1);
	zassert_equal(verification_handle(VERIFICATION_IFL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_IFL_STATUS, response, len));
	response[3] = 2;
	zassert_false(verification_response_valid(VERIFICATION_IFL_STATUS, response, len));
	zassert_equal(verification_handle(VERIFICATION_IFL_STATUS, response, 8, &len),
		      IFL_STAT__INTERNAL_ERR);
	zassert_equal(verification_handle(0xff, response, sizeof(response), &len),
		      IFL_STAT__BAD_PARAM);
	zassert_false(verification_response_valid(0xff, response, 2));
	zassert_false(verification_response_valid(VERIFICATION_IFL_STATUS, NULL, 0));
}

ZTEST(verification, test_reset_requires_current_boot_token)
{
	uint8_t request[1 + VERIFICATION_RESET_TOKEN_SIZE];
	uint8_t response[1 + VERIFICATION_RESET_TOKEN_SIZE];
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_RESET_TOKEN, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET_TOKEN, response, len));
	request[0] = VERIFICATION_RESET;
	memcpy(request + 1, response + 1, VERIFICATION_RESET_TOKEN_SIZE);
	zassert_equal(verification_handle_request(request, sizeof(request) - 1, response,
						  sizeof(response), &len), IFL_STAT__BAD_LEN);
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET, response, len));
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
}

ZTEST_SUITE(verification, NULL, NULL, NULL, NULL, NULL);
