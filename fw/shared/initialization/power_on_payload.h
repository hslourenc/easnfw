/**
 * @file power_on_payload.h
 * @brief Power-on status payload encoding interface.
 */
#ifndef EASNFW_POWER_ON_PAYLOAD_H
#define EASNFW_POWER_ON_PAYLOAD_H

#include "initialization.h"

/** Bytes preceding the non-terminated firmware version in a power-on payload. */
#define POWER_ON_PAYLOAD_HEADER_SIZE 7U
/** Maximum encoded power-on payload size. */
#define POWER_ON_PAYLOAD_MAX_SIZE (POWER_ON_PAYLOAD_HEADER_SIZE + IFL_FW_VERSION_MAX_SIZE)

/**
 * @brief Encode a component's firmware version and hardware reset cause.
 *
 * @param component Component that generated the payload.
 * @param info Firmware information to encode.
 * @param output Destination buffer.
 * @param capacity Available buffer space.
 * @param length Encoded byte count on success.
 * @return 0 on success or a negative error code.
 */
int power_on_payload_encode(enum init_component component, const struct init_fw_info *info,
			    uint8_t *output, size_t capacity, size_t *length);

#endif
