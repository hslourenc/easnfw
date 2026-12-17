/**
 * @file update_peer.h
 * @brief EASNFW-SENSOR update-coordination interface.
 */
#ifndef EASNFW_CLOUD_UPDATE_PEER_H
#define EASNFW_CLOUD_UPDATE_PEER_H

#include "fw_upgrade/receiver.h"
#include "fw_upgrade/trial.h"
#include "ifl/update_quiesce_protocol.h"

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Send an encoded automatic-update request to EASNFW-SENSOR.
 *
 * A successful return means a valid response was received. Operation errors
 * are returned separately so a transport failure can be retried safely.
 *
 * @param request Encoded receiver request.
 * @param length Request size.
 * @param status Receives the remote receiver status.
 * @param operation_error Receives the receiver operation's result.
 * @return 0 when a valid response was received, or a negative transport error.
 */
int cloud_update_peer_request(const uint8_t *request, size_t length,
			      struct fw_receiver_status *status, int *operation_error);

/**
 * @brief Retrieve the EASNFW-SENSOR's persistent automatic-update trial.
 *
 * @param trial Receives the trial when the remote operation succeeds.
 * @param operation_error Receives the remote storage result.
 * @return 0 when a valid response was received, or a negative transport error.
 */
int cloud_update_peer_trial_get(struct fw_trial *trial, int *operation_error);

/**
 * @brief Manage an EASNFW-SENSOR pause lease or queue a product-record scan.
 *
 * @param operation Requested lease operation.
 * @param session_id Unique nonzero update session.
 * @param lease_ms Lease duration for acquire; zero for other operations.
 * @param flags Receives the IFL_UPDATE_QUIESCE_* status flags.
 * @param scan_error Receives the completed record scan's result.
 * @param operation_error Receives the remote operation result.
 * @return 0 when a valid response was received, or a negative transport error.
 */
int cloud_update_peer_quiesce(enum ifl_update_quiesce_operation operation,
			      const uint8_t *session_id, uint32_t lease_ms, uint8_t *flags,
			      int *scan_error, int *operation_error);

#endif
