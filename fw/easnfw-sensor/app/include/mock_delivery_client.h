/**
 * @file mock_delivery_client.h
 * @brief EASNFW-SENSOR simulated delivery client interface.
 */
#ifndef EASNFW_MOCK_DELIVERY_CLIENT_H
#define EASNFW_MOCK_DELIVERY_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Send a simulated-delivery request over IFL.
 *
 * @param request Encoded request.
 * @param length Request size.
 * @param offset Receives the accepted offset.
 * @param complete Receives the simulated completion flag.
 * @return 0 for a valid accepted response or a negative error code.
 */
int backend_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
				 bool *complete);

#endif
