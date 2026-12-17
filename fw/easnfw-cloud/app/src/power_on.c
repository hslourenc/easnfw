/**
 * @file power_on.c
 * @brief Queue and report EASNFW-CLOUD power-on state.
 */
#include "power_on.h"

#include "initialization/initialization.h"
#include "initialization/power_on_payload.h"
#include "mock_payload.h"

#include <errno.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>

static atomic_t state;
static uint8_t payload[POWER_ON_PAYLOAD_MAX_SIZE];
static size_t payload_length;
static uint8_t transfer_id[MOCK_DELIVERY_ID_SIZE];

int cloud_power_on_queue(void)
{
	struct init_fw_info info;
	int err;

	if (atomic_get(&state) != CLOUD_POWER_ON_NOT_QUEUED) {
		return -EALREADY;
	}
	err = init_get_fw_info(&info);
	if (err != 0) {
		return err;
	}
	err = power_on_payload_encode(INIT_COMPONENT_CLOUD, &info, payload,
				      MIN(sizeof(payload), MOCK_DELIVERY_BLOCK_MAX), &payload_length);
	if (err != 0) {
		return err;
	}
	err = sys_csrand_get(transfer_id, sizeof(transfer_id));
	if (err != 0) {
		return err;
	}
	atomic_set(&state, CLOUD_POWER_ON_PENDING);
	return 0;
}

int cloud_power_on_poll(void)
{
	int err;

	if (atomic_get(&state) != CLOUD_POWER_ON_PENDING) {
		return -EALREADY;
	}
	err = cloud_backend_payload_send(transfer_id, payload, payload_length);
	if (err != 0) {
		return err;
	}
	atomic_set(&state, CLOUD_POWER_ON_ACKNOWLEDGED);
	return 0;
}

enum cloud_power_on_state cloud_power_on_get(void)
{
	return (enum cloud_power_on_state)atomic_get(&state);
}
