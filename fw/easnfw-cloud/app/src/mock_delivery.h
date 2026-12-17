/**
 * @file mock_delivery.h
 * @brief Simulated backend delivery interface.
 */
#ifndef EASNFW_MOCK_DELIVERY_H
#define EASNFW_MOCK_DELIVERY_H

#include "ifl/mock_delivery_protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Description of a complete payload submitted to the simulated backend. */
struct mock_delivery_description {
	uint8_t id[MOCK_DELIVERY_ID_SIZE];
	uint32_t length;
	uint32_t crc32;
};

/** Bounded state of one simulated backend transfer. */
struct mock_delivery {
	struct mock_delivery_description description;
	uint32_t received;
	uint32_t crc32;
	uint32_t last_offset;
	size_t last_length;
	uint8_t last_block[MOCK_DELIVERY_BLOCK_MAX];
	uint8_t cancelled_id[MOCK_DELIVERY_ID_SIZE];
	uint64_t last_activity_ms;
	bool active;
	bool complete;
	bool cancelled;
};

/**
 * @brief Begin or resume a simulated transfer.
 *
 * A matching transfer resumes at its accepted byte count, including after
 * completion. A different transfer cannot replace an incomplete one.
 * The caller serializes access and discards this state on a backend restart.
 *
 * @param delivery Simulated backend state, initially zero.
 * @param description Immutable transfer identity, size and checksum.
 * @param offset Receives the number of accepted bytes.
 * @param complete Receives whether simulated delivery was acknowledged.
 * @return 0 on success or a negative error code.
 */
int mock_delivery_begin(struct mock_delivery *delivery,
			const struct mock_delivery_description *description,
			uint32_t *offset, bool *complete);

/**
 * @brief Accept the next block or an identical retry of the previous block.
 *
 * @param delivery Active simulated transfer.
 * @param offset Position of the block.
 * @param data Block contents.
 * @param length Block length, at most MOCK_DELIVERY_BLOCK_MAX.
 * @return 0 on success or a negative error code.
 */
int mock_delivery_append(struct mock_delivery *delivery, uint32_t offset,
			 const uint8_t *data, size_t length);

/**
 * @brief Acknowledge a complete, checksum-verified simulated transfer.
 *
 * No complete payload is stored or sent to a cloud platform. Repeating this
 * operation for the same completed transfer succeeds until another begins.
 *
 * @param delivery Active simulated transfer.
 * @return 0 on acknowledgment or a negative error code.
 */
int mock_delivery_finish(struct mock_delivery *delivery);

/**
 * @brief Discard an incomplete transfer with a matching identifier.
 *
 * A completed transfer cannot be cancelled. A repeated cancellation of the
 * same transfer succeeds until another transfer begins.
 *
 * @param delivery Simulated backend state.
 * @param id Identifier of the transfer to cancel.
 * @return 0 on success or a negative error code.
 */
int mock_delivery_cancel(struct mock_delivery *delivery, const uint8_t id[MOCK_DELIVERY_ID_SIZE]);

/**
 * @brief Process one simulated delivery request.
 *
 * Requests contain an operation and a 16-byte identifier. Begin additionally
 * contains little-endian length and CRC32; append contains a little-endian
 * offset and one nonempty block. All successful responses contain the
 * operation, accepted byte count and completion flag. When offline, only
 * cancellation is accepted. An inactive incomplete transfer may be replaced
 * after MOCK_DELIVERY_LEASE_MS. Access to the state must be serialized.
 *
 * @param delivery Simulated backend state.
 * @param request Request bytes.
 * @param request_length Number of request bytes.
 * @param online Whether the simulated backend is available.
 * @param now_ms Current monotonic uptime in milliseconds.
 * @param response Response buffer of at least MOCK_DELIVERY_RESPONSE_SIZE bytes.
 * @return 0 on success or a negative error code.
 */
int mock_delivery_process(struct mock_delivery *delivery, const uint8_t *request,
			  size_t request_length, bool online, uint64_t now_ms,
			  uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE]);

#endif
