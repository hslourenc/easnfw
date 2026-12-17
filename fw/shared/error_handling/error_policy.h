/**
 * @file error_policy.h
 * @brief Shared fatal-error policy interface.
 */
#ifndef EASNFW_ERROR_POLICY_H
#define EASNFW_ERROR_POLICY_H

#include "error_handling.h"

struct error_diagnostic;

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/** Distinguishes an injected fatal from a product fatal in the atomic latch. */
#define ERROR_HANDLING_VERIFICATION_FLAG (1U << 30)

/** Positive verification states; negative values are completion errors. */
enum error_verification_state {
	ERROR_VERIFICATION_NONE,
	ERROR_VERIFICATION_QUEUED,
	ERROR_VERIFICATION_COMPLETE,
	ERROR_VERIFICATION_PROCESSING,
	ERROR_VERIFICATION_PREEMPTED_PROCESSING,
};
#endif

/** Recovery policy assigned to a reported error. */
enum error_policy {
	ERROR_POLICY_NONFATAL,
	ERROR_POLICY_FATAL_RESET,
	ERROR_POLICY_FATAL_DIAGNOSTIC,
};

/**
 * @brief Look up the policy for a recognized error.
 *
 * @param error Error to classify.
 * @param policy Receives the policy.
 * @return 0 on success or -EINVAL for an unknown error.
 */
int error_policy_get(enum easnfw_error error, enum error_policy *policy);

/**
 * @brief Apply the recovery policy for a latched fatal error in thread context.
 *
 * @param error First latched fatal error.
 */
void error_policy_handle_fatal(enum easnfw_error error);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Apply a fatal policy using isolated verification storage.
 *
 * @param error First latched fatal error.
 * @return 0 if an isolated diagnostic was stored, or a negative error.
 */
int error_policy_handle_verification_fatal(enum easnfw_error error);

/**
 * @brief Check whether the verification fatal remains the first latched error.
 *
 * @param error Injected error.
 * @return True while the injection has not been preempted by a genuine fatal.
 */
bool error_handling_verification_is_current(enum easnfw_error error);
#endif

/** @brief Request the platform recovery reset. */
void error_policy_reboot(void);

/**
 * @brief Queue a local fatal snapshot for simulated debug publication.
 *
 * @param snapshot Captured fatal state.
 * @param persist_error Result of storing the snapshot.
 * @return 0 if accepted or a negative error code.
 */
int error_handling_publish_diagnostic(const struct error_diagnostic *snapshot, int persist_error);

#endif
