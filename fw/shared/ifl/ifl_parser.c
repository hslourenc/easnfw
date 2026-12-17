/**
 * @file ifl_parser.c
 * @brief Parse inter-firmware link frames from a byte stream.
 */
#include "ifl_parser.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

int ifl_parser_init(struct ifl_parser *parser)
{
	if (parser == NULL) {
		return -EINVAL;
	}
	memset(parser, 0, sizeof(*parser));
	parser->discarding = true;
	return 0;
}

/** @brief Deliver frame. */
static void deliver_frame(struct ifl_parser *parser,
			  const struct ifl_parser_callbacks *callbacks)
{
	struct ifl_frame frame;
	int err = ifl_frame_decode(parser->encoded, parser->encoded_len,
				   parser->decoded, sizeof(parser->decoded), &frame);

	parser->encoded_len = 0;
	if (err != 0) {
		callbacks->error(err == -EILSEQ ? IFL_PARSER_FRAME_INVALID_CRC :
						IFL_PARSER_FRAME_INVALID,
				 callbacks->context);
		return;
	}
	if (parser->receive_order == UINT64_MAX) {
		return;
	}
	++parser->receive_order;
	if (parser->receive_order == UINT64_MAX) {
		callbacks->error(IFL_PARSER_ORDER_EXHAUSTED, callbacks->context);
	}
	if (callbacks->frame(&frame, parser->receive_order, callbacks->context) != 0) {
		callbacks->error(IFL_PARSER_FRAME_QUEUE_FULL, callbacks->context);
	}
}

int ifl_parser_feed(struct ifl_parser *parser, const struct ifl_rx_chunk *chunk,
		    uint32_t interchunk_timeout_ms,
		    const struct ifl_parser_callbacks *callbacks)
{
	if (parser == NULL || chunk == NULL || callbacks == NULL ||
	    callbacks->frame == NULL || callbacks->error == NULL ||
	    (chunk->len != 0 && chunk->data == NULL) || chunk->time_ms < 0 ||
	    chunk->time_ms < parser->last_chunk_time_ms) {
		return -EINVAL;
	}
	if (chunk->loss_count != parser->seen_loss_count) {
		parser->encoded_len = 0;
		parser->discarding = true;
		parser->seen_loss_count = chunk->loss_count;
	}
	if (parser->encoded_len != 0 &&
	    (uint64_t)(chunk->time_ms - parser->last_chunk_time_ms) >
		    interchunk_timeout_ms) {
		parser->encoded_len = 0;
		parser->discarding = true;
	}
	parser->last_chunk_time_ms = chunk->time_ms;

	for (size_t i = 0; i < chunk->len; ++i) {
		uint8_t byte = chunk->data[i];

		if (byte == 0) {
			if (parser->discarding) {
				parser->discarding = false;
				parser->encoded_len = 0;
			} else if (parser->encoded_len != 0) {
				deliver_frame(parser, callbacks);
			}
		} else if (!parser->discarding) {
			if (parser->encoded_len == sizeof(parser->encoded)) {
				parser->encoded_len = 0;
				parser->discarding = true;
				callbacks->error(IFL_PARSER_FRAME_INVALID,
						 callbacks->context);
			} else {
				parser->encoded[parser->encoded_len++] = byte;
			}
		}
	}
	return 0;
}
