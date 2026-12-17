/**
 * @file ifl_codec_test.c
 * @brief Test inter-firmware link frame and payload codecs.
 */
#include "../ifl.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/** @brief Check known frame behavior. */
static void check_known_frame(void)
{
	static const uint8_t expected[] = {
		0x00, 0x04, 0xa5, 0x01, 0x02, 0x10, 0x01, 0x02, 0x03, 0x04,
		0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e,
		0x0f, 0x02, 0x03, 0x02, 0x01, 0x04, 0x02, 0x9f, 0xf3, 0x00,
	};
	static const uint8_t payload[] = {1, 0, 2};
	struct ifl_frame frame = {
		.type = IFL_FRAME_COMMAND, .command = 2,
		.payload = payload, .payload_len = sizeof(payload),
	};
	struct ifl_frame decoded_frame;
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE];
	uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
	size_t wire_len = 0;

	for (size_t i = 0; i < IFL_REQUEST_ID_SIZE; ++i) {
		frame.request_id[i] = (uint8_t)i;
	}
	assert(ifl_frame_encode(&frame, wire, sizeof(wire), &wire_len) == 0);
	assert(wire_len == sizeof(expected));
	assert(memcmp(wire, expected, sizeof(expected)) == 0);
	assert(ifl_frame_decode(wire + 1, wire_len - 2, decoded, sizeof(decoded),
				&decoded_frame) == 0);
	assert(decoded_frame.type == frame.type && decoded_frame.command == frame.command);
	assert(memcmp(decoded_frame.request_id, frame.request_id, IFL_REQUEST_ID_SIZE) == 0);
	assert(decoded_frame.payload_len == sizeof(payload));
	assert(memcmp(decoded_frame.payload, payload, sizeof(payload)) == 0);

	wire[wire_len - 2] ^= 1;
	assert(ifl_frame_decode(wire + 1, wire_len - 2, decoded, sizeof(decoded),
				&decoded_frame) == -EILSEQ);
}

/** @brief Check lengths and bounds behavior. */
static void check_lengths_and_bounds(void)
{
	static const size_t lengths[] = {0, 1, 253, 254, 255, IFL_MAX_PAYLOAD_SIZE};
	uint8_t payload[IFL_MAX_PAYLOAD_SIZE];
	uint8_t wire[IFL_MAX_WIRE_FRAME_SIZE + 1];
	uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
	struct ifl_frame frame = {.type = IFL_FRAME_RESPONSE, .command = 2, .payload = payload};
	struct ifl_frame parsed;

	for (size_t i = 0; i < sizeof(payload); ++i) {
		payload[i] = (uint8_t)i;
	}
	for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); ++i) {
		size_t wire_len = 0;
		size_t ignored = 0;

		frame.payload_len = lengths[i];
		assert(ifl_frame_encode(&frame, wire, IFL_MAX_WIRE_FRAME_SIZE, &wire_len) == 0);
		assert(wire_len <= IFL_MAX_WIRE_FRAME_SIZE);
		assert(wire[0] == 0 && wire[wire_len - 1] == 0);
		assert(ifl_frame_decode(wire + 1, wire_len - 2, decoded, sizeof(decoded),
					&parsed) == 0);
		assert(parsed.payload_len == frame.payload_len);
		assert(memcmp(parsed.payload, payload, frame.payload_len) == 0);
		wire[wire_len - 1] = 0x7e;
		assert(ifl_frame_encode(&frame, wire, wire_len - 1, &ignored) == -ENOSPC);
		assert(wire[wire_len - 1] == 0x7e);
		assert(ifl_frame_decode(wire + 1, wire_len - 2, decoded,
					23 + frame.payload_len, &parsed) == -ENOSPC);
	}
}

