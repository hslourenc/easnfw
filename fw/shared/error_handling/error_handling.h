/**
 * @file error_handling.h
 * @brief Shared error handling and verification interface.
 */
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
	ERR_NVS_INIT_FAILED,
	ERR_MASS_STORAGE_INIT_FAILED,
	ERR_SENSORS_INIT_FAILED,
	ERR_ACQUISITION_FAILED,
	ERR_ACQUISITION_BLOCKED,
	ERR_ACQUISITION_BUSY,
	/** Terminal modem-library initialization failure on EASNFW-CLOUD. */
	ERR_MODEM_INIT_FAILED,
	/** Number of recognized error codes. */
	ERR_COUNT,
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

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Inject a non-reset fatal error using isolated verification storage.
 *
 * @param error Error classified as a non-reset fatal error.
 * @return 0 on success, -EALREADY if a fatal error is latched, or another error.
 */
int error_handling_report_verification(enum easnfw_error error);

/**
 * @brief Inject an isolated reset-recoverable verification fatal.
 *
 * @return 0 if queued, -EALREADY if a fatal is latched, or another error.
 */
int error_handling_report_verification_reset(void);

/**
 * @brief Get the persistence result of the injected fatal diagnostic.
 *
 * @return 0 when stored, -ENOENT before injection, -EINPROGRESS while pending,
 *         or the persistence or cancellation error.
 */
int error_handling_verification_result(void);
#endif

/**
 * @brief Read the first fatal error latched during the current boot.
 *
 * @param error Receives the latched error.
 * @return 0 on success, -ENOENT if no fatal error is latched, or -EINVAL.
 */
int error_handling_fatal_get(enum easnfw_error *error);

/**
 * @brief Stop component-specific work when a fatal error is first reported.
 *
 * This hook must be safe in interrupt context and must not block.
 */
void error_handling_on_fatal(void);

/**
 * @brief Notify the peer of a fatal error when the IFL is available.
 *
 * Called only from the Error Handling Thread and may wait for IFL.
 */
void error_handling_notify_peer(void);

#endif
