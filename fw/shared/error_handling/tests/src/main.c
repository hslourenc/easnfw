/**
 * @file main.c
 * @brief Test shared error handling and reset history.
 */
#include "error_handling/error_handling.h"
#include "error_handling/diagnostic_message.h"
#include "error_handling/diagnostic_store.h"
#include "error_handling/error_policy.h"
#include "ifl/ifl.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/logging/log_output.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

static int prepare_result;
static bool reset_allowed;
static unsigned int prepare_calls;
static unsigned int verification_prepare_calls;
static unsigned int reboot_calls;
static unsigned int notify_calls;
static unsigned int publish_calls;
static int published_persist_error;
static struct error_diagnostic published_snapshot;
static int diagnostic_write_result;
static atomic_t stop_calls;
static uint8_t diagnostic[48];
static size_t diagnostic_length;
static uint8_t verification_diagnostic[48];
static size_t verification_diagnostic_length;
static atomic_t pause_verification_notify;
static atomic_t observe_real_publication;
extern atomic_t error_handling_first_fatal;
extern atomic_t error_handling_verification_state;
extern struct k_sem error_handling_fatal_sem;
K_SEM_DEFINE(diagnostic_written, 0, 1);
K_SEM_DEFINE(diagnostic_published, 0, 1);
K_SEM_DEFINE(notify_paused, 0, 1);
K_SEM_DEFINE(notify_resume, 0, 1);
K_SEM_DEFINE(real_published, 0, 1);
K_SEM_DEFINE(nonfatal_logged, 0, 1);

static char nonfatal_log[128];
static size_t nonfatal_log_length;
static uint32_t nonfatal_log_level;
static uint8_t log_buffer[128];

/** @brief Collect the formatted log output for the nonfatal-error test. */
static int capture_log_output(uint8_t *data, size_t length, void *ctx)
{
	size_t remaining = sizeof(nonfatal_log) - 1U - nonfatal_log_length;
	size_t count = MIN(length, remaining);

	ARG_UNUSED(ctx);
	memcpy(nonfatal_log + nonfatal_log_length, data, count);
	nonfatal_log_length += count;
	nonfatal_log[nonfatal_log_length] = '\0';
	return (int)length;
}

LOG_OUTPUT_DEFINE(nonfatal_log_output, capture_log_output, log_buffer, sizeof(log_buffer));

/** @brief Capture logs from the shared Error Handling Thread. */
static void capture_log(const struct log_backend *const backend, union log_msg_generic *message)
{
	struct log_msg *msg = &message->log;
	const char *source = log_source_name_get(log_msg_get_domain(msg),
						 log_msg_get_source_id(msg));

	ARG_UNUSED(backend);
	if (source == NULL || strcmp(source, "easnfw_error_handling") != 0) {
		return;
	}
	nonfatal_log_level = log_msg_get_level(msg);
	log_output_msg_process(&nonfatal_log_output, msg, 0);
	k_sem_give(&nonfatal_logged);
}

static const struct log_backend_api capture_log_api = {
	.process = capture_log,
};

LOG_BACKEND_DEFINE(nonfatal_log_backend, capture_log_api, false);

/** @brief Provide the diagnostic context get test fixture. */
void diagnostic_context_get(struct diagnostic_context *context)
{
	context->component = DIAGNOSTIC_COMPONENT_SENSOR;
	context->sensor.mass_storage_state = 2;
	context->sensor.sensors_state = 1;
	context->sensor.cloud_readiness_state = 0;
	context->sensor.acquisition_stopped = 1;
}

/** @brief Provide the reset store prepare test fixture. */
int reset_store_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
			uint32_t error, bool *allowed)
{
	ARG_UNUSED(uptime_ms);
	zassert_equal(min_interval_ms, CONFIG_BOUNDED_RESET_MIN_INTERVAL);
	zassert_equal(error, ERR_SENSORS_INIT_FAILED);
	prepare_calls++;
	*allowed = reset_allowed;
	return prepare_result;
}

/** @brief Provide the reset store verification prepare test fixture. */
int reset_store_verification_prepare(uint64_t uptime_ms, uint64_t min_interval_ms,
				     uint32_t error, bool *allowed)
{
	ARG_UNUSED(uptime_ms);
	zassert_equal(min_interval_ms, CONFIG_BOUNDED_RESET_MIN_INTERVAL);
	zassert_equal(error, ERR_SENSORS_INIT_FAILED);
	verification_prepare_calls++;
	*allowed = reset_allowed;
	return prepare_result;
}

