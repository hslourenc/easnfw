/**
 * @file cloud_readiness.c
 * @brief Track readiness for EASNFW-SENSOR cloud operations.
 */
#include "cloud_readiness.h"

#include "ifl/ifl.h"
#include "sensor_power_on.h"
#include "record_delivery.h"
#include "periodic_acquisition.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(easnfw_cloud_readiness, LOG_LEVEL_INF);

/** Stack size for the initial EASNFW-CLOUD readiness polling thread. */
#define CLOUD_READINESS_STACK_SIZE 4096
/** Priority of the initial EASNFW-CLOUD readiness polling thread. */
#define CLOUD_READINESS_PRIORITY 5

K_THREAD_STACK_DEFINE(cloud_readiness_stack, CLOUD_READINESS_STACK_SIZE);
static struct k_thread cloud_readiness_thread;
static struct ifl_tx_result tx_result;
static atomic_t started;
static atomic_t reached;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
static atomic_t verification_failure_seen;

bool cloud_readiness_verification_failure_seen(void)
{
	return atomic_get(&verification_failure_seen) != 0;
}
#endif

/** @brief Wait without blocking the main or IFL command service threads. */
static void cloud_readiness_entry(void *arg1, void *arg2, void *arg3)
{
	struct cloud_connectivity_status status;
	int err;
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
	int last_reported_state = -1;
	bool last_reported_utc = false;
#endif

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	for (;;) {
		err = ifl_cloud_status_get(&status, &tx_result);
		if (err != 0) {
			LOG_WRN("EASNFW-CLOUD status request failed: %d", err);
		} else {
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
			if ((int)status.state != last_reported_state ||
			    status.utc_valid != last_reported_utc) {
				LOG_INF("CLOUD_STATUS state=%d utc_valid=%d", status.state,
					status.utc_valid);
				last_reported_state = status.state;
				last_reported_utc = status.utc_valid;
			}
#endif
			if (status.state == CLOUD_CONNECTIVITY_REGISTERED &&
			   status.utc_valid && status.utc_ms > 0) {
				atomic_set(&reached, 1);
				break;
			}
		}
		k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
	}
	do {
		err = sensor_power_on_queue();
		if (err != 0) {
			LOG_ERR("Failed to queue power-on payload: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		}
	} while (err != 0);
	do {
		err = record_delivery_start();
		if (err != 0) {
			LOG_ERR("Failed to schedule pending records: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		}
	} while (err != 0);
	do {
		err = periodic_acquisition_start();
		if (err != 0) {
			LOG_ERR("Failed to start periodic acquisition: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		}
	} while (err != 0);
	do {
		err = sensor_power_on_poll();
		if (err != 0) {
			LOG_WRN("Power-on delivery pending: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		}
	} while (err != 0);
	LOG_INF("Power-on payload acknowledged by simulated backend; no cloud copy exists");
}

int cloud_readiness_start(void)
{
	k_tid_t tid;

#ifdef CONFIG_EASNFW_VERIF_FAIL_READINESS_START
	atomic_set(&verification_failure_seen, 1);
	return -EIO;
#endif
	if (!atomic_cas(&started, 0, 1)) {
		return -EALREADY;
	}
	tid = k_thread_create(&cloud_readiness_thread, cloud_readiness_stack,
			      K_THREAD_STACK_SIZEOF(cloud_readiness_stack),
			      cloud_readiness_entry, NULL, NULL, NULL,
			      CLOUD_READINESS_PRIORITY, 0, K_NO_WAIT);
	if (tid == NULL) {
		atomic_set(&started, 0);
		return -ENOMEM;
	}
	resource_monitor_name_thread(tid, "cloud_readiness");
	return 0;
}

enum cloud_readiness_state cloud_readiness_get(void)
{
	if (atomic_get(&reached)) {
		return CLOUD_READINESS_REACHED;
	}
	return atomic_get(&started) ? CLOUD_READINESS_WAITING : CLOUD_READINESS_NOT_STARTED;
}
