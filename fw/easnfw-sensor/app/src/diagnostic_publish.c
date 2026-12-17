/**
 * @file diagnostic_publish.c
 * @brief Publish EASNFW-SENSOR diagnostic records to EASNFW-CLOUD.
 */
#include "error_handling/diagnostic_message.h"
#include "error_handling/error_policy.h"
#include "ifl/ifl.h"

#include <errno.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>

LOG_MODULE_REGISTER(easnfw_diagnostic_publish, LOG_LEVEL_INF);

static struct ifl_tx_result diagnostic_result;

int error_handling_publish_diagnostic(const struct error_diagnostic *snapshot, int persist_error)
{
	uint8_t message[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE];
	const struct ifl_tx_params params = {
		.command = IFL_CMD_DIAGNOSTIC_PUBLISH,
		.payload = message,
		.payload_len = sizeof(message),
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	int err;
	enum ifl_tx_request_status status;

	if (snapshot->ifl_status != IFL_INIT_STATUS_SUCCESS) {
		return -ENODEV;
	}
	err = sys_csrand_get(id, sizeof(id));
	if (err != 0) {
		return err;
	}
	err = diagnostic_message_encode(snapshot, persist_error, id, message, sizeof(message));
	if (err != 0) {
		return err;
	}
	status = ifl_transmit_sync(&params, &diagnostic_result);
	if (status != IFL_TX_REQ_STATUS_SUCCESS ||
	    !diagnostic_result.cmd_acked || !diagnostic_result.cmd_accepted ||
	    diagnostic_result.response_timed_out || diagnostic_result.response_len != 0) {
		LOG_ERR("Debug request failed: tx=%d ack=%d accepted=%d timeout=%d len=%u",
			status, diagnostic_result.cmd_acked, diagnostic_result.cmd_accepted,
			diagnostic_result.response_timed_out,
			(unsigned int)diagnostic_result.response_len);
		return -EIO;
	}
	return 0;
}
