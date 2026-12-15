#include "acquisition.h"

#include "sensors.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(easnfw_acquisition, LOG_LEVEL_INF);

/** Maximum random filename attempts before reporting a collision failure. */
#define ACQUISITION_ID_ATTEMPTS 16U

K_MUTEX_DEFINE(acquisition_mutex);
static atomic_t stop_requested;
static struct k_spinlock pause_lock;
static bool paused;
static bool capturing;
static int16_t audio_block[CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK];

void acquisition_stop(void)
{
	atomic_set(&stop_requested, 1);
}

bool acquisition_is_stopped(void)
{
	return atomic_get(&stop_requested) != 0;
}

void acquisition_pause(void)
{
	k_spinlock_key_t key = k_spin_lock(&pause_lock);

	paused = true;
	k_spin_unlock(&pause_lock, key);
}

void acquisition_resume(void)
{
	k_spinlock_key_t key = k_spin_lock(&pause_lock);

	paused = false;
	k_spin_unlock(&pause_lock, key);
}

bool acquisition_is_paused(void)
{
	k_spinlock_key_t key = k_spin_lock(&pause_lock);
	bool result = paused;

	k_spin_unlock(&pause_lock, key);
	return result;
}

bool acquisition_is_quiescent(void)
{
	k_spinlock_key_t key = k_spin_lock(&pause_lock);
	bool result = paused && !capturing;

	k_spin_unlock(&pause_lock, key);
	return result;
}

int acquisition_capture(enum record_store_area area, uint64_t utc_ms,
			uint32_t duration_seconds, struct record_metadata *metadata)
{
	struct record_metadata record = {
		.sample_rate_hz = CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ,
		.utc_ms = utc_ms,
	};
	struct record_writer writer;
	uint64_t total_bytes = (uint64_t)duration_seconds * CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ *
			       sizeof(int16_t);
	uint32_t remaining;
	bool writer_open = false;
	bool audio_running = false;
	k_spinlock_key_t key;
	int err;
	int cleanup_err;

	if (metadata == NULL || duration_seconds == 0 ||
	    total_bytes > UINT32_MAX - RECORD_STORE_HEADER_SIZE - RECORD_STORE_FOOTER_SIZE) {
		return -EINVAL;
	}
	if (k_mutex_lock(&acquisition_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	if (atomic_get(&stop_requested)) {
		err = -ECANCELED;
		goto out;
	}
	key = k_spin_lock(&pause_lock);
	if (paused) {
		k_spin_unlock(&pause_lock, key);
		err = -EAGAIN;
		goto out;
	}
	capturing = true;
	k_spin_unlock(&pause_lock, key);
	err = sensors_environment_read(&record.environment);
	if (err != 0) {
		goto out;
	}
	record.audio_bytes = (uint32_t)total_bytes;
	for (unsigned int attempt = 0; attempt < ACQUISITION_ID_ATTEMPTS; ++attempt) {
		if (atomic_get(&stop_requested)) {
			err = -ECANCELED;
			goto out;
		}
		err = sys_csrand_get(&record.id, sizeof(record.id));
		if (err != 0) {
			goto out;
		}
		err = record_store_begin(&writer, area, &record);
		if (err != -EEXIST) {
			break;
		}
	}
	if (err != 0) {
		goto out;
	}
	writer_open = true;
	if (atomic_get(&stop_requested)) {
		err = -ECANCELED;
		goto cleanup;
	}
	err = sensors_audio_start();
	if (err != 0) {
		goto cleanup;
	}
	audio_running = true;
	remaining = record.audio_bytes;
	while (remaining > 0) {
		size_t count;
		size_t used;
		uint8_t *bytes = (uint8_t *)audio_block;

		if (atomic_get(&stop_requested)) {
			err = -ECANCELED;
			goto cleanup;
		}
		err = sensors_audio_read(audio_block, ARRAY_SIZE(audio_block), &count);
		if (err != 0) {
			goto cleanup;
		}
		if (count != ARRAY_SIZE(audio_block)) {
			err = -EMSGSIZE;
			goto cleanup;
		}
		if (atomic_get(&stop_requested)) {
			err = -ECANCELED;
			goto cleanup;
		}
		used = MIN(count, remaining / sizeof(int16_t));
		for (size_t i = 0; i < used; ++i) {
			sys_put_le16((uint16_t)audio_block[i], bytes + i * sizeof(int16_t));
		}
		err = record_store_append(&writer, bytes, used * sizeof(int16_t));
		if (err != 0) {
			goto cleanup;
		}
		remaining -= (uint32_t)(used * sizeof(int16_t));
	}
cleanup:
	if (audio_running) {
		cleanup_err = sensors_audio_stop();
		if (cleanup_err != 0) {
			LOG_ERR("Failed to stop microphone: %d", cleanup_err);
			if (err == 0) {
				err = cleanup_err;
			}
		}
	}
	if (err == 0 && atomic_get(&stop_requested)) {
		err = -ECANCELED;
	}
	if (writer_open && err == 0) {
		err = record_store_finish(&writer);
		if (err == 0) {
			*metadata = writer.metadata;
			writer_open = false;
		}
	}
	if (writer_open) {
		cleanup_err = record_store_abort(&writer);
		if (cleanup_err != 0 && cleanup_err != -EINVAL) {
			LOG_ERR("Failed to close incomplete record: %d", cleanup_err);
		}
	}
out:
	key = k_spin_lock(&pause_lock);
	capturing = false;
	k_spin_unlock(&pause_lock, key);
	k_mutex_unlock(&acquisition_mutex);
	return err;
}
