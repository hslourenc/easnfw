/**
 * @file shell.c
 * @brief EASNFW-SENSOR-SHELL verification commands.
 */
#include "acquisition.h"
#include "cloud_readiness.h"
#include "error_handling/diagnostic_store.h"
#include "error_handling/diagnostic_message.h"
#include "error_handling/error_handling.h"
#include "fw_upgrade/fw_upgrade.h"
#include "fw_upgrade/receiver.h"
#include "initialization/initialization.h"
#include "ifl/ifl_uart.h"
#include "ifl/update_quiesce_protocol.h"
#include "mass_storage.h"
#include "periodic_acquisition.h"
#include "sensor_power_on.h"
#include "record_delivery.h"
#include "record_store.h"
#include "sensors.h"
#include "verification/upload.h"
#include "verification/ifl_stress.h"
#include "verification/verification.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(easnfw_verif_shell, LOG_LEVEL_INF);

/** Allow peer-initiated verification requests to exhaust their TX timeouts. */
#define VERIFICATION_FAULT_TIMEOUT_MS \
	(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT + CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT + \
	 CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS * \
		(CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT + CONFIG_IFL_ACK_TIMEOUT + \
		 CONFIG_IFL_UART_TX_MUTEX_TIMEOUT + CONFIG_IFL_UART_TX_TIMEOUT + \
		 CONFIG_IFL_UART_TX_ABORT_TIMEOUT + CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN) + \
	 1000)

static struct ifl_tx_result shell_tx_result;
static char peer_version[IFL_FW_VERSION_MAX_SIZE + 1];
static struct init_peer_info shell_peer_info;
static uint8_t cloud_upload_boot[VERIFICATION_RESET_TOKEN_SIZE];
static uint8_t cloud_upload_previous[VERIFICATION_RESET_TOKEN_SIZE];
static uint8_t cloud_upload_session[VERIFICATION_RESET_TOKEN_SIZE];
static bool cloud_upload_active;
static int16_t verification_audio[CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK];
static uint8_t debug_test_id[DIAGNOSTIC_MESSAGE_ID_SIZE];
static bool debug_test_active;
static uint8_t fatal_previous_id[DIAGNOSTIC_MESSAGE_ID_SIZE];
static bool fatal_previous_valid;
static bool fatal_test_active;
static enum diagnostic_component fatal_test_component;
static struct error_diagnostic fatal_test_snapshot;
static bool fatal_snapshot_ready;
/** Maximum record bytes returned by one special download command. */
#define SPECIAL_CHUNK_SIZE 256U
static struct record_reader special_reader;
static uint32_t special_id;
static uint32_t special_offset;
static bool special_active;
static bool special_reader_open;
static char special_token[33];

/**
 * @brief Retrieve a verification-only response from EASNFW-CLOUD.
 *
 * @param request Encoded verification request.
 * @param request_len Number of request bytes.
 * @return 0 on success, or a negative error code.
 */
static int cloud_verification_request(const uint8_t *request, size_t request_len)
{
	bool fault = request[0] >= VERIFICATION_DROP_ACK_ONCE &&
		     request[0] <= VERIFICATION_DROP_RESPONSE_ALL;
	bool fatal_mutation = request[0] == VERIFICATION_FATAL_INJECT ||
			      request[0] == VERIFICATION_FATAL_CLEAR ||
			      request[0] == VERIFICATION_RESET_FATAL_INJECT ||
			      request[0] == VERIFICATION_RESET_FATAL_CLEAR;
	bool nested = fault || request[0] == VERIFICATION_PEER_STOP_TEST ||
		      request[0] == VERIFICATION_DIAGNOSTIC_PEER ||
		      request[0] == VERIFICATION_UPDATE_PEER_STATUS ||
		      request[0] == VERIFICATION_UPDATE_QUIESCE || fatal_mutation;
	const struct ifl_tx_params params = {
		.command = IFL_CMD_VERIFICATION,
		.payload = request,
		.payload_len = request_len,
		.max_attempts = fault || fatal_mutation ||
				request[0] == VERIFICATION_UPDATE_QUIESCE ?
				1 : CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
		.verification_ack_timeout_ms = nested ? VERIFICATION_FAULT_TIMEOUT_MS : 0,
	};

	if (ifl_transmit_sync(&params, &shell_tx_result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !shell_tx_result.cmd_acked || !shell_tx_result.cmd_accepted ||
	    shell_tx_result.response_timed_out ||
	    !verification_response_valid(request[0], shell_tx_result.response,
					 shell_tx_result.response_len)) {
		return -EIO;
	}
	return 0;
}

/** @brief Run a cloud connectivity verification. */
static int cloud_verification(uint8_t operation)
{
	return cloud_verification_request(&operation, 1);
}

/** @brief Report cloud upload status. */
static int cloud_upload_status(uint8_t *boot, struct verification_upload_status *status)
{
	const size_t offset_index = 1U + 2U * VERIFICATION_RESET_TOKEN_SIZE;
	int err = cloud_verification(VERIFICATION_UPLOAD_STATUS);

	if (err != 0) {
		return err;
	}
	memcpy(boot, shell_tx_result.response + 1, VERIFICATION_RESET_TOKEN_SIZE);
	memcpy(status->session, shell_tx_result.response + 1 + VERIFICATION_RESET_TOKEN_SIZE,
	       sizeof(status->session));
	status->next_offset = 0;
	for (size_t i = 0; i < 4; ++i) {
		status->next_offset |= (uint32_t)shell_tx_result.response[offset_index + i] <<
				       (8 * i);
	}
	status->phase = (enum verification_upload_phase)
		shell_tx_result.response[offset_index + 4];
	status->last_offset = 0;
	for (size_t i = 0; i < 4; ++i) {
		status->last_offset |=
			(uint32_t)shell_tx_result.response[offset_index + 5 + i] << (8 * i);
	}
	status->last_len = shell_tx_result.response[offset_index + 9];
	memcpy(status->last_data, shell_tx_result.response + offset_index + 10,
	       status->last_len);
	return 0;
}

/** @brief Wait for an upload to complete. */
static int cloud_upload_wait(enum verification_upload_phase phase, uint32_t next_offset,
			     const uint8_t *fragment, size_t fragment_len)
{
	struct verification_upload_status status;
	uint8_t boot[VERIFICATION_RESET_TOKEN_SIZE];
	int64_t deadline = k_uptime_get() + 20000;
	int err;
	int last_error = 0;

	do {
		err = cloud_upload_status(boot, &status);
		if (err != 0) {
			last_error = err;
			k_sleep(K_MSEC(50));
			continue;
		}
		last_error = 0;
		if (memcmp(boot, cloud_upload_boot, sizeof(boot)) != 0 ||
		    memcmp(status.session, cloud_upload_session, sizeof(status.session)) != 0) {
			cloud_upload_active = false;
			return -ESTALE;
		}
		if (status.phase == phase && status.next_offset == next_offset) {
			if (fragment == NULL ||
			    (status.last_len == fragment_len &&
			     status.last_offset == next_offset - fragment_len &&
			     memcmp(status.last_data, fragment, fragment_len) == 0)) {
				return 0;
			}
			return -EBADMSG;
		}
		if (status.phase != VERIFICATION_UPLOAD_BUSY) {
			return -EIO;
		}
		k_sleep(K_MSEC(50));
	} while (k_uptime_get() < deadline);
	return last_error != 0 ? last_error : -ETIMEDOUT;
}

/**
 * @brief Print a formatted EASNFW-CLI command response.
 *
 * @param shell Shell used to print the response.
 * @param command Name of the command being answered.
 * @param err Command result; nonzero indicates failure.
 * @param data Optional response data, included only on success.
 * @return The command result.
 */
static int respond(const struct shell *shell, const char *command, int err,
		   const char *data)
{
	if (err == 0 && data != NULL) {
		shell_print(shell, "EASNFW-CLI:RSP:BEGIN CMD=%s STATUS=0 RSPDATA=%s EASNFW-CLI:RSP:END",
			    command, data);
	} else {
		shell_print(shell, "EASNFW-CLI:RSP:BEGIN CMD=%s STATUS=%d EASNFW-CLI:RSP:END",
			    command, err == 0 ? 0 : 1);
	}
	return err;
}

/** @brief Handle the firmware version shell command. */
static int print_fw_ver(const struct shell *shell, size_t argc, char **argv)
{
	struct init_fw_info info;
	struct ifl_fw_info wire_info;
	struct ifl_tx_params params;
	uint8_t payload[IFL_FW_INFO_MAX_SIZE];
	size_t payload_len;
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "print_fw_ver", -EINVAL, NULL);
	}
	err = init_get_fw_info(&info);
	if (err != 0 || strcmp(argv[1], "sensor") == 0) {
		return respond(shell, "print_fw_ver", err, err == 0 ? info.version : NULL);
	}
	wire_info = (struct ifl_fw_info) {
		.version = (const uint8_t *)info.version,
		.version_len = strlen(info.version),
		.reset_cause = info.reset_cause,
	};
	err = ifl_fw_info_encode(&wire_info, payload, sizeof(payload), &payload_len);
	if (err != 0) {
		return respond(shell, "print_fw_ver", err, NULL);
	}
	params = (struct ifl_tx_params) {
		.command = IFL_CMD_FW_INFO,
		.payload = payload,
		.payload_len = payload_len,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	if (ifl_transmit_sync(&params, &shell_tx_result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !shell_tx_result.cmd_acked || !shell_tx_result.cmd_accepted ||
	    shell_tx_result.response_timed_out) {
		return respond(shell, "print_fw_ver", -EIO, NULL);
	}
	err = ifl_fw_info_decode(shell_tx_result.response, shell_tx_result.response_len,
				 &wire_info);
	if (err != 0 || memchr(wire_info.version, '\0', wire_info.version_len) != NULL) {
		return respond(shell, "print_fw_ver", -EBADMSG, NULL);
	}
	err = init_peer_info_update(&wire_info, shell_tx_result.response_order);
	if (err != 0) {
		return respond(shell, "print_fw_ver", err, NULL);
	}
	memcpy(peer_version, wire_info.version, wire_info.version_len);
	peer_version[wire_info.version_len] = '\0';
	return respond(shell, "print_fw_ver", 0, peer_version);
}

/** @brief Report local IFL initialization and peer handshake status. */
static int ifl_status(const struct shell *shell, size_t argc, char **argv)
{
	struct init_peer_handshake handshake;
	enum ifl_init_status init_status;
	char status[96];
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_status", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = init_peer_handshake_get(&handshake);
		if (err != 0) {
			return respond(shell, "ifl_status", err, NULL);
		}
		init_status = ifl_init_status_get();
	} else {
		err = cloud_verification(VERIFICATION_IFL_STATUS);
		if (err != 0) {
			return respond(shell, "ifl_status", err, NULL);
		}
		init_status = (enum ifl_init_status)shell_tx_result.response[1];
		handshake = (struct init_peer_handshake) {
			.status = (enum init_peer_handshake_status)shell_tx_result.response[2],
			.request_made = shell_tx_result.response[3],
			.tx_status = (enum ifl_tx_request_status)shell_tx_result.response[4],
			.ack_timed_out = shell_tx_result.response[5],
			.cmd_acked = shell_tx_result.response[6],
			.cmd_accepted = shell_tx_result.response[7],
			.response_timed_out = shell_tx_result.response[8],
		};
	}
	snprintk(status, sizeof(status), "init:%d,handshake:%d,request:%d,tx:%d,"
		 "ack_timeout:%d,acked:%d,accepted:%d,response_timeout:%d",
		 (int)init_status, (int)handshake.status, handshake.request_made,
		 (int)handshake.tx_status, handshake.ack_timed_out, handshake.cmd_acked,
		 handshake.cmd_accepted, handshake.response_timed_out);
	return respond(shell, "ifl_status", 0, status);
}

