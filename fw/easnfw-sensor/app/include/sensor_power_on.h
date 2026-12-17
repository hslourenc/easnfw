/**
 * @file sensor_power_on.h
 * @brief EASNFW-SENSOR power-on state interface.
 */
#ifndef EASNFW_SENSOR_POWER_ON_H
#define EASNFW_SENSOR_POWER_ON_H

/** State of the EASNFW-SENSOR power-on payload. */
enum sensor_power_on_state {
	SENSOR_POWER_ON_NOT_QUEUED,
	SENSOR_POWER_ON_PENDING,
	SENSOR_POWER_ON_ACKNOWLEDGED,
};

/**
 * @brief Prepare a RAM-resident power-on payload for simulated delivery.
 *
 * Only one thread may queue or poll the payload.
 *
 * @return 0 on success or a negative error code.
 */
int sensor_power_on_queue(void);

/**
 * @brief Attempt or resume delivery of the queued payload.
 *
 * Only one thread may call this function. Failures leave the payload pending.
 *
 * @return 0 on simulated completion or a negative error code.
 */
int sensor_power_on_poll(void);

/**
 * @brief Obtain the power-on payload's current state.
 *
 * @return Current state.
 */
enum sensor_power_on_state sensor_power_on_get(void);

#endif
