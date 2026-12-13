#include "fw_upgrade/fw_upgrade.h"
#include "initialization/initialization.h"
#include "ifl/ifl_uart.h"
#include "verification/upload.h"
#include "verification/verification.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(easnfw_verif_shell, LOG_LEVEL_INF);

/** Allow the peer's injected request to exhaust its configured TX timeouts. */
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
	const struct ifl_tx_params params = {
		.command = IFL_CMD_VERIFICATION,
		.payload = request,
		.payload_len = request_len,
		.max_attempts = fault ? 1 : CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
		.verification_ack_timeout_ms = fault ? VERIFICATION_FAULT_TIMEOUT_MS : 0,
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

static int cloud_verification(uint8_t operation)
{
	return cloud_verification_request(&operation, 1);
}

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
		return respond(shell, "fw_img_data", fw_upgrade_write(offset, data, len), NULL);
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
		return respond(shell, "fw_upgrade", fw_upgrade_request(), NULL);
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
SHELL_CMD_REGISTER(ifl_async_info, NULL, "Queue firmware information", ifl_async_info);
SHELL_CMD_REGISTER(ifl_uart_buffers, NULL, "Print IFL receive buffer counters", ifl_uart_buffers);
SHELL_CMD_REGISTER(ifl_uart_event, NULL, "Exercise IFL UART event", ifl_uart_event);
SHELL_CMD_REGISTER(ifl_fault, NULL, "Exercise an IFL reply loss", ifl_fault);
SHELL_CMD_REGISTER(ifl_chunk_fault, NULL, "Inject an IFL receive chunk loss", ifl_chunk_fault);
SHELL_CMD_REGISTER(fw_img_data, NULL, "Write image data", fw_img_data);
SHELL_CMD_REGISTER(fw_upgrade, NULL, "Request firmware upgrade", fw_upgrade);
SHELL_CMD_REGISTER(reset, NULL, "Reset firmware", reset);