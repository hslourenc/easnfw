/**
 * @file ifl_tx_internal.h
 * @brief Internal inter-firmware link transmission state.
 */
#ifndef EASNFW_IFL_TX_INTERNAL_H
#define EASNFW_IFL_TX_INTERNAL_H

#include "ifl.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

/** Request data retained until both the requester and TX thread release it. */
struct ifl_tx_record {
	struct k_spinlock lock;
	struct k_sem started;
	struct k_sem finished;
	unsigned int references;
	bool timed_out;
	bool synchronous;
	struct ifl_tx_params params;
	uint8_t payload[IFL_MAX_PAYLOAD_SIZE];
	enum ifl_tx_request_status status;
	struct ifl_tx_result result;
};

/** Request admission, opened only after initialization succeeds. */
extern atomic_t ifl_request_admission;

/** @brief Return the acknowledgement timeout for a transmission. */
static inline uint32_t ifl_tx_ack_timeout_ms(const struct ifl_tx_params *params)
{
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	if (params->verification_ack_timeout_ms != 0) {
		return params->verification_ack_timeout_ms;
	}
#endif
	return CONFIG_IFL_ACK_TIMEOUT;
}

/**
 * @brief Release a reference to a queued transmission record.
 *
 * @param record Record whose reference is no longer needed.
 */
void ifl_tx_record_release(struct ifl_tx_record *record);

/**
 * @brief Signal a request milestone unless the requester has timed out.
 *
 * @param record Transmission record.
 * @param sem Milestone semaphore in the record.
 */
void ifl_tx_record_signal(struct ifl_tx_record *record, struct k_sem *sem);

#endif
