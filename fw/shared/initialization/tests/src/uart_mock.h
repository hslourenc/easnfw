#ifndef TEST_UART_MOCK_H
#define TEST_UART_MOCK_H

#include "ifl/ifl.h"

#include <stddef.h>
#include <stdint.h>

enum tx_behavior {
	TX_DONE,
	TX_ABORTED,
	TX_WAIT,
	TX_START_FAIL,
};

enum test_reply_mode {
	REPLY_NONE,
	REPLY_OK,
	REPLY_REJECT,
	REPLY_RETRY,
	REPLY_BAD_STOP_RESPONSE,
	REPLY_BAD_MOCK_RESPONSE,
	REPLY_RECEIVER_OPERATION_ERROR,
};

int test_uart_prepare(enum tx_behavior behavior);
const struct device *test_uart_device(void);
void test_uart_set_behavior(enum tx_behavior behavior);
void test_uart_set_reply_mode(enum test_reply_mode mode);
int test_uart_get_frame(struct ifl_frame *frame, uint8_t *decoded, size_t capacity);

#endif
