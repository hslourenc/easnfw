/**
 * @file mock_payload.c
 * @brief Submit payloads through the simulated backend.
 */
#include "mock_payload.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

int cloud_backend_payload_send(const uint8_t id[MOCK_DELIVERY_ID_SIZE],
			    const uint8_t *payload, size_t length)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 4U + MOCK_DELIVERY_BLOCK_MAX];
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];
	uint32_t offset;
	int err;

	if (id == NULL || payload == NULL || length == 0U || length > MOCK_DELIVERY_BLOCK_MAX) {
		return -EINVAL;
	}
	request[0] = MOCK_DELIVERY_BEGIN;
	memcpy(request + 1, id, MOCK_DELIVERY_ID_SIZE);
	sys_put_le32((uint32_t)length, request + header);
	sys_put_le32(crc32_ieee(payload, length), request + header + 4U);
	err = cloud_backend_delivery_request(request, header + 8U, response);
	if (err != 0) {
		return err;
	}
	offset = sys_get_le32(response + 1);
	if (response[0] != MOCK_DELIVERY_BEGIN || offset > length || response[5] > 1U ||
	    (response[5] != 0 && offset != length)) {
		return -EBADMSG;
	}
	if (response[5] == 0 && offset < length) {
		request[0] = MOCK_DELIVERY_APPEND;
		sys_put_le32(offset, request + header);
		memcpy(request + header + 4U, payload + offset, length - offset);
		err = cloud_backend_delivery_request(request, header + 4U + length - offset, response);
		if (err != 0) {
			return err;
		}
		if (response[0] != MOCK_DELIVERY_APPEND ||
		    sys_get_le32(response + 1) != length || response[5] != 0) {
			return -EBADMSG;
		}
	}
	if (response[5] == 0) {
		request[0] = MOCK_DELIVERY_FINISH;
		err = cloud_backend_delivery_request(request, header, response);
		if (err != 0) {
			return err;
		}
		if (response[0] != MOCK_DELIVERY_FINISH ||
		    sys_get_le32(response + 1) != length || response[5] != 1U) {
			return -EBADMSG;
		}
	}
	return 0;
}
