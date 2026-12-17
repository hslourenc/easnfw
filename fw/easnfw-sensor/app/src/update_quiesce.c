/**
 * @file update_quiesce.c
 * @brief Quiesce EASNFW-SENSOR operations for firmware updates.
 */
#include "update_quiesce.h"

#include "acquisition.h"
#include "ifl/update_quiesce_protocol.h"
#include "record_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_update_quiesce, LOG_LEVEL_INF);

static void expire_work_handler(struct k_work *work);
static void scan_entry(void *arg1, void *arg2, void *arg3);
static void expire_locked(int64_t now);

K_MUTEX_DEFINE(quiesce_mutex);
K_WORK_DELAYABLE_DEFINE(expire_work, expire_work_handler);
K_SEM_DEFINE(scan_sem, 0, 1);
K_THREAD_DEFINE(update_scan_thread, 4096, scan_entry, NULL, NULL, NULL, 5, 0, 0);
static uint8_t owner[FW_RECEIVER_ID_SIZE];
static int64_t deadline_ms;
static bool active;
static uint64_t generation;
static uint64_t scan_generation;
static bool scan_running;
static bool scan_complete;
static bool records_present;
static int scan_error;

int fw_receiver_reboot_guard(const uint8_t *session_id)
{
	int err;

	if (session_id == NULL) {
		return -EINVAL;
	}
	if (k_mutex_lock(&quiesce_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	expire_locked(k_uptime_get());
	if (!active || memcmp(owner, session_id, sizeof(owner)) != 0) {
		err = -ESTALE;
	} else if (!acquisition_is_quiescent()) {
		err = -EAGAIN;
	} else if (!acquisition_is_stopped() &&
		   (!scan_complete || scan_error != 0 || records_present)) {
		/* The pause prevents new product records after the scan. */
		err = scan_complete && scan_error != 0 ? scan_error : -EAGAIN;
	} else {
		err = record_store_reboot_lock();
	}
	if (err != 0) {
		k_mutex_unlock(&quiesce_mutex);
	}
	return err;
}

/** @brief Release an expired lease while holding the quiesce mutex. */
static void expire_locked(int64_t now)
{
	if (active && now >= deadline_ms) {
		acquisition_resume();
		memset(owner, 0, sizeof(owner));
		active = false;
		scan_running = false;
		scan_complete = false;
	}
}

/** @brief Expire the lease even when no further IFL requests arrive. */
static void expire_work_handler(struct k_work *work)
{
	int err;
	int64_t now;

	ARG_UNUSED(work);
	k_mutex_lock(&quiesce_mutex, K_FOREVER);
	now = k_uptime_get();
	expire_locked(now);
	if (active) {
		err = k_work_reschedule(&expire_work, K_MSEC(deadline_ms - now));
		if (err < 0) {
			LOG_ERR("Failed to reschedule update pause expiry: %d", err);
			acquisition_resume();
			memset(owner, 0, sizeof(owner));
			active = false;
			scan_running = false;
			scan_complete = false;
		}
	}
	k_mutex_unlock(&quiesce_mutex);
}

int update_quiesce_acquire(const uint8_t *session_id, uint32_t lease_ms)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	int64_t now;
	int err;

	if (session_id == NULL || memcmp(session_id, empty, sizeof(empty)) == 0 ||
	    lease_ms < UPDATE_QUIESCE_MIN_LEASE_MS || lease_ms > UPDATE_QUIESCE_MAX_LEASE_MS) {
		return -EINVAL;
	}
	k_mutex_lock(&quiesce_mutex, K_FOREVER);
	now = k_uptime_get();
	expire_locked(now);
	if (active && memcmp(owner, session_id, sizeof(owner)) != 0) {
		err = -EBUSY;
		goto out;
	}
	if (!active) {
		if (generation == UINT64_MAX) {
			err = -EOVERFLOW;
			goto out;
		}
		++generation;
		acquisition_pause();
		memcpy(owner, session_id, sizeof(owner));
		active = true;
	}
	deadline_ms = now + lease_ms;
	err = k_work_reschedule(&expire_work, K_MSEC(lease_ms));
	if (err < 0) {
		acquisition_resume();
		memset(owner, 0, sizeof(owner));
		active = false;
		scan_running = false;
		scan_complete = false;
	} else {
		err = 0;
	}
out:
	k_mutex_unlock(&quiesce_mutex);
	return err;
}

int update_quiesce_get(const uint8_t *session_id, struct update_quiesce_status *status)
{
	int err = 0;

	if (session_id == NULL || status == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&quiesce_mutex, K_FOREVER);
	expire_locked(k_uptime_get());
	if (!active || memcmp(owner, session_id, sizeof(owner)) != 0) {
		err = -ESTALE;
	} else {
		status->quiescent = acquisition_is_quiescent();
		status->fatal_stop = acquisition_is_stopped();
		status->scan_complete = scan_complete;
		status->records_present = scan_complete && records_present;
		status->scan_error = scan_complete ? scan_error : 0;
	}
	k_mutex_unlock(&quiesce_mutex);
	return err;
}

/** @brief Check record names outside the IFL and system workqueue threads. */
static void scan_entry(void *arg1, void *arg2, void *arg3)
{
	uint64_t current_generation;
	bool present;
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		k_sem_take(&scan_sem, K_FOREVER);
		k_mutex_lock(&quiesce_mutex, K_FOREVER);
		expire_locked(k_uptime_get());
		if (!active || !scan_running || generation != scan_generation) {
			k_mutex_unlock(&quiesce_mutex);
			continue;
		}
		current_generation = scan_generation;
		k_mutex_unlock(&quiesce_mutex);
		err = record_store_cleanup_invalid();
		if (err == 0) {
			err = record_store_has_files(RECORD_STORE_PRODUCT, &present);
		}
		k_mutex_lock(&quiesce_mutex, K_FOREVER);
		expire_locked(k_uptime_get());
		if (active && scan_running && scan_generation == current_generation &&
		    generation == current_generation) {
			scan_error = acquisition_is_quiescent() ? err : -EAGAIN;
			records_present = scan_error == 0 && present;
			scan_complete = true;
			scan_running = false;
		}
		k_mutex_unlock(&quiesce_mutex);
	}
}

