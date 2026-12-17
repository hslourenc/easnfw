/**
 * @file ifl_parser_test.c
 * @brief Test inter-firmware link parser behavior.
 */
#include "../ifl_parser.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/** Parser callback observations collected by the test cases. */
struct observations {
	unsigned int frames;
	unsigned int errors[IFL_PARSER_ORDER_EXHAUSTED + 1];
	uint64_t last_order;
	uint8_t last_command;
	bool reject_frame;
};

/** @brief Provide the frame received test fixture. */
static int frame_received(const struct ifl_frame *frame, uint64_t order, void *context)
{
	struct observations *observed = context;

	observed->frames++;
	observed->last_order = order;
	observed->last_command = frame->command;
	return observed->reject_frame ? -ENOSPC : 0;
}

/** @brief Provide the error received test fixture. */
static void error_received(enum ifl_parser_error error, void *context)
{
	struct observations *observed = context;

	observed->errors[error]++;
}

/** @brief Provide the make frame test fixture. */
static size_t make_frame(uint8_t *wire, size_t capacity)
{
	const uint8_t payload[] = {1, 0, 2};
	struct ifl_frame frame = {
		.type = IFL_FRAME_COMMAND, .command = 2,
		.payload = payload, .payload_len = sizeof(payload),
	};
	size_t len = 0;

	assert(ifl_frame_encode(&frame, wire, capacity, &len) == 0);
	return len;
}

/** @brief Provide the feed test fixture. */
static void feed(struct ifl_parser *parser, struct observations *observed,
		 const uint8_t *data, size_t len, int64_t time_ms, uint64_t loss_count)
{
	const struct ifl_rx_chunk chunk = {
		.data = data, .len = len, .time_ms = time_ms, .loss_count = loss_count,
	};
	const struct ifl_parser_callbacks callbacks = {
		.frame = frame_received, .error = error_received, .context = observed,
	};

	assert(ifl_parser_feed(parser, &chunk, 50, &callbacks) == 0);
}

/** @brief Check chunking and loss behavior. */
static void check_chunking_and_loss(void)
{
	struct ifl_parser parser;
	struct observations observed = {0};
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE];
	size_t len = make_frame(wire, sizeof(wire));
	const uint8_t noise[] = {3, 4};

	assert(ifl_parser_init(&parser) == 0);
	feed(&parser, &observed, noise, sizeof(noise), 1, 0);
	feed(&parser, &observed, wire, len / 2, 2, 0);
	feed(&parser, &observed, wire + len / 2, len - len / 2, 3, 0);
	assert(observed.frames == 1 && observed.last_order == 1);
	assert(observed.last_command == 2);

	feed(&parser, &observed, wire, len / 2, 4, 0);
	feed(&parser, &observed, wire + len / 2, len - len / 2, 5, 1);
	assert(observed.frames == 1);
	feed(&parser, &observed, wire, len, 6, 1);
	assert(observed.frames == 2 && observed.last_order == 2);

	feed(&parser, &observed, wire, len / 2, 7, 1);
	feed(&parser, &observed, wire + len / 2, len - len / 2, 58, 1);
	assert(observed.frames == 2);
	feed(&parser, &observed, wire, len, 59, 1);
	assert(observed.frames == 3 && observed.last_order == 3);
}

/** @brief Check invalid and overflow behavior. */
static void check_invalid_and_overflow(void)
{
	struct ifl_parser parser;
	struct observations observed = {0};
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE];
	uint8_t oversized[IFL_MAX_ENCODED_FRAME_SIZE + 3];
	size_t len = make_frame(wire, sizeof(wire));

	assert(ifl_parser_init(&parser) == 0);
	wire[len - 2] ^= 1;
	feed(&parser, &observed, wire, len, 1, 0);
	assert(observed.errors[IFL_PARSER_FRAME_INVALID_CRC] == 1);
	assert(observed.frames == 0);

	memset(oversized, 1, sizeof(oversized));
	oversized[0] = 0;
	oversized[sizeof(oversized) - 1] = 0;
	feed(&parser, &observed, oversized, sizeof(oversized), 2, 0);
	assert(observed.errors[IFL_PARSER_FRAME_INVALID] == 1);

	len = make_frame(wire, sizeof(wire));
	observed.reject_frame = true;
	feed(&parser, &observed, wire, len, 3, 0);
	assert(observed.errors[IFL_PARSER_FRAME_QUEUE_FULL] == 1);
	assert(observed.frames == 1);
}

/** @brief Check coalesced frames and timeout boundary behavior. */
static void check_coalesced_frames_and_timeout_boundary(void)
{
	struct ifl_parser parser;
	struct observations observed = {0};
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE];
	uint8_t combined[2 * IFL_MAX_WIRE_FRAME_SIZE];
	size_t len = make_frame(wire, sizeof(wire));

	assert(ifl_parser_init(&parser) == 0);
	memcpy(combined, wire, len);
	memcpy(combined + len, wire, len);
	feed(&parser, &observed, combined, 2 * len, 1, 0);
	assert(observed.frames == 2 && observed.last_order == 2);

	feed(&parser, &observed, wire, len / 2, 2, 0);
	feed(&parser, &observed, wire + len / 2, len - len / 2, 52, 0);
	assert(observed.frames == 3 && observed.last_order == 3);
}

/** @brief Check order exhaustion behavior. */
static void check_order_exhaustion(void)
{
	struct ifl_parser parser;
	struct observations observed = {0};
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE];
	size_t len = make_frame(wire, sizeof(wire));

	assert(ifl_parser_init(&parser) == 0);
	parser.receive_order = UINT64_MAX - 1;
	feed(&parser, &observed, wire, len, 1, 0);
	feed(&parser, &observed, wire, len, 2, 0);
	assert(observed.frames == 1 && observed.last_order == UINT64_MAX);
	assert(observed.errors[IFL_PARSER_ORDER_EXHAUSTED] == 1);
}

/** @brief Run the test suite. */
int main(void)
{
	check_chunking_and_loss();
	check_invalid_and_overflow();
	check_coalesced_frames_and_timeout_boundary();
	check_order_exhaustion();
	puts("IFL parser tests passed");
	return 0;
}
