/**
 * @file connectivity.c
 * @brief EASNFW-CLOUD connectivity and UTC status management.
 */
#include "connectivity.h"
#include "power_on.h"
#include "initialization/initialization.h"
#include "error_handling/error_handling.h"
#include "resource_monitor/resource_monitor.h"

#include <date_time.h>
#include <errno.h>
#include <modem/lte_lc.h>
#include <modem/nrf_modem_lib.h>
#include <nrf_errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(easnfw_connectivity, LOG_LEVEL_INF);

K_THREAD_STACK_DEFINE(connectivity_stack, CONFIG_EASNFW_CONNECTIVITY_STACK_SIZE);
static struct k_thread connectivity_thread;
static atomic_t started;
static atomic_t state = ATOMIC_INIT(CLOUD_CONNECTIVITY_NOT_STARTED);
static atomic_t last_error;
static atomic_t utc_source = ATOMIC_INIT(IFL_UTC_SOURCE_UNKNOWN);
static struct k_spinlock registration_lock;
static uint32_t registration_revision;
static bool confirm_after_setup;

/** @brief Track the latest successful date-time synchronization event. */
static void on_date_time(const struct date_time_evt *event)
{
	switch (event->type) {
	case DATE_TIME_OBTAINED_MODEM:
		atomic_set(&utc_source, IFL_UTC_SOURCE_MODEM);
		break;
	case DATE_TIME_OBTAINED_NTP:
		atomic_set(&utc_source, IFL_UTC_SOURCE_NTP);
		break;
	case DATE_TIME_OBTAINED_EXT:
		atomic_set(&utc_source, IFL_UTC_SOURCE_EXTERNAL);
		break;
	case DATE_TIME_NOT_OBTAINED:
		if (!date_time_is_valid()) {
			atomic_set(&utc_source, IFL_UTC_SOURCE_UNKNOWN);
		}
		break;
	default:
		LOG_WRN("Unknown date-time event: %d", event->type);
		break;
	}
}

/** @brief Map modem registration values to the wire-visible state. */
static enum cloud_connectivity_state registration_state(enum lte_lc_nw_reg_status status)
{
	switch (status) {
	case LTE_LC_NW_REG_REGISTERED_HOME:
	case LTE_LC_NW_REG_REGISTERED_ROAMING:
		return CLOUD_CONNECTIVITY_REGISTERED;
	case LTE_LC_NW_REG_SEARCHING:
		return CLOUD_CONNECTIVITY_SEARCHING;
	case LTE_LC_NW_REG_REGISTRATION_DENIED:
		return CLOUD_CONNECTIVITY_DENIED;
	default:
		return CLOUD_CONNECTIVITY_DISCONNECTED;
	}
}

/** @brief Keep the registration event handler short and independent of IFL. */
static void on_lte_event(const struct lte_lc_evt *event)
{
	k_spinlock_key_t key;

	if (event->type != LTE_LC_EVT_NW_REG_STATUS) {
		return;
	}
	key = k_spin_lock(&registration_lock);
	atomic_set(&state, registration_state(event->nw_reg_status));
	++registration_revision;
	k_spin_unlock(&registration_lock, key);
}

/** @brief Refresh status without replacing a newer registration event. */
static void refresh_registration(void)
{
	enum lte_lc_nw_reg_status status;
	k_spinlock_key_t key;
	uint32_t revision;
	int err;

	key = k_spin_lock(&registration_lock);
	revision = registration_revision;
	k_spin_unlock(&registration_lock, key);
	err = lte_lc_nw_reg_status_get(&status);
	if (err != 0) {
		LOG_ERR("Failed to query LTE registration: %d", err);
		return;
	}
	key = k_spin_lock(&registration_lock);
	if (revision == registration_revision) {
		atomic_set(&state, registration_state(status));
	}
	k_spin_unlock(&registration_lock, key);
}