/** @brief Provide the test wrapper for error policy reboot. */
void __wrap_error_policy_reboot(void)
{
	zassert_true(notify_calls > 0);
	reboot_calls++;
}

/** @brief Provide the test wrapper for error handling notify peer. */
void __wrap_error_handling_notify_peer(void)
{
	notify_calls++;
	if (atomic_cas(&pause_verification_notify, 1, 0)) {
		k_sem_give(&notify_paused);
		zassert_ok(k_sem_take(&notify_resume, K_SECONDS(2)));
	}
}

/** @brief Provide the ifl init status get test fixture. */
enum ifl_init_status ifl_init_status_get(void)
{
	return IFL_INIT_STATUS_SUCCESS;
}

/** @brief Provide the nvs store write test fixture. */
int nvs_store_write(enum nvs_store_entry id, const void *data, size_t length)
{
	uint8_t *destination;
	size_t *stored_length;

	zassert_true(id == NVS_STORE_DIAGNOSTIC || id == NVS_STORE_VERIFICATION_DIAGNOSTIC);
	destination = id == NVS_STORE_DIAGNOSTIC ? diagnostic : verification_diagnostic;
	stored_length = id == NVS_STORE_DIAGNOSTIC ? &diagnostic_length :
						     &verification_diagnostic_length;
	zassert_equal(length, sizeof(diagnostic));
	if (diagnostic_write_result != 0) {
		return diagnostic_write_result;
	}
	memcpy(destination, data, length);
	*stored_length = length;
	k_sem_give(&diagnostic_written);
	return 0;
}

/** @brief Provide the nvs store read test fixture. */
int nvs_store_read(enum nvs_store_entry id, void *data, size_t length)
{
	const uint8_t *source;
	size_t stored_length;

	zassert_true(id == NVS_STORE_DIAGNOSTIC || id == NVS_STORE_VERIFICATION_DIAGNOSTIC);
	source = id == NVS_STORE_DIAGNOSTIC ? diagnostic : verification_diagnostic;
	stored_length = id == NVS_STORE_DIAGNOSTIC ? diagnostic_length :
						     verification_diagnostic_length;
	if (length != stored_length) {
		return -EBADMSG;
	}
	memcpy(data, source, length);
	return 0;
}

/** @brief Provide the error handling on fatal test fixture. */
void error_handling_on_fatal(void)
{
	atomic_inc(&stop_calls);
}

/** @brief Provide the error handling publish diagnostic test fixture. */
int error_handling_publish_diagnostic(const struct error_diagnostic *snapshot, int persist_error)
{
	bool observe_real = snapshot->error == ERR_NVS_INIT_FAILED &&
			    atomic_get(&observe_real_publication);

	publish_calls++;
	published_snapshot = *snapshot;
	published_persist_error = persist_error;
	k_sem_give(&diagnostic_published);
	if (observe_real) {
		k_sem_give(&real_published);
	}
	return 0;
}

ZTEST(error_handling, test_classification)
{
	enum error_policy policy;

	for (int error = 0; error < ERR_COUNT; error++) {
		zassert_ok(error_policy_get((enum easnfw_error)error, &policy));
	}
	zassert_ok(error_policy_get(ERR_NVS_INIT_FAILED, &policy));
	zassert_equal(policy, ERROR_POLICY_FATAL_DIAGNOSTIC);
	zassert_ok(error_policy_get(ERR_SENSORS_INIT_FAILED, &policy));
	zassert_equal(policy, ERROR_POLICY_FATAL_RESET);
	zassert_ok(error_policy_get(ERR_PEER_HANDSHAKE_FAILED, &policy));
	zassert_equal(policy, ERROR_POLICY_NONFATAL);
	zassert_ok(error_policy_get(ERR_ACQUISITION_FAILED, &policy));
	zassert_equal(policy, ERROR_POLICY_FATAL_RESET);
	zassert_ok(error_policy_get(ERR_ACQUISITION_BLOCKED, &policy));
	zassert_equal(policy, ERROR_POLICY_FATAL_DIAGNOSTIC);
	zassert_ok(error_policy_get(ERR_ACQUISITION_BUSY, &policy));
	zassert_equal(policy, ERROR_POLICY_NONFATAL);
	zassert_ok(error_policy_get(ERR_MODEM_INIT_FAILED, &policy));
	zassert_equal(policy, ERROR_POLICY_FATAL_DIAGNOSTIC);
	zassert_equal(error_policy_get(ERR_COUNT, &policy), -EINVAL);
	zassert_equal(error_policy_get(ERR_SENSORS_INIT_FAILED, NULL), -EINVAL);
}

