/**
 * @file update_attempt.h
 * @brief Persistent firmware-update attempt interface.
 */
#ifndef EASNFW_CLOUD_UPDATE_ATTEMPT_H
#define EASNFW_CLOUD_UPDATE_ATTEMPT_H

#include "mock_update.h"
#include "fw_upgrade/trial.h"

/** Persistent state of a coordinator transfer and activation attempt. */
enum cloud_update_attempt_state {
	CLOUD_UPDATE_ATTEMPT_NONE,
	CLOUD_UPDATE_ATTEMPT_PREPARED,
	CLOUD_UPDATE_ATTEMPT_PENDING,
	CLOUD_UPDATE_ATTEMPT_CONFIRMED,
	CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED,
	CLOUD_UPDATE_ATTEMPT_TRANSFERRING,
};

/** Identities and numeric versions needed to reconcile an interrupted attempt. */
struct cloud_update_attempt {
	enum cloud_update_attempt_state state;
	enum mock_update_target target;
	uint8_t candidate_id[FW_RECEIVER_ID_SIZE];
	uint8_t boot_id[FW_RECEIVER_ID_SIZE];
	uint8_t session_id[FW_RECEIVER_ID_SIZE];
	struct mock_update_version previous;
	struct mock_update_version candidate;
};

/**
 * @brief Retrieve the last validated coordinator attempt.
 *
 * @param attempt Receives the attempt, or state NONE if no entry exists.
 * @return 0 on success or a negative storage or validation error.
 */
int cloud_update_attempt_get(struct cloud_update_attempt *attempt);

/**
 * @brief Persist a receiver session before starting its transfer.
 *
 * @param attempt Transfer identity with state TRANSFERRING.
 * @return 0 on success or a negative error.
 */
int cloud_update_attempt_start(const struct cloud_update_attempt *attempt);

/**
 * @brief Persist an activation intent without replacing an unresolved attempt.
 *
 * An identical tracked transfer advances to PREPARED. Identical retries
 * succeed without another write.
 *
 * @param attempt Prepared attempt with nonzero identifiers.
 * @return 0 on success or a negative error.
 */
int cloud_update_attempt_prepare(const struct cloud_update_attempt *attempt);

/**
 * @brief Record that the receiver reports an MCUboot test upgrade pending.
 *
 * @param attempt Identifies the prepared attempt.
 * @return 0 on success or a negative error.
 */
int cloud_update_attempt_pending(const struct cloud_update_attempt *attempt);

/**
 * @brief Record cancellation after the receiver has cleared its session.
 *
 * @param attempt Identifies the persisted prepared attempt.
 * @return 0 on success or a negative error.
 */
int cloud_update_attempt_cancel(const struct cloud_update_attempt *attempt);

/**
 * @brief Resolve an attempt using a trial record and post-reset receiver status.
 *
 * The caller must ensure the receiver did not reboot between obtaining its
 * status and the trial record. Numeric versions do not identify image content.
 *
 * @param attempt Identifies the persisted attempt.
 * @param status Receiver status after a different boot.
 * @param trial Receiver's persistent trial record.
 * @return 0 when resolved, -EAGAIN when inconclusive, or a negative error.
 */
int cloud_update_attempt_resolve(const struct cloud_update_attempt *attempt,
				 const struct fw_receiver_status *status,
				 const struct fw_trial *trial);

#endif
