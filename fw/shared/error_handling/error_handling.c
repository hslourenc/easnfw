/**
 * @file error_handling.c
 * @brief Coordinate fatal errors and verification outcomes.
 */
#include "error_handling.h"

#include "error_policy.h"
#include "objects/msgqueues.h"
#include "objects/threads.h"

#include <errno.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>

/** Maximum number of errors waiting for the Error Handling Thread. */
#define ERROR_HANDLING_QUEUE_SIZE 16

K_MSGQ_DEFINE(error_handling_queue, sizeof(enum easnfw_error),
	      ERROR_HANDLING_QUEUE_SIZE, __alignof__(enum easnfw_error));

K_SEM_DEFINE(error_handling_fatal_sem, 0, 1);
atomic_t error_handling_first_fatal;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
atomic_t error_handling_verification_state;
#endif

__weak void error_handling_on_fatal(void)
{
}

__weak void error_handling_notify_peer(void)
{
}

void error_policy_reboot(void)
{
	sys_reboot(SYS_REBOOT_COLD);
}

int error_handling_init(void)
{
	return error_handling_thread_start();
}

bool error_handling_is_ready(void)
{
	struct k_msgq_attrs attrs;

	k_msgq_get_attrs(&error_handling_queue, &attrs);
	return attrs.msg_size == sizeof(enum easnfw_error) &&
	       attrs.max_msgs == ERROR_HANDLING_QUEUE_SIZE &&
	       error_handling_thread_running();
}

int error_handling_report(enum easnfw_error error)
{
	enum error_policy policy;
	int err = error_policy_get(error, &policy);

	if (err != 0) {
		return err;
	}
	if (policy != ERROR_POLICY_NONFATAL) {
		error_handling_on_fatal();
		if (atomic_cas(&error_handling_first_fatal, 0, (atomic_val_t)error + 1)) {
			k_sem_give(&error_handling_fatal_sem);
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		else {
			atomic_val_t first = atomic_get(&error_handling_first_fatal);

			/* A genuine fatal must not be hidden by a verification injection. */
			if ((first & ERROR_HANDLING_VERIFICATION_FLAG) != 0 &&
			    atomic_cas(&error_handling_first_fatal, first, (atomic_val_t)error + 1)) {
				if (!atomic_cas(&error_handling_verification_state,
						ERROR_VERIFICATION_QUEUED, -ECANCELED) &&
				    !atomic_cas(&error_handling_verification_state,
						ERROR_VERIFICATION_PROCESSING,
						ERROR_VERIFICATION_PREEMPTED_PROCESSING)) {
					atomic_cas(&error_handling_verification_state,
						   ERROR_VERIFICATION_COMPLETE, -ECANCELED);
				}
				k_sem_give(&error_handling_fatal_sem);
			}
		}
#endif
		return 0;
	}
	return k_msgq_put(&error_handling_queue, &error, K_NO_WAIT);
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/** @brief Report a verification result to the error handler. */
static int report_verification(enum easnfw_error error, enum error_policy expected)
{
	enum error_policy policy;
	int err = error_policy_get(error, &policy);

	if (err != 0 || policy != expected) {
		return -EINVAL;
	}
	if (!atomic_cas(&error_handling_verification_state, ERROR_VERIFICATION_NONE,
			ERROR_VERIFICATION_QUEUED)) {
		return -EALREADY;
	}
	if (!atomic_cas(&error_handling_first_fatal, 0,
			(atomic_val_t)(((unsigned int)error + 1U) |
				       ERROR_HANDLING_VERIFICATION_FLAG))) {
		atomic_clear(&error_handling_verification_state);
		return -EALREADY;
	}
	error_handling_on_fatal();
	k_sem_give(&error_handling_fatal_sem);
	return 0;
}

int error_handling_report_verification(enum easnfw_error error)
{
	return report_verification(error, ERROR_POLICY_FATAL_DIAGNOSTIC);
}

int error_handling_report_verification_reset(void)
{
	return report_verification(ERR_SENSORS_INIT_FAILED, ERROR_POLICY_FATAL_RESET);
}

bool error_handling_verification_is_current(enum easnfw_error error)
{
	return atomic_get(&error_handling_first_fatal) ==
	       (atomic_val_t)(((unsigned int)error + 1U) | ERROR_HANDLING_VERIFICATION_FLAG);
}

int error_handling_verification_result(void)
{
	atomic_val_t result = atomic_get(&error_handling_verification_state);

	if (result == ERROR_VERIFICATION_NONE) {
		return -ENOENT;
	}
	if (result == ERROR_VERIFICATION_QUEUED || result == ERROR_VERIFICATION_PROCESSING ||
	    result == ERROR_VERIFICATION_PREEMPTED_PROCESSING) {
		return -EINPROGRESS;
	}
	if (result == ERROR_VERIFICATION_COMPLETE) {
		return (atomic_get(&error_handling_first_fatal) & ERROR_HANDLING_VERIFICATION_FLAG) ?
			0 : -ECANCELED;
	}
	return (int)result;
}
#endif

int error_handling_fatal_get(enum easnfw_error *error)
{
	atomic_val_t first;

	if (error == NULL) {
		return -EINVAL;
	}
	first = atomic_get(&error_handling_first_fatal);
	if (first == 0) {
		return -ENOENT;
	}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	first &= ~(atomic_val_t)ERROR_HANDLING_VERIFICATION_FLAG;
#endif
	*error = (enum easnfw_error)(first - 1);
	return 0;
}
