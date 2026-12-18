/**
 * @file thread_error_handling.c
 * @brief Run deferred shared error-handling work.
 */
#include "error_handling.h"

#include "error_policy.h"
#include "objects/msgqueues.h"
#include "objects/threads.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(easnfw_error_handling, LOG_LEVEL_INF);

/** Stack size for the Error Handling Thread, in bytes. */
#define ERROR_HANDLING_STACK_SIZE 2048
/** Priority of the Error Handling Thread. */
#define ERROR_HANDLING_PRIORITY 5

K_THREAD_STACK_DEFINE(error_handling_stack, ERROR_HANDLING_STACK_SIZE);
static struct k_thread error_handling_thread;
static bool started;
extern struct k_sem error_handling_fatal_sem;
extern atomic_t error_handling_first_fatal;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
extern atomic_t error_handling_verification_state;
#endif

/** @brief Process deferred error-handling work. */
static void error_handling_entry(void *arg1, void *arg2, void *arg3)
{
	enum easnfw_error error;
	struct k_poll_event events[] = {
		K_POLL_EVENT_INITIALIZER(K_POLL_TYPE_SEM_AVAILABLE, K_POLL_MODE_NOTIFY_ONLY,
					 &error_handling_fatal_sem),
		K_POLL_EVENT_INITIALIZER(K_POLL_TYPE_MSGQ_DATA_AVAILABLE, K_POLL_MODE_NOTIFY_ONLY,
					 &error_handling_queue),
	};
	atomic_val_t latched;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	atomic_val_t handled = 0;
#endif
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	for (;;) {
		if (k_sem_take(&error_handling_fatal_sem, K_NO_WAIT) == 0) {
			latched = atomic_get(&error_handling_first_fatal);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
			if (latched == handled) {
				continue;
			}
			handled = latched;
			error = (enum easnfw_error)
				((latched & ~(atomic_val_t)ERROR_HANDLING_VERIFICATION_FLAG) - 1);
			if ((latched & ERROR_HANDLING_VERIFICATION_FLAG) != 0) {
				if (!atomic_cas(&error_handling_verification_state,
						ERROR_VERIFICATION_QUEUED,
						ERROR_VERIFICATION_PROCESSING)) {
					continue;
				}
				LOG_ERR("Verification fatal EASNFW error: %d", (int)error);
				err = error_policy_handle_verification_fatal(error);
				if (!atomic_cas(&error_handling_verification_state,
						ERROR_VERIFICATION_PROCESSING,
						err == 0 ? ERROR_VERIFICATION_COMPLETE : err)) {
					atomic_cas(&error_handling_verification_state,
						   ERROR_VERIFICATION_PREEMPTED_PROCESSING, -ECANCELED);
				}
				continue;
			}
#else
			error = (enum easnfw_error)(latched - 1);
#endif
			LOG_ERR("Fatal EASNFW error: %d", (int)error);
			error_policy_handle_fatal(error);
			continue;
		}
		err = k_msgq_get(&error_handling_queue, &error, K_NO_WAIT);
		if (err == 0) {
			LOG_ERR("EASNFW error: %d", (int)error);
			continue;
		}
		err = k_poll(events, ARRAY_SIZE(events), K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to wait for an error: %d", err);
		}
		events[0].state = K_POLL_STATE_NOT_READY;
		events[1].state = K_POLL_STATE_NOT_READY;
	}
}

int error_handling_thread_start(void)
{
	k_tid_t tid;

	if (started) {
		return -EALREADY;
	}
	tid = k_thread_create(&error_handling_thread, error_handling_stack,
			      K_THREAD_STACK_SIZEOF(error_handling_stack),
			      error_handling_entry, NULL, NULL, NULL,
			      ERROR_HANDLING_PRIORITY, 0, K_NO_WAIT);
	if (tid == NULL) {
		return -ENOMEM;
	}
	resource_monitor_name_thread(tid, "error_handling");
	started = true;
	return 0;
}

bool error_handling_thread_running(void)
{
	return started && k_thread_join(&error_handling_thread, K_NO_WAIT) == -EBUSY;
}
