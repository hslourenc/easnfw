/**
 * @file update_service.h
 * @brief EASNFW-CLOUD firmware-update service interface.
 */
#ifndef EASNFW_CLOUD_UPDATE_SERVICE_H
#define EASNFW_CLOUD_UPDATE_SERVICE_H

#include "update_transfer.h"

/** Observable state of the experimental update worker. */
struct cloud_update_service_status {
	enum cloud_update_transfer_phase phase;
	enum mock_update_target target;
	uint8_t candidate_id[FW_RECEIVER_ID_SIZE];
	uint32_t offset;
	uint32_t length;
	int error;
	/** Last cancellation result; -EINPROGRESS while cancellation is pending. */
	int cancel_result;
	bool cancelling;
};

/** @brief Start the experimental simulated-update worker. */
int cloud_update_service_start(void);

/** @brief Read an update-worker status snapshot. */
int cloud_update_service_get(struct cloud_update_service_status *status);

/**
 * @brief Request cancellation of the identified non-pending transfer.
 *
 * @param candidate_id Candidate identity from the worker status.
 * @return 0 if accepted, -ESTALE for a different candidate, or another error.
 */
int cloud_update_service_cancel(const uint8_t *candidate_id);

#endif
