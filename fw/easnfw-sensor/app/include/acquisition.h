#ifndef EASNFW_ACQUISITION_H
#define EASNFW_ACQUISITION_H

#include "record_store.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Capture one environmental sample and a PCM16 audio record.
 *
 * Audio is passed through without further processing. A failed record is
 * retained. A failed commit may still leave a valid footer on the filesystem.
 *
 * @param area Product or verification record namespace.
 * @param utc_ms Capture timestamp in Unix-epoch milliseconds.
 * @param duration_seconds Requested audio duration in seconds.
 * @param metadata Destination, updated only after successful commit.
 * @return 0 on success or a negative error code.
 */
int acquisition_capture(enum record_store_area area, uint64_t utc_ms,
			uint32_t duration_seconds, struct record_metadata *metadata);

/**
 * @brief Latch a stop request for the current boot.
 *
 * Capture checks the request between blocks. Subsequent capture requests
 * fail until reset.
 */
void acquisition_stop(void);

/**
 * @brief Check whether acquisition has been stopped for this boot.
 *
 * @return True if a stop request has been latched.
 */
bool acquisition_is_stopped(void);

#endif
