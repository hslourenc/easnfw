/**
 * @file verification.c
 * @brief Test verification service initialization and state.
 */
#include "initialization/initialization.h"
#include "error_handling/diagnostic_message.h"
#include "error_handling/diagnostic_store.h"
#include "error_handling/reset_store.h"
#include "nvs/nvs_store.h"
#include "verification/verification.h"
#include "verification/ifl_stress.h"
#include "update_attempt.h"
#include "update_service.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

extern struct k_msgq debug_queue;
static int verification_fatal_result = -ENOENT;
static bool verification_fatal_latched;
static int fatal_query_error;
static int update_cancel_error;
static struct cloud_update_service_status update_status;
K_SEM_DEFINE(reset_fatal_reported, 0, 1);

ZTEST(verification, test_ifl_stress_validates_sequence_and_payload)
{
	uint8_t request[] = { VERIFICATION_IFL_STRESS, IFL_STRESS_BEGIN };
	uint8_t response[IFL_STRESS_STATUS_SIZE];
	uint8_t payload[64] = {0};
	struct ifl_frame frame = {
		.type = IFL_FRAME_COMMAND,
		.command = IFL_STRESS_COMMAND,
		.payload = payload,
		.payload_len = sizeof(payload),
	};
	size_t len;

	zassert_equal(ifl_stress_control((enum ifl_stress_action)-1, response,
					 sizeof(response)), -EINVAL);
	zassert_equal(verification_handle_request(request, 1, response, sizeof(response), &len),
		      IFL_STAT__BAD_LEN);
	request[1] = IFL_STRESS_END + 1U;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	request[1] = IFL_STRESS_BEGIN;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(request[0], response, len));
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BUSY);
	for (size_t i = 4; i < sizeof(payload); ++i) {
		payload[i] = (uint8_t)i;
	}
	zassert_true(ifl_stress_frame(&frame));
	sys_put_le32(2, payload);
	for (size_t i = 4; i < sizeof(payload); ++i) {
		payload[i] = (uint8_t)(i + 2);
	}
	zassert_true(ifl_stress_frame(&frame));
	sys_put_le32(3, payload);
	payload[4] ^= 0x80;
	zassert_true(ifl_stress_frame(&frame));
	ifl_stress_parser_error();
	request[1] = IFL_STRESS_END;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(sys_get_le32(response + 14), 3);
	zassert_equal(sys_get_le32(response + 18), 1);
	zassert_equal(sys_get_le32(response + 22), 1);
	zassert_equal(sys_get_le32(response + 26), 1);
	zassert_true(ifl_stress_frame(&frame));
	request[1] = IFL_STRESS_STATUS;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(sys_get_le32(response + 14), 3);
	response[1] = 8;
	zassert_false(verification_response_valid(request[0], response, len));
}

ZTEST(verification, test_ifl_stress_load_can_stop_and_restart)
{
	uint8_t response[IFL_STRESS_STATUS_SIZE];

	for (int i = 0; i < 2; ++i) {
		zassert_ok(ifl_stress_control(IFL_STRESS_BEGIN_LOAD, response, sizeof(response)));
		zassert_equal(response[1] & 1U, 1U);
		zassert_ok(ifl_stress_control(IFL_STRESS_END, response, sizeof(response)));
		zassert_equal(response[1], 0);
	}
}

/** @brief Provide the cloud update service start test fixture. */
int cloud_update_service_start(void)
{
	return 0;
}

/** @brief Provide the cloud update service get test fixture. */
int cloud_update_service_get(struct cloud_update_service_status *status)
{
	*status = update_status;
	return 0;
}

/** @brief Provide the cloud update service cancel test fixture. */
int cloud_update_service_cancel(const uint8_t *candidate_id)
{
	zassert_equal(candidate_id[0], 42);
	return update_cancel_error;
}

ZTEST(verification, test_local_update_receiver_status)
{
	struct fw_receiver_status status;
	uint8_t response[VERIFICATION_UPDATE_PEER_STATUS_SIZE];
	size_t len;

	zassert_ok(fw_receiver_status_get(&status));
	zassert_equal(verification_handle(VERIFICATION_UPDATE_LOCAL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_LOCAL_STATUS, response, len));
	zassert_equal(response[1], status.running_version.major);
	zassert_equal(response[2], status.running_version.minor);
	zassert_equal(sys_get_le16(response + 3U), status.running_version.revision);
	zassert_equal(sys_get_le32(response + 5U), status.running_version.build);
	zassert_equal(response[9], status.phase);
	zassert_equal(response[18], status.running_confirmed);
}