ZTEST(error_handling, test_diagnostic_message_round_trip_and_rejection)
{
	struct error_diagnostic source = {
		.error = ERR_NVS_INIT_FAILED,
		.uptime_ms = UINT64_C(0x1020304050607080),
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context = {
			.component = DIAGNOSTIC_COMPONENT_SENSOR,
			.sensor = {.mass_storage_state = 2, .sensors_state = 1,
				   .cloud_readiness_state = 0, .acquisition_stopped = 1},
		},
	};
	struct error_diagnostic decoded;
	uint8_t message[DIAGNOSTIC_MESSAGE_SIZE];
	const uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE] = {1, 2, 3};
	int persistence;

	zassert_ok(diagnostic_message_encode(&source, -EIO, id, message, sizeof(message)));
	zassert_ok(diagnostic_message_decode(message, sizeof(message), &decoded, &persistence));
	zassert_equal(decoded.error, source.error);
	zassert_equal(decoded.uptime_ms, source.uptime_ms);
	zassert_equal(decoded.ifl_status, source.ifl_status);
	zassert_equal(decoded.context.component, source.context.component);
	zassert_equal(decoded.context.sensor.mass_storage_state, 2);
	zassert_equal(decoded.context.sensor.acquisition_stopped, 1);
	zassert_equal(persistence, -EIO);
	zassert_mem_equal(message + DIAGNOSTIC_MESSAGE_ID_OFFSET, id, sizeof(id));
	zassert_equal(diagnostic_message_decode(message, sizeof(message) - 1, &decoded,
						&persistence), -EBADMSG);
	message[13] = UINT8_MAX;
	zassert_equal(diagnostic_message_decode(message, sizeof(message), &decoded, &persistence),
		      -EBADMSG);
	zassert_equal(diagnostic_message_encode(&source, 1, id, message, sizeof(message)), -EINVAL);
}

ZTEST(error_handling, test_reset_and_diagnostic_fallback)
{
	struct error_diagnostic decoded;
	unsigned int previous_reboots = reboot_calls;
	unsigned int previous_published = publish_calls;

	prepare_result = 0;
	reset_allowed = true;
	error_policy_handle_fatal(ERR_SENSORS_INIT_FAILED);
	zassert_equal(reboot_calls, previous_reboots + 1);
	zassert_equal(publish_calls, previous_published + 1);
	zassert_equal(published_persist_error, 0);
	zassert_equal(published_snapshot.error, ERR_SENSORS_INIT_FAILED);
	zassert_equal(sys_get_le32(diagnostic + 8), ERR_SENSORS_INIT_FAILED);
	zassert_equal(sys_get_le32(diagnostic + 20), IFL_INIT_STATUS_SUCCESS);
	zassert_equal(sys_get_le32(diagnostic + 44), crc32_ieee(diagnostic, 44));
	zassert_ok(diagnostic_store_read(&decoded));
	zassert_equal(decoded.error, ERR_SENSORS_INIT_FAILED);
	zassert_equal(decoded.ifl_status, IFL_INIT_STATUS_SUCCESS);
	zassert_equal(decoded.context.component, DIAGNOSTIC_COMPONENT_SENSOR);
	zassert_equal(decoded.context.sensor.mass_storage_state, 2);
	zassert_equal(decoded.context.sensor.sensors_state, 1);
	zassert_equal(decoded.context.sensor.acquisition_stopped, 1);
	diagnostic[12] ^= 1;
	zassert_equal(diagnostic_store_read(&decoded), -EBADMSG);

	reset_allowed = false;
	error_policy_handle_fatal(ERR_SENSORS_INIT_FAILED);
	zassert_equal(reboot_calls, previous_reboots + 1);
	prepare_result = -EIO;
	reset_allowed = true;
	error_policy_handle_fatal(ERR_SENSORS_INIT_FAILED);
	zassert_equal(reboot_calls, previous_reboots + 1);
	diagnostic_write_result = -EIO;
	error_policy_handle_fatal(ERR_SENSORS_INIT_FAILED);
	zassert_equal(published_persist_error, -EIO);
	diagnostic_write_result = 0;
}

