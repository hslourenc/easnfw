#include "verification.h"

#include "error_handling/error_handling.h"
#include "error_handling/diagnostic_store.h"
#include "error_handling/reset_history.h"
#include "error_handling/reset_store.h"
#include "ifl/ifl_uart.h"
#include "initialization/initialization.h"
#include "nvs/nvs_store.h"
#include "upload.h"

#ifdef CONFIG_EASNFW_CLOUD
#include "debug_payload.h"
#include "fatal_peer.h"
#include "power_on.h"
#endif

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(easnfw_verification, LOG_LEVEL_INF);

/** Header size of a valid peer-information verification response. */
#define PEER_INFO_HEADER_SIZE 15U
K_MUTEX_DEFINE(verification_reset_mutex);
K_MUTEX_DEFINE(verification_tx_mutex);
K_MUTEX_DEFINE(verification_fatal_mutex);
static uint8_t reset_token[VERIFICATION_RESET_TOKEN_SIZE];
static bool reset_token_valid;
static bool reset_pending;
static bool reset_fatal_armed;
static bool reset_fatal_scheduled;
static bool reset_fatal_active;
static int reset_fatal_error;
static struct ifl_tx_result verification_tx_result;
static uint8_t fault_payload[IFL_FW_INFO_MAX_SIZE];

/** @brief Exercise reset-history boundaries without modifying NVS or resetting. */
static bool verify_reset_policy(void)
{
	struct reset_history history = {0};
	struct reset_history decoded;
	uint8_t encoded[RESET_HISTORY_ENCODED_SIZE];
	bool allowed;

	for (uint32_t i = 1; i <= RESET_HISTORY_CAPACITY; i++) {
		if (reset_history_prepare(&history, i, 100, i, &allowed) != 0 || !allowed) {
			return false;
		}
	}
	if (reset_history_prepare(&history, 86, 100, 6, &allowed) != 0 || allowed ||
	    reset_history_prepare(&history, 87, 100, 6, &allowed) != 0 || !allowed ||
	    history.last_error != 6 || reset_history_encode(&history, encoded) != 0 ||
	    reset_history_decode(encoded, sizeof(encoded), &decoded) != 0 ||
	    decoded.last_error != 6) {
		return false;
	}
	encoded[12] ^= 1U;
	return reset_history_decode(encoded, sizeof(encoded), &decoded) == -EBADMSG;
}

static void reset_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	sys_reboot(SYS_REBOOT_COLD);
}

K_WORK_DELAYABLE_DEFINE(verification_reset_work, reset_work_handler);

/** @brief Report the isolated fatal after the injection response is sent. */
static void reset_fatal_work_handler(struct k_work *work)
{
	int err;

	ARG_UNUSED(work);
	k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
	err = error_handling_report_verification_reset();
	reset_fatal_error = err;
	reset_fatal_armed = false;
	reset_fatal_scheduled = false;
	k_mutex_unlock(&verification_fatal_mutex);
	if (err != 0) {
		LOG_ERR("Cannot inject verification reset fatal: %d", err);
	}
}

