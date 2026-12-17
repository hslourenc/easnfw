/**
 * @file update_quiesce.h
 * @brief EASNFW-SENSOR firmware-update quiescence interface.
 */
#ifndef EASNFW_UPDATE_QUIESCE_H
#define EASNFW_UPDATE_QUIESCE_H

#include "fw_upgrade/receiver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Minimum and maximum duration of an update pause lease, in milliseconds. */
#define UPDATE_QUIESCE_MIN_LEASE_MS 1000U
/** Maximum duration of an update pause lease, in milliseconds. */
#define UPDATE_QUIESCE_MAX_LEASE_MS 60000U

/** Acquisition state observed while an update pause is held. */
struct update_quiesce_status {
	bool quiescent;
	bool fatal_stop;
	bool scan_complete;
	bool records_present;
	int scan_error;
};

/**
 * @brief Acquire or renew a bounded pause for one update session.
 *
 * A paused capture may finish, but no new capture can start. The lease
 * expires without renewal even if the requesting firmware resets.
 *
 * @param session_id Nonzero update session identifier.
 * @param lease_ms Lease duration within the documented bounds.
 * @return 0 on success, -EBUSY for a different owner, or a negative error.
 */
int update_quiesce_acquire(const uint8_t *session_id, uint32_t lease_ms);

/**
 * @brief Read the pause state for the current unexpired owner.
 *
 * @param session_id Update session identifier.
 * @param status Receives the acquisition state.
 * @return 0 on success, -ESTALE for an expired or different owner, or an error.
 */
int update_quiesce_get(const uint8_t *session_id, struct update_quiesce_status *status);

/**
 * @brief Queue an asynchronous check for product record files.
 *
 * A new check requires a quiescent acquisition. Completion and errors are
 * reported by update_quiesce_get(). The result belongs only to the current
 * lease and is discarded if that lease expires or is released.
 *
 * @param session_id Update session identifier.
 * @return 0 when queued, -EALREADY while a check is active, or another error.
 */
int update_quiesce_scan(const uint8_t *session_id);

/**
 * @brief Release an update pause without clearing a fatal stop.
 *
 * @param session_id Update session identifier.
 * @return 0 on success, -ESTALE for an expired or different owner, or an error.
 */
int update_quiesce_release(const uint8_t *session_id);

/**
 * @brief Execute an encoded IFL update-pause request.
 *
 * Valid requests return a response containing the operation result.
 *
 * @param request Encoded request.
 * @param length Request length.
 * @param response Buffer of IFL_UPDATE_QUIESCE_RESPONSE_SIZE bytes.
 * @return 0 for a valid request, or a negative protocol error.
 */
int update_quiesce_handle(const uint8_t *request, size_t length, uint8_t *response);

#endif
