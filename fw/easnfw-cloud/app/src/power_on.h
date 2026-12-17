/**
 * @file power_on.h
 * @brief EASNFW-CLOUD power-on state interface.
 */
#ifndef EASNFW_CLOUD_POWER_ON_H
#define EASNFW_CLOUD_POWER_ON_H

#include "ifl/ifl.h"

/**
 * @brief Prepare the current boot's simulated power-on payload.
 *
 * Queue and poll operations are serialized by the Connectivity Thread.
 *
 * @return 0 on success or a negative error code.
 */
int cloud_power_on_queue(void);

/**
 * @brief Attempt simulated delivery of the pending power-on payload.
 *
 * An unsuccessful attempt remains pending for a later retry.
 *
 * @return 0 on simulated completion or a negative error code.
 */
int cloud_power_on_poll(void);

/**
 * @brief Read the current boot's power-on payload state.
 *
 * @return The current state.
 */
enum cloud_power_on_state cloud_power_on_get(void);

#endif
