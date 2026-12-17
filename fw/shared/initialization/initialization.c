/**
 * @file initialization.c
 * @brief Initialize shared EASNFW firmware services.
 */
#include "initialization.h"

#include "error_handling/error_handling.h"
#include "fw_upgrade/fw_upgrade.h"
#include "nvs/nvs_store.h"

#ifdef CONFIG_EASNFW_TRIAL_WATCHDOG_APPLICATION
#include "trial_watchdog/application.h"
#endif

#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
#include "fw_upgrade/trial.h"
#endif

#include <app_version.h>
#include <errno.h>
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_initialization, LOG_LEVEL_INF);

K_MUTEX_DEFINE(peer_info_mutex);
static struct init_peer_info peer_info;
static struct init_peer_handshake handshake;
static struct ifl_tx_result handshake_tx_result;
static uint8_t handshake_payload[IFL_FW_INFO_MAX_SIZE];

/** @brief Report init error. */
static void report_init_error(enum easnfw_error error)
{
	if (error_handling_report(error) != 0) {
		LOG_ERR("Failed to report initialization error %d", (int)error);
	}
}

int init_run(enum init_component component)
{
	const struct device *ifl_device = NULL;
	int err;
	int nvs_err;

	switch (component) {
	case INIT_COMPONENT_SENSOR:
		LOG_INF("EASNFW-CLI:EVT:BEGIN EVTNAME=EASNFW-SENSOR_Reset EASNFW-CLI:EVT:END");
		break;
	case INIT_COMPONENT_CLOUD:
		LOG_INF("EASNFW-CLI:EVT:BEGIN EVTNAME=EASNFW-CLOUD_Reset EASNFW-CLI:EVT:END");
		break;
	default:
		return -EINVAL;
	}
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
	if (component == INIT_COMPONENT_SENSOR) {
		uint32_t reset_cause;

		err = hwinfo_get_reset_cause(&reset_cause);
		if (err == 0) {
			LOG_INF("RESET_CAUSE flags=0x%08x", (unsigned int)reset_cause);
		} else {
			LOG_WRN("Cannot read reset cause: %d", err);
		}
	}
#endif
	nvs_err = nvs_store_init();
	if (nvs_err != 0) {
		LOG_ERR("Failed to initialize NVS: %d", nvs_err);
	}
	err = error_handling_init();
	if (err != 0) {
		LOG_ERR("Failed to initialize error handling: %d", err);
		return err;
	}
	if (nvs_err != 0) {
		report_init_error(ERR_NVS_INIT_FAILED);
	}

#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
	if (nvs_err == 0) {
		struct fw_image_version running;

		err = fw_upgrade_image_version(false, &running);
		if (err == 0) {
			err = fw_trial_observe(&running, fw_upgrade_is_confirmed());
		}
		if (err != 0) {
			LOG_ERR("Failed to observe update trial: %d", err);
		}
	}
#endif

#if DT_NODE_HAS_STATUS(DT_ALIAS(ifl_uart), okay)
	ifl_device = DEVICE_DT_GET(DT_ALIAS(ifl_uart));
#endif
	err = ifl_init(ifl_device);
	if (err != 0) {
		LOG_ERR("Failed to initialize IFL: %d", err);
		report_init_error(ERR_IFL_INIT_FAILED);
	} else if (init_peer_handshake() != 0) {
		LOG_ERR("Peer firmware handshake failed");
	}

	if (nvs_err != 0) {
		return nvs_err;
	}
	return err;
}

int init_confirm_image(void)
{
	enum easnfw_error fatal;
	int err = error_handling_fatal_get(&fatal);
#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
	struct fw_image_version running;
#endif

	if (err == 0) {
		LOG_ERR("Cannot confirm image after fatal error %d", (int)fatal);
		return -ECANCELED;
	}
	if (err != -ENOENT) {
		LOG_ERR("Cannot check fatal error state: %d", err);
		return err;
	}
#ifdef CONFIG_EASNFW_TRIAL_WATCHDOG_APPLICATION
	err = trial_watchdog_check();
	if (err != 0) {
		LOG_ERR("Cannot confirm image with incompatible trial watchdog: %d", err);
		return err;
	}
#endif
#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
	err = fw_upgrade_image_version(false, &running);
	if (err == 0) {
		err = fw_trial_observe(&running, false);
	}
	if (err != 0) {
		LOG_ERR("Cannot validate update trial before confirmation: %d", err);
		return err;
	}
#endif
	err = fw_upgrade_confirm();
	if (err != 0) {
		LOG_ERR("Failed to confirm running image: %d", err);
	}
#if defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER) || \
	defined(CONFIG_EASNFW_AUTOMATIC_UPDATE_COORDINATOR)
	if (err == 0) {
		err = fw_trial_confirmed(&running);
		if (err != 0) {
			LOG_ERR("Failed to record update trial result: %d", err);
		}
	}
#endif
	return err;
}

