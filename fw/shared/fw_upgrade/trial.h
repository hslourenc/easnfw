/**
 * @file trial.h
 * @brief Firmware trial-state interface.
 */
#ifndef EASNFW_FW_UPGRADE_TRIAL_H
#define EASNFW_FW_UPGRADE_TRIAL_H

#include "receiver.h"

/** Persistent result of the most recent automatic-update trial. */
enum fw_trial_result {
	FW_TRIAL_NONE,
	FW_TRIAL_PENDING,
	FW_TRIAL_CONFIRMED,
	FW_TRIAL_NOT_INSTALLED,
};

/** Persistent identity and versions of an automatic-update trial. */
struct fw_trial {
	enum fw_trial_result result;
	uint8_t session_id[FW_RECEIVER_ID_SIZE];
	struct fw_image_version previous;
	struct fw_image_version candidate;
};

/**
 * @brief Persist an intent before requesting an MCUboot test upgrade.
 *
 * A different unresolved trial cannot be replaced. An identical retry is
 * accepted without writing another entry.
 *
 * @param session_id Unique receiver session.
 * @param previous Active image version.
 * @param candidate Expected candidate version.
 * @return 0 on success or a negative error code.
 */
int fw_trial_prepare(const uint8_t *session_id, const struct fw_image_version *previous,
		     const struct fw_image_version *candidate);

/**
 * @brief Observe a trial once during startup after a reboot.
 *
 * An unconfirmed image leaves the trial pending. A confirmed previous image
 * means the candidate was not installed or was rolled back.
 *
 * @param running Active image version.
 * @param confirmed MCUboot confirmation status.
 * @return 0 on success or a negative error code.
 */
int fw_trial_observe(const struct fw_image_version *running, bool confirmed);

/**
 * @brief Record a successfully confirmed candidate without inferring a reboot.
 *
 * A pending trial of a different image is left unresolved when the running
 * image is still the previous version.
 *
 * @param running Active image version.
 * @return 0 on success or a negative error code.
 */
int fw_trial_confirmed(const struct fw_image_version *running);

/**
 * @brief Record cancellation of a prepared trial after the upgrade was cleared.
 *
 * The caller must first ensure that no MCUboot upgrade is pending. An
 * An unrelated or confirmed trial is not modified.
 *
 * @param session_id Receiver session whose activation was cancelled.
 * @return 0 on success or a negative storage or validation error.
 */
int fw_trial_cancel(const uint8_t *session_id);

/**
 * @brief Read the most recent trial from NVS.
 *
 * @param trial Receives the trial, or FW_TRIAL_NONE when no entry exists.
 * @return 0 on success or a negative error code.
 */
int fw_trial_get(struct fw_trial *trial);

#endif
