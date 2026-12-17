/**
 * @file thread_ifl_command_tx.c
 * @brief Transmit inter-firmware link commands and await replies.
 */
#include "ifl.h"
#include "ifl_tx_internal.h"
#include "ifl_uart.h"
#include "mock_delivery_protocol.h"
#include "update_quiesce_protocol.h"
#include "fw_upgrade/receiver_protocol.h"

#include "error_handling/error_handling.h"
#include "error_handling/diagnostic_store.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
#include "verification/verification.h"
#endif

#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/clock.h>

LOG_MODULE_REGISTER(easnfw_ifl_command_tx, LOG_LEVEL_INF);

/** Size of an IFL acknowledgement payload, in bytes. */
#define IFL_ACK_PAYLOAD_SIZE 6U

static struct ifl_rx_msgq_data reply;

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/** @brief Discard a matching reply requested by this verification transmission. */
static bool verification_drop(struct ifl_tx_record *record, enum ifl_frame_type type)
{
	if (record->params.verification_drop_type != type ||
	    record->result.verification_dropped >= record->params.verification_drop_limit) {
		return false;
	}
	++record->result.verification_dropped;
	return true;
}
#endif

/** @brief Report error. */
static void report_error(enum easnfw_error error)
{
	if (error_handling_report(error) != 0) {
		LOG_ERR("Failed to report IFL command TX error %d", (int)error);
	}
}

/** @brief Handle matching reply. */
static bool matching_reply(const struct ifl_rx_msgq_data *message,
			   const struct ifl_tx_record *record,
			   const uint8_t request_id[IFL_REQUEST_ID_SIZE],
			   enum ifl_frame_type type)
{
	return message->type == type && message->command == record->params.command &&
	       memcmp(message->request_id, request_id, IFL_REQUEST_ID_SIZE) == 0;
}

