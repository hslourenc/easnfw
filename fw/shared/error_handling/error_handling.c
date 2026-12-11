#include "error_handling.h"

#include "objects/msgqueues.h"
#include "objects/threads.h"

/** Maximum number of errors waiting for the Error Handling Thread. */
#define ERROR_HANDLING_QUEUE_SIZE 16

K_MSGQ_DEFINE(error_handling_queue, sizeof(enum easnfw_error),
	      ERROR_HANDLING_QUEUE_SIZE, __alignof__(enum easnfw_error));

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
	return k_msgq_put(&error_handling_queue, &error, K_NO_WAIT);
}
