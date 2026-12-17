/**
 * @file main.c
 * @brief Test firmware-update activation and peer coordination.
 */
#include "connectivity.h"
#include "mock_update_service.h"
#include "update_attempt.h"
#include "update_peer.h"
#include "update_service.h"
#include "fw_upgrade/receiver_protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/ztest.h>

K_SEM_DEFINE(local_reset, 0, 1);
static atomic_t attempt_state;
static atomic_t target;
static atomic_t peer_boot_changed;
static atomic_t wrong_session;
static atomic_t pause_flags;
static atomic_t pause_scan_error;
static atomic_t pause_transport_error;
static atomic_t scan_requests;
static atomic_t reboot_requests;
static atomic_t lose_reboot_response;
static atomic_t source_active;
static atomic_t activations;

/** @brief Provide the test wrapper for sys reboot. */
FUNC_NORETURN void __wrap_sys_reboot(int type)
{
	zassert_equal(type, SYS_REBOOT_COLD);
	k_sem_give(&local_reset);
	k_thread_abort(k_current_get());
	CODE_UNREACHABLE;
}

/** @brief Provide the cloud update attempt get test fixture. */
int cloud_update_attempt_get(struct cloud_update_attempt *attempt)
{
	*attempt = (struct cloud_update_attempt) {
		.state = atomic_get(&attempt_state), .target = atomic_get(&target),
		.candidate_id = {9}, .boot_id = {1}, .session_id = {3},
		.candidate.major = 1,
	};
	return 0;
}

/** @brief Provide the cloud update attempt pending test fixture. */
int cloud_update_attempt_pending(const struct cloud_update_attempt *attempt)
{
	zassert_equal(attempt->state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PENDING);
	return 0;
}

/** @brief Provide the cloud update attempt cancel test fixture. */
int cloud_update_attempt_cancel(const struct cloud_update_attempt *attempt)
{
	ARG_UNUSED(attempt);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	return 0;
}

/** @brief Provide the cloud update attempt resolve test fixture. */
int cloud_update_attempt_resolve(const struct cloud_update_attempt *attempt,
				 const struct fw_receiver_status *status,
				 const struct fw_trial *trial)
{
	zassert_equal(attempt->session_id[0], 3);
	zassert_equal(status->boot_id[0], 2);
	zassert_equal(trial->session_id[0], 3);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_CONFIRMED);
	return 0;
}

/** @brief Provide the cloud connectivity get test fixture. */
int cloud_connectivity_get(struct cloud_connectivity_status *status)
{
	*status = (struct cloud_connectivity_status) {.state = CLOUD_CONNECTIVITY_REGISTERED};
	return 0;
}

/** @brief Provide the cloud update source status test fixture. */
int cloud_update_source_status(struct mock_update_status *status)
{
	*status = (struct mock_update_status) {
		.active = atomic_get(&source_active),
		.manifest.target = MOCK_UPDATE_SENSOR,
	};
	return 0;
}

/** @brief Provide the fw upgrade image version test fixture. */
int fw_upgrade_image_version(bool secondary, struct fw_image_version *version)
{
	ARG_UNUSED(secondary);
	*version = (struct fw_image_version) {0};
	return 0;
}

/** @brief Provide the fw trial get test fixture. */
int fw_trial_get(struct fw_trial *trial)
{
	*trial = (struct fw_trial) {.result = FW_TRIAL_CONFIRMED, .session_id = {3}};
	return 0;
}

/** @brief Provide the cloud update peer trial get test fixture. */
int cloud_update_peer_trial_get(struct fw_trial *trial, int *operation_error)
{
	*operation_error = 0;
	return fw_trial_get(trial);
}

/** @brief Provide the cloud update peer quiesce test fixture. */
int cloud_update_peer_quiesce(enum ifl_update_quiesce_operation operation,
			      const uint8_t *session_id, uint32_t lease_ms, uint8_t *flags,
			      int *scan_error, int *operation_error)
{
	zassert_equal(session_id[0], 3);
	if (atomic_get(&pause_transport_error)) {
		return -ETIMEDOUT;
	}
	if (operation == IFL_UPDATE_QUIESCE_ACQUIRE) {
		zassert_equal(lease_ms, 60000);
	} else if (operation == IFL_UPDATE_QUIESCE_SCAN) {
		atomic_inc(&scan_requests);
	}
	*flags = atomic_get(&pause_flags);
	*scan_error = atomic_get(&pause_scan_error);
	*operation_error = 0;
	return 0;
}

/** @brief Provide the cloud update peer request test fixture. */
int cloud_update_peer_request(const uint8_t *request, size_t length,
			      struct fw_receiver_status *status, int *operation_error)
{
	ARG_UNUSED(length);
	*status = (struct fw_receiver_status) {
		.boot_id = {1 + atomic_get(&peer_boot_changed)},
		.session_id = {atomic_get(&wrong_session) ? 4 : 3},
		.phase = FW_RECEIVER_PENDING, .running_confirmed = true,
	};
	*operation_error = 0;
	if (request[0] == FW_RECEIVER_REBOOT) {
		zassert_equal(request[1], 1);
		zassert_equal(request[1U + FW_RECEIVER_ID_SIZE], 3);
		atomic_inc(&reboot_requests);
		if (atomic_cas(&lose_reboot_response, 1, 0)) {
			return -ETIMEDOUT;
		}
		atomic_set(&peer_boot_changed, 1);
	}
	return 0;
}

