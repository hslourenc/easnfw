/**
 * @file thread_upload.c
 * @brief Run the verification upload worker thread.
 */
#include "upload.h"

#include <zephyr/kernel.h>

/** Stack size for verification flash operations. */
#define VERIFICATION_UPLOAD_STACK_SIZE 2048
/** Verification flash worker priority. */
#define VERIFICATION_UPLOAD_PRIORITY 7

K_THREAD_DEFINE(verification_upload_thread, VERIFICATION_UPLOAD_STACK_SIZE,
		verification_upload_thread_entry, NULL, NULL, NULL,
		VERIFICATION_UPLOAD_PRIORITY, 0, 0);
