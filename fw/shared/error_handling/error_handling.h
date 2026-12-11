#ifndef EASNFW_ERROR_HANDLING_H
#define EASNFW_ERROR_HANDLING_H

#include <stdbool.h>

/** Errors reported to the Error Handling module. */
enum easnfw_error {
	ERR_IFL_INIT_FAILED,
	ERR_PEER_HANDSHAKE_FAILED,
	ERR_IFL_RX_FRAME_INVALID_CRC,
	ERR_IFL_TX_THREAD_UNEXPECTED_ACK,
	ERR_IFL_TX_THREAD_UNEXPECTED_RSP,
	ERR_IFL_TX_REQUEST_ID_FAILED,
	ERR_IFL_UART_TX_MUTEX_TIMEOUT,
	ERR_IFL_UART_TX_FAILED,
	ERR_IFL_UART_TX_UNAVAILABLE,
	ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE,
	ERR_IFL_RX_FRAME_INVALID,
	ERR_IFL_RX_CHUNK_QUEUE_FULL,
	ERR_IFL_RX_MSGQ_FULL,
	ERR_IFL_RX_ORDER_EXHAUSTED,
	ERR_IFL_RX_UART_ERROR,
	ERR_IFL_RX_UART_ENABLE_FAILED,
};

/**
 * @brief Initialize the Error Handling module.
 *
 * @return 0 on success, or a negative error code.
 */
int error_handling_init(void);

/**
 * @brief Check the queue configuration and Error Handling Thread state.
 *
 * @return True if the queue is ready and the thread is running.
 */
bool error_handling_is_ready(void);

/**
 * @brief Report an error without waiting for queue space.
 *
 * @param error Error to report.
 * @return 0 on success, or a negative error code.
 */
int error_handling_report(enum easnfw_error error);

#endif