/** @brief Report the local snapshot of peer firmware information. */
static int ifl_peer(const struct shell *shell, size_t argc, char **argv)
{
	static char data[IFL_FW_VERSION_MAX_SIZE + 80];
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_peer", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = init_peer_info_get(&shell_peer_info);
		if (err != 0) {
			return respond(shell, "ifl_peer", err, NULL);
		}
	} else {
		err = cloud_verification(VERIFICATION_PEER_INFO);
		if (err != 0) {
			return respond(shell, "ifl_peer", err, NULL);
		}
		memset(&shell_peer_info, 0, sizeof(shell_peer_info));
		shell_peer_info.valid = shell_tx_result.response[1];
		if (shell_peer_info.valid) {
			for (size_t i = 0; i < 8; ++i) {
				shell_peer_info.receive_order |=
					(uint64_t)shell_tx_result.response[2 + i] << (8 * i);
			}
			for (size_t i = 0; i < 4; ++i) {
				shell_peer_info.reset_cause |=
					(uint32_t)shell_tx_result.response[10 + i] << (8 * i);
			}
			shell_peer_info.version_len = shell_tx_result.response[14];
			memcpy(shell_peer_info.version, shell_tx_result.response + 15,
			       shell_peer_info.version_len);
		}
	}
	if (!shell_peer_info.valid) {
		return respond(shell, "ifl_peer", 0, "valid:0");
	}
	if (memchr(shell_peer_info.version, '\0', shell_peer_info.version_len) != NULL) {
		return respond(shell, "ifl_peer", -EBADMSG, NULL);
	}
	snprintk(data, sizeof(data), "valid:1,version:%.*s,reset_cause:0x%08x,order:%llu",
		 (int)shell_peer_info.version_len, (const char *)shell_peer_info.version,
		 (unsigned int)shell_peer_info.reset_cause,
		 (unsigned long long)shell_peer_info.receive_order);
	return respond(shell, "ifl_peer", 0, data);
}

/** @brief Report whether error handling initialization succeeded. */
static int error_handling_status(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t response[2];
	size_t len;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "error_handling_status", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "cloud") == 0) {
		if (cloud_verification(VERIFICATION_ERROR_STATUS) != 0 ||
		    shell_tx_result.response[1] == 0) {
			return respond(shell, "error_handling_status", -EIO, NULL);
		}
	} else {
		if (verification_handle(VERIFICATION_ERROR_STATUS, response, sizeof(response),
					&len) != IFL_STAT__OK ||
		    !verification_response_valid(VERIFICATION_ERROR_STATUS, response, len) ||
		    response[1] == 0) {
			return respond(shell, "error_handling_status", -EIO, NULL);
		}
	}
	return respond(shell, "error_handling_status", 0, "ready");
}

/** @brief Report the fatal error latched in this EASNFW-SENSOR boot. */
static int fatal_status(const struct shell *shell, size_t argc, char **argv)
{
	enum easnfw_error error;
	char data[24];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "fatal_status", -EINVAL, NULL);
	}
	err = error_handling_fatal_get(&error);
	if (err == -ENOENT) {
		return respond(shell, "fatal_status", 0, "none");
	}
	if (err != 0) {
		return respond(shell, "fatal_status", err, NULL);
	}
	snprintk(data, sizeof(data), "error:%d", (int)error);
	return respond(shell, "fatal_status", 0, data);
}

/** @brief Report the last validated local fatal diagnostic snapshot. */
static int diagnostic_status(const struct shell *shell, size_t argc, char **argv)
{
	struct error_diagnostic diagnostic;
	char data[192];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "diagnostic_status", -EINVAL, NULL);
	}
	err = diagnostic_store_read(&diagnostic);
	if (err == -ENOENT) {
		return respond(shell, "diagnostic_status", 0, "none");
	}
	if (err != 0) {
		return respond(shell, "diagnostic_status", err, NULL);
	}
	if (diagnostic.context.component == DIAGNOSTIC_COMPONENT_SENSOR) {
		snprintk(data, sizeof(data),
			 "error:%d,uptime_ms:%llu,ifl:%d,component:%d,storage:%u,sensors:%u,"
			 "cloud_readiness:%u,stopped:%u",
			 (int)diagnostic.error, (unsigned long long)diagnostic.uptime_ms,
			 (int)diagnostic.ifl_status, (int)diagnostic.context.component,
			 diagnostic.context.sensor.mass_storage_state,
			 diagnostic.context.sensor.sensors_state,
			 diagnostic.context.sensor.cloud_readiness_state,
			 diagnostic.context.sensor.acquisition_stopped);
	} else {
		snprintk(data, sizeof(data), "error:%d,uptime_ms:%llu,ifl:%d,component:%d",
			 (int)diagnostic.error, (unsigned long long)diagnostic.uptime_ms,
			 (int)diagnostic.ifl_status, (int)diagnostic.context.component);
	}
	return respond(shell, "diagnostic_status", 0, data);
}

/** @brief Report current local or peer state used in fatal diagnostics. */
static int diagnostic_context(const struct shell *shell, size_t argc, char **argv)
{
	struct diagnostic_context context = {0};
	char data[160];

	if (argc != 2) {
		return respond(shell, "diagnostic_context", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0 || strcmp(argv[1], "peer-sensor") == 0) {
		if (strcmp(argv[1], "sensor") == 0) {
			diagnostic_context_get(&context);
		} else if (cloud_verification(VERIFICATION_DIAGNOSTIC_PEER) != 0 ||
			   diagnostic_context_decode(shell_tx_result.response + 1,
						     shell_tx_result.response_len - 1,
						     &context) != 0) {
			return respond(shell, "diagnostic_context", -EIO, NULL);
		}
		if (context.component != DIAGNOSTIC_COMPONENT_SENSOR) {
			return respond(shell, "diagnostic_context", -EIO, NULL);
		}
		snprintk(data, sizeof(data), "component:%d,storage:%u,sensors:%u,"
			 "cloud_readiness:%u,stopped:%u",
			 (int)context.component, context.sensor.mass_storage_state,
			 context.sensor.sensors_state, context.sensor.cloud_readiness_state,
			 context.sensor.acquisition_stopped);
	} else if (strcmp(argv[1], "cloud") == 0) {
		if (diagnostic_context_query(&context, &shell_tx_result) != 0 ||
		    context.component != DIAGNOSTIC_COMPONENT_CLOUD) {
			return respond(shell, "diagnostic_context", -EIO, NULL);
		}
		snprintk(data, sizeof(data), "component:%u,state:%u,error:%d,"
			 "utc_valid:%u,status_error:%d",
			 (unsigned int)context.component, context.cloud.connectivity_state,
			 context.cloud.connectivity_error, context.cloud.utc_valid,
			 context.cloud.status_error);
	} else {
		return respond(shell, "diagnostic_context", -EINVAL, NULL);
	}
	return respond(shell, "diagnostic_context", 0, data);
}

/** @brief Report whether the selected firmware mounted its NVS partition. */
static int nvs_status(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t response[2];
	size_t len;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "nvs_status", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "cloud") == 0) {
		if (cloud_verification(VERIFICATION_NVS_STATUS) != 0 ||
		    shell_tx_result.response[1] == 0) {
			return respond(shell, "nvs_status", -EIO, NULL);
		}
	} else if (verification_handle(VERIFICATION_NVS_STATUS, response, sizeof(response),
				       &len) != IFL_STAT__OK ||
		   !verification_response_valid(VERIFICATION_NVS_STATUS, response, len) ||
		   response[1] == 0) {
		return respond(shell, "nvs_status", -EIO, NULL);
	}
	return respond(shell, "nvs_status", 0, "ready");
}

/** @brief Exercise reset-history boundaries on the selected firmware. */
static int reset_policy_test(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t response[2];
	size_t len;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "reset_policy_test", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "cloud") == 0) {
		if (cloud_verification(VERIFICATION_RESET_POLICY_TEST) != 0 ||
		    shell_tx_result.response[1] != 1) {
			return respond(shell, "reset_policy_test", -EIO, NULL);
		}
	} else if (verification_handle(VERIFICATION_RESET_POLICY_TEST, response,
				       sizeof(response), &len) != IFL_STAT__OK ||
		   !verification_response_valid(VERIFICATION_RESET_POLICY_TEST, response, len) ||
		   response[1] != 1) {
		return respond(shell, "reset_policy_test", -EIO, NULL);
	}
	return respond(shell, "reset_policy_test", 0, "verified");
}

/** @brief Exercise EASNFW-CLOUD's peer-stop request. */
static int peer_stop_test(const struct shell *shell, size_t argc, char **argv)
{
	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "peer_stop_test", -EINVAL, NULL);
	}
	if (cloud_verification(VERIFICATION_PEER_STOP_TEST) != 0) {
		return respond(shell, "peer_stop_test", -EIO, NULL);
	}
	return respond(shell, "peer_stop_test", 0, "verified");
}

