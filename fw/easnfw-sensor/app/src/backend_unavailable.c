/**
 * @file backend_unavailable.c
 * @brief Unavailable backend delivery implementation for EASNFW-SENSOR.
 */
#include "mock_delivery_client.h"

#include <errno.h>
#include <zephyr/sys/util.h>

int backend_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
				 bool *complete)
{
	ARG_UNUSED(request);
	ARG_UNUSED(length);
	ARG_UNUSED(offset);
	ARG_UNUSED(complete);
	return -ENOTSUP;
}
