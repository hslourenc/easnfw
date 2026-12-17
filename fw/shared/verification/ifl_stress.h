/** @file Verification-only IFL burst and receive-load controls. */
#ifndef EASNFW_IFL_STRESS_H
#define EASNFW_IFL_STRESS_H

#include "ifl/ifl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** IFL command reserved for verification-only unacknowledged burst frames. */
#define IFL_STRESS_COMMAND 0xf1U
/** Length of the encoded stress status, including the operation byte. */
#define IFL_STRESS_STATUS_SIZE 58U

/** Bounded stress-test actions. */
enum ifl_stress_action {
	IFL_STRESS_BEGIN,
	IFL_STRESS_BEGIN_LOAD,
	IFL_STRESS_SEND,
	IFL_STRESS_SEND_SMALL,
	IFL_STRESS_STATUS,
	IFL_STRESS_END,
};

/**
 * @brief Execute a stress action and serialize its synchronized status.
 *
 * @param action Requested action.
 * @param response Output buffer, including the caller-provided operation byte.
 * @param capacity Available output bytes.
 * @return 0 on success or a negative error.
 */
int ifl_stress_control(enum ifl_stress_action action, uint8_t *response, size_t capacity);

/**
 * @brief Consume a verification burst frame after normal frame validation.
 *
 * @param frame Decoded frame.
 * @return True when the frame belongs to the stress protocol.
 */
bool ifl_stress_frame(const struct ifl_frame *frame);

/** @brief Account for a parser error while a measurement is active. */
void ifl_stress_parser_error(void);

/**
 * @brief Measure delay from the receive event to parser dequeue.
 *
 * @param cycles Cycle count sampled in the UART callback.
 */
void ifl_stress_chunk_received(uint32_t cycles);

#endif
