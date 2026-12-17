/**
 * @file command_tx.c
 * @brief Test inter-firmware command transmit initialization.
 */
#include "ifl/ifl.h"
#include "ifl/mock_delivery_protocol.h"
#include "error_handling/diagnostic_store.h"
#include "ifl/ifl_tx_internal.h"
#include "initialization/initialization.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"
#include "uart_mock.h"
#include "verification/verification.h"
#include "fw_upgrade/receiver_protocol.h"
#include "update_peer.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

K_THREAD_STACK_DEFINE(command_tx_stack, 2048);
K_THREAD_STACK_DEFINE(delayed_reply_stack, 2048);
static struct k_thread command_tx_thread;
static struct k_thread delayed_reply_thread;
static struct ifl_tx_result result;
static uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
void test_set_hwinfo_result(int result);

/** @brief Reply after the normal ACK timeout, as a slow verification peer would. */
static void delayed_reply(void *arg1, void *arg2, void *arg3)
{
	struct ifl_rx_msgq_data reply = {0};
	struct ifl_frame frame;
	uint8_t frame_data[IFL_MAX_DECODED_FRAME_SIZE];

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	do {
		zassert_ok(test_uart_get_frame(&frame, frame_data, sizeof(frame_data)));
	} while (frame.command != IFL_CMD_VERIFICATION);
	reply.command = frame.command;
	memcpy(reply.request_id, frame.request_id, sizeof(reply.request_id));
	k_sleep(K_MSEC(CONFIG_IFL_ACK_TIMEOUT + 10));
	reply.type = IFL_FRAME_ACK;
	reply.payload_len = 6;
	reply.payload[0] = IFL_STAT__OK;
	zassert_ok(k_msgq_put(&ifl_command_reply_queue, &reply, K_NO_WAIT));
	reply.type = IFL_FRAME_RESPONSE;
	reply.payload_len = 2;
	reply.payload[0] = VERIFICATION_ERROR_STATUS;
	reply.payload[1] = 1;
	zassert_ok(k_msgq_put(&ifl_command_reply_queue, &reply, K_NO_WAIT));
}

