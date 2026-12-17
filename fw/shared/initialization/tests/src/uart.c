/**
 * @file uart.c
 * @brief Test inter-firmware UART initialization and transport.
 */
#include "error_handling/error_handling.h"
#include "error_handling/diagnostic_store.h"
#include "ifl/ifl_uart.h"
#include "ifl/mock_delivery_protocol.h"
#include "ifl/update_quiesce_protocol.h"
#include "objects/msgqueues.h"
#include "verification/verification.h"
#include "fw_upgrade/receiver_protocol.h"
#include "uart_mock.h"

#include <errno.h>
#include <string.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

extern struct k_sem error_reported;
extern enum easnfw_error last_error;

/** One transmission captured by the mock UART. */
struct captured_tx {
	uint8_t data[IFL_MAX_WIRE_FRAME_SIZE];
	size_t len;
};

K_MSGQ_DEFINE(captured_tx_queue, sizeof(struct captured_tx), 8,
	      __alignof__(struct captured_tx));

/** Mutable state for the mocked IFL UART device. */
struct mock_uart {
	uart_callback_t callback;
	void *user_data;
	uint8_t *rx_buffer;
	uint8_t *next_buffer;
	const uint8_t *tx_buffer;
	bool transmitting;
	bool confirm_abort;
	bool capture;
	enum tx_behavior behavior;
	enum test_reply_mode reply_mode;
	unsigned int command_count;
	unsigned int rx_starts;
};

static struct mock_uart mock;
static struct device_state mock_state = {.initialized = 1};
static struct device mock_device;
static struct ifl_chunk_msgq_data chunk;
static struct captured_tx captured_out;
static struct captured_tx captured_in;
static struct ifl_rx_msgq_data generated_reply;
static uint8_t command_decoded[IFL_MAX_DECODED_FRAME_SIZE];

/** @brief Emit an event through the test mock. */
static void emit(struct uart_event *event)
{
	mock.callback(&mock_device, event, mock.user_data);
}

/** @brief Mock callback set for the test. */
static int mock_callback_set(const struct device *dev, uart_callback_t cb, void *data)
{
	ARG_UNUSED(dev);
	mock.callback = cb;
	mock.user_data = data;
	return 0;
}

/** @brief Mock configure for the test. */
static int mock_configure(const struct device *dev, const struct uart_config *config)
{
	ARG_UNUSED(dev);
	zassert_equal(config->baudrate, CONFIG_IFL_UART_BAUDRATE);
	zassert_equal(config->flow_ctrl, UART_CFG_FLOW_CTRL_RTS_CTS);
	return 0;
}

/** @brief Mock rx enable for the test. */
static int mock_rx_enable(const struct device *dev, uint8_t *buffer, size_t len,
			  int32_t timeout)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(timeout);
	zassert_equal(len, CONFIG_IFL_UART_RX_BUF_SIZE);
	mock.rx_buffer = buffer;
	++mock.rx_starts;
	return 0;
}

/** @brief Mock rx buf rsp for the test. */
static int mock_rx_buf_rsp(const struct device *dev, uint8_t *buffer, size_t len)
{
	ARG_UNUSED(dev);
	zassert_equal(len, CONFIG_IFL_UART_RX_BUF_SIZE);
	mock.next_buffer = buffer;
	return 0;
}

/** @brief Mock rx disable for the test. */
static int mock_rx_disable(const struct device *dev)
{
	struct uart_event event = {.type = UART_RX_DISABLED};

	ARG_UNUSED(dev);
	emit(&event);
	return 0;
}

