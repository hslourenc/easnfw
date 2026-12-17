/**
 * @file receiver_protocol.c
 * @brief Handle firmware receiver protocol requests.
 */
#include "receiver_protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

int fw_receiver_protocol_handle(const uint8_t *request, size_t length, uint8_t *response)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;
	struct fw_receiver_status status;
	struct fw_image_version version;
	const uint8_t *boot;
	const uint8_t *session;
	int operation_error;
	int err;

	if (request == NULL || response == NULL || length == 0) {
		return -EINVAL;
	}
	if (request[0] == FW_RECEIVER_TRIAL_STATUS) {
		struct fw_trial trial;

		if (length != 1U) {
			return -EINVAL;
		}
		operation_error = fw_trial_get(&trial);
		memset(response, 0, FW_RECEIVER_RESPONSE_SIZE);
		response[0] = FW_RECEIVER_TRIAL_STATUS;
		if (operation_error == 0) {
			response[1] = trial.result;
			memcpy(response + 2U, trial.session_id, FW_RECEIVER_ID_SIZE);
			response[18] = trial.previous.major;
			response[19] = trial.previous.minor;
			sys_put_le16(trial.previous.revision, response + 20U);
			sys_put_le32(trial.previous.build, response + 22U);
			response[26] = trial.candidate.major;
			response[27] = trial.candidate.minor;
			sys_put_le16(trial.candidate.revision, response + 28U);
			sys_put_le32(trial.candidate.build, response + 30U);
		}
		sys_put_le32((uint32_t)operation_error, response + 34U);
		return 0;
	}
	boot = length >= header ? request + 1U : NULL;
	session = length >= header ? request + 1U + FW_RECEIVER_ID_SIZE : NULL;
	switch (request[0]) {
	case FW_RECEIVER_STATUS:
		if (length != 1U) {
			return -EINVAL;
		}
		operation_error = 0;
		break;
	case FW_RECEIVER_BEGIN:
		if (length != header + FW_RECEIVER_ID_SIZE + 16U) {
			return -EINVAL;
		}
		version.major = request[header + FW_RECEIVER_ID_SIZE + 8U];
		version.minor = request[header + FW_RECEIVER_ID_SIZE + 9U];
		version.revision = sys_get_le16(request + header + FW_RECEIVER_ID_SIZE + 10U);
		version.build = sys_get_le32(request + header + FW_RECEIVER_ID_SIZE + 12U);
		operation_error = fw_receiver_begin(boot, session, request + header,
						    sys_get_le32(request + header +
								 FW_RECEIVER_ID_SIZE),
						    sys_get_le32(request + header +
								 FW_RECEIVER_ID_SIZE + 4U), &version);
		break;
	case FW_RECEIVER_WRITE:
		if (length <= header + 4U ||
		    length > header + 4U + FW_RECEIVER_FRAGMENT_SIZE) {
			return -EINVAL;
		}
		operation_error = fw_receiver_write(boot, session, sys_get_le32(request + header),
						    request + header + 4U,
						    length - header - 4U);
		break;
	case FW_RECEIVER_FINISH:
	case FW_RECEIVER_CANCEL:
	case FW_RECEIVER_ACTIVATE:
	case FW_RECEIVER_REBOOT:
		if (length != header) {
			return -EINVAL;
		}
		if (request[0] == FW_RECEIVER_FINISH) {
			operation_error = fw_receiver_finish(boot, session);
		} else if (request[0] == FW_RECEIVER_CANCEL) {
			operation_error = fw_receiver_cancel(boot, session);
		} else if (request[0] == FW_RECEIVER_ACTIVATE) {
			operation_error = fw_receiver_activate(boot, session);
		} else {
			operation_error = fw_receiver_reboot(boot, session);
		}
		break;
	default:
		return -ENOTSUP;
	}
	err = fw_receiver_status_get(&status);
	if (err != 0) {
		return err;
	}
	response[0] = request[0];
	memcpy(response + 1U, status.boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(response + 1U + FW_RECEIVER_ID_SIZE, status.session_id, FW_RECEIVER_ID_SIZE);
	response[header] = status.phase;
	sys_put_le32(status.next_offset, response + header + 1U);
	sys_put_le32((uint32_t)status.error, response + header + 5U);
	sys_put_le32((uint32_t)operation_error, response + header + 9U);
	response[header + 13U] = status.running_version.major;
	response[header + 14U] = status.running_version.minor;
	sys_put_le16(status.running_version.revision, response + header + 15U);
	sys_put_le32(status.running_version.build, response + header + 17U);
	response[header + 21U] = status.running_confirmed;
	return 0;
}