/** @brief Queue a synthetic diagnostic without reporting a real fatal error. */
static int debug_delivery_test(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[1U + DIAGNOSTIC_MESSAGE_SIZE];
	struct error_diagnostic snapshot = {
		.error = ERR_ACQUISITION_BLOCKED,
		.uptime_ms = 123U,
		.ifl_status = ifl_init_status_get(),
	};
	struct ifl_tx_params params = {
		.command = IFL_CMD_DIAGNOSTIC_PUBLISH,
		.payload = request,
		.payload_len = DIAGNOSTIC_MESSAGE_SIZE,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 && strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "debug_delivery_test", -EINVAL, NULL);
	}
	debug_test_active = false;
	err = sys_csrand_get(debug_test_id, sizeof(debug_test_id));
	if (err != 0) {
		LOG_ERR("Failed to generate debug event identity: %d", err);
		return respond(shell, "debug_delivery_test", err, NULL);
	}
	if (strcmp(argv[1], "cloud") == 0) {
		request[0] = VERIFICATION_DEBUG_INJECT;
		memcpy(request + 1, debug_test_id, sizeof(debug_test_id));
		err = cloud_verification_request(request, 1U + sizeof(debug_test_id));
	} else {
		enum ifl_tx_request_status tx_status;

		diagnostic_context_get(&snapshot.context);
		err = diagnostic_message_encode(&snapshot, -EIO, debug_test_id, request,
						sizeof(request));
		if (err != 0) {
			LOG_ERR("Failed to encode synthetic debug snapshot: %d", err);
		}
		if (err == 0) {
			tx_status = ifl_transmit_sync(&params, &shell_tx_result);
			if (tx_status != IFL_TX_REQ_STATUS_SUCCESS || !shell_tx_result.cmd_acked ||
			    !shell_tx_result.cmd_accepted || shell_tx_result.response_timed_out ||
			    shell_tx_result.response_len != 0) {
				LOG_ERR("Debug request failed: tx=%d ack=%d accepted=%d timeout=%d len=%u",
					tx_status, shell_tx_result.cmd_acked,
					shell_tx_result.cmd_accepted,
					shell_tx_result.response_timed_out,
					(unsigned int)shell_tx_result.response_len);
				err = -EIO;
			}
		}
	}
	debug_test_active = err == 0;
	return respond(shell, "debug_delivery_test", err, err == 0 ? "queued" : NULL);
}

/** @brief Report the simulated acknowledgment for the last synthetic event. */
static int debug_delivery_status(const struct shell *shell, size_t argc, char **argv)
{
	const uint8_t *response;
	char data[128];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1 || !debug_test_active) {
		return respond(shell, "debug_delivery_status", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_DEBUG_STATUS);
	if (err != 0) {
		return respond(shell, "debug_delivery_status", err, NULL);
	}
	response = shell_tx_result.response;
	if (response[1] == 0 || memcmp(response + 2, debug_test_id, sizeof(debug_test_id)) != 0) {
		return respond(shell, "debug_delivery_status", 0, "match:0");
	}
	snprintk(data, sizeof(data), "match:1,source:%u,peer:%u,payload:%u,peer_error:%d",
		 response[18], response[19],
		 (unsigned int)(sys_get_le32(response + 20) == ERR_ACQUISITION_BLOCKED &&
				sys_get_le64(response + 24) == 123U &&
				(int32_t)sys_get_le32(response + 32) == -EIO),
		 (int32_t)sys_get_le32(response + 36));
	return respond(shell, "debug_delivery_status", 0, data);
}

/** @brief Inject, inspect, or clear an isolated fatal-diagnostic test. */
static int fatal_test(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t local_response[VERIFICATION_FATAL_STATUS_SIZE];
	const uint8_t *response = local_response;
	struct error_diagnostic snapshot;
	enum diagnostic_component component;
	uint8_t operation;
	size_t len;
	int persist_error;
	int err;
	char data[128];

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "fatal_test", -EINVAL, NULL);
	}
	component = strcmp(argv[1], "sensor") == 0 ? DIAGNOSTIC_COMPONENT_SENSOR :
							   DIAGNOSTIC_COMPONENT_CLOUD;
	if (strcmp(argv[2], "inject") == 0) {
		operation = VERIFICATION_FATAL_INJECT;
		fatal_test_active = false;
		fatal_snapshot_ready = false;
		err = cloud_verification(VERIFICATION_DEBUG_STATUS);
		if (err != 0) {
			return respond(shell, "fatal_test", err, NULL);
		}
		fatal_previous_valid = shell_tx_result.response[1] == 1;
		if (fatal_previous_valid) {
			memcpy(fatal_previous_id, shell_tx_result.response + 2,
			       sizeof(fatal_previous_id));
		}
	} else if (strcmp(argv[2], "status") == 0) {
		operation = VERIFICATION_FATAL_STATUS;
	} else if (strcmp(argv[2], "clear") == 0) {
		operation = VERIFICATION_FATAL_CLEAR;
	} else {
		return respond(shell, "fatal_test", -EINVAL, NULL);
	}
	if (component == DIAGNOSTIC_COMPONENT_CLOUD) {
		err = cloud_verification(operation);
		response = shell_tx_result.response;
		len = shell_tx_result.response_len;
	} else {
		err = verification_handle(operation, local_response, sizeof(local_response), &len) ==
			      IFL_STAT__OK ? 0 : -EIO;
	}
	if (err != 0 || !verification_response_valid(operation, response, len)) {
		return respond(shell, "fatal_test", err != 0 ? err : -EBADMSG, NULL);
	}
	if (operation == VERIFICATION_FATAL_INJECT) {
		fatal_test_active = true;
		fatal_test_component = component;
		return respond(shell, "fatal_test", 0, "queued");
	}
	if (operation == VERIFICATION_FATAL_CLEAR) {
		return respond(shell, "fatal_test", 0, "cleared");
	}
	if (response[1] < 2) {
		return respond(shell, "fatal_test", 0, response[1] == 0 ? "none" : "pending");
	}
	err = diagnostic_message_decode(response + 2, len - 2, &snapshot, &persist_error);
	if (err != 0 || snapshot.context.component != component) {
		return respond(shell, "fatal_test", err != 0 ? err : -EBADMSG, NULL);
	}
	if (fatal_test_active && fatal_test_component == component) {
		fatal_test_snapshot = snapshot;
		fatal_snapshot_ready = true;
	}
	snprintk(data, sizeof(data), "error:%d,component:%d,uptime_ms:%llu,stopped:%u",
		 (int)snapshot.error, (int)component, (unsigned long long)snapshot.uptime_ms,
		 component == DIAGNOSTIC_COMPONENT_SENSOR ?
			 snapshot.context.sensor.acquisition_stopped : 0U);
	return respond(shell, "fatal_test", 0, data);
}

/** @brief Inject, inspect, or clear an isolated reset-recoverable fatal test. */
static int fatal_reset_test(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t local_response[VERIFICATION_RESET_FATAL_STATUS_SIZE];
	const uint8_t *response = local_response;
	char token[2 * VERIFICATION_RESET_TOKEN_SIZE + 1];
	char data[96];
	uint8_t operation;
	size_t len;
	int err;
	bool cloud;

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "fatal_reset_test", -EINVAL, NULL);
	}
	cloud = strcmp(argv[1], "cloud") == 0;
	if (strcmp(argv[2], "inject") == 0) {
		operation = VERIFICATION_RESET_FATAL_INJECT;
	} else if (strcmp(argv[2], "status") == 0) {
		operation = VERIFICATION_RESET_FATAL_STATUS;
	} else if (strcmp(argv[2], "clear") == 0) {
		operation = VERIFICATION_RESET_FATAL_CLEAR;
	} else {
		return respond(shell, "fatal_reset_test", -EINVAL, NULL);
	}
	if (cloud) {
		err = cloud_verification(operation);
		response = shell_tx_result.response;
		len = shell_tx_result.response_len;
	} else {
		err = verification_handle(operation, local_response, sizeof(local_response), &len) ==
			      IFL_STAT__OK ? 0 : -EIO;
	}
	if (err != 0 || !verification_response_valid(operation, response, len)) {
		return respond(shell, "fatal_reset_test", err != 0 ? err : -EBADMSG, NULL);
	}
	if (operation == VERIFICATION_RESET_FATAL_INJECT) {
		err = respond(shell, "fatal_reset_test", 0, "queued");
		if (!cloud) {
			verification_response_sent(operation);
		}
		return err;
	}
	if (operation == VERIFICATION_RESET_FATAL_CLEAR) {
		return respond(shell, "fatal_reset_test", 0, "cleared");
	}
	if (bin2hex(response + 2, VERIFICATION_RESET_TOKEN_SIZE, token, sizeof(token)) !=
	    2 * VERIFICATION_RESET_TOKEN_SIZE) {
		return respond(shell, "fatal_reset_test", -EIO, NULL);
	}
	snprintk(data, sizeof(data), "phase:%u,boot:%s,count:%u,value:%d", response[1], token,
		 response[2 + VERIFICATION_RESET_TOKEN_SIZE],
		 (int32_t)sys_get_le32(response + 3 + VERIFICATION_RESET_TOKEN_SIZE));
	return respond(shell, "fatal_reset_test", 0, data);
}

/** @brief Report a matching simulated delivery for the last injected fatal. */
static int fatal_delivery_status(const struct shell *shell, size_t argc, char **argv)
{
	const uint8_t *response;
	char data[80];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1 || !fatal_test_active || !fatal_snapshot_ready) {
		return respond(shell, "fatal_delivery_status", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_DEBUG_STATUS);
	if (err != 0) {
		return respond(shell, "fatal_delivery_status", err, NULL);
	}
	response = shell_tx_result.response;
	if (response[1] == 0 ||
	    (fatal_previous_valid &&
	     memcmp(response + 2, fatal_previous_id, sizeof(fatal_previous_id)) == 0) ||
	    response[18] != fatal_test_component ||
	    sys_get_le32(response + 20) != (uint32_t)fatal_test_snapshot.error ||
	    sys_get_le64(response + 24) != fatal_test_snapshot.uptime_ms) {
		return respond(shell, "fatal_delivery_status", 0, "match:0");
	}
	snprintk(data, sizeof(data), "match:1,peer:%u,persist_error:%d,peer_error:%d",
		 response[19], (int32_t)sys_get_le32(response + 32),
		 (int32_t)sys_get_le32(response + 36));
	return respond(shell, "fatal_delivery_status", 0, data);
}

