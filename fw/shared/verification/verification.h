/**
 * @file verification.h
 * @brief Inter-firmware verification service interface.
 */
#ifndef EASNFW_VERIFICATION_H
#define EASNFW_VERIFICATION_H

#include "ifl/ifl.h"
#include "error_handling/diagnostic_message.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of a per-boot verification reset token. */
#define VERIFICATION_RESET_TOKEN_SIZE 16U
/** Length of a present simulated debug-delivery observation. */
#define VERIFICATION_DEBUG_STATUS_SIZE 40U
/** Length of a completed isolated fatal-diagnostic observation. */
#define VERIFICATION_FATAL_STATUS_SIZE (2U + DIAGNOSTIC_MESSAGE_SIZE)
/** Length of an isolated reset-fault observation. */
#define VERIFICATION_RESET_FATAL_STATUS_SIZE (2U + VERIFICATION_RESET_TOKEN_SIZE + 5U)
/** Length of a simulated-update producer response. */
#define VERIFICATION_MOCK_UPDATE_STATUS_SIZE 46U
/** Length of a peer automatic-update receiver status response. */
#define VERIFICATION_UPDATE_PEER_STATUS_SIZE 19U
/** Length of an experimental update-worker status response. */
#define VERIFICATION_UPDATE_WORKER_STATUS_SIZE 36U
/** Length of a persistent update-attempt observation. */
#define VERIFICATION_UPDATE_ATTEMPT_SIZE 39U
/** Largest experimental update-worker phase value. */
#define VERIFICATION_UPDATE_WORKER_PHASE_MAX 13U
/** Largest persistent update-attempt state value. */
#define VERIFICATION_UPDATE_ATTEMPT_STATE_MAX 5U

/** Verification-only simulated-update producer operations. */
enum verification_mock_update_operation {
	VERIFICATION_MOCK_UPDATE_STATUS,
	VERIFICATION_MOCK_UPDATE_OFFER,
	VERIFICATION_MOCK_UPDATE_SUPPLY,
	VERIFICATION_MOCK_UPDATE_CLEAR,
};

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
	VERIFICATION_NVS_STATUS = 20,
	VERIFICATION_RESET_POLICY_TEST = 21,
	VERIFICATION_PEER_STOP_TEST = 22,
	VERIFICATION_DIAGNOSTIC_PEER = 23,
	VERIFICATION_CLOUD_POWER_ON = 24,
	VERIFICATION_DEBUG_INJECT = 25,
	VERIFICATION_DEBUG_STATUS = 26,
	VERIFICATION_FATAL_INJECT = 27,
	VERIFICATION_FATAL_STATUS = 28,
	VERIFICATION_FATAL_CLEAR = 29,
	VERIFICATION_RESET_FATAL_INJECT = 30,
	VERIFICATION_RESET_FATAL_STATUS = 31,
	VERIFICATION_RESET_FATAL_CLEAR = 32,
	VERIFICATION_MOCK_UPDATE = 33,
	VERIFICATION_UPDATE_PEER_STATUS = 34,
	VERIFICATION_UPDATE_WORKER_STATUS = 35,
	VERIFICATION_UPDATE_WORKER_CANCEL = 36,
	VERIFICATION_UPDATE_QUIESCE = 37,
	VERIFICATION_UPDATE_LOCAL_STATUS = 38,
	VERIFICATION_UPDATE_ATTEMPT_STATUS = 39,
	VERIFICATION_IFL_STRESS = 40,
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
