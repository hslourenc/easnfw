/**
 * @file acquisition.h
 * @brief EASNFW-SENSOR acquisition control interface.
 */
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
 * @return 0 on success, -EAGAIN if paused, or another negative error code.
 */
int acquisition_capture(enum record_store_area area, uint64_t utc_ms,
			uint32_t duration_seconds, struct record_metadata *metadata);

/**
 * @brief Capture a record with the best-effort UTC synchronization source.
 *
 * @param area Product or verification record namespace.
 * @param utc_ms Capture timestamp in Unix-epoch milliseconds.
 * @param utc_source Last known synchronization source.
 * @param duration_seconds Requested audio duration in seconds.
 * @param metadata Destination, updated only after successful commit.
 * @return 0 on success or a negative error code.
 */
int acquisition_capture_with_source(enum record_store_area area, uint64_t utc_ms,
				    enum ifl_utc_source utc_source, uint32_t duration_seconds,
				    struct record_metadata *metadata);

#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
/** Verification-only workloads; stored records are owned by the current boot. */
enum acquisition_verification_task {
	ACQUISITION_VERIFICATION_CAPTURE,
	ACQUISITION_VERIFICATION_DISCARD,
	ACQUISITION_VERIFICATION_STORE,
};

/**
 * @brief Run a disposable workload using the normal acquisition exclusion.
 *
 * A failed workload attempts to remove any record it created.
 *
 * @param task Workload to execute.
 * @param duration_seconds Duration of the audio data.
 * @param metadata Receives metadata for a successfully stored record.
 * @param cleanup_error Receives a cleanup error, or zero.
 * @return 0 on success or a negative error code.
 */
int acquisition_verification_run(enum acquisition_verification_task task,
				 uint32_t duration_seconds, struct record_metadata *metadata,
				 int *cleanup_error);
#endif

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

/**
 * @brief Prevent new captures while allowing the active capture to finish.
 *
 * A fatal stop remains independent and cannot be undone by resuming.
 */
void acquisition_pause(void);

/** @brief Allow new captures unless a fatal stop has been latched. */
void acquisition_resume(void);

/** @brief Return whether new captures are paused. */
bool acquisition_is_paused(void);

/** @brief Return whether capture is paused and no capture is active. */
bool acquisition_is_quiescent(void);

#endif
