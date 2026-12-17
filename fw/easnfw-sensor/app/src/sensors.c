/**
 * @file sensors.c
 * @brief Initialize and access EASNFW-SENSOR hardware sensors.
 */
#include "sensors.h"

#include <errno.h>
#include <stdint.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(easnfw_sensors, LOG_LEVEL_INF);

/** Number of raw I2S receive buffers. */
#define AUDIO_RX_BLOCK_COUNT 8U
/** I2S read timeout used once acquisition is started, in milliseconds. */
#define AUDIO_READ_TIMEOUT_MS 1000
/** Allow at least 20 ms and two blocks for microphone startup. */
#define AUDIO_WARMUP_BLOCKS \
	MAX(2U, DIV_ROUND_UP(20U * CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ, \
			     1000U * CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK))
/** Raw microphone samples use 32-bit I2S slots. */
#define AUDIO_RX_BLOCK_BYTES (CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK * sizeof(int32_t))
/** Maximum attempts for a transient environmental sensor bus error. */
#define ENVIRONMENT_FETCH_ATTEMPTS 3U
/** Delay between environmental sensor bus retries, in milliseconds. */
#define ENVIRONMENT_FETCH_RETRY_MS 250

K_MEM_SLAB_DEFINE(audio_rx_slab, AUDIO_RX_BLOCK_BYTES, AUDIO_RX_BLOCK_COUNT,
		  sizeof(uint32_t));

static const struct device *const environment = DEVICE_DT_GET(DT_NODELABEL(easnfw_environment));
static const struct device *const microphone = DEVICE_DT_GET(DT_NODELABEL(i2s0));
static atomic_t state = ATOMIC_INIT(SENSORS_PENDING);
K_MUTEX_DEFINE(environment_mutex);
K_MUTEX_DEFINE(audio_mutex);
static bool audio_running;
static bool audio_available = true;

int sensors_init(void)
{
	const struct i2s_config config = {
		.word_size = 32U,
		.channels = 1U,
		.format = I2S_FMT_DATA_FORMAT_I2S,
		.options = I2S_OPT_BIT_CLK_CONTROLLER | I2S_OPT_FRAME_CLK_CONTROLLER,
		.frame_clk_freq = CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ,
		.mem_slab = &audio_rx_slab,
		.block_size = AUDIO_RX_BLOCK_BYTES,
		.timeout = AUDIO_READ_TIMEOUT_MS,
	};
	int err;

	if (atomic_get(&state) == SENSORS_READY) {
		return 0;
	}
	atomic_set(&state, SENSORS_PENDING);
	err = device_is_ready(environment) ? 0 : device_init(environment);
	if (err != 0 || !device_is_ready(environment)) {
		err = err != 0 ? err : -ENODEV;
		LOG_ERR("Environmental sensor initialization failed: %d", err);
		goto failed;
	}
	if (!device_is_ready(microphone)) {
		err = -ENODEV;
		LOG_ERR("Microphone I2S device is not ready");
		goto failed;
	}
	err = i2s_configure(microphone, I2S_DIR_RX, &config);
	if (err != 0) {
		LOG_ERR("Microphone I2S configuration failed: %d", err);
		goto failed;
	}
	atomic_set(&state, SENSORS_READY);
	return 0;

failed:
	atomic_set(&state, SENSORS_FAILED);
	return err;
}

enum sensors_state sensors_state_get(void)
{
	return (enum sensors_state)atomic_get(&state);
}

