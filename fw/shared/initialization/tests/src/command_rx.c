#include "error_handling/error_handling.h"
#include "initialization/initialization.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"
#include "uart_mock.h"
#include "verification/verification.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

extern struct k_sem error_reported;
extern enum easnfw_error last_error;
void test_set_hwinfo_result(int result);

K_THREAD_STACK_DEFINE(command_rx_stack, 2048);
static struct k_thread command_rx_thread;
static struct ifl_rx_msgq_data command;
static uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];

static void check_ack(enum ifl_status status)
{
	struct ifl_frame frame;

	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_equal(frame.type, IFL_FRAME_ACK);
	zassert_equal(frame.command, command.command);
	zassert_mem_equal(frame.request_id, command.request_id, IFL_REQUEST_ID_SIZE);
	zassert_equal(frame.payload_len, 6);
	zassert_equal(frame.payload[0], status);
	for (size_t i = 1; i < frame.payload_len; ++i) {
		zassert_equal(frame.payload[i], 0);
	}
}

ZTEST(ifl_command_rx, test_dispatch_and_acknowledgements)
{
	static const uint8_t version[] = "remote";
	struct ifl_startup_gate gate;
	const struct ifl_fw_info info = {
		.version = version, .version_len = sizeof(version) - 1, .reset_cause = 42,
	};
	struct ifl_fw_info response;
	struct init_peer_info snapshot;
	struct ifl_frame frame;
	uint8_t token_response[1 + VERIFICATION_RESET_TOKEN_SIZE];
	size_t len;
	size_t token_len;

	zassert_ok(ifl_parser_thread_prepare());
	zassert_ok(test_uart_prepare(TX_DONE));
	test_set_hwinfo_result(0);
	init_peer_info_reset();
	k_sem_reset(&error_reported);
	zassert_ok(k_sem_init(&gate.sem, 0, 1));
	atomic_set(&gate.succeeded, 1);
	zassert_not_null(k_thread_create(&command_rx_thread, command_rx_stack,
					 K_THREAD_STACK_SIZEOF(command_rx_stack),
					 ifl_command_rx_thread_entry, &gate, NULL, NULL,
					 5, 0, K_NO_WAIT));
	k_sem_give(&gate.sem);

	memset(&command, 0, sizeof(command));
	command.type = IFL_FRAME_COMMAND;
	command.command = IFL_CMD_FW_INFO;
	command.receive_order = 10;
	memset(command.request_id, 0xa5, sizeof(command.request_id));
	zassert_ok(ifl_fw_info_encode(&info, command.payload, sizeof(command.payload), &len));
	command.payload_len = len;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__OK);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_equal(frame.type, IFL_FRAME_RESPONSE);
	zassert_equal(frame.command, command.command);
	zassert_mem_equal(frame.request_id, command.request_id, IFL_REQUEST_ID_SIZE);
	zassert_ok(ifl_fw_info_decode(frame.payload, frame.payload_len, &response));
	zassert_ok(init_peer_info_get(&snapshot));
	zassert_true(snapshot.valid);
	zassert_equal(snapshot.receive_order, 10);
	zassert_equal(snapshot.reset_cause, 42);
	zassert_mem_equal(snapshot.version, version, sizeof(version) - 1);

	command.command = 0xff;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__UNKNOWN_CMD);
	zassert_not_equal(test_uart_get_frame(&frame, decoded, sizeof(decoded)), 0);
	command.command = IFL_CMD_FW_INFO;
	--command.payload_len;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__BAD_LEN);
	command.payload_len = len;
	command.payload[1] = 0xff;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__BAD_PARAM);

	zassert_ok(ifl_fw_info_encode(&info, command.payload, sizeof(command.payload), &len));
	test_set_hwinfo_result(-EIO);
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__INTERNAL_ERR);
	test_set_hwinfo_result(0);
	test_uart_set_behavior(TX_ABORTED);
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__OK);
	zassert_not_equal(test_uart_get_frame(&frame, decoded, sizeof(decoded)), 0);

	test_uart_set_behavior(TX_DONE);
	command.command = IFL_CMD_VERIFICATION;
	command.payload[0] = VERIFICATION_ERROR_STATUS;
	command.payload_len = 1;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__OK);
	zassert_ok(test_uart_get_frame(&frame, decoded, sizeof(decoded)));
	zassert_true(verification_response_valid(VERIFICATION_ERROR_STATUS,
						 frame.payload, frame.payload_len));
	zassert_equal(frame.payload[1], 1);
	command.payload[0] = 0xff;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__BAD_PARAM);
	zassert_not_equal(test_uart_get_frame(&frame, decoded, sizeof(decoded)), 0);

	zassert_equal(verification_handle(VERIFICATION_RESET_TOKEN, token_response,
					  sizeof(token_response), &token_len), IFL_STAT__OK);
	command.payload[0] = VERIFICATION_RESET;
	memcpy(command.payload + 1, token_response + 1, VERIFICATION_RESET_TOKEN_SIZE);
	command.payload_len = token_len;
	test_uart_set_behavior(TX_ABORTED);
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	check_ack(IFL_STAT__OK);
	k_sleep(K_MSEC(150));
	zassert_not_equal(test_uart_get_frame(&frame, decoded, sizeof(decoded)), 0);

	k_sem_reset(&error_reported);
	command.type = 0xfe;
	zassert_ok(k_msgq_put(&ifl_command_rx_queue, &command, K_NO_WAIT));
	zassert_ok(k_sem_take(&error_reported, K_SECONDS(1)));
	zassert_equal(last_error, ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE);
	k_thread_abort(&command_rx_thread);
}

ZTEST_SUITE(ifl_command_rx, NULL, NULL, NULL, NULL, NULL);
