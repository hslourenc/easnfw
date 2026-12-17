/**
 * @file uart_mock.h
 * @brief Inter-firmware UART test mock interface.
 */
#ifndef TEST_UART_MOCK_H
#define TEST_UART_MOCK_H

#include "ifl/ifl.h"

#include <stddef.h>
#include <stdint.h>

/** UART transmission behavior configured for a test. */
enum tx_behavior {
	TX_DONE,
	TX_ABORTED,
	TX_WAIT,
	TX_START_FAIL,
};

/** Reply behavior simulated by the mock UART. */
enum test_reply_mode {
	REPLY_NONE,
	REPLY_OK,
	REPLY_REJECT,
	REPLY_RETRY,
	REPLY_BAD_STOP_RESPONSE,
	REPLY_BAD_MOCK_RESPONSE,
	REPLY_RECEIVER_OPERATION_ERROR,
};

/**
 * @brief Prepare the mock UART with the selected transmit behavior.
 *
 * @param behavior Behavior to apply.
 * @return 0 on success or a negative error code.
 */
int test_uart_prepare(enum tx_behavior behavior);
/**
 * @brief Get the mock UART device used by the tests.
 *
 * @return Mock UART device.
 */
const struct device *test_uart_device(void);
/**
 * @brief Change the mock UART transmit behavior.
 *
 * @param behavior Behavior to apply.
 */
void test_uart_set_behavior(enum tx_behavior behavior);
/**
 * @brief Select the reply behavior simulated by the mock UART.
 *
 * @param mode Reply behavior to apply.
 */
void test_uart_set_reply_mode(enum test_reply_mode mode);
/**
 * @brief Read the next frame transmitted through the mock UART.
 *
 * @param frame Receives the decoded frame.
 * @param decoded Storage for decoded frame bytes.
 * @param capacity Available decoded-byte capacity.
 * @return 0 on success or a negative error code.
 */
int test_uart_get_frame(struct ifl_frame *frame, uint8_t *decoded, size_t capacity);

#endif
