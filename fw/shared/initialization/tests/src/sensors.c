/**
 * @file sensors.c
 * @brief Test sensor-device initialization.
 */
#include "sensors.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/ztest.h>

static int configure_result;
static int fetch_result;
static unsigned int fetch_failures;
static unsigned int fetch_calls;
static int read_result;
static int drop_result;
static unsigned int read_calls;
static unsigned int drop_calls;
static bool short_block;
static struct k_mem_slab *fake_slab;
static enum sensor_channel failed_channel = SENSOR_CHAN_ALL;
static struct sensor_value temperature = {.val1 = -2, .val2 = -345000};
static struct sensor_value pressure = {.val1 = 101, .val2 = 325000};
static struct sensor_value humidity = {.val1 = 45, .val2 = 125000};
static struct sensor_value gas = {.val1 = 12345, .val2 = 750000};

/** @brief Provide a fake device init implementation for the test. */
static int fake_device_init(const struct device *dev)
{
	ARG_UNUSED(dev);
	return 0;
}

/** @brief Provide a fake i2s configure implementation for the test. */
static int fake_i2s_configure(const struct device *dev, enum i2s_dir dir,
			      const struct i2s_config *config)
{
	ARG_UNUSED(dev);
	zassert_equal(dir, I2S_DIR_RX);
	zassert_equal(config->word_size, 32);
	zassert_equal(config->channels, 1);
	zassert_equal(config->frame_clk_freq, 48000);
	fake_slab = config->mem_slab;
	return configure_result;
}

/** @brief Provide a fake trigger implementation for the test. */
static int fake_trigger(const struct device *dev, enum i2s_dir dir,
			enum i2s_trigger_cmd command)
{
	ARG_UNUSED(dev);
	zassert_equal(dir, I2S_DIR_RX);
	if (command == I2S_TRIGGER_DROP) {
		drop_calls++;
		return drop_result;
	}
	zassert_equal(command, I2S_TRIGGER_START);
	return 0;
}

/** @brief Provide a fake read implementation for the test. */
static int fake_read(const struct device *dev, void **block, size_t *size)
{
	int32_t *raw;

	ARG_UNUSED(dev);
	read_calls++;
	if (read_result != 0) {
		return read_result;
	}
	zassert_ok(k_mem_slab_alloc(fake_slab, block, K_NO_WAIT));
	raw = *block;
	for (size_t i = 0; i < CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK; i++) {
		raw[i] = i % 2 == 0 ? 0x12345678 : INT32_MIN;
	}
	*size = CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK * sizeof(*raw);
	if (short_block) {
		(*size)--;
	}
	return 0;
}

/** @brief Provide a fake fetch implementation for the test. */
static int fake_fetch(const struct device *dev, enum sensor_channel channel)
{
	ARG_UNUSED(dev);
	zassert_equal(channel, SENSOR_CHAN_ALL);
	fetch_calls++;
	if (fetch_failures > 0) {
		fetch_failures--;
		return -EIO;
	}
	return fetch_result;
}

/** @brief Provide a fake channel get implementation for the test. */
static int fake_channel_get(const struct device *dev, enum sensor_channel channel,
			    struct sensor_value *value)
{
	ARG_UNUSED(dev);
	if (channel == failed_channel) {
		return -EIO;
	}
	switch (channel) {
	case SENSOR_CHAN_AMBIENT_TEMP: *value = temperature; break;
	case SENSOR_CHAN_PRESS: *value = pressure; break;
	case SENSOR_CHAN_HUMIDITY: *value = humidity; break;
	case SENSOR_CHAN_GAS_RES: *value = gas; break;
	default: return -ENOTSUP;
	}
	return 0;
}

static const struct i2s_driver_api i2s_api = {
	.configure = fake_i2s_configure,
	.trigger = fake_trigger,
	.read = fake_read,
};
static const struct sensor_driver_api sensor_api = {
	.sample_fetch = fake_fetch,
	.channel_get = fake_channel_get,
};

DEVICE_DT_DEFINE(DT_NODELABEL(i2s0), fake_device_init, NULL, NULL, NULL,
		 POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEVICE, &i2s_api);
DEVICE_DT_DEFINE(DT_NODELABEL(easnfw_environment), fake_device_init, NULL, NULL, NULL,
		 POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEVICE, &sensor_api);

ZTEST(sensors, test_initialization_and_environmental_sample)
{
	struct sensors_environment sample = {.pressure_pa = 7};
	static int16_t pcm[CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK];
	size_t count;

	zassert_equal(sensors_audio_start(), -ENODEV);
	zassert_equal(sensors_environment_read(NULL), -EINVAL);
	zassert_equal(sensors_environment_read(&sample), -ENODEV);
	zassert_equal(sensors_state_get(), SENSORS_PENDING);
	configure_result = -EIO;
	zassert_equal(sensors_init(), -EIO);
	zassert_equal(sensors_state_get(), SENSORS_FAILED);
	configure_result = 0;
	zassert_ok(sensors_init());
	zassert_equal(sensors_state_get(), SENSORS_READY);
	zassert_ok(sensors_environment_read(&sample));
	zassert_equal(sample.temperature_milli_c, -2345);
	zassert_equal(sample.pressure_pa, 101325);
	zassert_equal(sample.humidity_milli_pct, 45125);
	zassert_equal(sample.gas_resistance_ohms, 12345);

	fetch_failures = 2;
	fetch_calls = 0;
	zassert_ok(sensors_environment_read(&sample));
	zassert_equal(fetch_calls, 3);
	fetch_result = -EIO;
	fetch_calls = 0;
	zassert_equal(sensors_environment_read(&sample), -EIO);
	zassert_equal(fetch_calls, 3);
	zassert_equal(sample.pressure_pa, 101325);
	fetch_result = 0;
	failed_channel = SENSOR_CHAN_GAS_RES;
	zassert_equal(sensors_environment_read(&sample), -EIO);
	failed_channel = SENSOR_CHAN_ALL;
	pressure = (struct sensor_value){.val1 = 0, .val2 = -1};
	zassert_equal(sensors_environment_read(&sample), -ERANGE);
	zassert_equal(sample.pressure_pa, 101325);

	read_result = -EIO;
	zassert_equal(sensors_audio_start(), -EIO);
	zassert_equal(drop_calls, 1);
	read_result = 0;
	zassert_ok(sensors_audio_start());
	zassert_equal(read_calls, 3);
	zassert_equal(sensors_audio_start(), -EALREADY);
	zassert_ok(sensors_audio_read(pcm, ARRAY_SIZE(pcm), &count));
	zassert_equal(count, ARRAY_SIZE(pcm));
	zassert_equal(pcm[0], 0x1234);
	zassert_equal(pcm[1], INT16_MIN);
	short_block = true;
	zassert_equal(sensors_audio_read(pcm, ARRAY_SIZE(pcm), &count), -EMSGSIZE);
	zassert_equal(count, 0);
	short_block = false;
	zassert_equal(sensors_audio_read(pcm, 1, &count), -EINVAL);
	zassert_equal(count, 0);
	zassert_ok(sensors_audio_stop());
	zassert_equal(sensors_audio_read(pcm, ARRAY_SIZE(pcm), &count), -EPIPE);
	zassert_ok(sensors_audio_start());
	drop_result = -EIO;
	zassert_equal(sensors_audio_stop(), -EIO);
	zassert_equal(sensors_audio_start(), -EIO);
}

ZTEST_SUITE(sensors, NULL, NULL, NULL, NULL, NULL);
