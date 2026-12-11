#include "ifl.h"
#include "ifl_uart.h"

#include "error_handling/error_handling.h"
#include "initialization/initialization.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
#include "verification/verification.h"
#endif

#include <string.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_ifl_command_rx, LOG_LEVEL_INF);

/** Size of an acknowledgement payload, including reserved fields. */
#define IFL_ACK_PAYLOAD_SIZE 6U

static struct ifl_rx_msgq_data received;
static uint8_t response[IFL_MAX_PAYLOAD_SIZE];

static enum ifl_status handle_command(size_t *response_len)
{
	struct ifl_fw_info peer;

	*response_len = 0;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	if (received.command == IFL_CMD_VERIFICATION) {
		return verification_handle_request(received.payload, received.payload_len,
						   response, sizeof(response), response_len);
	}
#endif
	if (received.command != IFL_CMD_FW_INFO) {
		return IFL_STAT__UNKNOWN_CMD;
	}
	if (received.payload_len < 6U || received.payload[0] == 0 ||
	    received.payload_len != (size_t)received.payload[0] + 5U) {
		return IFL_STAT__BAD_LEN;
	}
	if (ifl_fw_info_decode(received.payload, received.payload_len, &peer) != 0) {
		return IFL_STAT__BAD_PARAM;
	}
	if (init_handle_fw_info(&peer, received.receive_order, response,
				sizeof(response), response_len) != 0) {
		return IFL_STAT__INTERNAL_ERR;
	}
	return IFL_STAT__OK;
}

void ifl_command_rx_thread_entry(void *arg1, void *arg2, void *arg3)
{
	struct ifl_startup_gate *gate = arg1;
	struct ifl_frame reply;
	uint8_t acknowledgement[IFL_ACK_PAYLOAD_SIZE] = {0};
	size_t response_len;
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
		err = k_msgq_get(&ifl_command_rx_queue, &received, K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to receive IFL command: %d", err);
			continue;
		}
		if (received.type != IFL_FRAME_COMMAND) {
			if (error_handling_report(ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE) != 0) {
				LOG_ERR("Failed to report unknown IFL frame type");
			}
			continue;
		}
		acknowledgement[0] = (uint8_t)handle_command(&response_len);
		reply = (struct ifl_frame) {
			.type = IFL_FRAME_ACK,
			.command = received.command,
			.payload = acknowledgement,
			.payload_len = sizeof(acknowledgement),
		};
		memcpy(reply.request_id, received.request_id, sizeof(reply.request_id));
		if (ifl_uart_send(&reply) != 0) {
			continue;
		}
		if (acknowledgement[0] == IFL_STAT__OK) {
			reply.type = IFL_FRAME_RESPONSE;
			reply.payload = response;
			reply.payload_len = response_len;
			err = ifl_uart_send(&reply);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
			if (err == 0 && received.command == IFL_CMD_VERIFICATION) {
				verification_response_sent(received.payload[0]);
			}
#endif
		}
	}
}