K_WORK_DELAYABLE_DEFINE(verification_reset_fatal_work, reset_fatal_work_handler);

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
#ifdef CONFIG_EASNFW_CLOUD
	if (request[0] == VERIFICATION_DEBUG_INJECT) {
		struct error_diagnostic snapshot = {
			.error = ERR_ACQUISITION_BLOCKED,
			.uptime_ms = 123U,
			.ifl_status = ifl_init_status_get(),
		};
		uint8_t message[DIAGNOSTIC_MESSAGE_SIZE];
		int err;

		if (request_len != 1U + DIAGNOSTIC_MESSAGE_ID_SIZE) {
			return IFL_STAT__BAD_LEN;
		}
		if (response == NULL || response_len == NULL || capacity < 2) {
			return IFL_STAT__INTERNAL_ERR;
		}
		diagnostic_context_get(&snapshot.context);
		err = diagnostic_message_encode(&snapshot, -EIO, request + 1, message,
						sizeof(message));
		if (err == 0) {
			err = cloud_debug_enqueue(message, sizeof(message));
		}
		if (err != 0) {
			return err == -EBUSY ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[0] = request[0];
		response[1] = 1U;
		*response_len = 2;
		return IFL_STAT__OK;
	}
#endif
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

	if (operation == VERIFICATION_RESET_FATAL_INJECT) {
		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		if (reset_fatal_armed && !reset_fatal_scheduled) {
			err = k_work_schedule(&verification_reset_fatal_work, K_MSEC(100));
			if (err < 0) {
				reset_fatal_error = err;
				reset_fatal_armed = false;
				LOG_ERR("Cannot schedule verification reset fatal: %d", err);
			} else {
				reset_fatal_scheduled = true;
			}
		}
		k_mutex_unlock(&verification_fatal_mutex);
		return;
	}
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
	if (k_mutex_lock(&verification_tx_mutex, K_NO_WAIT) != 0) {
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
	status = ifl_transmit_sync(&params, &verification_tx_result);
	if (status != IFL_TX_REQ_STATUS_SUCCESS) {
		goto failed;
	}
	response[1] = verification_tx_result.verification_attempts;
	response[2] = verification_tx_result.verification_dropped;
	response[3] = verification_tx_result.ack_timed_out;
	response[4] = verification_tx_result.cmd_acked;
	response[5] = verification_tx_result.cmd_accepted;
	response[6] = verification_tx_result.response_timed_out;
	*response_len = 7;
	k_mutex_unlock(&verification_tx_mutex);
	return IFL_STAT__OK;

failed:
	k_mutex_unlock(&verification_tx_mutex);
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
	case VERIFICATION_RESET_FATAL_INJECT: {
		struct reset_history history;
		enum easnfw_error fatal;
		int err;

		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		err = reset_fatal_armed ? -EALREADY : error_handling_fatal_get(&fatal);
		if (err == -ENOENT) {
			err = reset_store_verification_read(&history);
			if (err == -ENOENT) {
				reset_fatal_error = 0;
				reset_fatal_armed = true;
				reset_fatal_active = true;
				err = 0;
			} else if (err == 0) {
				err = -EALREADY;
			}
		} else if (err == 0) {
			err = -EALREADY;
		}
		k_mutex_unlock(&verification_fatal_mutex);
		if (err != 0) {
			LOG_ERR("Cannot arm verification reset fatal: %d", err);
			return err == -EALREADY ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	}
	case VERIFICATION_RESET_FATAL_STATUS: {
		struct reset_history history;
		int err;

		if (capacity < VERIFICATION_RESET_FATAL_STATUS_SIZE ||
		    get_reset_token(response + 2) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		err = reset_store_verification_read(&history);
		if (err == -ENOENT) {
			memset(&history, 0, sizeof(history));
			err = 0;
		}
		if (err == 0) {
			int result = error_handling_verification_result();
			int failure = reset_fatal_error;

			if (failure == 0 && reset_fatal_active && result < 0 &&
			    result != -ENOENT && result != -EINPROGRESS) {
				failure = result;
			}
			response[1] = reset_fatal_armed ||
				      (reset_fatal_active && result == -EINPROGRESS) ? 2 :
				      failure != 0 ? 3 : history.count != 0 ? 1 : 0;
			response[2 + VERIFICATION_RESET_TOKEN_SIZE] = history.count;
			sys_put_le32(response[1] == 3 ? (uint32_t)failure :
							 history.last_error,
				     response + 3 + VERIFICATION_RESET_TOKEN_SIZE);
		}
		k_mutex_unlock(&verification_fatal_mutex);
		if (err != 0) {
			LOG_ERR("Cannot read verification reset history: %d", err);
			return IFL_STAT__INTERNAL_ERR;
		}
		*response_len = VERIFICATION_RESET_FATAL_STATUS_SIZE;
		return IFL_STAT__OK;
	}
	case VERIFICATION_RESET_FATAL_CLEAR: {
		int err;

		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		err = reset_fatal_armed || error_handling_verification_result() == -EINPROGRESS ?
		      -EBUSY : nvs_store_clear_verification_reset_history();
		if (err == 0) {
			reset_fatal_error = 0;
			reset_fatal_active = false;
		}
		k_mutex_unlock(&verification_fatal_mutex);
		if (err != 0) {
			LOG_ERR("Cannot clear verification reset history: %d", err);
			return err == -EBUSY ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	}
	case VERIFICATION_FATAL_INJECT: {
		enum easnfw_error fatal;
		int err;

		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		err = error_handling_fatal_get(&fatal);
		if (err == -ENOENT) {
			err = nvs_store_clear_verification_diagnostic();
			if (err == 0) {
				err = error_handling_report_verification(ERR_ACQUISITION_BLOCKED);
			}
		} else if (err == 0) {
			err = -EALREADY;
		}
		k_mutex_unlock(&verification_fatal_mutex);
		if (err != 0) {
			LOG_ERR("Cannot inject verification fatal: %d", err);
			return err == -EALREADY ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	}
	case VERIFICATION_FATAL_STATUS: {
		struct error_diagnostic snapshot;
		const uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE] = {0};
		int err = error_handling_verification_result();

		if (err == -ENOENT || err == -EINPROGRESS) {
			response[1] = err == -ENOENT ? 0 : 1;
			*response_len = 2;
			return IFL_STAT__OK;
		}
		if (err == 0 && capacity >= VERIFICATION_FATAL_STATUS_SIZE) {
			err = diagnostic_store_read_verification(&snapshot);
			if (err == 0) {
				err = diagnostic_message_encode(&snapshot, 0, id, response + 2,
								capacity - 2);
			}
			if (err == 0) {
				response[1] = 2;
				*response_len = VERIFICATION_FATAL_STATUS_SIZE;
				return IFL_STAT__OK;
			}
		} else if (err == 0) {
			err = -ENOSPC;
		}
		LOG_ERR("Cannot retrieve verification fatal: %d", err);
		return IFL_STAT__INTERNAL_ERR;
	}
	case VERIFICATION_FATAL_CLEAR: {
		int err;

		k_mutex_lock(&verification_fatal_mutex, K_FOREVER);
		err = error_handling_verification_result();
		if (err != -EINPROGRESS) {
			err = nvs_store_clear_verification_diagnostic();
		}
		k_mutex_unlock(&verification_fatal_mutex);
		if (err != 0) {
			LOG_ERR("Cannot clear verification fatal: %d", err);
			return err == -EINPROGRESS ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	}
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
	case VERIFICATION_NVS_STATUS:
		response[1] = nvs_store_is_ready();
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_RESET_POLICY_TEST:
		response[1] = verify_reset_policy();
		*response_len = 2;
		return IFL_STAT__OK;
#ifdef CONFIG_EASNFW_CLOUD
	case VERIFICATION_DEBUG_STATUS: {
		struct cloud_debug_observation observation;
		int err = cloud_debug_last(&observation);

		if (err == -ENOENT) {
			response[1] = 0;
			*response_len = 2;
			return IFL_STAT__OK;
		}
		if (err != 0 || capacity < VERIFICATION_DEBUG_STATUS_SIZE) {
			return err == -EBUSY ? IFL_STAT__BUSY : IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		memcpy(response + 2, observation.id, sizeof(observation.id));
		response[18] = (uint8_t)observation.source;
		response[19] = observation.peer_available;
		sys_put_le32((uint32_t)observation.error, response + 20);
		sys_put_le64(observation.uptime_ms, response + 24);
		sys_put_le32((uint32_t)observation.persist_error, response + 32);
		sys_put_le32((uint32_t)observation.peer_error, response + 36);
		*response_len = VERIFICATION_DEBUG_STATUS_SIZE;
		return IFL_STAT__OK;
	}
	case VERIFICATION_CLOUD_POWER_ON:
		response[1] = (uint8_t)cloud_power_on_get();
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_PEER_STOP_TEST:
		if (cloud_request_peer_stop() != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		response[1] = 1;
		*response_len = 2;
		return IFL_STAT__OK;
	case VERIFICATION_DIAGNOSTIC_PEER: {
		struct diagnostic_context context;
		int err;

		if (capacity < 1 + DIAGNOSTIC_CONTEXT_WIRE_SIZE) {
			return IFL_STAT__INTERNAL_ERR;
		}
		if (k_mutex_lock(&verification_tx_mutex, K_NO_WAIT) != 0) {
			return IFL_STAT__BUSY;
		}
		err = diagnostic_context_query(&context, &verification_tx_result);
		k_mutex_unlock(&verification_tx_mutex);
		if (err != 0 ||
		    context.component != DIAGNOSTIC_COMPONENT_SENSOR ||
		    diagnostic_context_encode(&context, response + 1, capacity - 1) != 0) {
			return IFL_STAT__INTERNAL_ERR;
		}
		*response_len = 1 + DIAGNOSTIC_CONTEXT_WIRE_SIZE;
		return IFL_STAT__OK;
	}
#endif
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
	struct diagnostic_context context;
	struct error_diagnostic diagnostic;
	int persist_error;
	uint8_t encoded[IFL_FW_INFO_MAX_SIZE];
	size_t encoded_len;

	if (response == NULL || len < 2 || response[0] != operation) {
		return false;
	}
	switch (operation) {
	case VERIFICATION_RESET_FATAL_INJECT:
	case VERIFICATION_RESET_FATAL_CLEAR:
	case VERIFICATION_FATAL_INJECT:
	case VERIFICATION_FATAL_CLEAR:
		return len == 2 && response[1] == 1;
	case VERIFICATION_RESET_FATAL_STATUS:
		return len == VERIFICATION_RESET_FATAL_STATUS_SIZE && response[1] <= 3 &&
		       response[2 + VERIFICATION_RESET_TOKEN_SIZE] <= RESET_HISTORY_CAPACITY;
	case VERIFICATION_FATAL_STATUS:
		if (response[1] < 2) {
			return len == 2;
		}
		return response[1] == 2 && len == VERIFICATION_FATAL_STATUS_SIZE &&
		       diagnostic_message_decode(response + 2, len - 2, &diagnostic,
						 &persist_error) == 0 &&
		       diagnostic.error == ERR_ACQUISITION_BLOCKED && persist_error == 0;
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
	case VERIFICATION_DEBUG_INJECT:
		return len == 2 && response[1] == 1;
	case VERIFICATION_ERROR_STATUS:
	case VERIFICATION_NVS_STATUS:
	case VERIFICATION_RESET_POLICY_TEST:
		return len == 2 && response[1] <= 1;
	case VERIFICATION_ASYNC_FW_INFO:
		return len == 2 && response[1] <= IFL_TX_REQ_STATUS_INVALID_PARAM;
	case VERIFICATION_UART_BUFFERS:
		return len == 13;
	case VERIFICATION_DIAGNOSTIC_PEER:
		return len == 1 + DIAGNOSTIC_CONTEXT_WIRE_SIZE &&
		       diagnostic_context_decode(response + 1, len - 1, &context) == 0 &&
		       context.component == DIAGNOSTIC_COMPONENT_SENSOR;
	case VERIFICATION_CLOUD_POWER_ON:
		return len == 2 && response[1] <= CLOUD_POWER_ON_ACKNOWLEDGED;
	case VERIFICATION_DEBUG_STATUS:
		if (response[1] == 0) {
			return len == 2;
		}
		return len == VERIFICATION_DEBUG_STATUS_SIZE && response[1] == 1 &&
		       (response[18] == DIAGNOSTIC_COMPONENT_SENSOR ||
			response[18] == DIAGNOSTIC_COMPONENT_CLOUD) &&
		       response[19] <= 1 && sys_get_le32(response + 20) < ERR_COUNT &&
		       (int32_t)sys_get_le32(response + 32) <= 0 &&
		       (int32_t)sys_get_le32(response + 36) <= 0 &&
		       (response[19] != 0) == (sys_get_le32(response + 36) == 0);
	case VERIFICATION_UART_RX_STOPPED:
	case VERIFICATION_UART_RX_DISABLED:
	case VERIFICATION_UART_TX_ABORTED:
	case VERIFICATION_PEER_STOP_TEST:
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