/** @brief Report whether a stop request has been latched. */
static int acquisition_status(const struct shell *shell, size_t argc, char **argv)
{
	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "acquisition_status", -EINVAL, NULL);
	}
	return respond(shell, "acquisition_status", 0,
		       acquisition_is_stopped() ? "stopped" : "ready");
}

/** @brief Report the EASNFW-CLOUD simulated power-on delivery state. */
static int cloud_power_on_status(const struct shell *shell, size_t argc, char **argv)
{
	char data[16];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "cloud_power_on_status", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_CLOUD_POWER_ON);
	if (err != 0) {
		return respond(shell, "cloud_power_on_status", err, NULL);
	}
	snprintk(data, sizeof(data), "state:%u", shell_tx_result.response[1]);
	return respond(shell, "cloud_power_on_status", 0, data);
}

/** @brief Report the local simulated power-on delivery state. */
static int sensor_power_on_status(const struct shell *shell, size_t argc, char **argv)
{
	char data[16];

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "sensor_power_on_status", -EINVAL, NULL);
	}
	snprintk(data, sizeof(data), "state:%u", (unsigned int)sensor_power_on_get());
	return respond(shell, "sensor_power_on_status", 0, data);
}

/** @brief Report whether the SD filesystem is mounted. */
static int mass_storage_status(const struct shell *shell, size_t argc, char **argv)
{
	enum mass_storage_state state = mass_storage_state_get();

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "mass_storage_status", -EINVAL, NULL);
	}
	if (state == MASS_STORAGE_PENDING) {
		return respond(shell, "mass_storage_status", 0, "pending");
	}
	return respond(shell, "mass_storage_status", state == MASS_STORAGE_READY ? 0 : -EIO,
		       state == MASS_STORAGE_READY ? "ready" : NULL);
}

/** State used to find the test record during a verification scan. */
struct verification_record_scan {
	uint32_t id;
	unsigned int found;
};

/** @brief Check the scan result for the current disposable record. */
static int verification_record_visit(uint32_t id, int result,
				     const struct record_metadata *metadata, void *user_data)
{
	struct verification_record_scan *scan = user_data;

	ARG_UNUSED(metadata);
	if (id == scan->id) {
		if (result != 0) {
			return result;
		}
		++scan->found;
	}
	return 0;
}

/** @brief Exercise record storage using a disposable verification record. */
static int record_storage_test(const struct shell *shell, size_t argc, char **argv)
{
	static const uint8_t sample[] = {0, 1, 2, 3, 4, 5, 6, 7};
	struct record_metadata metadata = {
		.sample_rate_hz = 48000,
		.utc_ms = 123456,
		.audio_bytes = sizeof(sample),
	};
	struct record_metadata actual;
	struct record_writer writer;
	struct record_reader reader;
	struct verification_record_scan scan;
	uint8_t contents[RECORD_STORE_HEADER_SIZE + sizeof(sample) + RECORD_STORE_FOOTER_SIZE];
	size_t offset = 0;
	size_t count;
	int err = -EEXIST;
	int cleanup_err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "record_storage_test", -EINVAL, NULL);
	}
	for (unsigned int attempt = 0; attempt < 16 && err == -EEXIST; ++attempt) {
		err = sys_csrand_get(&metadata.id, sizeof(metadata.id));
		if (err == 0) {
			err = record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata);
		}
	}
	if (err != 0) {
		return respond(shell, "record_storage_test", err, NULL);
	}
	err = record_store_append(&writer, sample, sizeof(sample));
	if (err != 0) {
		cleanup_err = record_store_abort(&writer);
		if (cleanup_err != 0 && cleanup_err != -EINVAL) {
			LOG_ERR("Failed to abort verification record: %d", cleanup_err);
		}
		goto cleanup;
	}
	err = record_store_finish(&writer);
	if (err != 0) {
		if (err == -ENODATA) {
			cleanup_err = record_store_abort(&writer);
			if (cleanup_err != 0) {
				LOG_ERR("Failed to abort incomplete verification record: %d", cleanup_err);
			}
		}
		goto cleanup;
	}
	scan = (struct verification_record_scan) {.id = metadata.id};
	err = record_store_scan(RECORD_STORE_VERIFICATION, verification_record_visit, &scan);
	if (err == 0 && scan.found != 1) {
		err = -EBADMSG;
	}
	if (err != 0) {
		goto cleanup;
	}
	err = record_store_reader_open(&reader, RECORD_STORE_VERIFICATION, metadata.id, &actual);
	if (err != 0) {
		goto cleanup;
	}
	while (offset < sizeof(contents)) {
		err = record_store_read(&reader, contents + offset, sizeof(contents) - offset,
					&count);
		if (err != 0 || count == 0) {
			err = err != 0 ? err : -EBADMSG;
			break;
		}
		offset += count;
	}
	if (err == 0 &&
	    (actual.id != metadata.id || !actual.has_stable_id ||
	     memcmp(actual.stable_id, writer.metadata.stable_id, RECORD_STORE_ID_SIZE) != 0 ||
	     actual.sample_rate_hz != metadata.sample_rate_hz ||
	     actual.utc_ms != metadata.utc_ms || actual.audio_bytes != metadata.audio_bytes ||
	     memcmp(contents + RECORD_STORE_HEADER_SIZE, sample, sizeof(sample)) != 0)) {
		err = -EBADMSG;
	}
	cleanup_err = record_store_reader_close(&reader);
	if (cleanup_err != 0) {
		LOG_ERR("Failed to close verification record reader: %d", cleanup_err);
		if (err == 0) {
			err = cleanup_err;
		}
	}
cleanup:
	cleanup_err = record_store_verification_remove(metadata.id);
	if (cleanup_err != 0) {
		LOG_ERR("Failed to remove owned verification record: %d", cleanup_err);
		if (err == 0) {
			err = cleanup_err;
		}
	}
	return respond(shell, "record_storage_test", err, err == 0 ? "verified" : NULL);
}

/** @brief Send an isolated verification record to the simulated backend. */
static int record_delivery_test(const struct shell *shell, size_t argc, char **argv)
{
	static const uint8_t sample[600] = {1, 2, 3, 4};
	struct record_metadata metadata = {
		.sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = sizeof(sample),
	};
	struct record_metadata actual;
	struct record_delivery session;
	struct record_delivery second_session;
	struct record_writer writer;
	bool prepared = false;
	bool removed = false;
	int err = -EEXIST;
	int cleanup_err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "record_delivery_test", -EINVAL, NULL);
	}
	for (unsigned int attempt = 0; attempt < 16 && err == -EEXIST; ++attempt) {
		err = sys_csrand_get(&metadata.id, sizeof(metadata.id));
		if (err == 0) {
			err = record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata);
		}
	}
	if (err != 0) {
		return respond(shell, "record_delivery_test", err, NULL);
	}
	err = record_store_append(&writer, sample, sizeof(sample));
	if (err == 0) {
		err = record_store_finish(&writer);
	} else {
		cleanup_err = record_store_abort(&writer);
		if (cleanup_err != 0 && cleanup_err != -EINVAL) {
			LOG_ERR("Failed to abort verification record: %d", cleanup_err);
		}
	}
	if (err == 0) {
		err = record_delivery_prepare(&session, RECORD_STORE_VERIFICATION, metadata.id);
		prepared = err == 0;
	}
	if (err == 0) {
		err = record_delivery_prepare(&second_session, RECORD_STORE_VERIFICATION, metadata.id);
		if (err == 0 && (!session.identity_persistent || !second_session.identity_persistent ||
		    memcmp(session.transfer_id, second_session.transfer_id,
			   sizeof(session.transfer_id)) != 0)) {
			err = -EBADMSG;
		}
	}
	if (err == 0) {
		err = record_delivery_send(&session);
	}
	if (err != 0 && prepared) {
		cleanup_err = record_delivery_cancel(&session);
		if (cleanup_err != 0) {
			LOG_WRN("Could not cancel simulated transfer: %d", cleanup_err);
		}
	}
	if (err == 0) {
		err = record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual);
	}
	if (err == 0) {
		err = record_delivery_send_and_remove(&session);
		removed = err == 0;
	}
	if (!removed) {
		cleanup_err = record_store_verification_remove(metadata.id);
		if (cleanup_err != 0) {
			LOG_ERR("Failed to remove owned verification record: %d", cleanup_err);
			if (err == 0) {
				err = cleanup_err;
			}
		}
	}
	return respond(shell, "record_delivery_test", err, err == 0 ? "verified" : NULL);
}

/** @brief Capture and remove one disposable record. */
static int record_capture_test(const struct shell *shell, size_t argc, char **argv)
{
	struct record_metadata metadata;
	struct record_metadata actual;
	uint32_t duration;
	char data[96];
	int err;
	int cleanup_err;

	if (argc == 1) {
		duration = 1;
	} else if (argc == 2 && strcmp(argv[1], "full") == 0) {
		duration = CONFIG_EASNFW_TRACK_LEN_SECONDS;
	} else {
		return respond(shell, "record_capture_test", -EINVAL, NULL);
	}
	err = acquisition_capture(RECORD_STORE_VERIFICATION, 123456, duration, &metadata);
	if (err != 0) {
		return respond(shell, "record_capture_test", err, NULL);
	}
	err = record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual);
	if (err == 0 &&
	    (actual.audio_bytes != metadata.sample_rate_hz * duration * sizeof(int16_t) ||
	     actual.utc_ms != metadata.utc_ms || actual.id != metadata.id)) {
		err = -EBADMSG;
	}
	cleanup_err = record_store_verification_remove(metadata.id);
	if (cleanup_err != 0) {
		LOG_ERR("Failed to remove captured verification record: %d", cleanup_err);
		if (err == 0) {
			err = cleanup_err;
		}
	}
	if (err == 0) {
		snprintk(data, sizeof(data), "samples:%u,rate:%u,duration:%u",
			 actual.audio_bytes / (unsigned int)sizeof(int16_t), actual.sample_rate_hz,
			 duration);
	}
	return respond(shell, "record_capture_test", err, err == 0 ? data : NULL);
}

/** @brief Report the configuration used by special verification commands. */
static int special_info(const struct shell *shell, size_t argc, char **argv)
{
	char data[64];

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "special_info", -EINVAL, NULL);
	}
	snprintk(data, sizeof(data), "rate:%u,duration:%u",
		 CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ, CONFIG_EASNFW_TRACK_LEN_SECONDS);
	return respond(shell, "special_info", 0, data);
}

