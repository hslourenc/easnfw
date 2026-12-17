/**
 * @file mock_update.c
 * @brief Simulate a backend firmware-update source.
 */
#include "mock_update.h"

#include <errno.h>
#include <string.h>

/** @brief Compare numeric image versions without comparing struct padding. */
static int version_compare(const struct mock_update_version *a,
			   const struct mock_update_version *b)
{
	if (a->major != b->major) {
		return a->major > b->major ? 1 : -1;
	}
	if (a->minor != b->minor) {
		return a->minor > b->minor ? 1 : -1;
	}
	if (a->revision != b->revision) {
		return a->revision > b->revision ? 1 : -1;
	}
	if (a->build != b->build) {
		return a->build > b->build ? 1 : -1;
	}
	return 0;
}

/** @brief Build a simulated firmware-update candidate. */
static int candidate(const struct mock_update *backend, const uint8_t *id)
{
	if (backend == NULL || id == NULL) {
		return -EINVAL;
	}
	if (!backend->active) {
		return -ENOENT;
	}
	return memcmp(backend->manifest.id, id, FW_RECEIVER_ID_SIZE) == 0 ? 0 : -ESTALE;
}

int mock_update_offer(struct mock_update *backend, const struct mock_update_manifest *manifest)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	uint8_t previous[FW_RECEIVER_ID_SIZE];

	if (backend == NULL || manifest == NULL || manifest->length == 0 ||
	    manifest->length > UINT32_MAX - 3U ||
	    (manifest->target != MOCK_UPDATE_SENSOR && manifest->target != MOCK_UPDATE_CLOUD) ||
	    memcmp(manifest->id, empty, sizeof(empty)) == 0) {
		return -EINVAL;
	}
	if (backend->active) {
		return memcmp(backend->manifest.id, manifest->id, FW_RECEIVER_ID_SIZE) == 0 &&
		       backend->manifest.target == manifest->target &&
		       version_compare(&backend->manifest.version, &manifest->version) == 0 &&
		       backend->manifest.length == manifest->length &&
		       backend->manifest.crc32 == manifest->crc32 ? 0 : -EBUSY;
	}
	if (memcmp(backend->previous_id, manifest->id, FW_RECEIVER_ID_SIZE) == 0) {
		return -ESTALE;
	}
	memcpy(previous, backend->previous_id, sizeof(previous));
	memset(backend, 0, sizeof(*backend));
	memcpy(backend->previous_id, previous, sizeof(previous));
	backend->manifest = *manifest;
	backend->active = true;
	return 0;
}

int mock_update_supply(struct mock_update *backend, const uint8_t *id, uint32_t offset,
		       const uint8_t *data, size_t length)
{
	int err = candidate(backend, id);

	if (err != 0) {
		return err;
	}
	if (data == NULL || length == 0 || length > FW_RECEIVER_FRAGMENT_SIZE) {
		return -EINVAL;
	}
	if (backend->last_length == length && backend->last_offset == offset &&
	    memcmp(backend->last, data, length) == 0) {
		return 0;
	}
	if (backend->block_length != 0) {
		return backend->offset == offset && backend->block_length == length &&
		       memcmp(backend->block, data, length) == 0 ? 0 : -EBUSY;
	}
	if (backend->complete || offset != backend->offset ||
	    offset > backend->manifest.length || length > backend->manifest.length - offset ||
	    (length % 4U != 0 && length != backend->manifest.length - offset)) {
		return -EINVAL;
	}
	memcpy(backend->block, data, length);
	backend->block_length = length;
	return 0;
}

int mock_update_discover(const struct mock_update *backend, bool online,
			 enum mock_update_target target, const struct mock_update_version *installed,
			 struct mock_update_manifest *manifest)
{
	if (backend == NULL || installed == NULL || manifest == NULL ||
	    (target != MOCK_UPDATE_SENSOR && target != MOCK_UPDATE_CLOUD)) {
		return -EINVAL;
	}
	if (!online) {
		return -ENETDOWN;
	}
	if (!backend->active || backend->complete || backend->manifest.target != target ||
	    version_compare(&backend->manifest.version, installed) <= 0) {
		return -ENOENT;
	}
	*manifest = backend->manifest;
	return 0;
}

int mock_update_read(const struct mock_update *backend, bool online, const uint8_t *id,
		     uint32_t offset, uint8_t *output, size_t capacity, size_t *length)
{
	int err = candidate(backend, id);

	if (err != 0) {
		return err;
	}
	if (output == NULL || length == NULL) {
		return -EINVAL;
	}
	if (!online) {
		return -ENETDOWN;
	}
	if (offset != backend->offset || backend->complete) {
		return -ESTALE;
	}
	if (backend->block_length == 0) {
		return -EAGAIN;
	}
	if (capacity < backend->block_length) {
		return -ENOSPC;
	}
	memcpy(output, backend->block, backend->block_length);
	*length = backend->block_length;
	return 0;
}

int mock_update_consume(struct mock_update *backend, const uint8_t *id, uint32_t offset,
			size_t length)
{
	int err = candidate(backend, id);

	if (err != 0) {
		return err;
	}
	if (backend->last_length != 0 && backend->last_offset == offset &&
	    backend->last_length == length) {
		return 0;
	}
	if (backend->complete || backend->block_length == 0 || backend->offset != offset ||
	    backend->block_length != length) {
		return -EINVAL;
	}
	memcpy(backend->last, backend->block, length);
	backend->last_offset = offset;
	backend->last_length = length;
	backend->block_length = 0;
	backend->offset += length;
	return 0;
}

int mock_update_complete(struct mock_update *backend, const uint8_t *id)
{
	int err = candidate(backend, id);

	if (err != 0) {
		return err;
	}
	if (backend->offset != backend->manifest.length || backend->block_length != 0) {
		return -EAGAIN;
	}
	backend->complete = true;
	return 0;
}

int mock_update_clear(struct mock_update *backend, const uint8_t *id)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	uint8_t previous[FW_RECEIVER_ID_SIZE];
	int err = candidate(backend, id);

	if (err == -ENOENT && memcmp(backend->previous_id, empty, sizeof(empty)) != 0 &&
	    memcmp(backend->previous_id, id, FW_RECEIVER_ID_SIZE) == 0) {
		return 0;
	}
	if (err != 0) {
		return err;
	}
	memcpy(previous, id, sizeof(previous));
	memset(backend, 0, sizeof(*backend));
	memcpy(backend->previous_id, previous, sizeof(previous));
	return 0;
}
