#ifndef EASNFW_VERIFICATION_H
#define EASNFW_VERIFICATION_H

#include "ifl/ifl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of a per-boot verification reset token. */
#define VERIFICATION_RESET_TOKEN_SIZE 16U

/** Operations provided by verification images over IFL. */
enum verification_operation {
	VERIFICATION_ERROR_STATUS = 1,
	VERIFICATION_IFL_STATUS = 2,
	VERIFICATION_PEER_INFO = 3,
	VERIFICATION_ASYNC_FW_INFO = 4,
	VERIFICATION_UART_BUFFERS = 5,
	VERIFICATION_UART_RX_STOPPED = 6,
	VERIFICATION_UART_RX_DISABLED = 7,
	VERIFICATION_UART_TX_ABORTED = 8,
	VERIFICATION_RESET_TOKEN = 9,
	VERIFICATION_RESET = 10,
	VERIFICATION_UPLOAD_STATUS = 11,
	VERIFICATION_UPLOAD_WRITE = 12,
	VERIFICATION_UPLOAD_UPGRADE = 13,
	VERIFICATION_DROP_ACK_ONCE = 14,
	VERIFICATION_DROP_RESPONSE_ONCE = 15,
	VERIFICATION_DROP_ACK_ALL = 16,
	VERIFICATION_DROP_RESPONSE_ALL = 17,
	VERIFICATION_RX_DROP_ARM = 18,
	VERIFICATION_RX_DROP_STATUS = 19,
};

/**
 * @brief Queue an asynchronous firmware-information command to the peer.
 *
 * @param status Receives the request submission status.
 * @return 0 if local firmware information was obtained, or a negative error.
 */
int verification_send_fw_info_async(enum ifl_tx_request_status *status);

/**
 * @brief Execute a verification operation.
 *
 * @param operation Requested operation.
 * @param response Output buffer.
 * @param capacity Available output bytes.
 * @param response_len Receives the number of response bytes.
 * @return IFL acknowledgement status.
 */
enum ifl_status verification_handle(uint8_t operation, uint8_t *response,
				    size_t capacity, size_t *response_len);

/**
 * @brief Execute an encoded IFL verification request.
 *
 * @param request Request bytes.
 * @param request_len Number of request bytes.
 * @param response Output buffer.
 * @param capacity Available output bytes.
 * @param response_len Receives the number of response bytes.
 * @return IFL acknowledgement status.
 */
enum ifl_status verification_handle_request(const uint8_t *request, size_t request_len,
					    uint8_t *response, size_t capacity,
					    size_t *response_len);

/**
 * @brief Schedule an accepted reset after its response has been transmitted.
 *
 * @param operation The completed verification operation.
 */
void verification_response_sent(uint8_t operation);

/**
 * @brief Check whether an IFL verification response has the expected format.
 *
 * @param operation Requested operation.
 * @param response Encoded response.
 * @param len Encoded response length.
 * @return True if the response is valid for the operation.
 */
bool verification_response_valid(uint8_t operation, const uint8_t *response, size_t len);

#endif
