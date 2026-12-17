/**
 * @file update_quiesce_protocol.h
 * @brief Inter-firmware protocol for update quiescence.
 */
#ifndef EASNFW_IFL_UPDATE_QUIESCE_PROTOCOL_H
#define EASNFW_IFL_UPDATE_QUIESCE_PROTOCOL_H

#include "fw_upgrade/receiver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/sys/byteorder.h>

/** Operations on an EASNFW-SENSOR update pause lease. */
enum ifl_update_quiesce_operation {
	IFL_UPDATE_QUIESCE_ACQUIRE,
	IFL_UPDATE_QUIESCE_STATUS,
	IFL_UPDATE_QUIESCE_RELEASE,
	IFL_UPDATE_QUIESCE_SCAN,
};

/** Number of bytes in an update-pause response. */
#define IFL_UPDATE_QUIESCE_RESPONSE_SIZE 10U
/** Response flags for acquisition and the asynchronous record scan. */
#define IFL_UPDATE_QUIESCE_QUIESCENT 0x01U
#define IFL_UPDATE_QUIESCE_FATAL_STOP 0x02U
#define IFL_UPDATE_QUIESCE_SCAN_COMPLETE 0x04U
#define IFL_UPDATE_QUIESCE_RECORDS_PRESENT 0x08U

/**
 * @brief Validate an update-pause response before decoding it.
 *
 * @param operation Requested operation.
 * @param response Response payload.
 * @param length Response length.
 * @return True when the response has a valid shape and result.
 */
static inline bool ifl_update_quiesce_response_valid(uint8_t operation,
						    const uint8_t *response, size_t length)
{
	int32_t result;
	int32_t scan_error;
	uint8_t flags;

	if (response == NULL || operation > IFL_UPDATE_QUIESCE_SCAN ||
	    length != IFL_UPDATE_QUIESCE_RESPONSE_SIZE || response[0] != operation ||
	    (response[5] & ~(IFL_UPDATE_QUIESCE_QUIESCENT | IFL_UPDATE_QUIESCE_FATAL_STOP |
			     IFL_UPDATE_QUIESCE_SCAN_COMPLETE |
			     IFL_UPDATE_QUIESCE_RECORDS_PRESENT)) != 0) {
		return false;
	}
	result = (int32_t)sys_get_le32(response + 1U);
	scan_error = (int32_t)sys_get_le32(response + 6U);
	flags = response[5];
	if (result > 0 || scan_error > 0) {
		return false;
	}
	if (result != 0 || operation == IFL_UPDATE_QUIESCE_RELEASE) {
		return flags == 0 && scan_error == 0;
	}
	if ((flags & IFL_UPDATE_QUIESCE_SCAN_COMPLETE) == 0) {
		return scan_error == 0 && (flags & IFL_UPDATE_QUIESCE_RECORDS_PRESENT) == 0;
	}
	if (scan_error != 0) {
		return (flags & IFL_UPDATE_QUIESCE_RECORDS_PRESENT) == 0;
	}
	return (flags & IFL_UPDATE_QUIESCE_QUIESCENT) != 0;
}

#endif
