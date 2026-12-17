/**
 * @file ifl_parser.h
 * @brief Inter-firmware link frame parser interface.
 */
#ifndef EASNFW_IFL_PARSER_H
#define EASNFW_IFL_PARSER_H

#include "ifl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Parser errors to be reported by the caller. */
enum ifl_parser_error {
	IFL_PARSER_FRAME_INVALID,
	IFL_PARSER_FRAME_INVALID_CRC,
	IFL_PARSER_FRAME_QUEUE_FULL,
	IFL_PARSER_ORDER_EXHAUSTED,
};

/** Frame parsing state, owned by the IFL Frame Parser Thread. */
struct ifl_parser {
	uint8_t encoded[IFL_MAX_ENCODED_FRAME_SIZE];
	uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
	size_t encoded_len;
	uint64_t seen_loss_count;
	uint64_t receive_order;
	int64_t last_chunk_time_ms;
	bool discarding;
};

/** A received chunk and its ordered receive-stream metadata. */
struct ifl_rx_chunk {
	const uint8_t *data;
	size_t len;
	int64_t time_ms;
	uint64_t loss_count;
};

/**
 * @brief Frame and error delivery functions used while processing a chunk.
 *
 * A frame callback must copy any data it needs before returning: the frame and
 * its payload are valid only during the call. A nonzero frame callback result
 * reports a full destination queue. Error reporting must not wait.
 */
struct ifl_parser_callbacks {
	int (*frame)(const struct ifl_frame *frame, uint64_t order, void *context);
	void (*error)(enum ifl_parser_error error, void *context);
	void *context;
};

/**
 * @brief Reset parser state before reception is enabled.
 *
 * @param parser Parser state.
 * @return 0 on success, or -EINVAL for a null state.
 */
int ifl_parser_init(struct ifl_parser *parser);

/**
 * @brief Process a received chunk in receive-event order.
 *
 * @param parser Parser state.
 * @param chunk Received bytes and metadata.
 * @param interchunk_timeout_ms Maximum accepted gap in milliseconds.
 * @param callbacks Non-blocking frame and error delivery functions.
 * @return 0 on success, or -EINVAL for invalid arguments.
 */
int ifl_parser_feed(struct ifl_parser *parser, const struct ifl_rx_chunk *chunk,
		    uint32_t interchunk_timeout_ms,
		    const struct ifl_parser_callbacks *callbacks);

#endif