/** @brief Wait for acknowledgement. */
static bool wait_acknowledgement(struct ifl_tx_record *record,
				 const uint8_t request_id[IFL_REQUEST_ID_SIZE],
				 bool *accepted)
{
	k_timepoint_t deadline = sys_timepoint_calc(K_MSEC(ifl_tx_ack_timeout_ms(&record->params)));

	while (!sys_timepoint_expired(deadline)) {
		if (k_msgq_get(&ifl_command_reply_queue, &reply,
			       sys_timepoint_timeout(deadline)) != 0) {
			break;
		}
		if (!matching_reply(&reply, record, request_id, IFL_FRAME_ACK) ||
		    reply.payload_len != IFL_ACK_PAYLOAD_SIZE) {
			report_error(ERR_IFL_TX_THREAD_UNEXPECTED_ACK);
			continue;
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		if (verification_drop(record, IFL_FRAME_ACK)) {
			continue;
		}
#endif
		record->result.cmd_acked = true;
		*accepted = reply.payload[0] == IFL_STAT__OK;
		if (*accepted) {
			record->result.cmd_accepted = true;
		}
		return true;
	}
	return false;
}

/** @brief Wait for response. */
static bool wait_response(struct ifl_tx_record *record,
			  const uint8_t request_id[IFL_REQUEST_ID_SIZE])
{
	k_timepoint_t deadline =
		sys_timepoint_calc(K_MSEC(record->params.response_timeout_ms));
	struct ifl_fw_info info;
	struct cloud_connectivity_status cloud_status;
	struct diagnostic_context context;
	bool valid;

	while (!sys_timepoint_expired(deadline)) {
		if (k_msgq_get(&ifl_command_reply_queue, &reply,
			       sys_timepoint_timeout(deadline)) != 0) {
			break;
		}
		valid = record->params.command == IFL_CMD_FW_INFO &&
			ifl_fw_info_decode(reply.payload, reply.payload_len, &info) == 0;
		if (record->params.command == IFL_CMD_CLOUD_STATUS) {
			valid = ifl_cloud_status_decode(reply.payload, reply.payload_len,
							&cloud_status) == 0;
		}
		if (record->params.command == IFL_CMD_STOP_ACQUISITION ||
		    record->params.command == IFL_CMD_DIAGNOSTIC_PUBLISH) {
			valid = reply.payload_len == 0;
		}
		if (record->params.command == IFL_CMD_DIAGNOSTIC_CONTEXT) {
			valid = diagnostic_context_decode(reply.payload, reply.payload_len, &context) == 0;
		}
		if (record->params.command == IFL_CMD_MOCK_DELIVERY) {
			valid = record->params.payload_len >= 1U &&
				reply.payload_len == MOCK_DELIVERY_RESPONSE_SIZE &&
				reply.payload[0] == record->payload[0] && reply.payload[5] <= 1U;
		}
		if (record->params.command == IFL_CMD_FW_RECEIVER) {
			valid = record->params.payload_len >= 1U &&
				fw_receiver_protocol_response_valid(record->payload[0], reply.payload,
								    reply.payload_len);
		}
		if (record->params.command == IFL_CMD_UPDATE_QUIESCE) {
			valid = record->params.payload_len >= 1U &&
				ifl_update_quiesce_response_valid(record->payload[0], reply.payload,
								  reply.payload_len);
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		if (record->params.command == IFL_CMD_VERIFICATION &&
		    record->params.payload_len != 0) {
			valid = verification_response_valid(record->payload[0], reply.payload,
							    reply.payload_len);
		}
#endif
		if (!matching_reply(&reply, record, request_id, IFL_FRAME_RESPONSE) || !valid) {
			report_error(ERR_IFL_TX_THREAD_UNEXPECTED_RSP);
			continue;
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		if (verification_drop(record, IFL_FRAME_RESPONSE)) {
			continue;
		}
#endif
		record->result.response_timed_out = false;
		record->result.response_len = reply.payload_len;
		memcpy(record->result.response, reply.payload, reply.payload_len);
		record->result.response_order = reply.receive_order;
		return true;
	}
	return false;
}

/** @brief Handle transmit. */
static void transmit(struct ifl_tx_record *record)
{
	struct ifl_frame command = {
		.type = IFL_FRAME_COMMAND,
		.command = record->params.command,
		.payload = record->payload,
		.payload_len = record->params.payload_len,
	};
	bool accepted;

	memset(&record->result, 0, sizeof(record->result));
	record->result.response_timed_out = true;
	if (sys_csrand_get(command.request_id, sizeof(command.request_id)) != 0) {
		report_error(ERR_IFL_TX_REQUEST_ID_FAILED);
		record->status = IFL_TX_REQ_STATUS_ID_GENERATION_FAILED;
		return;
	}
	for (unsigned int attempt = 0; attempt < record->params.max_attempts; ++attempt) {
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		++record->result.verification_attempts;
#endif
		k_msgq_purge(&ifl_command_reply_queue);
		if (ifl_uart_send(&command) != 0) {
			continue;
		}
		if (!wait_acknowledgement(record, command.request_id, &accepted)) {
			continue;
		}
		if (accepted &&
		    (record->params.command == IFL_CMD_FW_INFO ||
		     record->params.command == IFL_CMD_CLOUD_STATUS ||
		     record->params.command == IFL_CMD_STOP_ACQUISITION ||
		     record->params.command == IFL_CMD_DIAGNOSTIC_CONTEXT ||
		     record->params.command == IFL_CMD_DIAGNOSTIC_PUBLISH ||
		     record->params.command == IFL_CMD_MOCK_DELIVERY ||
		     record->params.command == IFL_CMD_FW_RECEIVER ||
		     record->params.command == IFL_CMD_UPDATE_QUIESCE
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		     || record->params.command == IFL_CMD_VERIFICATION
#endif
		    ) &&
		    record->params.wait_for_response) {
			if (!wait_response(record, command.request_id)) {
				continue;
			}
		}
		return;
	}
	if (!record->result.cmd_acked) {
		record->result.ack_timed_out = true;
	}
}

void ifl_command_tx_thread_entry(void *arg1, void *arg2, void *arg3)
{
	struct ifl_startup_gate *gate = arg1;
	struct ifl_tx_record *record;
	int err;

	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	if (gate == NULL) {
		LOG_ERR("Missing IFL startup gate");
		return;
	}
	k_sem_take(&gate->sem, K_FOREVER);
	if (!atomic_get(&gate->succeeded)) {
		return;
	}
	for (;;) {
		err = k_msgq_get(&ifl_command_tx_queue, &record, K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to receive IFL transmission request: %d", err);
			continue;
		}
		if (record->synchronous) {
			ifl_tx_record_signal(record, &record->started);
		}
		transmit(record);
		if (record->synchronous) {
			ifl_tx_record_signal(record, &record->finished);
		}
		ifl_tx_record_release(record);
	}
}