ZTEST(error_handling, test_modem_failure_persists_without_reset)
{
	struct error_diagnostic decoded;
	unsigned int previous_reboots = reboot_calls;
	unsigned int previous_prepare = prepare_calls;
	unsigned int previous_notify = notify_calls;
	unsigned int previous_published = publish_calls;

	error_policy_handle_fatal(ERR_MODEM_INIT_FAILED);
	zassert_equal(reboot_calls, previous_reboots);
	zassert_equal(prepare_calls, previous_prepare);
	zassert_equal(notify_calls, previous_notify + 1);
	zassert_equal(publish_calls, previous_published + 1);
	zassert_equal(published_persist_error, 0);
	zassert_ok(diagnostic_store_read(&decoded));
	zassert_equal(decoded.error, ERR_MODEM_INIT_FAILED);
}

ZTEST(error_handling, test_legacy_and_cloud_diagnostic_snapshots)
{
	struct error_diagnostic snapshot = {
		.error = ERR_NVS_INIT_FAILED,
		.uptime_ms = 123,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context = {
			.component = DIAGNOSTIC_COMPONENT_CLOUD,
			.cloud = {.connectivity_state = 2, .connectivity_error = -5,
				  .utc_valid = 1, .status_error = -7},
		},
	};
	struct error_diagnostic decoded;

	zassert_ok(diagnostic_store_write(&snapshot));
	zassert_ok(diagnostic_store_read(&decoded));
	zassert_equal(decoded.context.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_equal(decoded.context.cloud.connectivity_error, -5);
	zassert_equal(decoded.context.cloud.status_error, -7);
	zassert_equal(decoded.context.cloud.utc_valid, 1);
	snapshot.context.cloud.utc_valid = 2;
	zassert_equal(diagnostic_store_write(&snapshot), -EINVAL);
	snapshot.context.cloud.utc_valid = 1;
	sys_put_le32(2, diagnostic + 36);
	sys_put_le32(crc32_ieee(diagnostic, 44), diagnostic + 44);
	zassert_equal(diagnostic_store_read(&decoded), -EBADMSG);

	sys_put_le32(1, diagnostic + 4);
	sys_put_le32(crc32_ieee(diagnostic, 24), diagnostic + 24);
	diagnostic_length = 28;
	zassert_ok(diagnostic_store_read(&decoded));
	zassert_equal(decoded.error, snapshot.error);
	zassert_equal(decoded.uptime_ms, snapshot.uptime_ms);
	zassert_equal(decoded.context.component, DIAGNOSTIC_COMPONENT_UNKNOWN);
	diagnostic[12] ^= 1;
	zassert_equal(diagnostic_store_read(&decoded), -EBADMSG);
}

ZTEST(error_handling, test_context_wire_format)
{
	struct diagnostic_context input = {
		.component = DIAGNOSTIC_COMPONENT_SENSOR,
		.sensor = {.mass_storage_state = 2, .sensors_state = 1,
			   .cloud_readiness_state = 2, .acquisition_stopped = 1},
	};
	struct diagnostic_context output;
	uint8_t payload[DIAGNOSTIC_CONTEXT_WIRE_SIZE];

	zassert_ok(diagnostic_context_encode(&input, payload, sizeof(payload)));
	zassert_ok(diagnostic_context_decode(payload, sizeof(payload), &output));
	zassert_equal(output.component, input.component);
	zassert_equal(output.sensor.mass_storage_state, 2);
	zassert_equal(output.sensor.cloud_readiness_state, 2);
	zassert_equal(output.sensor.acquisition_stopped, 1);
	zassert_equal(diagnostic_context_decode(payload, sizeof(payload) - 1, &output), -EBADMSG);
	payload[0] = 2;
	zassert_equal(diagnostic_context_decode(payload, sizeof(payload), &output), -EBADMSG);
	payload[0] = 1;
	payload[1] = 99;
	zassert_equal(diagnostic_context_decode(payload, sizeof(payload), &output), -EBADMSG);
	payload[1] = DIAGNOSTIC_COMPONENT_SENSOR;
	sys_put_le32(2, payload + 14);
	zassert_equal(diagnostic_context_decode(payload, sizeof(payload), &output), -EBADMSG);

	input.component = DIAGNOSTIC_COMPONENT_CLOUD;
	input.cloud.connectivity_state = CLOUD_CONNECTIVITY_DISCONNECTED;
	input.cloud.connectivity_error = -EIO;
	input.cloud.utc_valid = 1;
	input.cloud.status_error = -ENODEV;
	zassert_ok(diagnostic_context_encode(&input, payload, sizeof(payload)));
	zassert_ok(diagnostic_context_decode(payload, sizeof(payload), &output));
	zassert_equal(output.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_equal(output.cloud.connectivity_error, -EIO);
	zassert_equal(output.cloud.status_error, -ENODEV);
	sys_put_le32(CLOUD_CONNECTIVITY_MODEM_ERROR + 1, payload + 2);
	zassert_equal(diagnostic_context_decode(payload, sizeof(payload), &output), -EBADMSG);
}

ZTEST(error_handling, test_nonrecoverable_error_never_requests_reset)
{
	unsigned int before = prepare_calls;
	unsigned int previous_reboots = reboot_calls;

	diagnostic_write_result = -EIO;
	error_policy_handle_fatal(ERR_NVS_INIT_FAILED);
	zassert_equal(prepare_calls, before);
	zassert_equal(reboot_calls, previous_reboots);
	diagnostic_write_result = 0;
	error_policy_handle_fatal(ERR_NVS_INIT_FAILED);
	zassert_equal(sys_get_le32(diagnostic + 8), ERR_NVS_INIT_FAILED);
}

ZTEST(error_handling, test_verification_fatal_isolated_storage)
{
	struct error_diagnostic product = {
		.error = ERR_NVS_INIT_FAILED,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context.component = DIAGNOSTIC_COMPONENT_UNKNOWN,
	};
	struct error_diagnostic actual;
	unsigned int previous_prepares = prepare_calls;
	unsigned int previous_reboots = reboot_calls;

	zassert_ok(diagnostic_store_write(&product));
	zassert_ok(error_policy_handle_verification_fatal(ERR_ACQUISITION_BLOCKED));
	zassert_equal(prepare_calls, previous_prepares);
	zassert_equal(reboot_calls, previous_reboots);
	zassert_ok(diagnostic_store_read_verification(&actual));
	zassert_equal(actual.error, ERR_ACQUISITION_BLOCKED);
	zassert_equal(actual.context.sensor.acquisition_stopped, 1);
	zassert_ok(diagnostic_store_read(&actual));
	zassert_equal(actual.error, product.error);
	diagnostic_write_result = -EIO;
	zassert_equal(error_policy_handle_verification_fatal(ERR_ACQUISITION_BLOCKED), -EIO);
	zassert_equal(published_persist_error, -EIO);
	diagnostic_write_result = 0;
	zassert_equal(prepare_calls, previous_prepares);
}

ZTEST(error_handling, test_verification_reset_uses_isolated_history)
{
	unsigned int product_prepares = prepare_calls;
	unsigned int test_prepares = verification_prepare_calls;
	unsigned int previous_reboots = reboot_calls;

	prepare_result = 0;
	reset_allowed = true;
	atomic_set(&error_handling_first_fatal,
		   (ERR_SENSORS_INIT_FAILED + 1U) | ERROR_HANDLING_VERIFICATION_FLAG);
	zassert_equal(error_policy_handle_verification_fatal(ERR_SENSORS_INIT_FAILED), -EIO);
	zassert_equal(verification_prepare_calls, test_prepares + 1);
	zassert_equal(prepare_calls, product_prepares);
	zassert_equal(reboot_calls, previous_reboots + 1);
	atomic_set(&error_handling_first_fatal, ERR_NVS_INIT_FAILED + 1U);
	zassert_equal(error_policy_handle_verification_fatal(ERR_SENSORS_INIT_FAILED), -ECANCELED);
	zassert_equal(reboot_calls, previous_reboots + 1);
	atomic_set(&error_handling_first_fatal,
		   (ERR_SENSORS_INIT_FAILED + 1U) | ERROR_HANDLING_VERIFICATION_FLAG);
	reset_allowed = false;
	zassert_equal(error_policy_handle_verification_fatal(ERR_SENSORS_INIT_FAILED), -EAGAIN);
	prepare_result = -EIO;
	zassert_equal(error_policy_handle_verification_fatal(ERR_SENSORS_INIT_FAILED), -EIO);
	zassert_equal(reboot_calls, previous_reboots + 1);
	atomic_clear(&error_handling_first_fatal);
}

ZTEST(error_handling, test_verification_fatal_admission)
{
	enum easnfw_error fatal;

	zassert_equal(error_handling_verification_result(), -ENOENT);
	zassert_equal(error_handling_report_verification(ERR_SENSORS_INIT_FAILED), -EINVAL);
	zassert_equal(error_handling_report_verification(ERR_ACQUISITION_BUSY), -EINVAL);
	zassert_ok(error_handling_report_verification(ERR_ACQUISITION_BLOCKED));
	zassert_equal(error_handling_verification_result(), -EINPROGRESS);
	zassert_equal(error_handling_report_verification(ERR_ACQUISITION_BLOCKED), -EALREADY);
	zassert_ok(error_handling_fatal_get(&fatal));
	zassert_equal(fatal, ERR_ACQUISITION_BLOCKED);
	zassert_ok(error_handling_report(ERR_SENSORS_INIT_FAILED));
	zassert_equal(error_handling_verification_result(), -ECANCELED);
	zassert_ok(error_handling_fatal_get(&fatal));
	zassert_equal(fatal, ERR_SENSORS_INIT_FAILED);

	/* The worker is started by the final queue test. */
	atomic_clear(&error_handling_first_fatal);
	atomic_clear(&error_handling_verification_state);
	atomic_clear(&stop_calls);
	k_sem_reset(&error_handling_fatal_sem);
}

ZTEST(error_handling, test_y_verification_worker_and_real_fatal_precedence)
{
	struct error_diagnostic snapshot;
	enum easnfw_error fatal;
	int64_t deadline;
	int result;

	prepare_result = -EIO;
	reset_allowed = false;
	k_sem_reset(&diagnostic_written);
	k_sem_reset(&diagnostic_published);
	zassert_ok(error_handling_init());
	zassert_ok(error_handling_report_verification(ERR_ACQUISITION_BLOCKED));
	zassert_ok(k_sem_take(&diagnostic_published, K_SECONDS(2)));
	deadline = k_uptime_get() + 2000;
	do {
		result = error_handling_verification_result();
		if (result == -EINPROGRESS) {
			k_sleep(K_MSEC(1));
		}
	} while (result == -EINPROGRESS && k_uptime_get() < deadline);
	zassert_ok(result);
	zassert_ok(diagnostic_store_read_verification(&snapshot));
	zassert_equal(snapshot.error, ERR_ACQUISITION_BLOCKED);
	zassert_equal(snapshot.context.sensor.acquisition_stopped, 1);

	k_sem_reset(&diagnostic_published);
	zassert_ok(error_handling_report(ERR_NVS_INIT_FAILED));
	zassert_ok(k_sem_take(&diagnostic_published, K_SECONDS(2)));
	zassert_equal(error_handling_verification_result(), -ECANCELED);
	zassert_ok(error_handling_fatal_get(&fatal));
	zassert_equal(fatal, ERR_NVS_INIT_FAILED);
	zassert_ok(diagnostic_store_read(&snapshot));
	zassert_equal(snapshot.error, ERR_NVS_INIT_FAILED);
	zassert_ok(diagnostic_store_read_verification(&snapshot));
	zassert_equal(snapshot.error, ERR_ACQUISITION_BLOCKED);
	atomic_clear(&error_handling_first_fatal);
	atomic_clear(&error_handling_verification_state);
	atomic_clear(&stop_calls);
}

ZTEST(error_handling, test_yx_nonfatal_error_is_logged)
{
	char expected[48];
	int err = error_handling_init();

	zassert_true(err == 0 || err == -EALREADY);
	k_sem_reset(&nonfatal_logged);
	nonfatal_log_length = 0;
	nonfatal_log[0] = '\0';
	log_backend_enable(&nonfatal_log_backend, NULL, LOG_LEVEL_DBG);
	zassert_ok(error_handling_report(ERR_IFL_RX_FRAME_INVALID));
	zassert_ok(k_sem_take(&nonfatal_logged, K_SECONDS(2)));
	log_backend_disable(&nonfatal_log_backend);
	snprintk(expected, sizeof(expected), "EASNFW error: %d", ERR_IFL_RX_FRAME_INVALID);
	zassert_equal(nonfatal_log_level, LOG_LEVEL_ERR);
	zassert_not_null(strstr(nonfatal_log, expected), "Unexpected log: %s", nonfatal_log);
}

ZTEST(error_handling, test_yz_real_fatal_during_verification_processing)
{
	struct error_diagnostic snapshot;
	enum easnfw_error fatal;

	k_sem_reset(&notify_paused);
	k_sem_reset(&notify_resume);
	k_sem_reset(&real_published);
	atomic_set(&pause_verification_notify, 1);
	atomic_set(&observe_real_publication, 1);
	zassert_ok(error_handling_report_verification(ERR_ACQUISITION_BLOCKED));
	zassert_ok(k_sem_take(&notify_paused, K_SECONDS(2)));
	zassert_equal(error_handling_verification_result(), -EINPROGRESS);

	zassert_ok(error_handling_report(ERR_NVS_INIT_FAILED));
	zassert_ok(error_handling_fatal_get(&fatal));
	zassert_equal(fatal, ERR_NVS_INIT_FAILED);
	zassert_equal(error_handling_verification_result(), -EINPROGRESS);
	k_sem_give(&notify_resume);
	zassert_ok(k_sem_take(&real_published, K_SECONDS(2)));
	zassert_equal(error_handling_verification_result(), -ECANCELED);
	zassert_ok(diagnostic_store_read(&snapshot));
	zassert_equal(snapshot.error, ERR_NVS_INIT_FAILED);
	zassert_ok(diagnostic_store_read_verification(&snapshot));
	zassert_equal(snapshot.error, ERR_ACQUISITION_BLOCKED);

	atomic_clear(&observe_real_publication);
	atomic_clear(&error_handling_first_fatal);
	atomic_clear(&error_handling_verification_state);
	atomic_clear(&stop_calls);
}

ZTEST(error_handling, test_yzz_verification_worker_reports_storage_failure)
{
	int64_t deadline;
	int result;

	diagnostic_write_result = -EIO;
	k_sem_reset(&diagnostic_published);
	zassert_ok(error_handling_report_verification(ERR_ACQUISITION_BLOCKED));
	zassert_ok(k_sem_take(&diagnostic_published, K_SECONDS(2)));
	deadline = k_uptime_get() + 2000;
	do {
		result = error_handling_verification_result();
		if (result == -EINPROGRESS) {
			k_sleep(K_MSEC(1));
		}
	} while (result == -EINPROGRESS && k_uptime_get() < deadline);
	zassert_equal(result, -EIO);
	zassert_equal(published_persist_error, -EIO);

	diagnostic_write_result = 0;
	atomic_clear(&error_handling_first_fatal);
	atomic_clear(&error_handling_verification_state);
	atomic_clear(&stop_calls);
}

ZTEST(error_handling, test_z_fatal_survives_full_queue)
{
	enum easnfw_error fatal;
	unsigned int before;

	prepare_result = -EIO;
	reset_allowed = false;
	k_sem_reset(&diagnostic_written);
	zassert_true(error_handling_is_ready());
	zassert_equal(error_handling_fatal_get(&fatal), -ENOENT);
	zassert_equal(error_handling_fatal_get(NULL), -EINVAL);
	k_sched_lock();
	for (int i = 0; i < 16; i++) {
		zassert_ok(error_handling_report(ERR_IFL_RX_FRAME_INVALID));
	}
	zassert_not_equal(error_handling_report(ERR_IFL_RX_FRAME_INVALID), 0);
	before = prepare_calls;
	zassert_ok(error_handling_report(ERR_SENSORS_INIT_FAILED));
	zassert_ok(error_handling_report(ERR_SENSORS_INIT_FAILED));
	zassert_ok(error_handling_fatal_get(&fatal));
	zassert_equal(fatal, ERR_SENSORS_INIT_FAILED);
	zassert_equal(atomic_get(&stop_calls), 2);
	k_sched_unlock();
	zassert_ok(k_sem_take(&diagnostic_written, K_SECONDS(2)));
	zassert_equal(prepare_calls, before + 1);
	zassert_equal(sys_get_le32(diagnostic + 8), ERR_SENSORS_INIT_FAILED);
}

ZTEST_SUITE(error_handling, NULL, NULL, NULL, NULL, NULL);
