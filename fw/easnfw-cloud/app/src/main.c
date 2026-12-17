/**
 * @file main.c
 * @brief EASNFW-CLOUD application entry point and peer coordination.
 */
#include "initialization/initialization.h"
#include "error_handling/error_handling.h"
#include "ifl/ifl.h"
#include "connectivity.h"
#include "fatal_peer.h"
#include "debug_payload.h"
#ifdef CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR
#include "update_service.h"
#endif

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_cloud_main, LOG_LEVEL_INF);

static struct ifl_tx_result fatal_stop_result;
K_MUTEX_DEFINE(fatal_stop_mutex);

int cloud_request_peer_stop(void)
{
	const struct ifl_tx_params params = {
		.command = IFL_CMD_STOP_ACQUISITION,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	int err = 0;

	if (ifl_init_status_get() != IFL_INIT_STATUS_SUCCESS) {
		return -ENODEV;
	}
	if (k_mutex_lock(&fatal_stop_mutex, K_MSEC(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT)) != 0) {
		return -EBUSY;
	}
	if (ifl_transmit_sync(&params, &fatal_stop_result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !fatal_stop_result.cmd_acked || !fatal_stop_result.cmd_accepted ||
	    fatal_stop_result.response_timed_out || fatal_stop_result.response_len != 0) {
		err = -EIO;
	}
	k_mutex_unlock(&fatal_stop_mutex);
	return err;
}

void error_handling_notify_peer(void)
{
	int err = cloud_request_peer_stop();

	if (err != 0) {
		LOG_ERR("Failed to stop EASNFW-SENSOR acquisition over IFL: %d", err);
	}
}

/** @brief Start the microphone testbed application. */
int main(void)
{
	int init_err = init_run(INIT_COMPONENT_CLOUD);
	int debug_err = cloud_debug_start();
	int connectivity_err = cloud_connectivity_start(init_err == 0 && debug_err == 0);
#ifdef CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR
	int update_err = cloud_update_service_start();

#endif
#if !defined(CONFIG_EASNFW_MOCK_DELIVERY)
	LOG_WRN("Cloud backend unavailable: delivery and update discovery are disabled");
#elif defined(CONFIG_EASNFW_IMG_TYPE_NATURAL)
	LOG_WRN("Simulated delivery deletes acknowledged records; no cloud copy exists");
#endif
#ifdef CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR
	if (update_err != 0) {
		LOG_ERR("Failed to start update worker: %d", update_err);
	}
#endif

	if (debug_err != 0) {
		LOG_ERR("Failed to start debug payload worker: %d", debug_err);
	}
	if (init_err != 0 || debug_err != 0 || connectivity_err != 0) {
		return init_err != 0 ? init_err : (debug_err != 0 ? debug_err : connectivity_err);
	}
#ifdef CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR
	return update_err;
#else
	return 0;
#endif
}
