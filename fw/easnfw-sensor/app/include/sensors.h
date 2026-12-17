/**
 * @file sensors.h
 * @brief EASNFW-SENSOR hardware sensor interface.
 */
#ifndef EASNFW_SENSORS_H
#define EASNFW_SENSORS_H

#include <stddef.h>
#include <stdint.h>

/** Initialization state of the environmental sensor and microphone. */
enum sensors_state {
	SENSORS_PENDING,
	SENSORS_READY,
	SENSORS_FAILED,
};

/** Environmental sensor measurements in fixed-point SI units. */
struct sensors_environment {
	int32_t temperature_milli_c;
	uint32_t pressure_pa;
	uint32_t humidity_milli_pct;
	uint32_t gas_resistance_ohms;
};

/**
 * @brief Initialize the environmental sensor and configure the microphone.
 *
 * This configures I2S reception but does not start audio acquisition.
 *
 * @return 0 on success or a negative error code.
 */
int sensors_init(void);

/**
 * @brief Get the current sensors initialization state.
 *
 * @return The current state.
 */
enum sensors_state sensors_state_get(void);

/**
 * @brief Fetch one environmental sample.
 *
 * Gas resistance is a measured resistance, not a VOC concentration.
 *
 * @param sample Destination, updated only on success.
 * @return 0 on success or a negative error code.
 */
int sensors_environment_read(struct sensors_environment *sample);

/**
 * @brief Start microphone capture and discard startup transients.
 *
 * @return 0 on success or a negative error code.
 */
int sensors_audio_start(void);

/**
 * @brief Read one microphone block as mono PCM16.
 *
 * @param samples Destination for at least CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK samples.
 * @param capacity Number of samples available in the destination.
 * @param count Receives the number of samples read.
 * @return 0 on success or a negative error code.
 */
int sensors_audio_read(int16_t *samples, size_t capacity, size_t *count);

/**
 * @brief Stop microphone capture.
 *
 * @return 0 on success or a negative error code.
 */
int sensors_audio_stop(void);

#endif
