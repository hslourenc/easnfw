#include "verification.h"

#include "error_handling/error_handling.h"
#include "ifl/ifl_uart.h"
#include "initialization/initialization.h"
#include "upload.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(easnfw_verification, LOG_LEVEL_INF);

/** Header size of a valid peer-information verification response. */
#define PEER_INFO_HEADER_SIZE 15U
K_MUTEX_DEFINE(verification_reset_mutex);
K_MUTEX_DEFINE(verification_fault_mutex);
static uint8_t reset_token[VERIFICATION_RESET_TOKEN_SIZE];
static bool reset_token_valid;
static bool reset_pending;
static struct ifl_tx_result fault_result;
static uint8_t fault_payload[IFL_FW_INFO_MAX_SIZE];

static void reset_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	sys_reboot(SYS_REBOOT_COLD);
}

K_WORK_DELAYABLE_DEFINE(verification_reset_work, reset_work_handler);

static int get_reset_token(uint8_t *token)
{
	int err = 0;

	k_mutex_lock(&verification_reset_mutex, K_FOREVER);
	if (!reset_token_valid) {
		err = sys_csrand_get(reset_token, sizeof(reset_token));
		if (err == 0) {
			reset_token_valid = true;
		}
	}
	if (err == 0) {
		memcpy(token, reset_token, sizeof(reset_token));
	}
	k_mutex_unlock(&verification_reset_mutex);
	return err;
}

