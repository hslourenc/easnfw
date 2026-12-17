/**
 * @file thread_receiver.c
 * @brief Run the firmware receiver worker thread.
 */
#include "receiver.h"

#include <zephyr/kernel.h>

/** Stack size for automatic image flash operations. */
#define FW_RECEIVER_STACK_SIZE 2048
/** Priority of the automatic image flash worker. */
#define FW_RECEIVER_PRIORITY 7

K_THREAD_DEFINE(fw_receiver_thread, FW_RECEIVER_STACK_SIZE, fw_receiver_thread_entry,
		NULL, NULL, NULL, FW_RECEIVER_PRIORITY, 0, 0);