/** @brief Close and remove only the record owned by the special operation. */
static int special_release(void)
{
	int err;

	if (!special_active) {
		return 0;
	}
	if (special_reader_open) {
		err = record_store_reader_close(&special_reader);
		special_reader_open = false;
		if (err != 0) {
			return err;
		}
	}
	err = record_store_verification_remove(special_id);
	if (err == 0) {
		special_active = false;
	}
	return err;
}

/** @brief Capture a disposable record and open it for sequential download. */
static int special_capture(const struct shell *shell, size_t argc, char **argv)
{
	struct record_metadata metadata;
	struct record_metadata actual;
	unsigned long duration;
	char *end;
	char data[96];
	int cleanup_err = 0;
	int err;

	uint8_t token[16];

	if (argc != 3 || special_active || argv[1][0] == '-' ||
	    strlen(argv[2]) != 32U ||
	    hex2bin(argv[2], 32U, token, sizeof(token)) != sizeof(token)) {
		return respond(shell, "special_capture", -EINVAL, NULL);
	}
	errno = 0;
	duration = strtoul(argv[1], &end, 10);
	if (errno != 0 || *argv[1] == '\0' || *end != '\0' ||
	    duration == 0 || duration > UINT32_MAX) {
		return respond(shell, "special_capture", -EINVAL, NULL);
	}
	memcpy(special_token, argv[2], sizeof(special_token));
	err = acquisition_verification_run(ACQUISITION_VERIFICATION_CAPTURE, (uint32_t)duration,
					   &metadata, &cleanup_err);
	if (err != 0) {
		if (cleanup_err != 0) {
			special_id = metadata.id;
			special_active = true;
			shell_error(shell, "Incomplete record cleanup failed: %d", cleanup_err);
		}
		return respond(shell, "special_capture", err, NULL);
	}
	special_id = metadata.id;
	special_active = true;
	err = record_store_reader_open(&special_reader, RECORD_STORE_VERIFICATION, special_id,
				       &actual);
	if (err == 0) {
		special_reader_open = true;
		special_offset = 0;
		snprintk(data, sizeof(data), "id:%u,rate:%u,audio:%u,length:%u", special_id,
			 actual.sample_rate_hz, actual.audio_bytes, special_reader.length);
	} else {
		cleanup_err = special_release();
		if (cleanup_err != 0) {
			shell_error(shell, "Captured record cleanup failed: %d", cleanup_err);
		}
	}
	return respond(shell, "special_capture", err, err == 0 ? data : NULL);
}

/** @brief Read the next bounded block from the current special record. */
static int special_read(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t bytes[SPECIAL_CHUNK_SIZE];
	char hex[2U * SPECIAL_CHUNK_SIZE + 1U];
	char data[2U * SPECIAL_CHUNK_SIZE + 64U];
	char *end;
	unsigned long offset;
	size_t count;
	int err;

	if (argc != 2 || !special_active || !special_reader_open || argv[1][0] == '-') {
		return respond(shell, "special_read", -EINVAL, NULL);
	}
	errno = 0;
	offset = strtoul(argv[1], &end, 10);
	if (errno != 0 || *argv[1] == '\0' || *end != '\0' || offset != special_offset ||
	    special_reader.remaining == 0) {
		return respond(shell, "special_read", -EINVAL, NULL);
	}
	err = record_store_read(&special_reader, bytes, sizeof(bytes), &count);
	if (err == 0 && (count == 0 || bin2hex(bytes, count, hex, sizeof(hex)) != 2U * count)) {
		err = -EIO;
	}
	if (err == 0) {
		snprintk(data, sizeof(data), "id:%u,offset:%u,data:%s", special_id,
			 special_offset, hex);
		special_offset += (uint32_t)count;
	}
	return respond(shell, "special_read", err, err == 0 ? data : NULL);
}

/** @brief Release the current special record, if any. */
static int special_cleanup(const struct shell *shell, size_t argc, char **argv)
{
	if (argc != 2 || special_token[0] == '\0' || strcmp(argv[1], special_token) != 0) {
		return respond(shell, "special_cleanup", -ESTALE, NULL);
	}
	return respond(shell, "special_cleanup", special_release(), NULL);
}

/** @brief Execute an externally measured verification workload. */
static int special_task(const struct shell *shell, size_t argc, char **argv)
{
	struct record_metadata metadata;
	enum acquisition_verification_task task;
	uint8_t token[16];
	int cleanup_err = 0;
	int err;

	if (argc != 3 || special_active || strlen(argv[2]) != 32U ||
	    hex2bin(argv[2], 32U, token, sizeof(token)) != sizeof(token)) {
		return respond(shell, "special_task", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "acquire-sensor") == 0) {
		task = ACQUISITION_VERIFICATION_DISCARD;
	} else if (strcmp(argv[1], "store") == 0) {
		task = ACQUISITION_VERIFICATION_STORE;
	} else if (strcmp(argv[1], "acquire-store") == 0) {
		task = ACQUISITION_VERIFICATION_CAPTURE;
	} else {
		return respond(shell, "special_task", -EINVAL, NULL);
	}
	memcpy(special_token, argv[2], sizeof(special_token));
	shell_print(shell, "EASNFW-CLI:EVT:BEGIN EVTNAME=task_start EVTDATA=%s EASNFW-CLI:EVT:END",
		    argv[1]);
	err = acquisition_verification_run(task, CONFIG_EASNFW_TRACK_LEN_SECONDS, &metadata,
					   &cleanup_err);
	shell_print(shell, "EASNFW-CLI:EVT:BEGIN EVTNAME=task_end EVTDATA=%s EASNFW-CLI:EVT:END",
		    argv[1]);
	if (err != 0 && cleanup_err != 0) {
		special_id = metadata.id;
		special_active = true;
	}
	if (err == 0 && task != ACQUISITION_VERIFICATION_DISCARD) {
		cleanup_err = record_store_verification_remove(metadata.id);
		if (cleanup_err != 0) {
			special_id = metadata.id;
			special_active = true;
			err = cleanup_err;
		}
	}
	if (cleanup_err != 0) {
		shell_error(shell, "Verification record cleanup failed: %d", cleanup_err);
	}
	return respond(shell, "special_task", err, NULL);
}

/** @brief Exercise a scheduled capture using a disposable record. */
static int periodic_capture_test(const struct shell *shell, size_t argc, char **argv)
{
	struct record_metadata metadata;
	struct record_metadata actual;
	char data[144];
	int err;
	int cleanup_err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "periodic_capture_test", -EINVAL, NULL);
	}
	err = periodic_acquisition_once(RECORD_STORE_VERIFICATION, &metadata);
	if (err != 0) {
		LOG_ERR("Periodic verification capture failed: %d", err);
		return respond(shell, "periodic_capture_test", err, NULL);
	}
	err = record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual);
	if (err == 0 && (actual.utc_ms != metadata.utc_ms || actual.utc_ms == 0 ||
	    actual.utc_source != metadata.utc_source ||
	    actual.algorithm_version != metadata.algorithm_version ||
	    memcmp(actual.config_fingerprint, metadata.config_fingerprint,
		   sizeof(actual.config_fingerprint)) != 0 ||
	    actual.audio_bytes != metadata.audio_bytes)) {
		err = -EBADMSG;
	}
	cleanup_err = record_store_verification_remove(metadata.id);
	if (cleanup_err != 0) {
		LOG_ERR("Failed to remove periodic verification record: %d", cleanup_err);
		if (err == 0) {
			err = cleanup_err;
		}
	}
	if (err == 0) {
		snprintk(data, sizeof(data),
			 "utc_ms:%llu,samples:%u,rate:%u,duration:%u,source:%u,algorithm:%u",
			 (unsigned long long)actual.utc_ms,
			 actual.audio_bytes / (unsigned int)sizeof(int16_t), actual.sample_rate_hz,
			 CONFIG_EASNFW_TRACK_LEN_SECONDS, (unsigned int)actual.utc_source,
			 actual.algorithm_version);
	}
	return respond(shell, "periodic_capture_test", err, err == 0 ? data : NULL);
}

/** @brief Report whether the sensors were initialized. */
static int sensors_status(const struct shell *shell, size_t argc, char **argv)
{
	enum sensors_state state = sensors_state_get();

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "sensors_status", -EINVAL, NULL);
	}
	if (state == SENSORS_PENDING) {
		return respond(shell, "sensors_status", 0, "pending");
	}
	return respond(shell, "sensors_status", state == SENSORS_READY ? 0 : -EIO,
		       state == SENSORS_READY ? "ready" : NULL);
}

/** @brief Read one environmental sample. */
static int environment_sample(const struct shell *shell, size_t argc, char **argv)
{
	struct sensors_environment sample;
	char data[120];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "environment_sample", -EINVAL, NULL);
	}
	err = sensors_environment_read(&sample);
	if (err != 0) {
		return respond(shell, "environment_sample", err, NULL);
	}
	snprintk(data, sizeof(data), "temperature_mc:%d,pressure_pa:%u,humidity_mpct:%u,gas_ohms:%u",
		 sample.temperature_milli_c, sample.pressure_pa,
		 sample.humidity_milli_pct, sample.gas_resistance_ohms);
	return respond(shell, "environment_sample", 0, data);
}

/** @brief Capture one microphone block without writing it to storage. */
static int audio_sample(const struct shell *shell, size_t argc, char **argv)
{
	size_t count;
	uint32_t peak = 0;
	char data[80];
	int err;
	int stop_err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "audio_sample", -EINVAL, NULL);
	}
	err = sensors_audio_start();
	if (err != 0) {
		return respond(shell, "audio_sample", err, NULL);
	}
	err = sensors_audio_read(verification_audio, ARRAY_SIZE(verification_audio), &count);
	stop_err = sensors_audio_stop();
	if (stop_err != 0) {
		return respond(shell, "audio_sample", stop_err, NULL);
	}
	if (err != 0) {
		return respond(shell, "audio_sample", err, NULL);
	}
	for (size_t i = 0; i < count; i++) {
		int32_t value = verification_audio[i];
		uint32_t magnitude = value < 0 ? -value : value;

		peak = MAX(peak, magnitude);
	}
	snprintk(data, sizeof(data), "samples:%u,expected:%u,peak:%u", (unsigned int)count,
		 (unsigned int)ARRAY_SIZE(verification_audio), peak);
	return respond(shell, "audio_sample", 0, data);
}

