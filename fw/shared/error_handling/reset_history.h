/**
 * @file reset_history.h
 * @brief Reset-history encoding and preparation interface.
 */
#ifndef EASNFW_RESET_HISTORY_H
#define EASNFW_RESET_HISTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Number of application-triggered resets retained for reset limiting. */
#define RESET_HISTORY_CAPACITY 5U
/** Serialized history size, including its integrity check. */
#define RESET_HISTORY_ENCODED_SIZE 56U

/** History of application-triggered reset uptimes, oldest at next when full. */
struct reset_history {
	uint64_t uptimes_ms[RESET_HISTORY_CAPACITY];
	uint32_t last_error;
	uint8_t count;
	uint8_t next;
};

/**
 * @brief Encode a reset history for storage as a single NVS entry.
 *
 * @param history History to serialize.
 * @param output Destination buffer of RESET_HISTORY_ENCODED_SIZE bytes.
 * @return 0 on success or a negative error code.
 */
int reset_history_encode(const struct reset_history *history, uint8_t *output);

/**
 * @brief Decode and validate a stored reset history.
 *
 * @param input Serialized history.
 * @param length Number of input bytes.
 * @param history Destination for the validated history.
 * @return 0 on success or a negative error code.
 */
int reset_history_decode(const uint8_t *input, size_t length, struct reset_history *history);

/**
 * @brief Determine whether a reset is permitted and prepare its history.
 *
 * The first five resets are permitted. Thereafter the current uptime and
 * the four most recent recorded uptimes must sum to more than the interval.
 * A denied request leaves the history unchanged. Persist an allowed history
 * before performing the reset.
 *
 * @param history Valid history, updated only if the reset is permitted.
 * @param uptime_ms Current application uptime in milliseconds.
 * @param min_interval_ms Minimum five-uptime sum, in milliseconds.
 * @param error Error causing the requested reset.
 * @param allowed Receives whether the reset is permitted.
 * @return 0 on success or a negative error code.
 */
int reset_history_prepare(struct reset_history *history, uint64_t uptime_ms,
			  uint64_t min_interval_ms, uint32_t error, bool *allowed);

#endif
