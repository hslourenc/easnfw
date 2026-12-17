/**
 * @file mock_delivery.c
 * @brief Simulate bounded backend payload delivery.
 */
#include "mock_delivery.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

int mock_delivery_begin(struct mock_delivery *delivery,
			const struct mock_delivery_description *description,
			uint32_t *offset, bool *complete)
{
	bool same_id;

	if (delivery == NULL || description == NULL || offset == NULL || complete == NULL ||
	    description->length == 0) {
		return -EINVAL;
	}
	same_id = delivery->active &&
		  memcmp(delivery->description.id, description->id, MOCK_DELIVERY_ID_SIZE) == 0;
	if (same_id) {
		if (delivery->description.length != description->length ||
		    delivery->description.crc32 != description->crc32) {
			return -EINVAL;
		}
	} else {
		if (delivery->active && !delivery->complete) {
			return -EBUSY;
		}
		memset(delivery, 0, sizeof(*delivery));
		delivery->description = *description;
		delivery->active = true;
	}
	*offset = delivery->received;
	*complete = delivery->complete;
	return 0;
}

int mock_delivery_append(struct mock_delivery *delivery, uint32_t offset,
			 const uint8_t *data, size_t length)
{
	if (delivery == NULL || data == NULL || length == 0 || length > MOCK_DELIVERY_BLOCK_MAX) {
		return -EINVAL;
	}
	if (!delivery->active) {
		return -ENOENT;
	}
	if (delivery->last_length == length && delivery->last_offset == offset &&
	    memcmp(delivery->last_block, data, length) == 0) {
		return 0;
	}
	if (delivery->complete || offset != delivery->received ||
	    length > delivery->description.length - delivery->received) {
		return -EINVAL;
	}
	delivery->crc32 = crc32_ieee_update(delivery->crc32, data, length);
	memcpy(delivery->last_block, data, length);
	delivery->last_offset = offset;
	delivery->last_length = length;
	delivery->received += (uint32_t)length;
	return 0;
}

int mock_delivery_finish(struct mock_delivery *delivery)
{
	if (delivery == NULL) {
		return -EINVAL;
	}
	if (!delivery->active) {
		return -ENOENT;
	}
	if (delivery->received != delivery->description.length) {
		return -EAGAIN;
	}
	if (delivery->crc32 != delivery->description.crc32) {
		return -EBADMSG;
	}
	delivery->complete = true;
	return 0;
}

int mock_delivery_cancel(struct mock_delivery *delivery, const uint8_t id[MOCK_DELIVERY_ID_SIZE])
{
	uint8_t cancelled_id[MOCK_DELIVERY_ID_SIZE];

	if (delivery == NULL || id == NULL) {
		return -EINVAL;
	}
	if (!delivery->active) {
		return delivery->cancelled &&
		       memcmp(delivery->cancelled_id, id, MOCK_DELIVERY_ID_SIZE) == 0 ? 0 : -ENOENT;
	}
	if (memcmp(delivery->description.id, id, MOCK_DELIVERY_ID_SIZE) != 0) {
		return -EINVAL;
	}
	if (delivery->complete) {
		return -EALREADY;
	}
	memcpy(cancelled_id, id, sizeof(cancelled_id));
	memset(delivery, 0, sizeof(*delivery));
	memcpy(delivery->cancelled_id, cancelled_id, sizeof(cancelled_id));
	delivery->cancelled = true;
	return 0;
}

int mock_delivery_process(struct mock_delivery *delivery, const uint8_t *request,
			  size_t request_length, bool online, uint64_t now_ms,
			  uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE])
{
	const size_t header_size = 1U + MOCK_DELIVERY_ID_SIZE;
	struct mock_delivery_description description;
	uint32_t offset;
	bool complete;
	int err;

	if (delivery == NULL || request == NULL || response == NULL || request_length < header_size) {
		return -EINVAL;
	}
	if (!online && request[0] != MOCK_DELIVERY_CANCEL) {
		return -EAGAIN;
	}
	if (request[0] == MOCK_DELIVERY_BEGIN) {
		if (request_length != header_size + 8U) {
			return -EINVAL;
		}
		memcpy(description.id, request + 1, sizeof(description.id));
		description.length = sys_get_le32(request + header_size);
		description.crc32 = sys_get_le32(request + header_size + 4U);
		if (delivery->active && !delivery->complete &&
		    memcmp(delivery->description.id, description.id, sizeof(description.id)) != 0 &&
		    now_ms >= delivery->last_activity_ms &&
		    now_ms - delivery->last_activity_ms >= MOCK_DELIVERY_LEASE_MS &&
		    description.length != 0) {
			memset(delivery, 0, sizeof(*delivery));
		}
		err = mock_delivery_begin(delivery, &description, &offset, &complete);
	} else if (request[0] == MOCK_DELIVERY_CANCEL) {
		err = request_length == header_size ?
			mock_delivery_cancel(delivery, request + 1) : -EINVAL;
		offset = 0;
		complete = false;
	} else {
		if (!delivery->active ||
		    memcmp(delivery->description.id, request + 1, MOCK_DELIVERY_ID_SIZE) != 0) {
			return -ENOENT;
		}
		switch (request[0]) {
		case MOCK_DELIVERY_APPEND:
			if (request_length <= header_size + 4U) {
				return -EINVAL;
			}
			err = mock_delivery_append(delivery, sys_get_le32(request + header_size),
						   request + header_size + 4U,
						   request_length - header_size - 4U);
			break;
		case MOCK_DELIVERY_FINISH:
			err = request_length == header_size ? mock_delivery_finish(delivery) : -EINVAL;
			break;
		default:
			return -EINVAL;
		}
		offset = delivery->received;
		complete = delivery->complete;
	}
	if (err != 0) {
		return err;
	}
	delivery->last_activity_ms = now_ms;
	response[0] = request[0];
	sys_put_le32(offset, response + 1);
	response[5] = complete ? 1U : 0U;
	return 0;
}
