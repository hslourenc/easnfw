/**
 * @file msgqueues.h
 * @brief Declare shared firmware message queues.
 */
#ifndef EASNFW_MSGQUEUES_H
#define EASNFW_MSGQUEUES_H

#include "ifl/ifl.h"

#include <stddef.h>
#include <stdint.h>
#include <zephyr/kernel.h>

/** A copied UART receive event and its receive-stream metadata. */
struct ifl_chunk_msgq_data {
	uint8_t data[CONFIG_IFL_UART_RX_BUF_SIZE];
	size_t len;
	int64_t time_ms;
	uint64_t loss_count;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	/** Cycle counter sampled when the UART event was queued. */
	uint32_t verification_cycles;
#endif
};

/** A received frame with payload storage owned by the queue message. */
struct ifl_rx_msgq_data {
	uint8_t type;
	uint8_t command;
	uint8_t request_id[IFL_REQUEST_ID_SIZE];
	uint8_t flags;
	uint8_t payload[IFL_MAX_PAYLOAD_SIZE];
	size_t payload_len;
	uint64_t receive_order;
};

/** Queue carrying errors to the Error Handling Thread. */
extern struct k_msgq error_handling_queue;
/** UART receive chunks waiting for the IFL Frame Parser Thread. */
extern struct k_msgq ifl_rx_chunk_queue;
/** Valid command frames waiting for the IFL Command RX Thread. */
extern struct k_msgq ifl_command_rx_queue;
/** Valid acknowledgement and response frames waiting for the IFL Command TX Thread. */
extern struct k_msgq ifl_command_reply_queue;
/** Command transmission requests waiting for the IFL Command TX Thread. */
extern struct k_msgq ifl_command_tx_queue;

#endif