/** @brief Report the initial EASNFW-CLOUD readiness polling state. */
static int cloud_readiness_status(const struct shell *shell, size_t argc, char **argv)
{
	enum cloud_readiness_state state;
	const char *data;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "cloud_readiness_status", -EINVAL, NULL);
	}
	if (cloud_readiness_verification_failure_seen()) {
		return respond(shell, "cloud_readiness_status", 0, "start_failed");
	}
	state = cloud_readiness_get();
	switch (state) {
	case CLOUD_READINESS_NOT_STARTED:
		data = "not_started";
		break;
	case CLOUD_READINESS_WAITING:
		data = "waiting";
		break;
	case CLOUD_READINESS_REACHED:
		data = "ready";
		break;
	default:
		return respond(shell, "cloud_readiness_status", -EIO, NULL);
	}
	return respond(shell, "cloud_readiness_status", 0, data);
}

/** @brief Report EASNFW-CLOUD connectivity and UTC status over IFL. */
static int cloud_status(const struct shell *shell, size_t argc, char **argv)
{
	struct cloud_connectivity_status status;
	char data[100];

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "cloud_status", -EINVAL, NULL);
	}
	if (ifl_cloud_status_get(&status, &shell_tx_result) != 0) {
		return respond(shell, "cloud_status", -EIO, NULL);
	}
	snprintk(data, sizeof(data), "state:%d,error:%d,utc_valid:%u,utc_ms:%lld,source:%u",
		 status.state, status.error, status.utc_valid,
		 (long long)status.utc_ms, (unsigned int)status.utc_source);
	return respond(shell, "cloud_status", 0, data);
}

/** @brief Queue a firmware-information command on the selected firmware. */
static int ifl_async_info(const struct shell *shell, size_t argc, char **argv)
{
	enum ifl_tx_request_status status = IFL_TX_REQ_STATUS_INVALID_PARAM;
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_async_info", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = verification_send_fw_info_async(&status);
	} else {
		err = cloud_verification(VERIFICATION_ASYNC_FW_INFO);
		if (err == 0) {
			status = (enum ifl_tx_request_status)shell_tx_result.response[1];
		}
	}
	if (err != 0 || status != IFL_TX_REQ_STATUS_SUCCESS) {
		return respond(shell, "ifl_async_info", err != 0 ? err : -EIO, NULL);
	}
	return respond(shell, "ifl_async_info", 0, NULL);
}

/** @brief Report receive buffer handoff counters. */
static int ifl_uart_buffers(const struct shell *shell, size_t argc, char **argv)
{
	struct ifl_uart_buffer_stats stats = {0};
	char data[80];
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_uart_buffers", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		ifl_uart_buffer_stats_get(&stats);
	} else {
		err = cloud_verification(VERIFICATION_UART_BUFFERS);
		if (err != 0) {
			return respond(shell, "ifl_uart_buffers", err, NULL);
		}
		for (size_t i = 0; i < 4; ++i) {
			stats.given |= (uint32_t)shell_tx_result.response[1 + i] << (8 * i);
			stats.released |= (uint32_t)shell_tx_result.response[5 + i] << (8 * i);
			stats.reused |= (uint32_t)shell_tx_result.response[9 + i] << (8 * i);
		}
	}
	snprintk(data, sizeof(data), "given:%u,released:%u,reused:%u",
		 (unsigned int)stats.given, (unsigned int)stats.released,
		 (unsigned int)stats.reused);
	return respond(shell, "ifl_uart_buffers", 0, data);
}

/** @brief Exercise a UART event path on the selected firmware. */
static int ifl_uart_event(const struct shell *shell, size_t argc, char **argv)
{
	enum ifl_uart_verification_event event;
	uint8_t operation;
	int err;

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_uart_event", -EINVAL, NULL);
	}
	if (strcmp(argv[2], "stopped") == 0) {
		event = IFL_UART_VERIFY_RX_STOPPED;
		operation = VERIFICATION_UART_RX_STOPPED;
	} else if (strcmp(argv[2], "disabled") == 0) {
		event = IFL_UART_VERIFY_RX_DISABLED;
		operation = VERIFICATION_UART_RX_DISABLED;
	} else if (strcmp(argv[2], "aborted") == 0) {
		event = IFL_UART_VERIFY_TX_ABORTED;
		operation = VERIFICATION_UART_TX_ABORTED;
	} else {
		return respond(shell, "ifl_uart_event", -EINVAL, NULL);
	}
	err = strcmp(argv[1], "sensor") == 0 ? ifl_uart_verify_event(event) :
						cloud_verification(operation);
	return respond(shell, "ifl_uart_event", err, NULL);
}

/** @brief Exercise a dropped acknowledgement or response on the selected firmware. */
static int ifl_fault(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t response[7];
	const uint8_t *result = response;
	size_t len;
	uint8_t operation;
	char data[96];
	int err;

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_fault", -EINVAL, NULL);
	}
	if (strcmp(argv[2], "ack-once") == 0) {
		operation = VERIFICATION_DROP_ACK_ONCE;
	} else if (strcmp(argv[2], "response-once") == 0) {
		operation = VERIFICATION_DROP_RESPONSE_ONCE;
	} else if (strcmp(argv[2], "ack-all") == 0) {
		operation = VERIFICATION_DROP_ACK_ALL;
	} else if (strcmp(argv[2], "response-all") == 0) {
		operation = VERIFICATION_DROP_RESPONSE_ALL;
	} else {
		return respond(shell, "ifl_fault", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = verification_handle(operation, response, sizeof(response), &len) ==
		      IFL_STAT__OK ? 0 : -EIO;
		if (err == 0 && !verification_response_valid(operation, response, len)) {
			err = -EBADMSG;
		}
	} else {
		err = cloud_verification(operation);
		result = shell_tx_result.response;
	}
	if (err != 0) {
		return respond(shell, "ifl_fault", err, NULL);
	}
	snprintk(data, sizeof(data), "attempts:%u,dropped:%u,ack_timeout:%u,"
		 "acked:%u,accepted:%u,response_timeout:%u",
		 result[1], result[2], result[3], result[4], result[5], result[6]);
	return respond(shell, "ifl_fault", 0, data);
}

/** @brief Arm or inspect a simulated receive-chunk queue-full loss. */
static int ifl_chunk_fault(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t response[11];
	const uint8_t *result = response;
	size_t len;
	uint8_t operation;
	uint64_t loss_count = 0;
	char data[64];
	int err;

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_chunk_fault", -EINVAL, NULL);
	}
	if (strcmp(argv[2], "arm") == 0) {
		operation = VERIFICATION_RX_DROP_ARM;
	} else if (strcmp(argv[2], "status") == 0) {
		operation = VERIFICATION_RX_DROP_STATUS;
	} else {
		return respond(shell, "ifl_chunk_fault", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = verification_handle(operation, response, sizeof(response), &len) ==
		      IFL_STAT__OK ? 0 : -EIO;
		if (err == 0 && !verification_response_valid(operation, response, len)) {
			err = -EBADMSG;
		}
	} else {
		err = cloud_verification(operation);
		result = shell_tx_result.response;
	}
	if (err != 0) {
		return respond(shell, "ifl_chunk_fault", err, NULL);
	}
	if (operation == VERIFICATION_RX_DROP_ARM) {
		return respond(shell, "ifl_chunk_fault", 0, "armed:1");
	}
	for (size_t i = 0; i < 8; ++i) {
		loss_count |= (uint64_t)result[3 + i] << (8 * i);
	}
	snprintk(data, sizeof(data), "armed:%u,dropped:%u,loss:%llu",
		 result[1], result[2], (unsigned long long)loss_count);
	return respond(shell, "ifl_chunk_fault", 0, data);
}

/** @brief Control a bounded IFL burst or receiver-load measurement. */
static int ifl_stress(const struct shell *shell, size_t argc, char **argv)
{
	static const char *const names[] = {
		"begin", "begin-load", "send", "send-small", "status", "end",
	};
	uint8_t request[] = { VERIFICATION_IFL_STRESS, 0 };
	uint8_t response[IFL_STRESS_STATUS_SIZE];
	const uint8_t *result = response;
	size_t length;
	char data[300];
	int err;

	if (argc != 3 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "ifl_stress", -EINVAL, NULL);
	}
	for (request[1] = 0; request[1] < ARRAY_SIZE(names); ++request[1]) {
		if (strcmp(argv[2], names[request[1]]) == 0) {
			break;
		}
	}
	if (request[1] == ARRAY_SIZE(names)) {
		return respond(shell, "ifl_stress", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		err = verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &length) == IFL_STAT__OK ?
		      0 : -EIO;
		if (err == 0 && !verification_response_valid(request[0], response, length)) {
			err = -EBADMSG;
		}
	} else {
		err = cloud_verification_request(request, sizeof(request));
		result = shell_tx_result.response;
	}
	if (err != 0) {
		return respond(shell, "ifl_stress", err, NULL);
	}
	snprintk(data, sizeof(data),
		 "flags:%u,sent:%u,send_ms:%u,send_err:%d,received:%u,"
		 "sequence_err:%u,payload_err:%u,parser_err:%u,delay_us:%u,peak:%u,"
		 "loss:%llu,load_runs:%u,load_us:%llu",
		 result[1], sys_get_le32(result + 2U), sys_get_le32(result + 6U),
		 (int32_t)sys_get_le32(result + 10U), sys_get_le32(result + 14U),
		 sys_get_le32(result + 18U), sys_get_le32(result + 22U),
		 sys_get_le32(result + 26U), sys_get_le32(result + 30U),
		 sys_get_le32(result + 34U),
		 (unsigned long long)sys_get_le64(result + 38U),
		 sys_get_le32(result + 46U),
		 (unsigned long long)sys_get_le64(result + 50U));
	return respond(shell, "ifl_stress", 0, data);
}

/** @brief Query the experimental EASNFW-CLOUD update worker. */
static int cloud_update_status(const struct shell *shell, size_t argc, char **argv)
{
	char id[2U * FW_RECEIVER_ID_SIZE + 1U];
	char data[160];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "cloud_update_status", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_UPDATE_WORKER_STATUS);
	if (err != 0) {
		return respond(shell, "cloud_update_status", err, NULL);
	}
	if (bin2hex(shell_tx_result.response + 4U, FW_RECEIVER_ID_SIZE, id, sizeof(id)) !=
	    2U * FW_RECEIVER_ID_SIZE) {
		return respond(shell, "cloud_update_status", -EIO, NULL);
	}
	snprintk(data, sizeof(data), "phase:%u,target:%u,cancelling:%u,id:%s,offset:%u,length:%u,error:%d,cancel_result:%d",
		 shell_tx_result.response[1], shell_tx_result.response[2],
		 shell_tx_result.response[3], id, sys_get_le32(shell_tx_result.response + 20U),
		 sys_get_le32(shell_tx_result.response + 24U),
		 (int32_t)sys_get_le32(shell_tx_result.response + 28U),
		 (int32_t)sys_get_le32(shell_tx_result.response + 32U));
	return respond(shell, "cloud_update_status", 0, data);
}

