/**
 * @file mock_payload.h
 * @brief Simulated backend payload submission interface.
 */
#ifndef EASNFW_CLOUD_MOCK_PAYLOAD_H
#define EASNFW_CLOUD_MOCK_PAYLOAD_H

#include "mock_delivery_service.h"

/**
 * @brief Attempt a bounded payload delivery through the simulated backend.
 *
 * A later call with the same identity and bytes resumes an incomplete transfer.
 *
 * @param id Stable transfer identity.
 * @param payload Payload bytes.
 * @param length Payload length, no larger than one simulated block.
 * @return 0 only after simulated acknowledgment, otherwise a negative error.
 */
int cloud_backend_payload_send(const uint8_t id[MOCK_DELIVERY_ID_SIZE],
			    const uint8_t *payload, size_t length);

#endif
