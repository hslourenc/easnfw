/**
 * @file reset_history.c
 * @brief Encode, decode and prepare reset history.
 */
#include "reset_history.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

/** Magic, version and CRC offset of the serialized reset-history record. */
#define RESET_HISTORY_MAGIC 0x45525354U
#define RESET_HISTORY_VERSION 1U
#define RESET_HISTORY_CRC_OFFSET 52U

/** @brief Validate reset-history data. */
static bool history_valid(const struct reset_history *history)
{
	return history->count <= RESET_HISTORY_CAPACITY &&
	       history->next < RESET_HISTORY_CAPACITY &&
	       (history->count == RESET_HISTORY_CAPACITY || history->next == history->count);
}

int reset_history_encode(const struct reset_history *history, uint8_t *output)
{
	if (history == NULL || output == NULL || !history_valid(history)) {
		return -EINVAL;
	}

	memset(output, 0, RESET_HISTORY_ENCODED_SIZE);
	sys_put_le32(RESET_HISTORY_MAGIC, output);
	output[4] = RESET_HISTORY_VERSION;
	output[5] = history->count;
	output[6] = history->next;
	sys_put_le32(history->last_error, output + 8);
	for (size_t i = 0; i < RESET_HISTORY_CAPACITY; i++) {
		sys_put_le64(history->uptimes_ms[i], output + 12 + i * sizeof(uint64_t));
	}
	sys_put_le32(crc32_ieee(output, RESET_HISTORY_CRC_OFFSET),
		     output + RESET_HISTORY_CRC_OFFSET);
	return 0;
}

int reset_history_decode(const uint8_t *input, size_t length, struct reset_history *history)
{
	struct reset_history decoded = {0};

	if (input == NULL || history == NULL) {
		return -EINVAL;
	}
	if (length != RESET_HISTORY_ENCODED_SIZE || sys_get_le32(input) != RESET_HISTORY_MAGIC ||
	    input[4] != RESET_HISTORY_VERSION || input[7] != 0 ||
	    sys_get_le32(input + RESET_HISTORY_CRC_OFFSET) !=
		    crc32_ieee(input, RESET_HISTORY_CRC_OFFSET)) {
		return -EBADMSG;
	}
	decoded.count = input[5];
	decoded.next = input[6];
	decoded.last_error = sys_get_le32(input + 8);
	for (size_t i = 0; i < RESET_HISTORY_CAPACITY; i++) {
		decoded.uptimes_ms[i] = sys_get_le64(input + 12 + i * sizeof(uint64_t));
	}
	if (!history_valid(&decoded)) {
		return -EBADMSG;
	}
	*history = decoded;
	return 0;
}

int reset_history_prepare(struct reset_history *history, uint64_t uptime_ms,
			  uint64_t min_interval_ms, uint32_t error, bool *allowed)
{
	uint64_t sum = uptime_ms;
	bool exceeds = sum > min_interval_ms;

	if (history == NULL || allowed == NULL || !history_valid(history)) {
		return -EINVAL;
	}
	if (history->count == RESET_HISTORY_CAPACITY && !exceeds) {
		for (size_t i = 0; i < RESET_HISTORY_CAPACITY; i++) {
			uint64_t previous = history->uptimes_ms[i];

			if (i == history->next) {
				continue;
			}
			if (previous > min_interval_ms - sum) {
				exceeds = true;
				break;
			}
			sum += previous;
		}
	}
	*allowed = history->count < RESET_HISTORY_CAPACITY || exceeds;
	if (!*allowed) {
		return 0;
	}
	history->uptimes_ms[history->next] = uptime_ms;
	history->next = (history->next + 1U) % RESET_HISTORY_CAPACITY;
	if (history->count < RESET_HISTORY_CAPACITY) {
		history->count++;
	}
	history->last_error = error;
	return 0;
}