/** @brief Query the persisted EASNFW-CLOUD update attempt. */
static int cloud_update_attempt(const struct shell *shell, size_t argc, char **argv)
{
	const uint8_t *response;
	char id[2U * FW_RECEIVER_ID_SIZE + 1U];
	char data[160];
	int err;

	ARG_UNUSED(argv);
	if (argc != 1) {
		return respond(shell, "cloud_update_attempt", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_UPDATE_ATTEMPT_STATUS);
	if (err != 0) {
		return respond(shell, "cloud_update_attempt", err, NULL);
	}
	response = shell_tx_result.response;
	err = (int32_t)sys_get_le32(response + 35U);
	if (err != 0) {
		shell_error(shell, "Cannot read update attempt: %d", err);
		return respond(shell, "cloud_update_attempt", err, NULL);
	}
	if (bin2hex(response + 3U, FW_RECEIVER_ID_SIZE, id, sizeof(id)) !=
	    2U * FW_RECEIVER_ID_SIZE) {
		return respond(shell, "cloud_update_attempt", -EIO, NULL);
	}
	snprintk(data, sizeof(data),
		 "state:%u,target:%u,id:%s,previous:%u.%u.%u+%u,candidate:%u.%u.%u+%u",
		 response[1], response[2], id, response[19], response[20],
		 sys_get_le16(response + 21U), sys_get_le32(response + 23U),
		 response[27], response[28], sys_get_le16(response + 29U),
		 sys_get_le32(response + 31U));
	return respond(shell, "cloud_update_attempt", 0, data);
}

/** @brief Request cancellation using the current EASNFW-CLOUD boot token. */
static int cloud_update_cancel(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[1U + VERIFICATION_RESET_TOKEN_SIZE + FW_RECEIVER_ID_SIZE] = {
		VERIFICATION_UPDATE_WORKER_CANCEL,
	};
	int err;

	if (argc != 3 || strlen(argv[1]) != 2U * VERIFICATION_RESET_TOKEN_SIZE ||
	    strlen(argv[2]) != 2U * FW_RECEIVER_ID_SIZE ||
	    hex2bin(argv[1], strlen(argv[1]), request + 1U, VERIFICATION_RESET_TOKEN_SIZE) !=
		    VERIFICATION_RESET_TOKEN_SIZE ||
	    hex2bin(argv[2], strlen(argv[2]), request + 1U + VERIFICATION_RESET_TOKEN_SIZE,
		    FW_RECEIVER_ID_SIZE) != FW_RECEIVER_ID_SIZE) {
		return respond(shell, "cloud_update_cancel", -EINVAL, NULL);
	}
	err = cloud_verification_request(request, sizeof(request));
	return respond(shell, "cloud_update_cancel", err, NULL);
}

/** @brief Query an update receiver through EASNFW-CLOUD. */
static int update_receiver_status(const struct shell *shell, size_t argc,
				  const char *command, uint8_t operation)
{
	char data[96];
	int err;

	if (argc != 1) {
		return respond(shell, command, -EINVAL, NULL);
	}
	err = cloud_verification(operation);
	if (err != 0) {
		return respond(shell, command, err, NULL);
	}
	snprintk(data, sizeof(data), "version:%u.%u.%u+%u,phase:%u,offset:%u,error:%d,confirmed:%u",
		 shell_tx_result.response[1], shell_tx_result.response[2],
		 sys_get_le16(shell_tx_result.response + 3U),
		 sys_get_le32(shell_tx_result.response + 5U), shell_tx_result.response[9],
		 sys_get_le32(shell_tx_result.response + 10U),
		 (int32_t)sys_get_le32(shell_tx_result.response + 14U),
		 shell_tx_result.response[18]);
	return respond(shell, command, 0, data);
}

/** @brief Query EASNFW-SENSOR's receiver through the peer client. */
static int update_peer_status(const struct shell *shell, size_t argc, char **argv)
{
	ARG_UNUSED(argv);
	return update_receiver_status(shell, argc, "update_peer_status",
				      VERIFICATION_UPDATE_PEER_STATUS);
}

/** @brief Query EASNFW-CLOUD's experimental local receiver. */
static int update_local_status(const struct shell *shell, size_t argc, char **argv)
{
	ARG_UNUSED(argv);
	return update_receiver_status(shell, argc, "update_local_status",
				      VERIFICATION_UPDATE_LOCAL_STATUS);
}

/** @brief Exercise EASNFW-CLOUD's update-pause client using an encoded request. */
static int update_pause(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[1U + VERIFICATION_RESET_TOKEN_SIZE + 1U + FW_RECEIVER_ID_SIZE + 4U];
	const size_t header = 1U + VERIFICATION_RESET_TOKEN_SIZE;
	char data[80];
	size_t len;
	int err;

	if (argc != 2 || strlen(argv[1]) % 2U != 0 ||
	    strlen(argv[1]) < 2U * (1U + FW_RECEIVER_ID_SIZE) ||
	    strlen(argv[1]) > 2U * (1U + FW_RECEIVER_ID_SIZE + 4U)) {
		return respond(shell, "update_pause", -EINVAL, NULL);
	}
	len = hex2bin(argv[1], strlen(argv[1]), request + header, sizeof(request) - header);
	if (len != strlen(argv[1]) / 2U || request[header] > IFL_UPDATE_QUIESCE_SCAN ||
	    len != 1U + FW_RECEIVER_ID_SIZE +
			   (request[header] == IFL_UPDATE_QUIESCE_ACQUIRE ? 4U : 0U)) {
		return respond(shell, "update_pause", -EINVAL, NULL);
	}
	err = cloud_verification(VERIFICATION_RESET_TOKEN);
	if (err != 0) {
		return respond(shell, "update_pause", err, NULL);
	}
	request[0] = VERIFICATION_UPDATE_QUIESCE;
	memcpy(request + 1U, shell_tx_result.response + 1U, VERIFICATION_RESET_TOKEN_SIZE);
	err = cloud_verification_request(request, header + len);
	if (err != 0 || shell_tx_result.response[1] != request[header]) {
		return respond(shell, "update_pause", err != 0 ? err : -EBADMSG, NULL);
	}
	snprintk(data, sizeof(data), "result:%d,flags:%u,scan_error:%d",
		 (int32_t)sys_get_le32(shell_tx_result.response + 2U),
		 shell_tx_result.response[6],
		 (int32_t)sys_get_le32(shell_tx_result.response + 7U));
	return respond(shell, "update_pause", 0, data);
}

/** @brief Forward a verification-only simulated-update producer request. */
static int cloud_mock_update(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[2U + VERIFICATION_RESET_TOKEN_SIZE + FW_RECEIVER_ID_SIZE + 4U + 64U];
	char id[2U * FW_RECEIVER_ID_SIZE + 1U];
	char token[2U * VERIFICATION_RESET_TOKEN_SIZE + 1U];
	char data[160];
	size_t len;
	int err;

	if (argc != 2 || strlen(argv[1]) == 0 || strlen(argv[1]) % 2U != 0 ||
	    strlen(argv[1]) > 2U * (sizeof(request) - 1U)) {
		return respond(shell, "cloud_mock_update", -EINVAL, NULL);
	}
	request[0] = VERIFICATION_MOCK_UPDATE;
	len = hex2bin(argv[1], strlen(argv[1]), request + 1U, sizeof(request) - 1U);
	if (len != strlen(argv[1]) / 2U) {
		return respond(shell, "cloud_mock_update", -EINVAL, NULL);
	}
	err = cloud_verification_request(request, len + 1U);
	if (err != 0 || shell_tx_result.response[1] != request[1]) {
		return respond(shell, "cloud_mock_update", err != 0 ? err : -EBADMSG, NULL);
	}
	if (bin2hex(shell_tx_result.response + 4U, FW_RECEIVER_ID_SIZE, id, sizeof(id)) !=
		    2U * FW_RECEIVER_ID_SIZE ||
	    bin2hex(shell_tx_result.response + 30U, VERIFICATION_RESET_TOKEN_SIZE,
		    token, sizeof(token)) != 2U * VERIFICATION_RESET_TOKEN_SIZE) {
		return respond(shell, "cloud_mock_update", -EIO, NULL);
	}
	snprintk(data, sizeof(data), "active:%u,complete:%u,id:%s,offset:%u,queued:%u,error:%d,token:%s",
		 shell_tx_result.response[2], shell_tx_result.response[3], id,
		 sys_get_le32(shell_tx_result.response + 20U),
		 sys_get_le16(shell_tx_result.response + 24U),
		 (int32_t)sys_get_le32(shell_tx_result.response + 26U), token);
	return respond(shell, "cloud_mock_update", 0, data);
}

/** @brief Decode and write a firmware image fragment from a shell command. */
static int fw_img_data(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t data[VERIFICATION_UPLOAD_FRAGMENT_SIZE];
	uint8_t request[VERIFICATION_UPLOAD_WRITE_HEADER_SIZE +
			VERIFICATION_UPLOAD_FRAGMENT_SIZE];
	struct verification_upload_status status;
	char *end;
	unsigned long offset;
	size_t len;
	int err;

	if (argc != 4 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0) ||
	    strlen(argv[2]) == 0 || strlen(argv[2]) > sizeof(data) * 2 ||
	    strlen(argv[2]) % 2 != 0) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	errno = 0;
	offset = strtoul(argv[3], &end, 10);
	if (errno != 0 || *argv[3] == '\0' || *end != '\0' || argv[3][0] == '-') {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	len = hex2bin(argv[2], strlen(argv[2]), data, sizeof(data));
	if (len != strlen(argv[2]) / 2) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		return respond(shell, "fw_img_data",
			       fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, offset, data, len),
			       NULL);
	}
	if (offset > UINT32_MAX || len > UINT32_MAX - offset) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	if (offset == 0) {
		cloud_upload_active = false;
		err = cloud_upload_status(cloud_upload_boot, &status);
		if (err != 0 || status.phase == VERIFICATION_UPLOAD_BUSY) {
			return respond(shell, "fw_img_data", err != 0 ? err : -EBUSY, NULL);
		}
		memcpy(cloud_upload_previous, status.session, sizeof(cloud_upload_previous));
		err = sys_csrand_get(cloud_upload_session, sizeof(cloud_upload_session));
		if (err != 0) {
			return respond(shell, "fw_img_data", err, NULL);
		}
	} else if (!cloud_upload_active) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	request[0] = VERIFICATION_UPLOAD_WRITE;
	memcpy(request + 1, cloud_upload_boot, sizeof(cloud_upload_boot));
	memcpy(request + 1 + VERIFICATION_RESET_TOKEN_SIZE, cloud_upload_previous,
	       sizeof(cloud_upload_previous));
	memcpy(request + 1 + 2 * VERIFICATION_RESET_TOKEN_SIZE, cloud_upload_session,
	       sizeof(cloud_upload_session));
	for (size_t i = 0; i < 4; ++i) {
		request[1 + 3 * VERIFICATION_RESET_TOKEN_SIZE + i] = (uint8_t)(offset >> (8 * i));
	}
	memcpy(request + VERIFICATION_UPLOAD_WRITE_HEADER_SIZE, data, len);
	err = cloud_verification_request(request, VERIFICATION_UPLOAD_WRITE_HEADER_SIZE + len);
	if (err != 0) {
		LOG_WRN("Fragment request failed; checking upload status");
	}
	cloud_upload_active = true;
	err = cloud_upload_wait(VERIFICATION_UPLOAD_READY, (uint32_t)(offset + len),
				data, len);
	return respond(shell, "fw_img_data", err, NULL);
}

