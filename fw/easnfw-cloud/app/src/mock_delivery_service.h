/**
 * @file mock_delivery_service.h
 * @brief Interface for the simulated delivery service.
 */
#ifndef EASNFW_MOCK_DELIVERY_SERVICE_H
#define EASNFW_MOCK_DELIVERY_SERVICE_H

#include "mock_delivery.h"

/**
 * @brief Submit one request to the shared simulated backend.
 *
 * This operation does not wait for another client. Connectivity and the
 * transfer lease are checked by the same backend used by IFL requests.
 *
 * @param request Request bytes.
 * @param length Request length.
 * @param response Response storage.
 * @return 0 on success or a negative error code.
 */
int cloud_backend_delivery_request(const uint8_t *request, size_t length,
				uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE]);

#endif