/** @brief Run modem setup and periodic UTC acquisition outside IFL workers. */
static void connectivity_entry(void *arg1, void *arg2, void *arg3)
{
	int err;
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
	int last_reported_state = -1;
	int last_reported_source = -1;
	bool last_reported_utc = false;
#endif

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);

	atomic_set(&state, CLOUD_CONNECTIVITY_STARTING);
	for (;;) {
		err = IS_ENABLED(CONFIG_EASNFW_VERIF_FAIL_MODEM_INIT) ?
			-NRF_EIO : nrf_modem_lib_init();
		if (err == 0) {
			break;
		}
		atomic_set(&last_error, err);
		atomic_set(&state, CLOUD_CONNECTIVITY_MODEM_ERROR);
		if (err != -NRF_ETIMEDOUT && err != -NRF_EAGAIN) {
			LOG_ERR("Terminal modem initialization failure: %d", err);
			err = error_handling_report(ERR_MODEM_INIT_FAILED);
			if (err != 0) {
				LOG_ERR("Failed to report modem initialization fatal: %d", err);
			}
			return;
		}
		LOG_WRN("Modem initialization failed: %d; retry in %d s",
			err, CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS);
		k_sleep(K_SECONDS(CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
	}
	do {
		err = cloud_power_on_queue();
		if (err != 0) {
			LOG_ERR("Failed to queue power-on payload: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
		}
	} while (err != 0);
	do {
		err = lte_lc_connect_async(on_lte_event);
		if (err != 0) {
			atomic_set(&last_error, err);
			atomic_set(&state, CLOUD_CONNECTIVITY_MODEM_ERROR);
			LOG_ERR("LTE connection setup failed: %d", err);
			k_sleep(K_SECONDS(CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
		}
	} while (err != 0);
	if (confirm_after_setup) {
		err = init_confirm_image();
		if (err != 0) {
			LOG_ERR("EASNFW-CLOUD image remains unconfirmed: %d", err);
		}
	}
	atomic_set(&last_error, 0);
	/* A registration event may already have arrived during connection setup. */
	atomic_cas(&state, CLOUD_CONNECTIVITY_STARTING, CLOUD_CONNECTIVITY_SEARCHING);
	atomic_cas(&state, CLOUD_CONNECTIVITY_MODEM_ERROR, CLOUD_CONNECTIVITY_SEARCHING);

	for (;;) {
		refresh_registration();
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
		int current_state = atomic_get(&state);
		int current_source = atomic_get(&utc_source);
		bool current_utc = date_time_is_valid();

		if (current_state != last_reported_state || current_source != last_reported_source ||
		    current_utc != last_reported_utc) {
			LOG_INF("CONNECTIVITY state=%d utc_valid=%d utc_source=%d",
				current_state, current_utc, current_source);
			last_reported_state = current_state;
			last_reported_source = current_source;
			last_reported_utc = current_utc;
		}
#endif
		if (atomic_get(&state) == CLOUD_CONNECTIVITY_REGISTERED &&
		    cloud_power_on_get() == CLOUD_POWER_ON_PENDING) {
			err = cloud_power_on_poll();
			if (err == 0) {
				LOG_INF("Power-on payload simulated; no cloud copy exists");
			} else {
				LOG_WRN("Simulated power-on delivery pending: %d", err);
			}
		}
		if (atomic_get(&state) == CLOUD_CONNECTIVITY_REGISTERED &&
		    !date_time_is_valid()) {
			err = date_time_update_async(NULL);
			if (err != 0) {
				LOG_ERR("UTC update request failed: %d", err);
			}
		}
		k_sleep(K_SECONDS(CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
	}
}

int cloud_connectivity_start(bool confirm_image)
{
	if (!atomic_cas(&started, 0, 1)) {
		return -EALREADY;
	}
	confirm_after_setup = confirm_image;
	date_time_register_handler(on_date_time);
	k_thread_create(&connectivity_thread, connectivity_stack,
			K_THREAD_STACK_SIZEOF(connectivity_stack), connectivity_entry,
			NULL, NULL, NULL, CONFIG_EASNFW_CONNECTIVITY_PRIORITY, 0, K_NO_WAIT);
	resource_monitor_name_thread(&connectivity_thread, "connectivity");
	return 0;
}

int cloud_connectivity_get(struct cloud_connectivity_status *status)
{
	int err;

	if (status == NULL) {
		return -EINVAL;
	}
	status->state = (enum cloud_connectivity_state)atomic_get(&state);
	status->error = atomic_get(&last_error);
	status->utc_ms = 0;
	status->utc_valid = false;
	status->utc_source = IFL_UTC_SOURCE_UNKNOWN;
	if (date_time_is_valid()) {
		err = date_time_now(&status->utc_ms);
		if (err != 0) {
			LOG_ERR("Failed to read UTC: %d", err);
			return err;
		}
		status->utc_valid = true;
		status->utc_source = (enum ifl_utc_source)atomic_get(&utc_source);
	}
	return 0;
}