/** @brief Check invalid input behavior. */
static void check_invalid_input(void)
{
	const uint8_t truncated[] = {3, 1};
	const uint8_t zero_in_block[] = {3, 1, 0};
	uint8_t decoded[IFL_MAX_DECODED_FRAME_SIZE];
	struct ifl_frame frame;

	assert(ifl_frame_decode(truncated, sizeof(truncated), decoded, sizeof(decoded),
				&frame) == -EBADMSG);
	assert(ifl_frame_decode(zero_in_block, sizeof(zero_in_block), decoded, sizeof(decoded),
				&frame) == -EBADMSG);
	assert(ifl_frame_decode(truncated, 0, decoded, sizeof(decoded), &frame) == -EBADMSG);
}

/** @brief Check firmware info behavior. */
static void check_firmware_info(void)
{
	static const uint8_t version[] = {'1', '.', '2', '-', 0xc3, 0xa9};
	static const uint8_t expected[] = {6, '1', '.', '2', '-', 0xc3, 0xa9,
					    0x78, 0x56, 0x34, 0x12};
	static const uint8_t invalid[][5] = {
		{0xc0, 0x80}, {0xe0, 0x80, 0x80}, {0xed, 0xa0, 0x80},
		{0xf4, 0x90, 0x80, 0x80}, {0xf0, 0x9f, 0x92},
	};
	static const size_t invalid_len[] = {2, 3, 3, 4, 3};
	uint8_t payload[IFL_FW_INFO_MAX_SIZE];
	struct ifl_fw_info info = {
		.version = version, .version_len = sizeof(version), .reset_cause = 0x12345678,
	};
	struct ifl_fw_info decoded;
	uint8_t max_version[IFL_FW_VERSION_MAX_SIZE];
	size_t len;

	assert(ifl_fw_info_encode(&info, payload, sizeof(payload), &len) == 0);
	assert(len == sizeof(expected) && memcmp(payload, expected, len) == 0);
	assert(ifl_fw_info_decode(payload, len, &decoded) == 0);
	assert(decoded.version_len == sizeof(version));
	assert(memcmp(decoded.version, version, sizeof(version)) == 0);
	assert(decoded.reset_cause == info.reset_cause);
	assert(ifl_fw_info_encode(&info, payload, len - 1, &len) == -ENOSPC);
	assert(ifl_fw_info_decode(payload, sizeof(expected) - 1, &decoded) == -EBADMSG);

	for (size_t i = 0; i < sizeof(invalid_len) / sizeof(invalid_len[0]); ++i) {
		info.version = invalid[i];
		info.version_len = invalid_len[i];
		assert(ifl_fw_info_encode(&info, payload, sizeof(payload), &len) == -EINVAL);
		payload[0] = (uint8_t)info.version_len;
		memcpy(payload + 1, info.version, info.version_len);
		assert(ifl_fw_info_decode(payload, info.version_len + 5, &decoded) == -EBADMSG);
	}
	info.version = version;
	info.version_len = 0;
	assert(ifl_fw_info_encode(&info, payload, sizeof(payload), &len) == -EINVAL);
	payload[0] = 0;
	assert(ifl_fw_info_decode(payload, 5, &decoded) == -EBADMSG);

	memset(max_version, 'a', sizeof(max_version));
	info.version = max_version;
	info.version_len = sizeof(max_version);
	assert(ifl_fw_info_encode(&info, payload, sizeof(payload), &len) == 0);
	assert(len == IFL_FW_INFO_MAX_SIZE);
	assert(ifl_fw_info_decode(payload, len, &decoded) == 0);
	assert(decoded.version_len == sizeof(max_version));
	assert(memcmp(decoded.version, max_version, sizeof(max_version)) == 0);
	assert(ifl_fw_info_decode(payload, len - 1, &decoded) == -EBADMSG);
}

/** @brief Run the test suite. */
int main(void)
{
	check_known_frame();
	check_lengths_and_bounds();
	check_invalid_input();
	check_firmware_info();
	puts("IFL codec tests passed");
	return 0;
}
