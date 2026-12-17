/**
 * @file mock_update_service.h
 * @brief Interface for the simulated firmware-update service.
 */
#ifndef EASNFW_CLOUD_MOCK_UPDATE_SERVICE_H
#define EASNFW_CLOUD_MOCK_UPDATE_SERVICE_H

#include "mock_update.h"

/** Observable producer state for the simulated candidate stream. */
struct mock_update_status {
	struct mock_update_manifest manifest;
	uint32_t offset;
	size_t block_length;
	bool active;
	bool complete;
};

/** @brief Obtain a synchronized simulated-backend snapshot. */
int cloud_update_source_status(struct mock_update_status *status);

/** @brief Publish one simulated candidate. */
int cloud_mock_update_offer(const struct mock_update_manifest *manifest);

/** @brief Supply one simulated candidate block. */
int cloud_mock_update_supply(const uint8_t *id, uint32_t offset, const uint8_t *data,
			     size_t length);

/** @brief Discover a newer candidate for the target while LTE-M is registered. */
int cloud_update_source_discover(enum mock_update_target target,
			       const struct mock_update_version *installed,
			       struct mock_update_manifest *manifest);

/** @brief Read an available candidate block while LTE-M is registered. */
int cloud_update_source_read(const uint8_t *id, uint32_t offset, uint8_t *output,
			   size_t capacity, size_t *length);

/** @brief Acknowledge one staged candidate block. */
int cloud_update_source_consume(const uint8_t *id, uint32_t offset, size_t length);

/** @brief Mark one fully staged candidate complete. */
int cloud_update_source_complete(const uint8_t *id);

/** @brief Remove one explicitly identified simulated candidate. */
int cloud_update_source_clear(const uint8_t *id);

#endif
