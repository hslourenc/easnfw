/**
 * @file upload.h
 * @brief Verification firmware upload interface.
 */
#ifndef EASNFW_VERIFICATION_UPLOAD_H
#define EASNFW_VERIFICATION_UPLOAD_H

#include "verification.h"

#include <stddef.h>
#include <stdint.h>

/** Maximum verification image fragment size. */
#define VERIFICATION_UPLOAD_FRAGMENT_SIZE 32U
/** Size of a verification upload status response. */
#define VERIFICATION_UPLOAD_STATUS_SIZE \
	(1U + 2U * VERIFICATION_RESET_TOKEN_SIZE + 10U + VERIFICATION_UPLOAD_FRAGMENT_SIZE)
/** Size of a write request before its fragment bytes. */
#define VERIFICATION_UPLOAD_WRITE_HEADER_SIZE (1U + 3U * VERIFICATION_RESET_TOKEN_SIZE + 4U)

/** State of the current verification upload. */
enum verification_upload_phase {
	VERIFICATION_UPLOAD_IDLE,
	VERIFICATION_UPLOAD_BUSY,
	VERIFICATION_UPLOAD_READY,
	VERIFICATION_UPLOAD_FAILED,
	VERIFICATION_UPLOAD_PENDING,
};

/** Snapshot of the receiver's current upload. */
struct verification_upload_status {
	uint8_t session[VERIFICATION_RESET_TOKEN_SIZE];
	uint32_t next_offset;
	enum verification_upload_phase phase;
	uint32_t last_offset;
	size_t last_len;
	uint8_t last_data[VERIFICATION_UPLOAD_FRAGMENT_SIZE];
};

/**
 * @brief Obtain a synchronized upload status snapshot.
 *
 * @param status Receives the status.
 */
void verification_upload_status_get(struct verification_upload_status *status);

/**
 * @brief Queue an image fragment without repeating completed flash operations.
 *
 * @param expected Current session expected when starting a new upload.
 * @param session New or current upload session.
 * @param offset Fragment offset.
 * @param data Fragment data.
 * @param len Fragment length.
 * @return 0 if accepted, or a negative error code.
 */
int verification_upload_write(const uint8_t *expected, const uint8_t *session,
			      uint32_t offset, const uint8_t *data, size_t len);

/**
 * @brief Queue a test upgrade for the current upload.
 *
 * @param session Current upload session.
 * @return 0 if accepted, or a negative error code.
 */
int verification_upload_upgrade(const uint8_t *session);

/** @brief Process queued verification flash operations. */
void verification_upload_thread_entry(void *arg1, void *arg2, void *arg3);

#endif
