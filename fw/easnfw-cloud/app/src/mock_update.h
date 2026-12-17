/**
 * @file mock_update.h
 * @brief Simulated firmware-update source interface.
 */
#ifndef EASNFW_CLOUD_MOCK_UPDATE_H
#define EASNFW_CLOUD_MOCK_UPDATE_H

#include "fw_upgrade/receiver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Component targeted by a simulated firmware update. */
enum mock_update_target {
	MOCK_UPDATE_SENSOR = 1,
	MOCK_UPDATE_CLOUD = 2,
};

/** MCUboot-compatible numeric image version, ordered by its fields. */
struct mock_update_version {
	uint8_t major;
	uint8_t minor;
	uint16_t revision;
	uint32_t build;
};

/** Description of a simulated candidate image. */
struct mock_update_manifest {
	uint8_t id[FW_RECEIVER_ID_SIZE];
	enum mock_update_target target;
	struct mock_update_version version;
	uint32_t length;
	uint32_t crc32;
};

/** A simulated backend holds only one unconsumed block and the previous block. */
struct mock_update {
	struct mock_update_manifest manifest;
	uint8_t previous_id[FW_RECEIVER_ID_SIZE];
	uint32_t offset;
	uint32_t last_offset;
	size_t block_length;
	size_t last_length;
	uint8_t block[FW_RECEIVER_FRAGMENT_SIZE];
	uint8_t last[FW_RECEIVER_FRAGMENT_SIZE];
	bool active;
	bool complete;
};

/**
 * @brief Publish a simulated candidate, or repeat its existing announcement.
 *
 * @param backend Simulated backend.
 * @param manifest Candidate identity and metadata.
 * @return 0 on success or a negative error code.
 */
int mock_update_offer(struct mock_update *backend, const struct mock_update_manifest *manifest);

/**
 * @brief Supply one candidate block to the bounded simulated backend.
 *
 * @param backend Simulated backend.
 * @param id Candidate identifier.
 * @param offset Candidate byte offset.
 * @param data Block bytes.
 * @param length Block byte count.
 * @return 0 on success or a negative error code.
 */
int mock_update_supply(struct mock_update *backend, const uint8_t *id, uint32_t offset,
		       const uint8_t *data, size_t length);

/**
 * @brief Discover the offered candidate if it is newer for the requested target.
 *
 * @param backend Simulated backend.
 * @param online Whether the simulated backend is available.
 * @param target Component requesting an update.
 * @param installed Installed numeric image version.
 * @param manifest Receives candidate metadata.
 * @return 0 on success, -ENOENT if no newer candidate, or another negative error.
 */
int mock_update_discover(const struct mock_update *backend, bool online,
			 enum mock_update_target target, const struct mock_update_version *installed,
			 struct mock_update_manifest *manifest);

/**
 * @brief Read a candidate block without consuming it.
 *
 * @param backend Simulated backend.
 * @param online Whether the simulated backend is available.
 * @param id Candidate identifier.
 * @param offset Expected byte offset.
 * @param output Receives the block.
 * @param capacity Available output bytes.
 * @param length Receives the block byte count.
 * @return 0 on success or a negative error code.
 */
int mock_update_read(const struct mock_update *backend, bool online, const uint8_t *id,
		     uint32_t offset, uint8_t *output, size_t capacity, size_t *length);

/**
 * @brief Acknowledge a block after it has been staged.
 *
 * @param backend Simulated backend.
 * @param id Candidate identifier.
 * @param offset Block offset.
 * @param length Block byte count.
 * @return 0 on success or a negative error code.
 */
int mock_update_consume(struct mock_update *backend, const uint8_t *id, uint32_t offset,
			size_t length);

/**
 * @brief Mark a fully consumed candidate complete.
 *
 * @param backend Simulated backend.
 * @param id Candidate identifier.
 * @return 0 on success or a negative error code.
 */
int mock_update_complete(struct mock_update *backend, const uint8_t *id);

/**
 * @brief Remove one explicitly identified simulated candidate.
 *
 * @param backend Simulated backend.
 * @param id Candidate identifier.
 * @return 0 on success or a negative error code.
 */
int mock_update_clear(struct mock_update *backend, const uint8_t *id);

#endif
