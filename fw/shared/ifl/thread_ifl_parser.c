/**
 * @file thread_ifl_parser.c
 * @brief Run deferred inter-firmware link frame parsing.
 */
#include "ifl_parser.h"

#include "error_handling/error_handling.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
#include "verification/ifl_stress.h"
#endif

#include <string.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_ifl_parser, LOG_LEVEL_INF);

K_MSGQ_DEFINE(ifl_rx_chunk_queue, sizeof(struct ifl_chunk_msgq_data),
	      CONFIG_IFL_RX_CHUNK_QUEUE_SIZE, __alignof__(struct ifl_chunk_msgq_data));
K_MSGQ_DEFINE(ifl_command_rx_queue, sizeof(struct ifl_rx_msgq_data),
	      CONFIG_IFL_RX_FRAME_QUEUE_SIZE, __alignof__(struct ifl_rx_msgq_data));
K_MSGQ_DEFINE(ifl_command_reply_queue, sizeof(struct ifl_rx_msgq_data),
	      CONFIG_IFL_RX_FRAME_QUEUE_SIZE, __alignof__(struct ifl_rx_msgq_data));

static struct ifl_parser parser;
static struct ifl_rx_msgq_data received;

/** @brief Deliver frame. */
static int deliver_frame(const struct ifl_frame *frame, uint64_t order, void *context)
{
	struct k_msgq *queue;

	ARG_UNUSED(context);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	if (ifl_stress_frame(frame)) {
		return 0;
	}
#endif
	received.type = frame->type;
	received.command = frame->command;
	memcpy(received.request_id, frame->request_id, sizeof(received.request_id));
	received.flags = frame->flags;
	received.payload_len = frame->payload_len;
	memcpy(received.payload, frame->payload, frame->payload_len);
	received.receive_order = order;
	queue = frame->type == IFL_FRAME_ACK || frame->type == IFL_FRAME_RESPONSE ?
		&ifl_command_reply_queue : &ifl_command_rx_queue;
	return k_msgq_put(queue, &received, K_NO_WAIT);
}

/** @brief Report error. */
static void report_error(enum ifl_parser_error error, void *context)
{
	static const enum easnfw_error errors[] = {
		[IFL_PARSER_FRAME_INVALID] = ERR_IFL_RX_FRAME_INVALID,
		[IFL_PARSER_FRAME_INVALID_CRC] = ERR_IFL_RX_FRAME_INVALID_CRC,
		[IFL_PARSER_FRAME_QUEUE_FULL] = ERR_IFL_RX_MSGQ_FULL,
		[IFL_PARSER_ORDER_EXHAUSTED] = ERR_IFL_RX_ORDER_EXHAUSTED,
	};

	ARG_UNUSED(context);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	ifl_stress_parser_error();
#endif
	if (error_handling_report(errors[error]) != 0) {
		LOG_ERR("Failed to report IFL parser error %d", (int)error);
	}
}

int ifl_parser_thread_prepare(void)
{
	k_msgq_purge(&ifl_rx_chunk_queue);
	k_msgq_purge(&ifl_command_rx_queue);
	k_msgq_purge(&ifl_command_reply_queue);
	return ifl_parser_init(&parser);
}

void ifl_parser_thread_entry(void *arg1, void *arg2, void *arg3)
{
	const struct ifl_parser_callbacks callbacks = {
		.frame = deliver_frame,
		.error = report_error,
	};
	struct ifl_startup_gate *gate = arg1;
	struct ifl_chunk_msgq_data message;
	struct ifl_rx_chunk chunk;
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
		err = k_msgq_get(&ifl_rx_chunk_queue, &message, K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to receive IFL chunk: %d", err);
			continue;
		}
		if (message.len > sizeof(message.data)) {
			report_error(IFL_PARSER_FRAME_INVALID, NULL);
			continue;
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		ifl_stress_chunk_received(message.verification_cycles);
#endif
		chunk = (struct ifl_rx_chunk) {
			.data = message.data, .len = message.len,
			.time_ms = message.time_ms, .loss_count = message.loss_count,
		};
		err = ifl_parser_feed(&parser, &chunk, CONFIG_IFL_RX_INTERCHUNK_TIMEOUT,
				      &callbacks);
		if (err != 0) {
			LOG_ERR("Invalid IFL chunk: %d", err);
			report_error(IFL_PARSER_FRAME_INVALID, NULL);
		}
	}
}
