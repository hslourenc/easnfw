/**
 * @file reset_store.c
 * @brief Persist reset history in non-volatile storage.
 */
#include "reset_store.h"

#include "nvs/nvs_store.h"

#include <errno.h>
#include <zephyr/kernel.h>

K_MUTEX_DEFINE(reset_store_mutex);

/** @brief Read reset history from non-volatile storage. */
static int read_history(enum nvs_store_entry id, struct reset_history *history)
{
	uint8_t encoded[RESET_HISTORY_ENCODED_SIZE];
	int err;

	if (history == NULL) {
		return -EINVAL;
	}
	err = nvs_store_read(id, encoded, sizeof(encoded));
	if (err != 0) {
		return err;
	}
	return reset_history_decode(encoded, sizeof(encoded), history);
}

int reset_store_read(struct reset_history *history)
{
	return read_history(NVS_STORE_RESET_HISTORY, history);
}

/** @brief Prepare reset history for persistence. */
static int prepare_history(enum nvs_store_entry id, uint64_t uptime_ms,
			   uint64_t min_interval_ms, uint32_t error, bool *allowed)
{
	struct reset_history history = {0};
	uint8_t encoded[RESET_HISTORY_ENCODED_SIZE];
	bool permitted;
	int err;

	if (allowed == NULL) {
		return -EINVAL;
	}
	*allowed = false;
	k_mutex_lock(&reset_store_mutex, K_FOREVER);
	err = read_history(id, &history);
	if (err != 0 && err != -ENOENT) {
		goto out;
	}
	err = reset_history_prepare(&history, uptime_ms, min_interval_ms, error, &permitted);
	if (err != 0 || !permitted) {
		goto out;
	}
	err = reset_history_encode(&history, encoded);
	if (err != 0) {
		goto out;
	}
	err = nvs_store_write(id, encoded, sizeof(encoded));
	if (err == 0) {
		*allowed = true;
	}
out:
	k_mutex_unlock(&reset_store_mutex);
	return err;
}

int reset_store_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
			uint32_t error, bool *allowed)
{
	return prepare_history(NVS_STORE_RESET_HISTORY, uptime_ms, min_interval_ms, error, allowed);
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
int reset_store_verification_read(struct reset_history *history)
{
	return read_history(NVS_STORE_VERIFICATION_RESET_HISTORY, history);
}

int reset_store_verification_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
				     uint32_t error, bool *allowed)
{
	return prepare_history(NVS_STORE_VERIFICATION_RESET_HISTORY, uptime_ms,
			       min_interval_ms, error, allowed);
}
#endif
