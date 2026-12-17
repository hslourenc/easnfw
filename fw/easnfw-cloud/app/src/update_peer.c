/**
 * @file update_peer.c
 * @brief Coordinate firmware-update requests with EASNFW-SENSOR.
 */
#include "update_peer.h"

#include "fw_upgrade/receiver_protocol.h"
#include "ifl/ifl.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_update_peer, LOG_LEVEL_INF);

K_MUTEX_DEFINE(update_peer_mutex);
static struct ifl_tx_result result;

/** @brief Transmit a request while holding the peer mutex. */
static int exchange(uint8_t command, const uint8_t *request, size_t length)
{
	struct ifl_tx_params params;
	bool valid;

	params = (struct ifl_tx_params) {
		.command = command,
		.payload = request,
		.payload_len = length,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	if (ifl_transmit_sync(&params, &result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !result.cmd_acked || !result.cmd_accepted || result.response_timed_out) {
		LOG_WRN("Automatic update request failed over IFL");
		return -EIO;
	}
	valid = command == IFL_CMD_FW_RECEIVER ?
		fw_receiver_protocol_response_valid(request[0], result.response, result.response_len) :
		ifl_update_quiesce_response_valid(request[0], result.response, result.response_len);
	if (!valid) {
		LOG_WRN("Invalid automatic update response over IFL");
		return -EBADMSG;
	}
	return 0;
}

int cloud_update_peer_request(const uint8_t *request, size_t length,
			      struct fw_receiver_status *status, int *operation_error)
{
	int err;

	if (request == NULL || length == 0 || length > IFL_MAX_PAYLOAD_SIZE ||
	    status == NULL || operation_error == NULL || request[0] == FW_RECEIVER_TRIAL_STATUS ||
	    request[0] > FW_RECEIVER_REBOOT) {
		return -EINVAL;
	}
	if (k_mutex_lock(&update_peer_mutex, K_MSEC(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT)) != 0) {
		return -EBUSY;
	}
	err = exchange(IFL_CMD_FW_RECEIVER, request, length);
	if (err == 0) {
		err = fw_receiver_protocol_decode(request[0], result.response, result.response_len,
						  status, operation_error);
	}
	k_mutex_unlock(&update_peer_mutex);
	return err;
}

int cloud_update_peer_trial_get(struct fw_trial *trial, int *operation_error)
{
	const uint8_t request = FW_RECEIVER_TRIAL_STATUS;
	int err;

	if (trial == NULL || operation_error == NULL) {
		return -EINVAL;
	}
	if (k_mutex_lock(&update_peer_mutex, K_MSEC(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT)) != 0) {
		return -EBUSY;
	}
	err = exchange(IFL_CMD_FW_RECEIVER, &request, sizeof(request));
	if (err == 0) {
		err = fw_receiver_trial_decode(result.response, result.response_len, trial,
					       operation_error);
	}
	k_mutex_unlock(&update_peer_mutex);
	return err;
}

int cloud_update_peer_quiesce(enum ifl_update_quiesce_operation operation,
			      const uint8_t *session_id, uint32_t lease_ms, uint8_t *flags,
			      int *scan_error, int *operation_error)
{
	uint8_t request[1U + FW_RECEIVER_ID_SIZE + 4U];
	size_t length = 1U + FW_RECEIVER_ID_SIZE;
	int err;

	if ((unsigned int)operation > IFL_UPDATE_QUIESCE_SCAN || session_id == NULL ||
	    flags == NULL || scan_error == NULL || operation_error == NULL ||
	    (operation != IFL_UPDATE_QUIESCE_ACQUIRE && lease_ms != 0)) {
		return -EINVAL;
	}
	request[0] = operation;
	memcpy(request + 1U, session_id, FW_RECEIVER_ID_SIZE);
	if (operation == IFL_UPDATE_QUIESCE_ACQUIRE) {
		sys_put_le32(lease_ms, request + length);
		length += 4U;
	}
	if (k_mutex_lock(&update_peer_mutex, K_MSEC(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT)) != 0) {
		return -EBUSY;
	}
	err = exchange(IFL_CMD_UPDATE_QUIESCE, request, length);
	if (err == 0) {
		*operation_error = (int32_t)sys_get_le32(result.response + 1U);
		*flags = result.response[5];
		*scan_error = (int32_t)sys_get_le32(result.response + 6U);
	}
	k_mutex_unlock(&update_peer_mutex);
	return err;
}
