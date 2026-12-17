/**
 * @file update_transfer.h
 * @brief Firmware image transfer interface.
 */
#ifndef EASNFW_CLOUD_UPDATE_TRANSFER_H
#define EASNFW_CLOUD_UPDATE_TRANSFER_H

#include "mock_update.h"
#include "fw_upgrade/receiver.h"

/** Progress of one bounded simulated candidate transfer. */
enum cloud_update_transfer_phase {
	CLOUD_UPDATE_IDLE,
	CLOUD_UPDATE_QUERY,
	CLOUD_UPDATE_BEGIN,
	CLOUD_UPDATE_READ,
	CLOUD_UPDATE_WRITE,
	CLOUD_UPDATE_WAIT_WRITE,
	CLOUD_UPDATE_FINISH,
	CLOUD_UPDATE_WAIT_FINISH,
	CLOUD_UPDATE_STAGED,
	CLOUD_UPDATE_FAILED,
	CLOUD_UPDATE_ACTIVATE,
	CLOUD_UPDATE_WAIT_ACTIVATE,
	CLOUD_UPDATE_PENDING,
	CLOUD_UPDATE_RECOVERING,
};

/** Transfer state, owned and serialized by its caller. */
struct cloud_update_transfer {
	enum cloud_update_transfer_phase phase;
	struct mock_update_manifest manifest;
	struct mock_update_version installed;
	uint8_t boot_id[FW_RECEIVER_ID_SIZE];
	uint8_t previous_id[FW_RECEIVER_ID_SIZE];
	uint8_t session_id[FW_RECEIVER_ID_SIZE];
	uint8_t block[FW_RECEIVER_FRAGMENT_SIZE];
	uint32_t offset;
	size_t block_length;
	int error;
	bool begin_attempted;
	bool attempt_tracked;
	bool attempt_prepared;
};

/**
 * @brief Exchange a receiver request without conflating operation and transport errors.
 *
 * A zero return supplies both status and operation_error. A negative return
 * means no valid response was obtained and the same request may be retried.
 */
typedef int (*cloud_update_exchange_fn)(enum mock_update_target target, const uint8_t *request,
					size_t length, struct fw_receiver_status *status,
					int *operation_error, void *context);

/**
 * @brief Discover one newer simulated candidate and prepare a transfer.
 *
 * @param transfer Zero-initialized, idle transfer.
 * @param target Target component.
 * @param installed Installed numeric image version.
 * @return 0 on success or a negative error code.
 */
int cloud_update_transfer_start(struct cloud_update_transfer *transfer,
				enum mock_update_target target,
				const struct mock_update_version *installed);

/**
 * @brief Advance at most one bounded transfer operation.
 *
 * @param transfer Transfer state.
 * @param exchange Receiver request transport.
 * @param context Transport context.
 * @return 0 on progress, -EAGAIN while waiting, or a negative error code.
 */
int cloud_update_transfer_step(struct cloud_update_transfer *transfer,
			       cloud_update_exchange_fn exchange, void *context);

/**
 * @brief Begin an explicit test-upgrade request for a staged candidate.
 *
 * This persists an activation intent but does not reset the target. The caller
 * must coordinate acquisition and pending records before invoking it.
 *
 * @param transfer Staged transfer state.
 * @return 0 on success or a negative error code.
 */
int cloud_update_transfer_activate(struct cloud_update_transfer *transfer);

/**
 * @brief Cancel the receiver session and remove its simulated candidate.
 *
 * Repeat after -EAGAIN or a transport error. A pending upgrade cannot be
 * cancelled. After a receiver reboot, a transfer without a prepared
 * activation can be discarded without contacting the new receiver session.
 * The caller must not run this concurrently with a transfer step.
 *
 * @param transfer Transfer state.
 * @param exchange Receiver request transport.
 * @param context Transport context.
 * @return 0 when cancelled, -EAGAIN while waiting, or a negative error.
 */
int cloud_update_transfer_cancel(struct cloud_update_transfer *transfer,
				 cloud_update_exchange_fn exchange, void *context);

#endif