/** @brief Mock tx for the test. */
static int mock_tx(const struct device *dev, const uint8_t *buffer, size_t len,
		   int32_t timeout)
{
	struct uart_event event = {.data.tx.buf = buffer};
	struct ifl_frame command;
	const uint8_t version[] = "peer";
	const struct ifl_fw_info info = {
		.version = version, .version_len = sizeof(version) - 1, .reset_cause = 7,
	};
	size_t response_len;

	ARG_UNUSED(dev);
	ARG_UNUSED(len);
	ARG_UNUSED(timeout);
	if (mock.behavior == TX_START_FAIL) {
		return -EIO;
	}
	if (mock.capture) {
		zassert_true(len <= sizeof(captured_out.data));
		memcpy(captured_out.data, buffer, len);
		captured_out.len = len;
		zassert_ok(k_msgq_put(&captured_tx_queue, &captured_out, K_NO_WAIT));
	}
	if (mock.reply_mode != REPLY_NONE &&
	    ifl_frame_decode(buffer + 1, len - 2, command_decoded,
			     sizeof(command_decoded), &command) == 0 &&
	    command.type == IFL_FRAME_COMMAND) {
		++mock.command_count;
		if (mock.reply_mode != REPLY_RETRY || mock.command_count != 2) {
			memset(&generated_reply, 0, sizeof(generated_reply));
			generated_reply.type = IFL_FRAME_ACK;
			generated_reply.command = command.command;
			memcpy(generated_reply.request_id, command.request_id, IFL_REQUEST_ID_SIZE);
			generated_reply.payload_len = 6;
			generated_reply.payload[0] = mock.reply_mode == REPLY_REJECT ?
				IFL_STAT__BAD_PARAM : IFL_STAT__OK;
			zassert_ok(k_msgq_put(&ifl_command_reply_queue, &generated_reply, K_NO_WAIT));
			if (mock.reply_mode != REPLY_REJECT &&
			    (mock.reply_mode != REPLY_RETRY || mock.command_count >= 3)) {
				generated_reply.type = IFL_FRAME_RESPONSE;
				generated_reply.receive_order = 17;
				if (command.command == IFL_CMD_VERIFICATION) {
					zassert_equal(verification_handle_request(command.payload,
						command.payload_len,
						generated_reply.payload,
						sizeof(generated_reply.payload), &response_len),
						IFL_STAT__OK);
				} else if (command.command == IFL_CMD_CLOUD_STATUS) {
					const struct cloud_connectivity_status status = {
						.state = CLOUD_CONNECTIVITY_SEARCHING,
					};

					zassert_ok(ifl_cloud_status_encode(&status,
						generated_reply.payload,
						sizeof(generated_reply.payload)));
					response_len = IFL_CLOUD_STATUS_SIZE;
				} else if (command.command == IFL_CMD_STOP_ACQUISITION ||
					   command.command == IFL_CMD_DIAGNOSTIC_PUBLISH) {
					response_len = mock.reply_mode == REPLY_BAD_STOP_RESPONSE ? 1 : 0;
				} else if (command.command == IFL_CMD_MOCK_DELIVERY) {
					response_len = MOCK_DELIVERY_RESPONSE_SIZE;
					memset(generated_reply.payload, 0, response_len);
					generated_reply.payload[0] = command.payload[0];
					if (mock.reply_mode == REPLY_BAD_MOCK_RESPONSE) {
						generated_reply.payload[5] = 2;
					}
				} else if (command.command == IFL_CMD_FW_RECEIVER) {
					response_len = FW_RECEIVER_RESPONSE_SIZE;
					memset(generated_reply.payload, 0, response_len);
					generated_reply.payload[0] = command.payload[0];
					if (command.payload[0] != FW_RECEIVER_TRIAL_STATUS) {
						generated_reply.payload[1] = 1;
					}
					if (mock.reply_mode == REPLY_BAD_MOCK_RESPONSE) {
						response_len--;
					} else if (mock.reply_mode == REPLY_RECEIVER_OPERATION_ERROR) {
						sys_put_le32((uint32_t)-EBUSY,
							     generated_reply.payload +
							     (command.payload[0] ==
							      FW_RECEIVER_TRIAL_STATUS ? 34U :
							      1U + 2U * FW_RECEIVER_ID_SIZE + 9U));
					}
				} else if (command.command == IFL_CMD_UPDATE_QUIESCE) {
					response_len = IFL_UPDATE_QUIESCE_RESPONSE_SIZE;
					memset(generated_reply.payload, 0, response_len);
					generated_reply.payload[0] = command.payload[0];
					if (mock.reply_mode == REPLY_BAD_MOCK_RESPONSE) {
						response_len--;
					} else if (mock.reply_mode == REPLY_RECEIVER_OPERATION_ERROR) {
						sys_put_le32((uint32_t)-EBUSY,
							     generated_reply.payload + 1U);
					} else if (command.payload[0] != IFL_UPDATE_QUIESCE_RELEASE) {
						generated_reply.payload[5] = IFL_UPDATE_QUIESCE_QUIESCENT;
					}
				} else if (command.command == IFL_CMD_DIAGNOSTIC_CONTEXT) {
					struct diagnostic_context context = {0};

					diagnostic_context_get(&context);
					zassert_ok(diagnostic_context_encode(
						&context, generated_reply.payload,
						sizeof(generated_reply.payload)));
					response_len = DIAGNOSTIC_CONTEXT_WIRE_SIZE;
				} else {
					zassert_ok(ifl_fw_info_encode(&info, generated_reply.payload,
								      sizeof(generated_reply.payload),
								      &response_len));
				}
				generated_reply.payload_len = response_len;
				zassert_ok(k_msgq_put(&ifl_command_reply_queue, &generated_reply,
						      K_NO_WAIT));
			}
		}
	}
	mock.tx_buffer = buffer;
	mock.transmitting = true;
	if (mock.behavior == TX_DONE || mock.behavior == TX_ABORTED) {
		event.type = mock.behavior == TX_DONE ? UART_TX_DONE : UART_TX_ABORTED;
		mock.transmitting = false;
		emit(&event);
	}
	return 0;
}

