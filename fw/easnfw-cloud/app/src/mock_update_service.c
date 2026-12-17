/**
 * @file mock_update_service.c
 * @brief Adapt the simulated update source to the backend interface.
 */
#include "mock_update_service.h"
#include "connectivity.h"

#include <errno.h>
#include <zephyr/kernel.h>

K_MUTEX_DEFINE(mock_update_mutex);
static struct mock_update backend;

/** @brief Check connectivity without hiding a status-query failure. */
static int online(void)
{
	struct cloud_connectivity_status status;
	int err = cloud_connectivity_get(&status);

	if (err != 0) {
		return err;
	}
	return status.state == CLOUD_CONNECTIVITY_REGISTERED ? 0 : -ENETDOWN;
}

int cloud_update_source_status(struct mock_update_status *status)
{
	if (status == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	*status = (struct mock_update_status) {
		.manifest = backend.manifest,
		.offset = backend.offset,
		.block_length = backend.block_length,
		.active = backend.active,
		.complete = backend.complete,
	};
	k_mutex_unlock(&mock_update_mutex);
	return 0;
}

int cloud_mock_update_offer(const struct mock_update_manifest *manifest)
{
	int err;

	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_offer(&backend, manifest);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_mock_update_supply(const uint8_t *id, uint32_t offset, const uint8_t *data,
			     size_t length)
{
	int err;

	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_supply(&backend, id, offset, data, length);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_update_source_discover(enum mock_update_target target,
			       const struct mock_update_version *installed,
			       struct mock_update_manifest *manifest)
{
	int err;

	if (installed == NULL || manifest == NULL ||
	    (target != MOCK_UPDATE_SENSOR && target != MOCK_UPDATE_CLOUD)) {
		return -EINVAL;
	}
	err = online();
	if (err != 0) {
		return err;
	}
	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_discover(&backend, true, target, installed, manifest);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_update_source_read(const uint8_t *id, uint32_t offset, uint8_t *output,
			   size_t capacity, size_t *length)
{
	int err;

	if (id == NULL || output == NULL || length == NULL) {
		return -EINVAL;
	}
	err = online();
	if (err != 0) {
		return err;
	}
	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_read(&backend, true, id, offset, output, capacity, length);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_update_source_consume(const uint8_t *id, uint32_t offset, size_t length)
{
	int err;

	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_consume(&backend, id, offset, length);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_update_source_complete(const uint8_t *id)
{
	int err;

	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_complete(&backend, id);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}

int cloud_update_source_clear(const uint8_t *id)
{
	int err;

	k_mutex_lock(&mock_update_mutex, K_FOREVER);
	err = mock_update_clear(&backend, id);
	k_mutex_unlock(&mock_update_mutex);
	return err;
}