int update_quiesce_scan(const uint8_t *session_id)
{
	int err = 0;

	if (session_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&quiesce_mutex, K_FOREVER);
	expire_locked(k_uptime_get());
	if (!active || memcmp(owner, session_id, sizeof(owner)) != 0) {
		err = -ESTALE;
	} else if (!acquisition_is_quiescent()) {
		err = -EAGAIN;
	} else if (scan_running) {
		err = -EALREADY;
	} else {
		scan_generation = generation;
		scan_complete = false;
		scan_running = true;
		k_sem_give(&scan_sem);
	}
	k_mutex_unlock(&quiesce_mutex);
	return err;
}

int update_quiesce_release(const uint8_t *session_id)
{
	int err = 0;

	if (session_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&quiesce_mutex, K_FOREVER);
	expire_locked(k_uptime_get());
	if (!active || memcmp(owner, session_id, sizeof(owner)) != 0) {
		err = -ESTALE;
	} else {
		acquisition_resume();
		memset(owner, 0, sizeof(owner));
		active = false;
		scan_running = false;
		scan_complete = false;
		k_work_cancel_delayable(&expire_work);
	}
	k_mutex_unlock(&quiesce_mutex);
	return err;
}

int update_quiesce_handle(const uint8_t *request, size_t length, uint8_t *response)
{
	const size_t header = 1U + FW_RECEIVER_ID_SIZE;
	struct update_quiesce_status status;
	int err;

	if (request == NULL || response == NULL || length == 0) {
		return -EINVAL;
	}
	if (request[0] > IFL_UPDATE_QUIESCE_SCAN) {
		return -ENOTSUP;
	}
	if (length != header + (request[0] == IFL_UPDATE_QUIESCE_ACQUIRE ? 4U : 0U)) {
		return -EINVAL;
	}
	if (request[0] == IFL_UPDATE_QUIESCE_ACQUIRE) {
		err = update_quiesce_acquire(request + 1U, sys_get_le32(request + header));
	} else if (request[0] == IFL_UPDATE_QUIESCE_RELEASE) {
		err = update_quiesce_release(request + 1U);
	} else if (request[0] == IFL_UPDATE_QUIESCE_SCAN) {
		err = update_quiesce_scan(request + 1U);
	} else {
		err = 0;
	}
	if (err == 0 && request[0] != IFL_UPDATE_QUIESCE_RELEASE) {
		err = update_quiesce_get(request + 1U, &status);
	}
	response[0] = request[0];
	sys_put_le32((uint32_t)err, response + 1U);
	response[5] = 0;
	sys_put_le32(0, response + 6U);
	if (err == 0 && request[0] != IFL_UPDATE_QUIESCE_RELEASE) {
		response[5] = (status.quiescent ? IFL_UPDATE_QUIESCE_QUIESCENT : 0U) |
			      (status.fatal_stop ? IFL_UPDATE_QUIESCE_FATAL_STOP : 0U) |
			      (status.scan_complete ? IFL_UPDATE_QUIESCE_SCAN_COMPLETE : 0U) |
			      (status.records_present ? IFL_UPDATE_QUIESCE_RECORDS_PRESENT : 0U);
		sys_put_le32((uint32_t)status.scan_error, response + 6U);
	}
	return 0;
}