/** @brief Mock tx abort for the test. */
static int mock_tx_abort(const struct device *dev)
{
	struct uart_event event = {
		.type = UART_TX_ABORTED, .data.tx.buf = mock.tx_buffer,
	};

	ARG_UNUSED(dev);
	if (!mock.transmitting) {
		return -EFAULT;
	}
	if (mock.confirm_abort) {
		mock.transmitting = false;
		emit(&event);
	}
	return 0;
}

static DEVICE_API(uart, mock_api) = {
	.configure = mock_configure,
	.callback_set = mock_callback_set,
	.tx = mock_tx,
	.tx_abort = mock_tx_abort,
	.rx_enable = mock_rx_enable,
	.rx_buf_rsp = mock_rx_buf_rsp,
	.rx_disable = mock_rx_disable,
};

static struct device mock_device = {
	.api = &mock_api,
	.state = &mock_state,
};

/** @brief Configure uart prepare for the test. */
int test_uart_prepare(enum tx_behavior behavior)
{
	memset(&mock, 0, sizeof(mock));
	k_msgq_purge(&captured_tx_queue);
	mock.behavior = behavior;
	mock.capture = true;
	return ifl_uart_init(&mock_device);
}

/** @brief Configure uart device for the test. */
const struct device *test_uart_device(void)
{
	return &mock_device;
}

/** @brief Configure uart set behavior for the test. */
void test_uart_set_behavior(enum tx_behavior behavior)
{
	mock.behavior = behavior;
}

/** @brief Configure uart set reply mode for the test. */
void test_uart_set_reply_mode(enum test_reply_mode mode)
{
	mock.reply_mode = mode;
	mock.command_count = 0;
}

/** @brief Configure uart get frame for the test. */
int test_uart_get_frame(struct ifl_frame *frame, uint8_t *decoded, size_t capacity)
{
	int err = k_msgq_get(&captured_tx_queue, &captured_in, K_MSEC(50));

	if (err != 0) {
		return err;
	}
	return ifl_frame_decode(captured_in.data + 1, captured_in.len - 2,
				decoded, capacity, frame);
}