ZTEST(verification, test_update_worker_status_and_cancellation)
{
	uint8_t status_request[] = {VERIFICATION_MOCK_UPDATE, VERIFICATION_MOCK_UPDATE_STATUS};
	uint8_t request[1U + VERIFICATION_RESET_TOKEN_SIZE + FW_RECEIVER_ID_SIZE] = {
		VERIFICATION_UPDATE_WORKER_CANCEL,
	};
	uint8_t response[VERIFICATION_MOCK_UPDATE_STATUS_SIZE];
	size_t len;

	update_status = (struct cloud_update_service_status) {
		.phase = CLOUD_UPDATE_READ,
		.target = MOCK_UPDATE_CLOUD,
		.candidate_id = {42},
		.offset = 12,
		.length = 100,
		.error = -EAGAIN,
		.cancel_result = -EBUSY,
	};
	zassert_equal(verification_handle(VERIFICATION_UPDATE_WORKER_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response, len));
	zassert_equal(response[1], CLOUD_UPDATE_READ);
	zassert_equal(response[2], MOCK_UPDATE_CLOUD);
	zassert_equal(response[4], 42);
	zassert_equal(sys_get_le32(response + 20U), 12);
	zassert_equal(sys_get_le32(response + 24U), 100);
	zassert_equal((int32_t)sys_get_le32(response + 28U), -EAGAIN);
	zassert_equal((int32_t)sys_get_le32(response + 32U), -EBUSY);

	zassert_equal(verification_handle_request(status_request, sizeof(status_request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	memcpy(request + 1U, response + 30U, VERIFICATION_RESET_TOKEN_SIZE);
	request[1U + VERIFICATION_RESET_TOKEN_SIZE] = 42;
	zassert_equal(verification_handle_request(request, sizeof(request) - 1U, response,
						  sizeof(response), &len), IFL_STAT__BAD_LEN);
	request[1] ^= 0x80;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	request[1] ^= 0x80;
	update_cancel_error = -EBUSY;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BUSY);
	update_cancel_error = 0;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_WORKER_CANCEL, response, len));
}

ZTEST(verification, test_update_worker_response_validation)
{
	uint8_t response[VERIFICATION_UPDATE_WORKER_STATUS_SIZE] = {
		VERIFICATION_UPDATE_WORKER_STATUS,
	};

	response[1] = VERIFICATION_UPDATE_WORKER_PHASE_MAX;
	response[2] = 2;
	response[3] = 1;
	sys_put_le32((uint32_t)-EIO, response + 28U);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response,
						sizeof(response)));
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response,
						 sizeof(response) - 1U));
	response[1]++;
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response,
						 sizeof(response)));
	response[1] = 0;
	response[2] = 3;
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response,
						 sizeof(response)));
	response[2] = 0;
	sys_put_le32(1, response + 28U);
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_WORKER_STATUS, response,
						 sizeof(response)));
}

ZTEST(verification, test_update_attempt_status_and_storage_error)
{
	struct cloud_update_attempt attempt = {
		.state = CLOUD_UPDATE_ATTEMPT_PREPARED, .target = MOCK_UPDATE_SENSOR,
		.candidate_id = {88}, .boot_id = {89}, .session_id = {90},
		.candidate.major = 2,
	};
	uint8_t response[VERIFICATION_UPDATE_ATTEMPT_SIZE];
	uint8_t saved[76];
	uint8_t corrupt[76];
	size_t len;

	zassert_ok(nvs_store_init());
	zassert_ok(cloud_update_attempt_prepare(&attempt));
	zassert_equal(verification_handle(VERIFICATION_UPDATE_ATTEMPT_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_ATTEMPT_STATUS, response, len));
	zassert_equal(response[1], attempt.state);
	zassert_equal(response[2], attempt.target);
	zassert_mem_equal(response + 3U, attempt.candidate_id, FW_RECEIVER_ID_SIZE);
	zassert_equal(response[19], attempt.previous.major);
	zassert_equal(response[27], attempt.candidate.major);
	zassert_equal((int32_t)sys_get_le32(response + 35U), 0);
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_ATTEMPT_STATUS, response,
						 len - 1U));
	response[1] = CLOUD_UPDATE_ATTEMPT_TRANSFERRING;
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_ATTEMPT_STATUS, response, len));
	response[1] = CLOUD_UPDATE_ATTEMPT_TRANSFERRING + 1;
	zassert_false(verification_response_valid(VERIFICATION_UPDATE_ATTEMPT_STATUS, response, len));

	zassert_ok(nvs_store_read(NVS_STORE_CLOUD_UPDATE_ATTEMPT, saved, sizeof(saved)));
	memcpy(corrupt, saved, sizeof(corrupt));
	corrupt[8] ^= 1U;
	zassert_ok(nvs_store_write(NVS_STORE_CLOUD_UPDATE_ATTEMPT, corrupt, sizeof(corrupt)));
	zassert_equal(verification_handle(VERIFICATION_UPDATE_ATTEMPT_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPDATE_ATTEMPT_STATUS, response, len));
	zassert_equal((int32_t)sys_get_le32(response + 35U), -EBADMSG);
	zassert_equal(response[1], CLOUD_UPDATE_ATTEMPT_NONE);
	zassert_ok(nvs_store_write(NVS_STORE_CLOUD_UPDATE_ATTEMPT, saved, sizeof(saved)));
	zassert_ok(cloud_update_attempt_cancel(&attempt));
}

