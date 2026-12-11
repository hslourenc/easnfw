#include "error_handling.h"

#include "objects/msgqueues.h"
#include "objects/threads.h"

#include <errno.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_error_handling, LOG_LEVEL_INF);

/** Stack size for the Error Handling Thread, in bytes. */
#define ERROR_HANDLING_STACK_SIZE 1024
/** Priority of the Error Handling Thread. */
#define ERROR_HANDLING_PRIORITY 5

K_THREAD_STACK_DEFINE(error_handling_stack, ERROR_HANDLING_STACK_SIZE);
static struct k_thread error_handling_thread;
static bool started;

static void error_handling_entry(void *arg1, void *arg2, void *arg3)
{
	enum easnfw_error error;
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	for (;;) {
		err = k_msgq_get(&error_handling_queue, &error, K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to receive an error: %d", err);
			continue;
		}
		LOG_ERR("EASNFW error: %d", (int)error);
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
	started = true;
	return 0;
}

bool error_handling_thread_running(void)
{
	return started && k_thread_join(&error_handling_thread, K_NO_WAIT) == -EBUSY;
}
