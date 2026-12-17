/**
 * @file debug_payload.h
 * @brief Diagnostic payload collection and publication interface.
 */
#ifndef EASNFW_CLOUD_DEBUG_PAYLOAD_H
#define EASNFW_CLOUD_DEBUG_PAYLOAD_H

#include "error_handling/diagnostic_message.h"

/**
 * @brief Queue a validated fatal-event message without waiting for delivery.
 *
 * Duplicate recent event identities are accepted without a second queue entry.
 *
 * @param message Encoded fatal snapshot.
 * @param length Message length.
 * @return 0 if accepted or already queued, otherwise a negative error.
 */
int cloud_debug_enqueue(const uint8_t *message, size_t length);

/**
 * @brief Start the debug aggregation and simulated delivery worker.
 *
 * @return 0 on success or a negative error code.
 */
int cloud_debug_start(void);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/** Last debug payload acknowledged by the simulated backend in this boot. */
struct cloud_debug_observation {
	uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE];
	enum diagnostic_component source;
	enum easnfw_error error;
	uint64_t uptime_ms;
	int persist_error;
	bool peer_available;
	int peer_error;
};

/**
 * @brief Retrieve the last simulated debug acknowledgment.
 *
 * @param observation Destination for the observed payload fields.
 * @return 0 on success, -ENOENT if none, or -EBUSY.
 */
int cloud_debug_last(struct cloud_debug_observation *observation);
#endif

#endif
