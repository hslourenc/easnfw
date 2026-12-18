/**
 * @file periodic_acquisition.c
 * @brief Capture periodic sensor records on EASNFW-SENSOR.
 */
#include "periodic_acquisition.h"

#include "acquisition.h"
#include "error_handling/error_handling.h"
#include "ifl/ifl.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(easnfw_periodic_acquisition, LOG_LEVEL_INF);

/** Stack size for periodic capture, in bytes. */
#define PERIODIC_ACQUISITION_STACK_SIZE 4096
/** Priority of the periodic acquisition thread. */
#define PERIODIC_ACQUISITION_PRIORITY 5

static atomic_t started;
static struct ifl_tx_result utc_result;
K_MUTEX_DEFINE(periodic_mutex);
#if !defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
K_THREAD_STACK_DEFINE(periodic_stack, PERIODIC_ACQUISITION_STACK_SIZE);
static struct k_thread periodic_thread;
#endif

/** @brief Capture one track and distinguish missing UTC from capture failure. */
static int capture_once(enum record_store_area area, struct record_metadata *metadata,
			bool *waiting_for_utc)
{
	struct cloud_connectivity_status status;
	int err;

	*waiting_for_utc = false;
	if (metadata == NULL) {
		return -EINVAL;
	}
	if (acquisition_is_stopped()) {
		return -ECANCELED;
	}
	if (k_mutex_lock(&periodic_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	err = ifl_cloud_status_get(&status, &utc_result);
	if (err != 0) {
		LOG_WRN("Failed to query EASNFW-CLOUD UTC: %d", err);
		*waiting_for_utc = true;
		err = -EAGAIN;
	} else if (!status.utc_valid || status.utc_ms <= 0) {
		*waiting_for_utc = true;
		err = -EAGAIN;
	} else {
		err = acquisition_capture_with_source(area, (uint64_t)status.utc_ms, status.utc_source,
						      CONFIG_EASNFW_TRACK_LEN_SECONDS, metadata);
	}
	k_mutex_unlock(&periodic_mutex);
	return err;
}

int periodic_acquisition_once(enum record_store_area area, struct record_metadata *metadata)
{
	bool waiting_for_utc;

	return capture_once(area, metadata, &waiting_for_utc);
}

#if !defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
/** @brief Capture tracks periodically without blocking IFL or startup. */
static void periodic_entry(void *arg1, void *arg2, void *arg3)
{
	int err;
	bool waiting_for_utc;
	struct record_metadata metadata;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		err = capture_once(RECORD_STORE_PRODUCT, &metadata, &waiting_for_utc);
		if (err == -ECANCELED && acquisition_is_stopped()) {
			return;
		}
		if (err != 0) {
			if (err == -EAGAIN && acquisition_is_paused()) {
				k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
				continue;
			} else if (waiting_for_utc) {
				LOG_WRN("Waiting for EASNFW-CLOUD UTC");
			} else {
				enum easnfw_error error =
					(err == -EBUSY || err == -EAGAIN) ? ERR_ACQUISITION_BUSY :
					(err == -ENOSPC || err == -EINVAL || err == -EFBIG) ?
						ERR_ACQUISITION_BLOCKED : ERR_ACQUISITION_FAILED;

				LOG_ERR("Periodic acquisition failed: %d", err);
				if (error_handling_report(error) != 0) {
					LOG_ERR("Failed to report periodic acquisition error");
					if (error != ERR_ACQUISITION_BUSY) {
						acquisition_stop();
					}
				}
			}
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		} else {
			k_sleep(K_SECONDS(CONFIG_EASNFW_INTER_TRACK_INTERVAL_SECONDS));
		}
	}
}
#endif

int periodic_acquisition_start(void)
{
	if (!atomic_cas(&started, 0, 1)) {
		return -EALREADY;
	}
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
	LOG_WRN("Automatic product acquisition disabled in verification images");
#else
	if (k_thread_create(&periodic_thread, periodic_stack, K_THREAD_STACK_SIZEOF(periodic_stack),
			    periodic_entry, NULL, NULL, NULL, PERIODIC_ACQUISITION_PRIORITY, 0,
			    K_NO_WAIT) == NULL) {
		atomic_set(&started, 0);
		return -ENOMEM;
	}
	resource_monitor_name_thread(&periodic_thread, "periodic_acquisition");
#endif
	return 0;
}
