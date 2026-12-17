/**
 * @file backend_unavailable.c
 * @brief Unavailable backend implementations for EASNFW-CLOUD.
 */
#include "mock_payload.h"
#include "mock_update_service.h"

#include <errno.h>
#include <zephyr/sys/util.h>

#ifndef CONFIG_EASNFW_MOCK_DELIVERY
int cloud_backend_payload_send(const uint8_t id[MOCK_DELIVERY_ID_SIZE],
			    const uint8_t *payload, size_t length)
{
	ARG_UNUSED(id);
	ARG_UNUSED(payload);
	ARG_UNUSED(length);
	return -ENOTSUP;
}
#endif

int cloud_update_source_status(struct mock_update_status *status)
{
	ARG_UNUSED(status);
	return -ENOTSUP;
}

int cloud_update_source_discover(enum mock_update_target target,
			       const struct mock_update_version *installed,
			       struct mock_update_manifest *manifest)
{
	ARG_UNUSED(target);
	ARG_UNUSED(installed);
	ARG_UNUSED(manifest);
	return -ENOTSUP;
}

int cloud_update_source_read(const uint8_t *id, uint32_t offset, uint8_t *output,
			   size_t capacity, size_t *length)
{
	ARG_UNUSED(id);
	ARG_UNUSED(offset);
	ARG_UNUSED(output);
	ARG_UNUSED(capacity);
	ARG_UNUSED(length);
	return -ENOTSUP;
}

int cloud_update_source_consume(const uint8_t *id, uint32_t offset, size_t length)
{
	ARG_UNUSED(id);
	ARG_UNUSED(offset);
	ARG_UNUSED(length);
	return -ENOTSUP;
}

int cloud_update_source_complete(const uint8_t *id)
{
	ARG_UNUSED(id);
	return -ENOTSUP;
}

int cloud_update_source_clear(const uint8_t *id)
{
	ARG_UNUSED(id);
	return -ENOTSUP;
}
