/**
 * @file reset_store.h
 * @brief Persistent reset-history interface.
 */
#ifndef EASNFW_RESET_STORE_H
#define EASNFW_RESET_STORE_H

#include "reset_history.h"

/**
 * @brief Read the most recently persisted application reset history.
 *
 * @param history Destination for the validated history.
 * @return 0 on success, -ENOENT if absent, or another negative error code.
 */
int reset_store_read(struct reset_history *history);

/**
 * @brief Check and persist an application-triggered reset request.
 *
 * An allowed request is recorded together with its error before this function
 * returns. On failure or denial, the caller must not perform the reset.
 *
 * @param uptime_ms Current application uptime in milliseconds.
 * @param min_interval_ms Minimum five-uptime sum, in milliseconds.
 * @param error Error causing the requested reset.
 * @param allowed Receives whether a persisted reset is permitted.
 * @return 0 on success or a negative error code.
 */
int reset_store_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
			uint32_t error, bool *allowed);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Read the isolated verification reset history.
 *
 * @param history Destination for the validated history.
 * @return 0 on success, -ENOENT if absent, or another negative error code.
 */
int reset_store_verification_read(struct reset_history *history);

/**
 * @brief Persist an isolated verification reset using the production policy.
 *
 * @param uptime_ms Current application uptime in milliseconds.
 * @param min_interval_ms Minimum five-uptime sum, in milliseconds.
 * @param error Error causing the requested reset.
 * @param allowed Receives whether a persisted reset is permitted.
 * @return 0 on success or a negative error code.
 */
int reset_store_verification_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
				     uint32_t error, bool *allowed);
#endif

#endif