/** @brief Handle the test upgrade request shell command. */
static int fw_upgrade(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[1 + 2 * VERIFICATION_RESET_TOKEN_SIZE];
	struct verification_upload_status status;
	uint8_t boot[VERIFICATION_RESET_TOKEN_SIZE];
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "fw_upgrade", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "sensor") == 0) {
		return respond(shell, "fw_upgrade",
			       fw_upgrade_request(FW_UPGRADE_OWNER_VERIFICATION), NULL);
	}
	if (!cloud_upload_active) {
		return respond(shell, "fw_upgrade", -EINVAL, NULL);
	}
	err = cloud_upload_status(boot, &status);
	if (err != 0 || memcmp(boot, cloud_upload_boot, sizeof(boot)) != 0 ||
	    memcmp(status.session, cloud_upload_session, sizeof(status.session)) != 0) {
		return respond(shell, "fw_upgrade", err != 0 ? err : -ESTALE, NULL);
	}
	request[0] = VERIFICATION_UPLOAD_UPGRADE;
	memcpy(request + 1, cloud_upload_boot, sizeof(cloud_upload_boot));
	memcpy(request + 1 + VERIFICATION_RESET_TOKEN_SIZE, cloud_upload_session,
	       sizeof(cloud_upload_session));
	err = cloud_verification_request(request, sizeof(request));
	if (err != 0) {
		LOG_WRN("Upgrade request failed; checking upload status");
	}
	err = cloud_upload_wait(VERIFICATION_UPLOAD_PENDING, status.next_offset, NULL, 0);
	return respond(shell, "fw_upgrade", err, NULL);
}

/** @brief Respond to the reset shell command and reboot. */
static int reset(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t request[1 + VERIFICATION_RESET_TOKEN_SIZE];
	int64_t deadline;
	int err;

	if (argc != 2 || (strcmp(argv[1], "sensor") != 0 &&
			  strcmp(argv[1], "cloud") != 0)) {
		return respond(shell, "reset", -EINVAL, NULL);
	}
	if (strcmp(argv[1], "cloud") == 0) {
		err = cloud_verification(VERIFICATION_RESET_TOKEN);
		if (err != 0) {
			return respond(shell, "reset", err, NULL);
		}
		request[0] = VERIFICATION_RESET;
		memcpy(request + 1, shell_tx_result.response + 1, VERIFICATION_RESET_TOKEN_SIZE);
		err = cloud_verification_request(request, sizeof(request));
		if (err != 0) {
			return respond(shell, "reset", err, NULL);
		}
		/* MCUboot may need to swap a full image before the peer can respond. */
		deadline = k_uptime_get() + 90000;
		do {
			k_sleep(K_MSEC(100));
			err = cloud_verification(VERIFICATION_RESET_TOKEN);
			if (err == 0 &&
			    memcmp(request + 1, shell_tx_result.response + 1,
				   VERIFICATION_RESET_TOKEN_SIZE) != 0) {
				return respond(shell, "reset", 0, NULL);
			}
		} while (k_uptime_get() < deadline);
		return respond(shell, "reset", -ETIMEDOUT, NULL);
	}
	respond(shell, "reset", 0, NULL);
	k_sleep(K_MSEC(100));
	sys_reboot(SYS_REBOOT_COLD);
	return 0;
}

SHELL_CMD_REGISTER(print_fw_ver, NULL, "Print firmware version", print_fw_ver);
SHELL_CMD_REGISTER(ifl_status, NULL, "Print IFL status", ifl_status);
SHELL_CMD_REGISTER(ifl_peer, NULL, "Print peer firmware snapshot", ifl_peer);
SHELL_CMD_REGISTER(error_handling_status, NULL, "Check error handling", error_handling_status);
SHELL_CMD_REGISTER(fatal_status, NULL, "Report local fatal error", fatal_status);
SHELL_CMD_REGISTER(diagnostic_status, NULL, "Report local diagnostic snapshot", diagnostic_status);
SHELL_CMD_REGISTER(diagnostic_context, NULL, "Report live diagnostic state", diagnostic_context);
SHELL_CMD_REGISTER(nvs_status, NULL, "Check NVS initialization", nvs_status);
SHELL_CMD_REGISTER(reset_policy_test, NULL, "Verify reset history in RAM", reset_policy_test);
SHELL_CMD_REGISTER(peer_stop_test, NULL, "Request peer acquisition stop", peer_stop_test);
SHELL_CMD_REGISTER(debug_delivery_test, NULL, "Queue synthetic fatal diagnostic", debug_delivery_test);
SHELL_CMD_REGISTER(debug_delivery_status, NULL, "Report synthetic debug acknowledgment", debug_delivery_status);
SHELL_CMD_REGISTER(fatal_test, NULL, "Inject, inspect or clear isolated fatal diagnostics", fatal_test);
SHELL_CMD_REGISTER(fatal_reset_test, NULL, "Inject or inspect an isolated recovery reset", fatal_reset_test);
SHELL_CMD_REGISTER(fatal_delivery_status, NULL, "Report injected fatal acknowledgment", fatal_delivery_status);
SHELL_CMD_REGISTER(acquisition_status, NULL, "Report acquisition stop latch", acquisition_status);
SHELL_CMD_REGISTER(cloud_power_on_status, NULL, "Report simulated power-on state", cloud_power_on_status);
SHELL_CMD_REGISTER(sensor_power_on_status, NULL, "Report local simulated power-on state", sensor_power_on_status);
SHELL_CMD_REGISTER(mass_storage_status, NULL, "Check SD filesystem", mass_storage_status);
SHELL_CMD_REGISTER(record_storage_test, NULL, "Verify disposable record", record_storage_test);
SHELL_CMD_REGISTER(record_delivery_test, NULL, "Verify simulated record delivery", record_delivery_test);
SHELL_CMD_REGISTER(record_capture_test, NULL, "Capture disposable record", record_capture_test);
SHELL_CMD_REGISTER(special_info, NULL, "Report special workload configuration", special_info);
SHELL_CMD_REGISTER(special_capture, NULL, "Capture record for download", special_capture);
SHELL_CMD_REGISTER(special_read, NULL, "Read captured record", special_read);
SHELL_CMD_REGISTER(special_cleanup, NULL, "Remove special record", special_cleanup);
SHELL_CMD_REGISTER(special_task, NULL, "Run profiling workload", special_task);
SHELL_CMD_REGISTER(periodic_capture_test, NULL, "Capture a UTC-timestamped disposable record", periodic_capture_test);
SHELL_CMD_REGISTER(sensors_status, NULL, "Check sensor initialization", sensors_status);
SHELL_CMD_REGISTER(environment_sample, NULL, "Read environmental sensor", environment_sample);
SHELL_CMD_REGISTER(audio_sample, NULL, "Capture microphone block", audio_sample);
SHELL_CMD_REGISTER(cloud_readiness_status, NULL, "Report initial cloud readiness", cloud_readiness_status);
SHELL_CMD_REGISTER(cloud_status, NULL, "Report EASNFW-CLOUD connectivity", cloud_status);
SHELL_CMD_REGISTER(ifl_async_info, NULL, "Queue firmware information", ifl_async_info);
SHELL_CMD_REGISTER(ifl_uart_buffers, NULL, "Print IFL receive buffer counters", ifl_uart_buffers);
SHELL_CMD_REGISTER(ifl_uart_event, NULL, "Exercise IFL UART event", ifl_uart_event);
SHELL_CMD_REGISTER(ifl_fault, NULL, "Exercise an IFL reply loss", ifl_fault);
SHELL_CMD_REGISTER(ifl_chunk_fault, NULL, "Inject an IFL receive chunk loss", ifl_chunk_fault);
SHELL_CMD_REGISTER(ifl_stress, NULL, "Run a bounded IFL receive stress test", ifl_stress);
SHELL_CMD_REGISTER(cloud_mock_update, NULL, "Control simulated update source", cloud_mock_update);
SHELL_CMD_REGISTER(cloud_update_status, NULL, "Report simulated update worker", cloud_update_status);
SHELL_CMD_REGISTER(cloud_update_attempt, NULL, "Report persisted update attempt", cloud_update_attempt);
SHELL_CMD_REGISTER(cloud_update_cancel, NULL, "Cancel simulated update transfer", cloud_update_cancel);
SHELL_CMD_REGISTER(update_peer_status, NULL, "Query peer update receiver", update_peer_status);
SHELL_CMD_REGISTER(update_local_status, NULL, "Query EASNFW-CLOUD update receiver", update_local_status);
SHELL_CMD_REGISTER(update_pause, NULL, "Exercise peer update pause", update_pause);
SHELL_CMD_REGISTER(fw_img_data, NULL, "Write image data", fw_img_data);
SHELL_CMD_REGISTER(fw_upgrade, NULL, "Request firmware upgrade", fw_upgrade);
SHELL_CMD_REGISTER(reset, NULL, "Reset firmware", reset);