int sensors_environment_read(struct sensors_environment *sample)
{
	struct sensors_environment result;
	struct sensor_value temperature;
	struct sensor_value pressure;
	struct sensor_value humidity;
	struct sensor_value gas;
	int64_t temp_milli;
	int64_t pressure_pa;
	int64_t humidity_milli;
	int64_t gas_ohms;
	int err;

	if (sample == NULL) {
		return -EINVAL;
	}
	if (sensors_state_get() != SENSORS_READY) {
		return -ENODEV;
	}
	k_mutex_lock(&environment_mutex, K_FOREVER);
	for (unsigned int attempt = 0; attempt < ENVIRONMENT_FETCH_ATTEMPTS; ++attempt) {
		err = sensor_sample_fetch(environment);
		if (err != -EIO || attempt + 1U == ENVIRONMENT_FETCH_ATTEMPTS) {
			break;
		}
		LOG_WRN("Environmental sensor bus error; retrying");
		k_sleep(K_MSEC(ENVIRONMENT_FETCH_RETRY_MS));
	}
	if (err == 0) {
		err = sensor_channel_get(environment, SENSOR_CHAN_AMBIENT_TEMP, &temperature);
	}
	if (err == 0) {
		err = sensor_channel_get(environment, SENSOR_CHAN_PRESS, &pressure);
	}
	if (err == 0) {
		err = sensor_channel_get(environment, SENSOR_CHAN_HUMIDITY, &humidity);
	}
	if (err == 0) {
		err = sensor_channel_get(environment, SENSOR_CHAN_GAS_RES, &gas);
	}
	k_mutex_unlock(&environment_mutex);
	if (err != 0) {
		LOG_ERR("Environmental sensor read failed: %d", err);
		return err;
	}

	temp_milli = sensor_value_to_micro(&temperature) / 1000;
	pressure_pa = sensor_value_to_micro(&pressure);
	humidity_milli = sensor_value_to_micro(&humidity);
	gas_ohms = sensor_value_to_micro(&gas);
	if (pressure_pa < 0 || humidity_milli < 0 || gas_ohms < 0) {
		LOG_ERR("Environmental sensor returned a negative value");
		return -ERANGE;
	}
	pressure_pa /= 1000;
	humidity_milli /= 1000;
	gas_ohms /= 1000000;
	if (temp_milli < INT32_MIN || temp_milli > INT32_MAX ||
	    pressure_pa > UINT32_MAX || humidity_milli > UINT32_MAX ||
	    gas_ohms > UINT32_MAX) {
		LOG_ERR("Environmental sensor returned an out-of-range value");
		return -ERANGE;
	}
	result = (struct sensors_environment) {
		.temperature_milli_c = (int32_t)temp_milli,
		.pressure_pa = (uint32_t)pressure_pa,
		.humidity_milli_pct = (uint32_t)humidity_milli,
		.gas_resistance_ohms = (uint32_t)gas_ohms,
	};
	*sample = result;
	return 0;
}

/** @brief Stop audio while holding the sensor state lock. */
static int audio_stop_locked(void)
{
	int err;

	if (!audio_running) {
		return audio_available ? 0 : -EIO;
	}
	err = i2s_trigger(microphone, I2S_DIR_RX, I2S_TRIGGER_DROP);
	if (err != 0) {
		audio_available = false;
		LOG_ERR("Failed to stop microphone: %d", err);
	}
	audio_running = false;
	return err;
}

int sensors_audio_start(void)
{
	int err;

	if (sensors_state_get() != SENSORS_READY) {
		return -ENODEV;
	}
	k_mutex_lock(&audio_mutex, K_FOREVER);
	if (!audio_available) {
		err = -EIO;
		goto out;
	}
	if (audio_running) {
		err = -EALREADY;
		goto out;
	}
	err = i2s_trigger(microphone, I2S_DIR_RX, I2S_TRIGGER_START);
	if (err != 0) {
		LOG_ERR("Failed to start microphone: %d", err);
		goto out;
	}
	audio_running = true;
	for (size_t i = 0; i < AUDIO_WARMUP_BLOCKS; i++) {
		void *block = NULL;
		size_t length = 0;

		err = i2s_read(microphone, &block, &length);
		if (err == 0 && (block == NULL || length != AUDIO_RX_BLOCK_BYTES)) {
			err = -EMSGSIZE;
		}
		if (block != NULL) {
			k_mem_slab_free(&audio_rx_slab, block);
		}
		if (err != 0) {
			int stop_err = audio_stop_locked();

			LOG_ERR("Microphone warmup failed: %d", err);
			if (stop_err != 0) {
				err = stop_err;
			}
			break;
		}
	}
out:
	k_mutex_unlock(&audio_mutex);
	return err;
}

int sensors_audio_read(int16_t *samples, size_t capacity, size_t *count)
{
	void *block = NULL;
	size_t length = 0;
	int err;

	if (count == NULL) {
		return -EINVAL;
	}
	*count = 0;
	if (samples == NULL || capacity < CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK) {
		return -EINVAL;
	}
	k_mutex_lock(&audio_mutex, K_FOREVER);
	if (!audio_running) {
		err = -EPIPE;
		goto out;
	}
	err = i2s_read(microphone, &block, &length);
	if (err == 0 && (block == NULL || length != AUDIO_RX_BLOCK_BYTES)) {
		err = -EMSGSIZE;
	}
	if (err == 0) {
		const int32_t *raw = block;

		for (size_t i = 0; i < CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK; i++) {
			samples[i] = (int16_t)(raw[i] >> 16);
		}
		*count = CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK;
	} else {
		LOG_ERR("Microphone read failed: %d", err);
	}
	if (block != NULL) {
		k_mem_slab_free(&audio_rx_slab, block);
	}
out:
	k_mutex_unlock(&audio_mutex);
	return err;
}

int sensors_audio_stop(void)
{
	int err;

	k_mutex_lock(&audio_mutex, K_FOREVER);
	err = audio_stop_locked();
	k_mutex_unlock(&audio_mutex);
	return err;
}