/** @brief Provide the fw receiver protocol handle test fixture. */
int fw_receiver_protocol_handle(const uint8_t *request, size_t length, uint8_t *response)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;

	ARG_UNUSED(length);
	memset(response, 0, FW_RECEIVER_RESPONSE_SIZE);
	response[0] = request[0];
	response[1] = 1;
	response[1U + FW_RECEIVER_ID_SIZE] = 3;
	response[header] = FW_RECEIVER_PENDING;
	response[header + 21U] = 1;
	return 0;
}

/** @brief Provide the cloud update transfer start test fixture. */
int cloud_update_transfer_start(struct cloud_update_transfer *transfer,
				enum mock_update_target target,
				const struct mock_update_version *installed)
{
	ARG_UNUSED(installed);
	atomic_set(&source_active, 0);
	*transfer = (struct cloud_update_transfer) {
		.phase = CLOUD_UPDATE_STAGED, .manifest.target = target,
		.manifest.id = {9}, .boot_id = {1}, .session_id = {3},
	};
	return 0;
}

/** @brief Provide the cloud update transfer activate test fixture. */
int cloud_update_transfer_activate(struct cloud_update_transfer *transfer)
{
	atomic_inc(&activations);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	transfer->phase = CLOUD_UPDATE_ACTIVATE;
	return 0;
}

/** @brief Provide the cloud update transfer step test fixture. */
int cloud_update_transfer_step(struct cloud_update_transfer *transfer,
			       cloud_update_exchange_fn exchange, void *context)
{
	ARG_UNUSED(exchange);
	ARG_UNUSED(context);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PENDING);
	transfer->phase = CLOUD_UPDATE_PENDING;
	return 0;
}

/** @brief Provide the cloud update transfer cancel test fixture. */
int cloud_update_transfer_cancel(struct cloud_update_transfer *transfer,
				 cloud_update_exchange_fn exchange, void *context)
{
	ARG_UNUSED(transfer);
	ARG_UNUSED(exchange);
	ARG_UNUSED(context);
	return -ENOTSUP;
}

ZTEST(update_activation, test_pending_recovery_staged_activation_and_local_reboot)
{
	struct cloud_update_service_status status;

	atomic_set(&target, MOCK_UPDATE_SENSOR);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PENDING);
	atomic_set(&wrong_session, 1);
	zassert_ok(cloud_update_service_start());
	k_sleep(K_MSEC(1200));
	zassert_ok(cloud_update_service_get(&status));
	zassert_equal(status.error, -ESTALE);
	zassert_equal(atomic_get(&reboot_requests), 0);

	atomic_set(&wrong_session, 0);
	atomic_set(&pause_transport_error, 1);
	k_sleep(K_MSEC(1200));
	zassert_ok(cloud_update_service_get(&status));
	zassert_equal(status.error, -ETIMEDOUT);
	zassert_equal(atomic_get(&reboot_requests), 0);
	atomic_set(&pause_transport_error, 0);
	atomic_set(&pause_flags, IFL_UPDATE_QUIESCE_QUIESCENT |
				      IFL_UPDATE_QUIESCE_SCAN_COMPLETE |
				      IFL_UPDATE_QUIESCE_RECORDS_PRESENT);
	k_sleep(K_MSEC(1200));
	zassert_true(atomic_get(&scan_requests) > 0);
	zassert_equal(atomic_get(&reboot_requests), 0);
	atomic_set(&pause_flags, IFL_UPDATE_QUIESCE_QUIESCENT |
				      IFL_UPDATE_QUIESCE_SCAN_COMPLETE);
	atomic_set(&pause_scan_error, -EIO);
	k_sleep(K_MSEC(1200));
	zassert_ok(cloud_update_service_get(&status));
	zassert_equal(status.error, -EIO);
	zassert_equal(atomic_get(&reboot_requests), 0);

	atomic_set(&pause_scan_error, 0);
	atomic_set(&pause_flags, IFL_UPDATE_QUIESCE_QUIESCENT |
				      IFL_UPDATE_QUIESCE_SCAN_COMPLETE);
	atomic_set(&lose_reboot_response, 1);
	for (int i = 0; i < 80 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_CONFIRMED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&reboot_requests), 2);
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_CONFIRMED);

	atomic_set(&peer_boot_changed, 0);
	atomic_set(&reboot_requests, 0);
	atomic_set(&pause_flags, IFL_UPDATE_QUIESCE_QUIESCENT |
				      IFL_UPDATE_QUIESCE_SCAN_COMPLETE |
				      IFL_UPDATE_QUIESCE_RECORDS_PRESENT);
	atomic_set(&source_active, 1);
	k_sleep(K_MSEC(2200));
	zassert_equal(atomic_get(&activations), 0);
	atomic_or(&pause_flags, IFL_UPDATE_QUIESCE_FATAL_STOP);
	for (int i = 0; i < 80 && atomic_get(&reboot_requests) == 0; ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&activations), 1);
	zassert_equal(atomic_get(&reboot_requests), 1);
	for (int i = 0; i < 80 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_CONFIRMED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_CONFIRMED);

	atomic_set(&target, MOCK_UPDATE_CLOUD);
	atomic_set(&pause_flags, IFL_UPDATE_QUIESCE_QUIESCENT |
				      IFL_UPDATE_QUIESCE_SCAN_COMPLETE);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PENDING);
	zassert_ok(k_sem_take(&local_reset, K_SECONDS(5)));
}

ZTEST_SUITE(update_activation, NULL, NULL, NULL, NULL, NULL);
