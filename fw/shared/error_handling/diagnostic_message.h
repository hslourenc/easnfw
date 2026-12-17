/**
 * @file diagnostic_message.h
 * @brief Diagnostic message encoding interface.
 */
#ifndef EASNFW_DIAGNOSTIC_MESSAGE_H
#define EASNFW_DIAGNOSTIC_MESSAGE_H

#include "diagnostic_store.h"

/** Size and offset of a randomly generated fatal-event identity. */
#define DIAGNOSTIC_MESSAGE_ID_SIZE 16U
/** Byte offset of the fatal-event identity in the encoded message. */
#define DIAGNOSTIC_MESSAGE_ID_OFFSET (18U + DIAGNOSTIC_CONTEXT_WIRE_SIZE)
/** Encoded fatal snapshot with its persistence result and event identity. */
#define DIAGNOSTIC_MESSAGE_SIZE (DIAGNOSTIC_MESSAGE_ID_OFFSET + DIAGNOSTIC_MESSAGE_ID_SIZE)

/**
 * @brief Encode a fatal snapshot and its local persistence result.
 *
 * @param diagnostic Local fatal snapshot.
 * @param persist_error Zero on persistence success or a negative error.
 * @param id Identity retained across retransmissions.
 * @param output Destination buffer.
 * @param capacity Available bytes.
 * @return 0 on success or a negative error code.
 */
int diagnostic_message_encode(const struct error_diagnostic *diagnostic, int persist_error,
			      const uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE], uint8_t *output,
			      size_t capacity);

/**
 * @brief Decode and validate a fatal snapshot message.
 *
 * @param input Encoded message.
 * @param length Message length.
 * @param diagnostic Destination snapshot.
 * @param persist_error Destination persistence result.
 * @return 0 on success or a negative error code.
 */
int diagnostic_message_decode(const uint8_t *input, size_t length,
			      struct error_diagnostic *diagnostic, int *persist_error);

#endif