ZTEST(ifl_command_tx, test_requests_retries_and_copied_payload)
{
	uint8_t payload[] = {1, 2, 3};
	struct ifl_tx_params params = {
		.command = IFL_CMD_FW_INFO, .payload = payload, .payload_len = sizeof(payload),
		.max_attempts = 3, .wait_for_response = true, .response_timeout_ms = 5,
	};
	struct ifl_startup_gate gate;
	struct ifl_frame frame;
	struct cloud_connectivity_status cloud_status;
	struct diagnostic_context context;
	struct init_peer_info snapshot;
	struct init_peer_handshake handshake;
	uint8_t request_id[IFL_REQUEST_ID_SIZE];

	atomic_set(&ifl_request_admission, 0);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_UNAVAILABLE);
	zassert_ok(ifl_parser_thread_prepare());
	zassert_ok(test_uart_prepare(TX_DONE));
	zassert_ok(k_sem_init(&gate.sem, 0, 1));
	atomic_set(&gate.succeeded, 1);
	atomic_set(&ifl_request_admission, 1);
	zassert_not_null(k_thread_create(&command_tx_thread, command_tx_stack,
					 K_THREAD_STACK_SIZEOF(command_tx_stack),
					 ifl_command_tx_thread_entry, &gate, NULL, NULL,
					 5, 0, K_NO_WAIT));

	test_uart_set_reply_mode(REPLY_OK);
	zassert_equal(ifl_transmit_async(&params), IFL_TX_REQ_STATUS_SUCCESS);
	payload[0] = 9;
	k_sem_give(&gate.sem);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_equal(frame.payload[0], 1);

	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_acked);
	zassert_true(result.cmd_accepted);
	zassert_false(result.ack_timed_out);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_order, 17);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_equal(frame.payload[0], 9);

	zassert_equal(ifl_cloud_status_get(NULL, &result), -EINVAL);
	zassert_ok(ifl_cloud_status_get(&cloud_status, &result));
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_len, IFL_CLOUD_STATUS_SIZE);
	zassert_equal(cloud_status.state, CLOUD_CONNECTIVITY_SEARCHING);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_ok(diagnostic_context_query(&context, &result));
	zassert_equal(context.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));

	params.command = IFL_CMD_STOP_ACQUISITION;
	params.payload = NULL;
	params.payload_len = 0;
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_acked);
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_len, 0);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	params.max_attempts = 1;
	test_uart_set_reply_mode(REPLY_BAD_STOP_RESPONSE);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_true(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	params.command = IFL_CMD_DIAGNOSTIC_PUBLISH;
	params.payload = payload;
	params.payload_len = 1;
	test_uart_set_reply_mode(REPLY_OK);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_len, 0);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	test_uart_set_reply_mode(REPLY_BAD_STOP_RESPONSE);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_true(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	params.command = IFL_CMD_MOCK_DELIVERY;
	params.payload = payload;
	params.payload_len = 1;
	payload[0] = MOCK_DELIVERY_BEGIN;
	test_uart_set_reply_mode(REPLY_OK);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_len, MOCK_DELIVERY_RESPONSE_SIZE);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	test_uart_set_reply_mode(REPLY_BAD_MOCK_RESPONSE);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_true(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	params.command = IFL_CMD_FW_RECEIVER;
	payload[0] = FW_RECEIVER_STATUS;
	test_uart_set_reply_mode(REPLY_OK);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_equal(result.response_len, FW_RECEIVER_RESPONSE_SIZE);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	{
		struct fw_receiver_status receiver_status;
		struct fw_trial trial;
		const uint8_t session[FW_RECEIVER_ID_SIZE] = {1};
		uint8_t flags;
		int scan_error;
		int operation_error;

		zassert_ok(cloud_update_peer_quiesce(IFL_UPDATE_QUIESCE_ACQUIRE, session, 1000,
						     &flags, &scan_error, &operation_error));
		zassert_ok(operation_error);
		zassert_ok(scan_error);
		zassert_equal(flags, IFL_UPDATE_QUIESCE_QUIESCENT);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_equal(frame.command, IFL_CMD_UPDATE_QUIESCE);
		zassert_equal(sys_get_le32(frame.payload + 1U + FW_RECEIVER_ID_SIZE), 1000);
		zassert_ok(cloud_update_peer_trial_get(&trial, &operation_error));
		zassert_ok(operation_error);
		zassert_equal(trial.result, FW_TRIAL_NONE);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_ok(cloud_update_peer_request(payload, 1, &receiver_status,
						     &operation_error));
		zassert_ok(operation_error);
		zassert_equal(receiver_status.phase, FW_RECEIVER_IDLE);
		zassert_equal(receiver_status.next_offset, 0);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		test_uart_set_reply_mode(REPLY_RECEIVER_OPERATION_ERROR);
		zassert_ok(cloud_update_peer_request(payload, 1, &receiver_status,
						     &operation_error));
		zassert_equal(operation_error, -EBUSY);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_ok(cloud_update_peer_trial_get(&trial, &operation_error));
		zassert_equal(operation_error, -EBUSY);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_ok(cloud_update_peer_quiesce(IFL_UPDATE_QUIESCE_STATUS, session, 0,
						     &flags, &scan_error, &operation_error));
		zassert_equal(operation_error, -EBUSY);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		test_uart_set_reply_mode(REPLY_BAD_MOCK_RESPONSE);
		zassert_equal(cloud_update_peer_request(payload, 1, &receiver_status,
							&operation_error), -EIO);
		for (int i = 0; i < CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS; ++i) {
			zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		}
		{
			uint8_t response[VERIFICATION_UPDATE_PEER_STATUS_SIZE];
			size_t response_len;

			test_uart_set_reply_mode(REPLY_OK);
			zassert_equal(verification_handle(VERIFICATION_UPDATE_PEER_STATUS, response,
							  sizeof(response), &response_len),
				      IFL_STAT__OK);
			zassert_true(verification_response_valid(VERIFICATION_UPDATE_PEER_STATUS,
								 response, response_len));
			zassert_equal(response[9], FW_RECEIVER_IDLE);
			zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
			response[9] = FW_RECEIVER_STAGED + 1U;
			zassert_false(verification_response_valid(VERIFICATION_UPDATE_PEER_STATUS,
								  response, response_len));
		}
		{
			const size_t header = 1U + VERIFICATION_RESET_TOKEN_SIZE;
			uint8_t request[1U + VERIFICATION_RESET_TOKEN_SIZE + 1U +
					FW_RECEIVER_ID_SIZE + 4U] = {VERIFICATION_UPDATE_QUIESCE};
			uint8_t response[1U + IFL_UPDATE_QUIESCE_RESPONSE_SIZE];
			uint8_t token_response[1U + VERIFICATION_RESET_TOKEN_SIZE];
			size_t response_len;

			zassert_equal(verification_handle(VERIFICATION_RESET_TOKEN, token_response,
							  sizeof(token_response), &response_len),
				      IFL_STAT__OK);
			memcpy(request + 1U, token_response + 1U, VERIFICATION_RESET_TOKEN_SIZE);
			request[header] = IFL_UPDATE_QUIESCE_ACQUIRE;
			memcpy(request + header + 1U, session, sizeof(session));
			sys_put_le32(1000, request + header + 1U + sizeof(session));
			zassert_equal(verification_handle_request(request, sizeof(request) - 1U,
					response, sizeof(response), &response_len), IFL_STAT__BAD_LEN);
			request[1] ^= 1U;
			zassert_equal(verification_handle_request(request, sizeof(request), response,
					sizeof(response), &response_len), IFL_STAT__BAD_PARAM);
			request[1] ^= 1U;
			zassert_equal(verification_handle_request(request, sizeof(request), response,
					sizeof(response), &response_len), IFL_STAT__OK);
			zassert_true(verification_response_valid(VERIFICATION_UPDATE_QUIESCE,
								 response, response_len));
			zassert_equal(response[1], IFL_UPDATE_QUIESCE_ACQUIRE);
			zassert_equal(response[6], IFL_UPDATE_QUIESCE_QUIESCENT);
			zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
			zassert_equal(frame.command, IFL_CMD_UPDATE_QUIESCE);
			zassert_mem_equal(frame.payload + 1U, session, sizeof(session));
			zassert_equal(sys_get_le32(frame.payload + 1U + sizeof(session)), 1000);
			response[6] |= 0x80U;
			zassert_false(verification_response_valid(VERIFICATION_UPDATE_QUIESCE,
								  response, response_len));
			test_uart_set_reply_mode(REPLY_RECEIVER_OPERATION_ERROR);
			request[header] = IFL_UPDATE_QUIESCE_STATUS;
			zassert_equal(verification_handle_request(request, sizeof(request) - 4U,
					response, sizeof(response), &response_len), IFL_STAT__OK);
			zassert_true(verification_response_valid(VERIFICATION_UPDATE_QUIESCE,
								 response, response_len));
			zassert_equal((int32_t)sys_get_le32(response + 2U), -EBUSY);
			zassert_equal(response[6], 0);
			zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
			test_uart_set_reply_mode(REPLY_OK);
		}
	}
	test_uart_set_reply_mode(REPLY_BAD_MOCK_RESPONSE);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_accepted);
	zassert_true(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	params.max_attempts = 3;
	params.command = IFL_CMD_FW_INFO;
	params.payload = payload;
	params.payload_len = sizeof(payload);

	test_uart_set_reply_mode(REPLY_OK);
	test_set_hwinfo_result(0);
	init_peer_info_reset();
	zassert_ok(init_peer_handshake());
	zassert_ok(init_peer_handshake_get(&handshake));
	zassert_equal(handshake.status, PEER_HANDSHAKE_STATUS_SUCCESS);
	zassert_true(handshake.request_made);
	zassert_true(handshake.cmd_acked);
	zassert_true(handshake.cmd_accepted);
	zassert_false(handshake.response_timed_out);
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_true(snapshot.valid);
	zassert_equal(snapshot.receive_order, 17);
	zassert_equal(snapshot.reset_cause, 7);
	zassert_mem_equal(snapshot.version, "peer", 4);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	test_set_hwinfo_result(-EIO);
	zassert_equal(init_peer_handshake(), -EIO);
	zassert_ok(init_peer_handshake_get(&handshake));
	zassert_equal(handshake.status, PEER_HANDSHAKE_STATUS_FAILED);
	zassert_false(handshake.request_made);
	test_set_hwinfo_result(0);

	params.command = IFL_CMD_VERIFICATION;
	params.payload_len = 1;
	test_uart_set_reply_mode(REPLY_OK);
	for (uint8_t operation = VERIFICATION_ERROR_STATUS;
	     operation <= VERIFICATION_UART_BUFFERS; ++operation) {
		if (operation == VERIFICATION_ASYNC_FW_INFO) {
			continue;
		}
		payload[0] = operation;
		zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
		zassert_true(result.cmd_accepted);
		zassert_false(result.response_timed_out);
		zassert_true(verification_response_valid(operation, result.response,
							 result.response_len));
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	}
	{
		uint8_t response[2];
		size_t len;

		zassert_equal(verification_handle(VERIFICATION_ASYNC_FW_INFO, response,
						  sizeof(response), &len), IFL_STAT__OK);
		zassert_true(verification_response_valid(VERIFICATION_ASYNC_FW_INFO,
							 response, len));
		zassert_equal(response[1], IFL_TX_REQ_STATUS_SUCCESS);
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_equal(frame.command, IFL_CMD_FW_INFO);
	}
	params.command = IFL_CMD_FW_INFO;
	params.payload_len = sizeof(payload);

	params.verification_ack_timeout_ms = 50;
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_INVALID_PARAM);
	params.command = IFL_CMD_VERIFICATION;
	params.payload_len = 1;
	params.max_attempts = 1;
	payload[0] = VERIFICATION_ERROR_STATUS;
	test_uart_set_reply_mode(REPLY_NONE);
	zassert_not_null(k_thread_create(&delayed_reply_thread, delayed_reply_stack,
					 K_THREAD_STACK_SIZEOF(delayed_reply_stack), delayed_reply,
					 NULL, NULL, NULL, 5, 0, K_NO_WAIT));
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_acked);
	zassert_true(result.cmd_accepted);
	zassert_false(result.response_timed_out);
	zassert_ok(k_thread_join(&delayed_reply_thread, K_SECONDS(1)));
	params.verification_ack_timeout_ms = 0;
	params.command = IFL_CMD_FW_INFO;
	params.payload_len = sizeof(payload);
	params.max_attempts = 3;

	params.verification_drop_limit = 1;
	params.verification_drop_type = IFL_FRAME_RESPONSE;
	params.wait_for_response = false;
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_INVALID_PARAM);
	params.verification_drop_type = IFL_FRAME_COMMAND;
	params.wait_for_response = true;
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_INVALID_PARAM);
	params.verification_drop_limit = 0;

	test_uart_set_reply_mode(REPLY_REJECT);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_acked);
	zassert_false(result.cmd_accepted);
	zassert_true(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));

	test_uart_set_reply_mode(REPLY_RETRY);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.cmd_acked);
	zassert_false(result.ack_timed_out);
	zassert_false(result.response_timed_out);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	memcpy(request_id, frame.request_id, sizeof(request_id));
	for (int i = 0; i < 2; ++i) {
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
		zassert_mem_equal(frame.request_id, request_id, sizeof(request_id));
	}

	{
		const uint8_t operations[] = {
			VERIFICATION_DROP_ACK_ONCE, VERIFICATION_DROP_RESPONSE_ONCE,
			VERIFICATION_DROP_ACK_ALL, VERIFICATION_DROP_RESPONSE_ALL,
		};
		uint8_t response[7];
		size_t len;

		for (size_t i = 0; i < ARRAY_SIZE(operations); ++i) {
			bool all = i >= 2;
			bool ack = i == 0 || i == 2;
			uint8_t attempts = all ? CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS : 2;

			test_uart_set_reply_mode(REPLY_OK);
			zassert_equal(verification_handle(operations[i], response, sizeof(response),
							  &len), IFL_STAT__OK);
			zassert_true(verification_response_valid(operations[i], response, len));
			zassert_equal(response[1], attempts);
			zassert_equal(response[2], all ? attempts : 1);
			zassert_equal(response[3], all && ack);
			zassert_equal(response[4], !(all && ack));
			zassert_equal(response[5], !(all && ack));
			zassert_equal(response[6], all);
			for (int j = 0; j < attempts; ++j) {
				zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
				if (j == 0) {
					memcpy(request_id, frame.request_id, sizeof(request_id));
				} else {
					zassert_mem_equal(frame.request_id, request_id,
							  sizeof(request_id));
				}
			}
		}
	}

	test_uart_set_reply_mode(REPLY_NONE);
	zassert_equal(ifl_transmit_sync(&params, &result), IFL_TX_REQ_STATUS_SUCCESS);
	zassert_true(result.ack_timed_out);
	zassert_false(result.cmd_acked);
	for (int i = 0; i < 3; ++i) {
		zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	}
	params.max_attempts = 0;
	zassert_equal(ifl_transmit_async(&params), IFL_TX_REQ_STATUS_INVALID_PARAM);
	atomic_set(&ifl_request_admission, 0);
	{
		uint8_t response[2];
		size_t len;

		zassert_equal(verification_handle(VERIFICATION_ASYNC_FW_INFO, response,
						  sizeof(response), &len), IFL_STAT__OK);
		zassert_equal(response[1], IFL_TX_REQ_STATUS_UNAVAILABLE);
		test_set_hwinfo_result(-EIO);
		zassert_equal(verification_handle(VERIFICATION_ASYNC_FW_INFO, response,
						  sizeof(response), &len),
			      IFL_STAT__INTERNAL_ERR);
		test_set_hwinfo_result(0);
	}
	k_thread_abort(&command_tx_thread);
}

ZTEST_SUITE(ifl_command_tx, NULL, NULL, NULL, NULL, NULL);