int init_get_fw_info(struct init_fw_info *info)
{
	uint32_t reset_cause;
	int err;

	if (info == NULL) {
		return -EINVAL;
	}

	err = hwinfo_get_reset_cause(&reset_cause);
	if (err != 0) {
		return err;
	}

	info->version = APP_VERSION_STRING;
	info->reset_cause = reset_cause;
	return 0;
}

int init_peer_handshake_get(struct init_peer_handshake *result)
{
	if (result == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	*result = handshake;
	k_mutex_unlock(&peer_info_mutex);
	return 0;
}

int init_peer_handshake(void)
{
	struct init_fw_info local;
	struct ifl_fw_info wire_info;
	struct ifl_tx_params params;
	enum ifl_tx_request_status tx_status;
	size_t payload_len;
	int err;

	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	memset(&handshake, 0, sizeof(handshake));
	k_mutex_unlock(&peer_info_mutex);
	err = init_get_fw_info(&local);
	if (err != 0) {
		goto failed;
	}
	wire_info.version = (const uint8_t *)local.version;
	wire_info.version_len = strlen(local.version);
	wire_info.reset_cause = local.reset_cause;
	err = ifl_fw_info_encode(&wire_info, handshake_payload, sizeof(handshake_payload),
				 &payload_len);
	if (err != 0) {
		goto failed;
	}
	params = (struct ifl_tx_params) {
		.command = IFL_CMD_FW_INFO,
		.payload = handshake_payload,
		.payload_len = payload_len,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	tx_status = ifl_transmit_sync(&params, &handshake_tx_result);
	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	handshake.request_made = true;
	handshake.tx_status = tx_status;
	if (tx_status == IFL_TX_REQ_STATUS_SUCCESS) {
		handshake.ack_timed_out = handshake_tx_result.ack_timed_out;
		handshake.cmd_acked = handshake_tx_result.cmd_acked;
		handshake.cmd_accepted = handshake_tx_result.cmd_accepted;
		handshake.response_timed_out = handshake_tx_result.response_timed_out;
	}
	k_mutex_unlock(&peer_info_mutex);
	if (tx_status != IFL_TX_REQ_STATUS_SUCCESS || !handshake_tx_result.cmd_acked ||
	    !handshake_tx_result.cmd_accepted || handshake_tx_result.response_timed_out) {
		err = -EIO;
		goto failed;
	}
	err = ifl_fw_info_decode(handshake_tx_result.response, handshake_tx_result.response_len,
				 &wire_info);
	if (err == 0) {
		err = init_peer_info_update(&wire_info, handshake_tx_result.response_order);
	}
	if (err != 0) {
		goto failed;
	}
	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	handshake.status = PEER_HANDSHAKE_STATUS_SUCCESS;
	k_mutex_unlock(&peer_info_mutex);
	return 0;

failed:
	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	handshake.status = PEER_HANDSHAKE_STATUS_FAILED;
	k_mutex_unlock(&peer_info_mutex);
	report_init_error(ERR_PEER_HANDSHAKE_FAILED);
	return err;
}

void init_peer_info_reset(void)
{
	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	memset(&peer_info, 0, sizeof(peer_info));
	k_mutex_unlock(&peer_info_mutex);
}

int init_peer_info_update(const struct ifl_fw_info *info, uint64_t receive_order)
{
	if (info == NULL || info->version == NULL || info->version_len == 0 ||
	    info->version_len > sizeof(peer_info.version)) {
		return -EINVAL;
	}

	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	if (!peer_info.valid || receive_order > peer_info.receive_order) {
		memcpy(peer_info.version, info->version, info->version_len);
		peer_info.version_len = info->version_len;
		peer_info.reset_cause = info->reset_cause;
		peer_info.receive_order = receive_order;
		peer_info.valid = true;
	}
	k_mutex_unlock(&peer_info_mutex);
	return 0;
}

int init_peer_info_get(struct init_peer_info *info)
{
	if (info == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&peer_info_mutex, K_FOREVER);
	*info = peer_info;
	k_mutex_unlock(&peer_info_mutex);
	return 0;
}

int init_handle_fw_info(const struct ifl_fw_info *peer, uint64_t receive_order,
			uint8_t *response, size_t capacity, size_t *response_len)
{
	struct init_fw_info local;
	struct ifl_fw_info local_payload;
	int err;

	if (response_len == NULL) {
		return -EINVAL;
	}
	*response_len = 0;
	if (response == NULL) {
		return -EINVAL;
	}
	err = init_peer_info_update(peer, receive_order);
	if (err != 0) {
		return err;
	}
	err = init_get_fw_info(&local);
	if (err != 0) {
		return err;
	}
	local_payload.version = (const uint8_t *)local.version;
	local_payload.version_len = strlen(local.version);
	local_payload.reset_cause = local.reset_cause;
	return ifl_fw_info_encode(&local_payload, response, capacity, response_len);
}
