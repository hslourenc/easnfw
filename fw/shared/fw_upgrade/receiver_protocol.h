/**
 * @file receiver_protocol.h
 * @brief Firmware receiver protocol interface.
 */
#ifndef EASNFW_FW_UPGRADE_RECEIVER_PROTOCOL_H
#define EASNFW_FW_UPGRADE_RECEIVER_PROTOCOL_H

#include "receiver.h"
#include "trial.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <zephyr/sys/byteorder.h>

/** Automatic-update IFL request types. */
enum fw_receiver_operation {
	FW_RECEIVER_STATUS,
	FW_RECEIVER_BEGIN,
	FW_RECEIVER_WRITE,
	FW_RECEIVER_FINISH,
	FW_RECEIVER_CANCEL,
	FW_RECEIVER_ACTIVATE,
	FW_RECEIVER_TRIAL_STATUS,
	FW_RECEIVER_REBOOT,
};

/** Fixed response length, including operation, status, and operation error. */
#define FW_RECEIVER_RESPONSE_SIZE (1U + 2U * FW_RECEIVER_ID_SIZE + 22U)

/**
 * @brief Execute an encoded receiver request.
 *
 * A valid request returns a status response even when its operation fails.
 *
 * @param request Encoded request.
 * @param length Request length.
 * @param response Output buffer of FW_RECEIVER_RESPONSE_SIZE bytes.
 * @return 0 on success or a negative error code.
 */
int fw_receiver_protocol_handle(const uint8_t *request, size_t length, uint8_t *response);

/**
 * @brief Validate an encoded receiver response.
 *
 * @param operation Requested operation.
 * @param response Encoded response.
 * @param length Response length.
 * @return True when the response has the expected shape.
 */
static inline bool fw_receiver_protocol_response_valid(uint8_t operation, const uint8_t *response,
						       size_t length)
{
	static const uint8_t empty_id[FW_RECEIVER_ID_SIZE];
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;

	if (operation == FW_RECEIVER_TRIAL_STATUS) {
		static const uint8_t empty[34] = {0};
		int32_t operation_error;

		if (response == NULL || length != FW_RECEIVER_RESPONSE_SIZE ||
		    response[0] != operation || response[1] > FW_TRIAL_NOT_INSTALLED ||
		    memcmp(response + 38U, empty, FW_RECEIVER_RESPONSE_SIZE - 38U) != 0) {
			return false;
		}
		operation_error = (int32_t)sys_get_le32(response + 34U);
		if (operation_error > 0) {
			return false;
		}
		if (operation_error != 0 || response[1] == FW_TRIAL_NONE) {
			return memcmp(response + 1U, empty, 33U) == 0;
		}
		return memcmp(response + 2U, empty, FW_RECEIVER_ID_SIZE) != 0 &&
		       memcmp(response + 18U, response + 26U, 8U) != 0;
	}
	return response != NULL && length == FW_RECEIVER_RESPONSE_SIZE &&
	       operation <= FW_RECEIVER_REBOOT && response[0] == operation &&
	       memcmp(response + 1U, empty_id, sizeof(empty_id)) != 0 &&
	       response[header] <= FW_RECEIVER_STAGED &&
	       (int32_t)sys_get_le32(response + header + 5U) <= 0 &&
	       (int32_t)sys_get_le32(response + header + 9U) <= 0 &&
	       response[header + 21U] <= 1U &&
	       (response[header] != FW_RECEIVER_FAILED ||
		(int32_t)sys_get_le32(response + header + 5U) < 0);
}

/**
 * @brief Decode a validated automatic-update response.
 *
 * @param operation Requested operation.
 * @param response Encoded response.
 * @param length Response length.
 * @param status Receives the receiver status.
 * @param operation_error Receives the operation result.
 * @return 0 on success or -EINVAL for an invalid response.
 */
static inline int fw_receiver_protocol_decode(uint8_t operation, const uint8_t *response,
					      size_t length, struct fw_receiver_status *status,
					      int *operation_error)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;

	if (operation == FW_RECEIVER_TRIAL_STATUS || status == NULL || operation_error == NULL ||
	    !fw_receiver_protocol_response_valid(operation, response, length)) {
		return -EINVAL;
	}
	memcpy(status->boot_id, response + 1U, FW_RECEIVER_ID_SIZE);
	memcpy(status->session_id, response + 1U + FW_RECEIVER_ID_SIZE, FW_RECEIVER_ID_SIZE);
	status->phase = (enum fw_receiver_phase)response[header];
	status->next_offset = sys_get_le32(response + header + 1U);
	status->error = (int32_t)sys_get_le32(response + header + 5U);
	*operation_error = (int32_t)sys_get_le32(response + header + 9U);
	status->running_version.major = response[header + 13U];
	status->running_version.minor = response[header + 14U];
	status->running_version.revision = sys_get_le16(response + header + 15U);
	status->running_version.build = sys_get_le32(response + header + 17U);
	status->running_confirmed = response[header + 21U] != 0;
	return 0;
}

/**
 * @brief Decode the persistent trial-status response.
 *
 * @param response Encoded response.
 * @param length Response length.
 * @param trial Receives the trial when the operation succeeded.
 * @param operation_error Receives the remote storage result.
 * @return 0 on success or -EINVAL for an invalid response.
 */
static inline int fw_receiver_trial_decode(const uint8_t *response, size_t length,
					   struct fw_trial *trial, int *operation_error)
{
	if (trial == NULL || operation_error == NULL ||
	    !fw_receiver_protocol_response_valid(FW_RECEIVER_TRIAL_STATUS, response, length)) {
		return -EINVAL;
	}
	memset(trial, 0, sizeof(*trial));
	*operation_error = (int32_t)sys_get_le32(response + 34U);
	if (*operation_error == 0) {
		trial->result = (enum fw_trial_result)response[1];
		memcpy(trial->session_id, response + 2U, FW_RECEIVER_ID_SIZE);
		trial->previous.major = response[18];
		trial->previous.minor = response[19];
		trial->previous.revision = sys_get_le16(response + 20U);
		trial->previous.build = sys_get_le32(response + 22U);
		trial->candidate.major = response[26];
		trial->candidate.minor = response[27];
		trial->candidate.revision = sys_get_le16(response + 28U);
		trial->candidate.build = sys_get_le32(response + 30U);
	}
	return 0;
}

#endif
