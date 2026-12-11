#include "ifl/ifl.h"
#include "ifl/ifl_tx_internal.h"
#include "initialization/initialization.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"
#include "uart_mock.h"
#include "verification/verification.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

K_THREAD_STACK_DEFINE(command_tx_stack, 2048);
static struct k_thread command_tx_thread;
static struct ifl_tx_result result;
static uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
void test_set_hwinfo_result(int result);

ZTEST(ifl_command_tx, test_requests_retries_and_copied_payload)
{
	uint8_t payload[] = {1, 2, 3};
	struct ifl_tx_params params = {
		.command = IFL_CMD_FW_INFO, .payload = payload, .payload_len = sizeof(payload),
		.max_attempts = 3, .wait_for_response = true, .response_timeout_ms = 5,
	};
	struct ifl_startup_gate gate;
	struct ifl_frame frame;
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