enum ifl_status verification_handle_request(const uint8_t *request, size_t request_len,
					    uint8_t *response, size_t capacity,
					    size_t *response_len)
{
#ifdef CONFIG_EASNFW_VERIF_UPLOAD_RECEIVER
	uint8_t token[VERIFICATION_RESET_TOKEN_SIZE];
	uint32_t offset;
	int err;
#endif

	if (request == NULL || request_len == 0) {
		return IFL_STAT__BAD_LEN;
	}
#ifdef CONFIG_EASNFW_VERIF_UPLOAD_RECEIVER
	if (request[0] == VERIFICATION_UPLOAD_WRITE ||
	    request[0] == VERIFICATION_UPLOAD_UPGRADE) {
		if ((request[0] == VERIFICATION_UPLOAD_WRITE &&
		     (request_len <= VERIFICATION_UPLOAD_WRITE_HEADER_SIZE ||
		      request_len > VERIFICATION_UPLOAD_WRITE_HEADER_SIZE +
					    VERIFICATION_UPLOAD_FRAGMENT_SIZE)) ||
		    (request[0] == VERIFICATION_UPLOAD_UPGRADE &&
		     request_len != 1U + 2U * VERIFICATION_RESET_TOKEN_SIZE)) {
			return IFL_STAT__BAD_LEN;
		}
		if (response == NULL || response_len == NULL || capacity < 2) {
			return IFL_STAT__INTERNAL_ERR;
		}
		*response_len = 0;
		if (get_reset_token(token) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		if (memcmp(request + 1, token, sizeof(token)) != 0) {
			return IFL_STAT__BAD_PARAM;
		}
		if (request[0] == VERIFICATION_UPLOAD_WRITE) {
			const size_t offset_index = 1U + 3U * VERIFICATION_RESET_TOKEN_SIZE;

			offset = 0;
			for (size_t i = 0; i < 4; ++i) {
				offset |= (uint32_t)request[offset_index + i] << (8 * i);
			}
			err = verification_upload_write(
				request + 1U + VERIFICATION_RESET_TOKEN_SIZE,
				request + 1U + 2U * VERIFICATION_RESET_TOKEN_SIZE, offset,
				request + VERIFICATION_UPLOAD_WRITE_HEADER_SIZE,
				request_len - VERIFICATION_UPLOAD_WRITE_HEADER_SIZE);
		} else {
			err = verification_upload_upgrade(request + 1U +
							  VERIFICATION_RESET_TOKEN_SIZE);
		}
		if (err != 0) {
			return err == -EBUSY ? IFL_STAT__BUSY : IFL_STAT__BAD_PARAM;
		}
		response[0] = request[0];
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	}
#endif
	if (request[0] != VERIFICATION_RESET) {
		if (request_len != 1) {
			return IFL_STAT__BAD_LEN;
		}
		return verification_handle(request[0], response, capacity, response_len);
	}
	if (request_len != 1 + VERIFICATION_RESET_TOKEN_SIZE) {
		return IFL_STAT__BAD_LEN;
	}
	if (response == NULL || response_len == NULL || capacity < 2) {
		return IFL_STAT__INTERNAL_ERR;
	}
	*response_len = 0;
	k_mutex_lock(&verification_reset_mutex, K_FOREVER);
	if (!reset_token_valid || memcmp(request + 1, reset_token, sizeof(reset_token)) != 0) {
		k_mutex_unlock(&verification_reset_mutex);
		return IFL_STAT__BAD_PARAM;
	}
	reset_pending = true;
	k_mutex_unlock(&verification_reset_mutex);
	response[0] = VERIFICATION_RESET;
	response[1] = 1;
	*response_len = 2;
	return IFL_STAT__OK;
}

void verification_response_sent(uint8_t operation)
{
	int err;

	if (operation != VERIFICATION_RESET) {
		return;
	}
	k_mutex_lock(&verification_reset_mutex, K_FOREVER);
	if (reset_pending) {
		err = k_work_schedule(&verification_reset_work, K_MSEC(100));
		if (err < 0) {
			LOG_ERR("Failed to schedule verification reset: %d", err);
		}
	}
	k_mutex_unlock(&verification_reset_mutex);
}

int verification_send_fw_info_async(enum ifl_tx_request_status *status)
{
	struct init_fw_info local;
	struct ifl_fw_info info;
	struct ifl_tx_params params;
	uint8_t payload[IFL_FW_INFO_MAX_SIZE];
	size_t len;
	int err;

	if (status == NULL) {
		return -EINVAL;
	}
	err = init_get_fw_info(&local);
	if (err != 0) {
		return err;
	}
	info = (struct ifl_fw_info) {
		.version = (const uint8_t *)local.version,
		.version_len = strlen(local.version),
		.reset_cause = local.reset_cause,
	};
	err = ifl_fw_info_encode(&info, payload, sizeof(payload), &len);
	if (err != 0) {
		return err;
	}
	params = (struct ifl_tx_params) {
		.command = IFL_CMD_FW_INFO,
		.payload = payload,
		.payload_len = len,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = false,
	};
	*status = ifl_transmit_async(&params);
	return 0;
}

/** @brief Transmit firmware information while injecting the selected reply loss. */
static enum ifl_status verify_dropped_reply(uint8_t operation, uint8_t *response,
					   size_t capacity, size_t *response_len)
{
	struct init_fw_info local;
	struct ifl_fw_info info;
	struct ifl_tx_params params;
	enum ifl_tx_request_status status;
	size_t len;
	int err;

	if (capacity < 7) {
		return IFL_STAT__INTERNAL_ERR;
	}
	if (k_mutex_lock(&verification_fault_mutex, K_NO_WAIT) != 0) {
		return IFL_STAT__BUSY;
	}
	err = init_get_fw_info(&local);
	if (err != 0) {
		goto failed;
	}
	info = (struct ifl_fw_info) {
		.version = (const uint8_t *)local.version,
		.version_len = strlen(local.version),
		.reset_cause = local.reset_cause,
	};
	err = ifl_fw_info_encode(&info, fault_payload, sizeof(fault_payload), &len);
	if (err != 0) {
		goto failed;
	}
	params = (struct ifl_tx_params) {
		.command = IFL_CMD_FW_INFO,
		.payload = fault_payload,
		.payload_len = len,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
		.verification_drop_type = (operation == VERIFICATION_DROP_ACK_ONCE ||
					   operation == VERIFICATION_DROP_ACK_ALL) ?
					  IFL_FRAME_ACK : IFL_FRAME_RESPONSE,
		.verification_drop_limit = (operation == VERIFICATION_DROP_ACK_ONCE ||
					    operation == VERIFICATION_DROP_RESPONSE_ONCE) ?
					   1 : CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
	};
	status = ifl_transmit_sync(&params, &fault_result);
	if (status != IFL_TX_REQ_STATUS_SUCCESS) {
		goto failed;
	}
	response[1] = fault_result.verification_attempts;
	response[2] = fault_result.verification_dropped;
	response[3] = fault_result.ack_timed_out;
	response[4] = fault_result.cmd_acked;
	response[5] = fault_result.cmd_accepted;
	response[6] = fault_result.response_timed_out;
	*response_len = 7;
	k_mutex_unlock(&verification_fault_mutex);
	return IFL_STAT__OK;

failed:
	k_mutex_unlock(&verification_fault_mutex);
	return IFL_STAT__INTERNAL_ERR;
}

enum ifl_status verification_handle(uint8_t operation, uint8_t *response,
				    size_t capacity, size_t *response_len)
{
	struct init_peer_handshake handshake;
	struct init_peer_info peer_info;
	struct ifl_uart_buffer_stats buffers;
	struct ifl_uart_drop_status drop_status;
	enum ifl_uart_verification_event uart_event;
	enum ifl_tx_request_status tx_status;

	if (response == NULL || response_len == NULL) {
		return IFL_STAT__INTERNAL_ERR;
	}
	*response_len = 0;
	if (capacity < 2) {
		return IFL_STAT__INTERNAL_ERR;
	}
	response[0] = operation;
	switch (operation) {
	case VERIFICATION_RX_DROP_ARM:
		if (ifl_uart_verify_drop_next() != 0) {
			return IFL_STAT__BUSY;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_RX_DROP_STATUS:
		if (capacity < 11) {
			return IFL_STAT__INTERNAL_ERR;
		}
		ifl_uart_verify_drop_status(&drop_status);
		response[1] = drop_status.armed;
		response[2] = drop_status.dropped;
		for (size_t i = 0; i < 8; ++i) {
			response[3 + i] = (uint8_t)(drop_status.loss_count >> (8 * i));
		}
		*response_len = 11;
		return IFL_STAT__OK;
	case VERIFICATION_DROP_ACK_ONCE:
	case VERIFICATION_DROP_RESPONSE_ONCE:
	case VERIFICATION_DROP_ACK_ALL:
	case VERIFICATION_DROP_RESPONSE_ALL:
		return verify_dropped_reply(operation, response, capacity, response_len);
#ifdef CONFIG_EASNFW_VERIF_UPLOAD_RECEIVER
	case VERIFICATION_UPLOAD_STATUS: {
		struct verification_upload_status status;
		const size_t offset_index = 1U + 2U * VERIFICATION_RESET_TOKEN_SIZE;

		if (capacity < VERIFICATION_UPLOAD_STATUS_SIZE ||
		    get_reset_token(response + 1) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		verification_upload_status_get(&status);
		memcpy(response + 1U + VERIFICATION_RESET_TOKEN_SIZE, status.session,
		       sizeof(status.session));
		for (size_t i = 0; i < 4; ++i) {
			response[offset_index + i] =
				(uint8_t)(status.next_offset >> (8 * i));
			response[offset_index + 5U + i] =
				(uint8_t)(status.last_offset >> (8 * i));
		}
		response[offset_index + 4U] = (uint8_t)status.phase;
		response[offset_index + 9U] = (uint8_t)status.last_len;
		memset(response + offset_index + 10U, 0, VERIFICATION_UPLOAD_FRAGMENT_SIZE);
		memcpy(response + offset_index + 10U, status.last_data, status.last_len);
		*response_len = VERIFICATION_UPLOAD_STATUS_SIZE;
		return IFL_STAT__OK;
	}
#endif
	case VERIFICATION_RESET_TOKEN:
		if (capacity < 1 + VERIFICATION_RESET_TOKEN_SIZE ||
		    get_reset_token(response + 1) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		*response_len = 1 + VERIFICATION_RESET_TOKEN_SIZE;
		return IFL_STAT__OK;
	case VERIFICATION_ERROR_STATUS:
		response[1] = error_handling_is_ready();
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_IFL_STATUS:
		if (capacity < 9 || init_peer_handshake_get(&handshake) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		response[1] = (uint8_t)ifl_init_status_get();
		response[2] = (uint8_t)handshake.status;
		response[3] = handshake.request_made;
		response[4] = (uint8_t)handshake.tx_status;
		response[5] = handshake.ack_timed_out;
		response[6] = handshake.cmd_acked;
		response[7] = handshake.cmd_accepted;
		response[8] = handshake.response_timed_out;
		*response_len = 9;
		return IFL_STAT__OK;
	case VERIFICATION_ASYNC_FW_INFO:
		if (verification_send_fw_info_async(&tx_status) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		response[1] = (uint8_t)tx_status;
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_UART_BUFFERS:
		if (capacity < 13) {
			return IFL_STAT__INTERNAL_ERR;
		}
		ifl_uart_buffer_stats_get(&buffers);
		for (size_t i = 0; i < 4; ++i) {
			response[1 + i] = (uint8_t)(buffers.given >> (8 * i));
			response[5 + i] = (uint8_t)(buffers.released >> (8 * i));
			response[9 + i] = (uint8_t)(buffers.reused >> (8 * i));
		}
		*response_len = 13;
		return IFL_STAT__OK;
	case VERIFICATION_UART_RX_STOPPED:
	case VERIFICATION_UART_RX_DISABLED:
	case VERIFICATION_UART_TX_ABORTED:
		uart_event = operation == VERIFICATION_UART_RX_STOPPED ?
			IFL_UART_VERIFY_RX_STOPPED :
			operation == VERIFICATION_UART_RX_DISABLED ?
			IFL_UART_VERIFY_RX_DISABLED : IFL_UART_VERIFY_TX_ABORTED;
		if (ifl_uart_verify_event(uart_event) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_PEER_INFO:
		if (init_peer_info_get(&peer_info) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		response[1] = peer_info.valid;
		if (!peer_info.valid) {
			*response_len = 2;
			return IFL_STAT__OK;
		}
		if (capacity < PEER_INFO_HEADER_SIZE + peer_info.version_len) {
			return IFL_STAT__INTERNAL_ERR;
		}
		for (size_t i = 0; i < 8; ++i) {
			response[2 + i] = (uint8_t)(peer_info.receive_order >> (8 * i));
		}
		for (size_t i = 0; i < 4; ++i) {
			response[10 + i] = (uint8_t)(peer_info.reset_cause >> (8 * i));
		}
		response[14] = (uint8_t)peer_info.version_len;
		memcpy(response + PEER_INFO_HEADER_SIZE, peer_info.version, peer_info.version_len);
		*response_len = PEER_INFO_HEADER_SIZE + peer_info.version_len;
		return IFL_STAT__OK;
	default:
		return IFL_STAT__BAD_PARAM;
	}
}

bool verification_response_valid(uint8_t operation, const uint8_t *response, size_t len)
{
	struct ifl_fw_info version;
	uint8_t encoded[IFL_FW_INFO_MAX_SIZE];
	size_t encoded_len;

	if (response == NULL || len < 2 || response[0] != operation) {
		return false;
	}
	switch (operation) {
	case VERIFICATION_RX_DROP_ARM:
		return len == 2 && response[1] == 1;
	case VERIFICATION_RX_DROP_STATUS:
		return len == 11 && response[1] <= 1 && response[2] <= 1 &&
		       !(response[1] && response[2]);
	case VERIFICATION_DROP_ACK_ONCE:
	case VERIFICATION_DROP_RESPONSE_ONCE:
	case VERIFICATION_DROP_ACK_ALL:
	case VERIFICATION_DROP_RESPONSE_ALL:
		return len == 7 && response[1] != 0 && response[2] <= response[1] &&
		       response[3] <= 1 && response[4] <= 1 && response[5] <= 1 &&
		       response[6] <= 1;
	case VERIFICATION_UPLOAD_STATUS:
		return len == VERIFICATION_UPLOAD_STATUS_SIZE &&
		       response[1U + 2U * VERIFICATION_RESET_TOKEN_SIZE + 4U] <=
			       VERIFICATION_UPLOAD_PENDING &&
		       response[1U + 2U * VERIFICATION_RESET_TOKEN_SIZE + 9U] <=
			       VERIFICATION_UPLOAD_FRAGMENT_SIZE;
	case VERIFICATION_UPLOAD_WRITE:
	case VERIFICATION_UPLOAD_UPGRADE:
		return len == 2 && response[1] == 1;
	case VERIFICATION_RESET_TOKEN:
		return len == 1 + VERIFICATION_RESET_TOKEN_SIZE;
	case VERIFICATION_RESET:
		return len == 2 && response[1] == 1;
	case VERIFICATION_ERROR_STATUS:
		return len == 2 && response[1] <= 1;
	case VERIFICATION_ASYNC_FW_INFO:
		return len == 2 && response[1] <= IFL_TX_REQ_STATUS_INVALID_PARAM;
	case VERIFICATION_UART_BUFFERS:
		return len == 13;
	case VERIFICATION_UART_RX_STOPPED:
	case VERIFICATION_UART_RX_DISABLED:
	case VERIFICATION_UART_TX_ABORTED:
		return len == 2 && response[1] == 1;
	case VERIFICATION_IFL_STATUS:
		return len == 9 && response[1] <= IFL_INIT_STATUS_UART_RX_ENABLE_FAILED &&
		       response[2] <= PEER_HANDSHAKE_STATUS_FAILED && response[3] <= 1 &&
		       response[4] <= IFL_TX_REQ_STATUS_INVALID_PARAM && response[5] <= 1 &&
		       response[6] <= 1 && response[7] <= 1 && response[8] <= 1;
	case VERIFICATION_PEER_INFO:
		if (response[1] == 0) {
			return len == 2;
		}
		if (response[1] != 1 || len < PEER_INFO_HEADER_SIZE || response[14] == 0 ||
		    len != PEER_INFO_HEADER_SIZE + response[14]) {
			return false;
		}
		version = (struct ifl_fw_info) {
			.version = response + PEER_INFO_HEADER_SIZE,
			.version_len = response[14],
		};
		return ifl_fw_info_encode(&version, encoded, sizeof(encoded), &encoded_len) == 0;
	default:
		return false;
	}
}