ZTEST(ifl_uart, test_receive_loss_buffers_and_cleanup)
{
	struct uart_event event;
	struct ifl_uart_buffer_stats stats;
	struct ifl_uart_queue_stats queue_stats;
	struct ifl_uart_telemetry telemetry;
	uint8_t *first_buffer;
	uint8_t response[2];
	size_t response_len;

	memset(&mock, 0, sizeof(mock));
	k_msgq_purge(&ifl_rx_chunk_queue);
	k_sem_reset(&error_reported);
	zassert_ok(ifl_uart_init(&mock_device));
	zassert_ok(ifl_uart_rx_start());
	first_buffer = mock.rx_buffer;
	event = (struct uart_event) {.type = UART_RX_BUF_REQUEST};
	emit(&event);
	zassert_not_equal(mock.next_buffer, first_buffer);
	event = (struct uart_event) {
		.type = UART_RX_BUF_RELEASED, .data.rx_buf.buf = first_buffer,
	};
	emit(&event);
	event.type = UART_RX_BUF_REQUEST;
	emit(&event);
	zassert_equal(mock.next_buffer, first_buffer);
	ifl_uart_buffer_stats_get(&stats);
	zassert_equal(stats.given, 2);
	zassert_equal(stats.released, 1);
	zassert_equal(stats.reused, 1);

	first_buffer[2] = 0xa5;
	event = (struct uart_event) {
		.type = UART_RX_RDY,
		.data.rx = {.buf = first_buffer, .offset = 2, .len = 1},
	};
	emit(&event);
	zassert_ok(k_msgq_get(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
	zassert_equal(chunk.len, 1);
	zassert_equal(chunk.data[0], 0xa5);
	zassert_equal(chunk.loss_count, 0);

	ifl_uart_verify_queue_start();
	for (int i = 0; i < CONFIG_IFL_RX_CHUNK_QUEUE_SIZE; ++i) {
		emit(&event);
	}
	emit(&event);
	zassert_ok(k_sem_take(&error_reported, K_NO_WAIT));
	zassert_equal(last_error, ERR_IFL_RX_CHUNK_QUEUE_FULL);
	ifl_uart_verify_queue_get(&queue_stats, true);
	zassert_equal(queue_stats.peak, CONFIG_IFL_RX_CHUNK_QUEUE_SIZE);
	zassert_equal(queue_stats.loss_count, 1);
	ifl_uart_telemetry_get(&telemetry);
	zassert_equal(telemetry.peak, CONFIG_IFL_RX_CHUNK_QUEUE_SIZE);
	zassert_equal(telemetry.queue_drops, 1);
	zassert_equal(telemetry.loss_events, 1);
	k_msgq_purge(&ifl_rx_chunk_queue);
	emit(&event);
	zassert_ok(k_msgq_get(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
	zassert_equal(chunk.loss_count, 1);

	event.type = UART_RX_STOPPED;
	emit(&event);
	event.type = UART_RX_DISABLED;
	emit(&event);
	zassert_equal(mock.rx_starts, 2);
	event = (struct uart_event) {
		.type = UART_RX_RDY,
		.data.rx = {.buf = mock.rx_buffer, .offset = 0, .len = 1},
	};
	emit(&event);
	zassert_ok(k_msgq_get(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
	zassert_equal(chunk.loss_count, 3);
	zassert_equal(verification_handle(VERIFICATION_UART_RX_STOPPED, response,
					  sizeof(response), &response_len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UART_RX_STOPPED,
						 response, response_len));
	zassert_equal(last_error, ERR_IFL_RX_UART_ERROR);
	zassert_equal(verification_handle(VERIFICATION_UART_RX_DISABLED, response,
					  sizeof(response), &response_len), IFL_STAT__OK);
	zassert_equal(mock.rx_starts, 3);
	zassert_equal(verification_handle(VERIFICATION_UART_TX_ABORTED, response,
					  sizeof(response), &response_len), IFL_STAT__OK);
	{
		struct ifl_uart_drop_status before, after;
		uint8_t drop_response[11];
		size_t drop_response_len;

		ifl_uart_verify_drop_status(&before);
		zassert_equal(verification_handle(VERIFICATION_RX_DROP_ARM, drop_response,
						  sizeof(drop_response), &drop_response_len),
			      IFL_STAT__OK);
		zassert_true(verification_response_valid(VERIFICATION_RX_DROP_ARM, drop_response,
							 drop_response_len));
		zassert_equal(ifl_uart_verify_drop_next(), -EBUSY);
		ifl_uart_verify_drop_status(&after);
		zassert_true(after.armed);
		zassert_false(after.dropped);
		k_sem_reset(&error_reported);
		emit(&event);
		zassert_ok(k_sem_take(&error_reported, K_NO_WAIT));
		zassert_equal(last_error, ERR_IFL_RX_CHUNK_QUEUE_FULL);
		zassert_not_equal(k_msgq_get(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT), 0);
		ifl_uart_verify_drop_status(&after);
		zassert_false(after.armed);
		zassert_true(after.dropped);
		zassert_equal(after.loss_count, before.loss_count + 1);
		zassert_equal(verification_handle(VERIFICATION_RX_DROP_STATUS, drop_response,
						  sizeof(drop_response), &drop_response_len),
			      IFL_STAT__OK);
		zassert_true(verification_response_valid(VERIFICATION_RX_DROP_STATUS,
							 drop_response, drop_response_len));
		zassert_equal(drop_response[1], 0);
		zassert_equal(drop_response[2], 1);
		emit(&event);
		zassert_ok(k_msgq_get(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
		zassert_equal(chunk.loss_count, after.loss_count);
	}
	zassert_ok(ifl_uart_rx_cleanup(K_MSEC(10)));
	zassert_equal(mock.rx_starts, 3);
}

ZTEST(ifl_uart, test_transmission_terminal_events_and_unavailable)
{
	const struct ifl_frame frame = {.type = IFL_FRAME_COMMAND, .command = 2};

	memset(&mock, 0, sizeof(mock));
	k_sem_reset(&error_reported);
	zassert_ok(ifl_uart_init(&mock_device));
	mock.behavior = TX_DONE;
	zassert_ok(ifl_uart_send(&frame));
	mock.behavior = TX_ABORTED;
	zassert_equal(ifl_uart_send(&frame), -EIO);
	zassert_equal(last_error, ERR_IFL_UART_TX_FAILED);
	mock.behavior = TX_WAIT;
	mock.confirm_abort = true;
	zassert_equal(ifl_uart_send(&frame), -EIO);
	zassert_equal(last_error, ERR_IFL_UART_TX_FAILED);
	mock.confirm_abort = false;
	zassert_not_equal(ifl_uart_send(&frame), 0);
	zassert_equal(last_error, ERR_IFL_UART_TX_UNAVAILABLE);
	zassert_not_equal(ifl_uart_send(&frame), 0);
	mock.confirm_abort = true;
	zassert_ok(ifl_uart_init(&mock_device));
	mock.behavior = TX_START_FAIL;
	zassert_not_equal(ifl_uart_send(&frame), 0);
	zassert_equal(last_error, ERR_IFL_UART_TX_UNAVAILABLE);
}

ZTEST_SUITE(ifl_uart, NULL, NULL, NULL, NULL, NULL);