/** @brief Set the fatal latched condition for the test. */
void test_set_fatal_latched(bool latched)
{
	verification_fatal_latched = latched;
}

/** @brief Set the fatal query error condition for the test. */
void test_set_fatal_query_error(int error)
{
	fatal_query_error = error;
}

/** @brief Provide the error handling fatal get test fixture. */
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

/** @brief Provide the error handling report verification test fixture. */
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

/** @brief Provide the error handling report verification reset test fixture. */
int error_handling_report_verification_reset(void)
{
	verification_fatal_latched = true;
	verification_fatal_result = -EINPROGRESS;
	k_sem_give(&reset_fatal_reported);
	return 0;
}

/** @brief Provide the error handling verification result test fixture. */
int error_handling_verification_result(void)
{
	return verification_fatal_result;
}

ZTEST(verification, test_mock_update_producer_token_and_backpressure)
{
	const size_t header = 2U + VERIFICATION_RESET_TOKEN_SIZE;
	uint8_t request[2U + VERIFICATION_RESET_TOKEN_SIZE + 33U] = {
		VERIFICATION_MOCK_UPDATE, VERIFICATION_MOCK_UPDATE_STATUS,
	};
	uint8_t response[VERIFICATION_MOCK_UPDATE_STATUS_SIZE];
	uint8_t token[VERIFICATION_RESET_TOKEN_SIZE];
	size_t len;

	zassert_equal(verification_handle_request(request, 2, response, sizeof(response), &len),
		      IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_MOCK_UPDATE, response, len));
	zassert_equal(response[2], 0);
	memcpy(token, response + 30U, sizeof(token));
	request[1] = VERIFICATION_MOCK_UPDATE_OFFER;
	memcpy(request + 2U, token, sizeof(token));
	request[2] ^= 0x80;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	memcpy(request + 2U, token, sizeof(token));
	request[header] = 90;
	request[header + 16U] = 1;
	request[header + 17U] = 1;
	sys_put_le32(4, request + header + 25U);
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_MOCK_UPDATE, response, len));
	zassert_equal((int32_t)sys_get_le32(response + 26U), 0);
	zassert_equal(response[2], 1);
	zassert_equal(response[4], 90);

	request[1] = VERIFICATION_MOCK_UPDATE_SUPPLY;
	sys_put_le32(0, request + header + 16U);
	memset(request + header + 20U, 5, 4);
	zassert_equal(verification_handle_request(request, header + 24U, response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal((int32_t)sys_get_le32(response + 26U), 0);
	zassert_equal(sys_get_le16(response + 24U), 4);
	request[header + 20U] = 6;
	zassert_equal(verification_handle_request(request, header + 24U, response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal((int32_t)sys_get_le32(response + 26U), -EBUSY);
	request[1] = VERIFICATION_MOCK_UPDATE_CLEAR;
	request[header] = 91;
	zassert_equal(verification_handle_request(request, header + 16U, response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal((int32_t)sys_get_le32(response + 26U), -ESTALE);
	zassert_equal(response[2], 1);
	request[header] = 90;
	zassert_equal(verification_handle_request(request, header + 16U, response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal((int32_t)sys_get_le32(response + 26U), 0);
	zassert_equal(response[2], 0);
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
