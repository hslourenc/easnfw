/**
 * @file power_on_payload.c
 * @brief Encode power-on status payloads.
 */
#include "power_on_payload.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

int power_on_payload_encode(enum init_component component, const struct init_fw_info *info,
			    uint8_t *output, size_t capacity, size_t *length)
{
	size_t version_length;

	if ((component != INIT_COMPONENT_SENSOR && component != INIT_COMPONENT_CLOUD) ||
	    info == NULL || info->version == NULL || output == NULL || length == NULL) {
		return -EINVAL;
	}
	version_length = strlen(info->version);
	if (version_length == 0 || version_length > IFL_FW_VERSION_MAX_SIZE ||
	    capacity < POWER_ON_PAYLOAD_HEADER_SIZE + version_length) {
		return -EMSGSIZE;
	}
	output[0] = 1U;
	output[1] = (uint8_t)component;
	output[2] = (uint8_t)version_length;
	sys_put_le32(info->reset_cause, output + 3);
	memcpy(output + POWER_ON_PAYLOAD_HEADER_SIZE, info->version, version_length);
	*length = POWER_ON_PAYLOAD_HEADER_SIZE + version_length;
	return 0;
}
