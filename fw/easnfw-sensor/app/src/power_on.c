/**
 * @file power_on.c
 * @brief Queue and report EASNFW-SENSOR power-on state.
 */
#include "sensor_power_on.h"

#include "initialization/power_on_payload.h"
#include "ifl/mock_delivery_protocol.h"
#include "mock_delivery_client.h"

#include <errno.h>
#include <string.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

static atomic_t state;
static uint8_t payload[POWER_ON_PAYLOAD_MAX_SIZE];
static size_t payload_length;
static uint8_t transfer_id[MOCK_DELIVERY_ID_SIZE];
static uint32_t payload_crc;
static uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 4U + POWER_ON_PAYLOAD_MAX_SIZE];

int sensor_power_on_queue(void)
{
	struct init_fw_info info;
	int err;

	if (atomic_get(&state) != SENSOR_POWER_ON_NOT_QUEUED) {
		return -EALREADY;
	}
	err = init_get_fw_info(&info);
	if (err == 0) {
		err = power_on_payload_encode(INIT_COMPONENT_SENSOR, &info, payload,
					      MIN(sizeof(payload), MOCK_DELIVERY_BLOCK_MAX),
					      &payload_length);
	}
	if (err == 0) {
		err = sys_csrand_get(transfer_id, sizeof(transfer_id));
	}
	if (err == 0) {
		payload_crc = crc32_ieee(payload, payload_length);
		atomic_set(&state, SENSOR_POWER_ON_PENDING);
	}
	return err;
}

int sensor_power_on_poll(void)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint32_t offset;
	bool complete;
	int err;

	if (atomic_get(&state) != SENSOR_POWER_ON_PENDING) {
		return -EALREADY;
	}
	request[0] = MOCK_DELIVERY_BEGIN;
	memcpy(request + 1, transfer_id, sizeof(transfer_id));
	sys_put_le32((uint32_t)payload_length, request + header);
	sys_put_le32(payload_crc, request + header + 4U);
	err = backend_delivery_client_request(request, header + 8U, &offset, &complete);
	if (err != 0) {
		return err;
	}
	if (offset > payload_length || (complete && offset != payload_length)) {
		return -EBADMSG;
	}
	if (!complete && offset < payload_length) {
		request[0] = MOCK_DELIVERY_APPEND;
		sys_put_le32(offset, request + header);
		memcpy(request + header + 4U, payload + offset, payload_length - offset);
		err = backend_delivery_client_request(request, header + 4U + payload_length - offset,
						   &offset, &complete);
		if (err != 0) {
			return err;
		}
		if (offset != payload_length || complete) {
			return -EBADMSG;
		}
	}
	if (!complete) {
		request[0] = MOCK_DELIVERY_FINISH;
		err = backend_delivery_client_request(request, header, &offset, &complete);
		if (err != 0) {
			return err;
		}
		if (offset != payload_length || !complete) {
			return -EBADMSG;
		}
	}
	atomic_set(&state, SENSOR_POWER_ON_ACKNOWLEDGED);
	return 0;
}

enum sensor_power_on_state sensor_power_on_get(void)
{
	return (enum sensor_power_on_state)atomic_get(&state);
}
