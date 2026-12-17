/**
 * @file cloud_readiness.h
 * @brief EASNFW-SENSOR cloud-readiness state interface.
 */
#ifndef EASNFW_SENSOR_CLOUD_READINESS_H
#define EASNFW_SENSOR_CLOUD_READINESS_H

#include <stdbool.h>

/** Initial EASNFW-CLOUD readiness polling state. */
enum cloud_readiness_state {
	CLOUD_READINESS_NOT_STARTED,
	CLOUD_READINESS_WAITING,
	CLOUD_READINESS_REACHED,
};

/**
 * @brief Start polling EASNFW-CLOUD for registration and valid UTC.
 *
 * A failed request or an unready peer is retried until readiness is observed.
 * This milestone alone does not mean that all startup work has completed.
 *
 * @return 0 on success or a negative error code.
 */
int cloud_readiness_start(void);

/**
 * @brief Obtain the initial readiness polling state.
 *
 * @return Current polling state.
 */
enum cloud_readiness_state cloud_readiness_get(void);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Check whether the verification-only startup fault was injected.
 *
 * @return True after the readiness start failure was injected.
 */
bool cloud_readiness_verification_failure_seen(void);
#endif

#endif
