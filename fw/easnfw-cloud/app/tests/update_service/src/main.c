/**
 * @file main.c
 * @brief Test EASNFW-CLOUD firmware-update service behavior.
 */
#include "connectivity.h"
#include "mock_update_service.h"
#include "update_peer.h"
#include "update_attempt.h"
#include "update_service.h"
#include "fw_upgrade/receiver_protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

K_SEM_DEFINE(step_started, 0, 1);
K_SEM_DEFINE(finish_step, 0, 1);
K_SEM_DEFINE(retry_step, 0, 1);
static atomic_t source_active;
static atomic_t retry_not_ready;
static atomic_t finish_as_pending;
static atomic_t allow_recovery;
static atomic_t reboot_during_trial;
static atomic_t attempt_state;
static atomic_t peer_recovery_phase;
static atomic_t peer_recovery_session;
static atomic_t peer_previous_after_boot;
static atomic_t lose_cancel_response;
static atomic_t cancel_requests;
static int attempt_error;

/** @brief Provide the cloud update attempt get test fixture. */
int cloud_update_attempt_get(struct cloud_update_attempt *attempt)
{
	memset(attempt, 0, sizeof(*attempt));
	attempt->state = atomic_get(&attempt_state);
	attempt->target = MOCK_UPDATE_SENSOR;
	attempt->candidate_id[0] = 9;
	attempt->boot_id[0] = 1;
	attempt->session_id[0] = 3;
	attempt->candidate.major = 1;
	return attempt_error;
}

/** @brief Provide the cloud update attempt resolve test fixture. */
int cloud_update_attempt_resolve(const struct cloud_update_attempt *attempt,
				 const struct fw_receiver_status *status,
				 const struct fw_trial *trial)
{
	zassert_equal(attempt->candidate_id[0], 9);
	zassert_equal(status->boot_id[0], 2);
	zassert_equal(trial->session_id[0], 3);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_CONFIRMED);
	return 0;
}

/** @brief Provide the cloud update attempt cancel test fixture. */
int cloud_update_attempt_cancel(const struct cloud_update_attempt *attempt)
{
	zassert_true(attempt->state == CLOUD_UPDATE_ATTEMPT_PREPARED ||
		     attempt->state == CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	return 0;
}

/** @brief Provide the cloud update attempt pending test fixture. */
int cloud_update_attempt_pending(const struct cloud_update_attempt *attempt)
{
	zassert_equal(attempt->state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PENDING);
	return 0;
}

/** @brief Provide the fw trial get test fixture. */
int fw_trial_get(struct fw_trial *trial)
{
	ARG_UNUSED(trial);
	return -ENOTSUP;
}

/** @brief Provide the cloud update peer trial get test fixture. */
int cloud_update_peer_trial_get(struct fw_trial *trial, int *operation_error)
{
	if (atomic_cas(&reboot_during_trial, 1, 0)) {
		atomic_set(&allow_recovery, 2);
	}
	*trial = (struct fw_trial) {
		.result = FW_TRIAL_CONFIRMED, .session_id = {3}, .candidate.major = 1,
	};
	*operation_error = 0;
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
		.manifest = {.target = MOCK_UPDATE_CLOUD},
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

/** @brief Provide the cloud update peer request test fixture. */
int cloud_update_peer_request(const uint8_t *request, size_t length,
			      struct fw_receiver_status *status, int *operation_error)
{
	bool lost = false;

	if (request[0] == FW_RECEIVER_CANCEL) {
		zassert_equal(length, 1U + 2U * FW_RECEIVER_ID_SIZE);
		zassert_equal(request[1], 1);
		zassert_equal(request[1U + FW_RECEIVER_ID_SIZE], 3);
		atomic_inc(&cancel_requests);
		atomic_set(&peer_recovery_phase, FW_RECEIVER_IDLE);
		lost = atomic_cas(&lose_cancel_response, 1, 0);
	}
	*status = (struct fw_receiver_status) {
		.boot_id = {1 + atomic_get(&allow_recovery)},
		.session_id = {atomic_get(&peer_recovery_session) ? 3 : 0},
		.phase = atomic_get(&peer_recovery_phase),
		.running_version.major = atomic_get(&allow_recovery) &&
					 !atomic_get(&peer_previous_after_boot) ? 1 : 0,
		.running_confirmed = true,
	};
	*operation_error = 0;
	return lost ? -ETIMEDOUT : 0;
}

/** @brief Provide the fw receiver protocol handle test fixture. */
int fw_receiver_protocol_handle(const uint8_t *request, size_t length, uint8_t *response)
{
	ARG_UNUSED(request);
	ARG_UNUSED(length);
	ARG_UNUSED(response);
	return -ENOTSUP;
}

/** @brief Provide the cloud update transfer start test fixture. */
int cloud_update_transfer_start(struct cloud_update_transfer *transfer,
				enum mock_update_target target,
				const struct mock_update_version *installed)
{
	ARG_UNUSED(installed);
	transfer->manifest.target = target;
	transfer->manifest.id[0] = 42;
	transfer->phase = CLOUD_UPDATE_READ;
	return 0;
}

/** @brief Provide the cloud update transfer step test fixture. */
int cloud_update_transfer_step(struct cloud_update_transfer *transfer,
			       cloud_update_exchange_fn exchange, void *context)
{
	ARG_UNUSED(exchange);
	ARG_UNUSED(context);
	if (atomic_get(&retry_not_ready)) {
		k_sem_give(&retry_step);
		return -EAGAIN;
	}
	k_sem_give(&step_started);
	k_sem_take(&finish_step, K_FOREVER);
	if (atomic_get(&finish_as_pending)) {
		transfer->phase = CLOUD_UPDATE_STAGED;
	}
	return 0;
}

/** @brief Provide the cloud update transfer cancel test fixture. */
int cloud_update_transfer_cancel(struct cloud_update_transfer *transfer,
				 cloud_update_exchange_fn exchange, void *context)
{
	ARG_UNUSED(exchange);
	ARG_UNUSED(context);
	if (transfer->phase == CLOUD_UPDATE_STAGED) {
		return -EBUSY;
	}
	if (transfer->phase != CLOUD_UPDATE_READ) {
		return -EINVAL;
	}
	atomic_set(&source_active, 0);
	memset(transfer, 0, sizeof(*transfer));
	return 0;
}

ZTEST(update_service, test_cancellation_and_pending_upgrade_race)
{
	struct cloud_update_service_status status;
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {42};
	const uint8_t stale_id[FW_RECEIVER_ID_SIZE] = {43};

	attempt_error = -EIO;
	zassert_equal(cloud_update_service_start(), -EIO);
	attempt_error = 0;
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_READY);
	zassert_ok(cloud_update_service_start());
	zassert_equal(cloud_update_service_start(), -EALREADY);
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (status.phase == CLOUD_UPDATE_RECOVERING) {
			break;
		}
	}
	zassert_equal(status.phase, CLOUD_UPDATE_RECOVERING);
	zassert_equal(status.error, -ESTALE);
	zassert_equal(cloud_update_service_cancel((const uint8_t[FW_RECEIVER_ID_SIZE]){9}), -EBUSY);
	zassert_equal(atomic_get(&cancel_requests), 0);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_IDLE);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	atomic_set(&peer_recovery_session, 1);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_STAGED);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	zassert_equal(atomic_get(&cancel_requests), 1);
	atomic_set(&peer_recovery_session, 0);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_READY);
	atomic_set(&allow_recovery, 1);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	k_sleep(K_MSEC(1200));
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (status.phase == CLOUD_UPDATE_RECOVERING && status.error == -ESTALE) {
			break;
		}
	}
	zassert_equal(status.error, -ESTALE);
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	atomic_set(&peer_previous_after_boot, 1);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	zassert_equal(atomic_get(&cancel_requests), 1);
	atomic_set(&peer_previous_after_boot, 0);
	atomic_set(&allow_recovery, 0);
	atomic_set(&cancel_requests, 0);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	atomic_set(&peer_recovery_session, 0);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_PENDING);
	k_sleep(K_MSEC(1200));
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_PREPARED);
	zassert_equal(atomic_get(&cancel_requests), 0);
	zassert_ok(cloud_update_service_get(&status));
	zassert_equal(status.error, -ESTALE);
	atomic_set(&peer_recovery_session, 1);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_PENDING;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_PENDING);
	zassert_equal(atomic_get(&cancel_requests), 0);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	atomic_set(&lose_cancel_response, 1);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_STAGED);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	zassert_equal(atomic_get(&cancel_requests), 1);
	atomic_set(&peer_recovery_session, 0);
	atomic_set(&peer_recovery_phase, FW_RECEIVER_BUSY);
	atomic_set(&attempt_state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (status.phase == CLOUD_UPDATE_RECOVERING && status.error == -EAGAIN) {
			break;
		}
	}
	zassert_equal(status.error, -EAGAIN);
	atomic_set(&reboot_during_trial, 1);
	atomic_set(&allow_recovery, 1);
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (status.error == -ESTALE) {
			break;
		}
	}
	zassert_equal(status.error, -ESTALE);
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_PREPARED);
	atomic_set(&allow_recovery, 1);
	for (int i = 0; i < 50 && atomic_get(&attempt_state) != CLOUD_UPDATE_ATTEMPT_CONFIRMED;
	     ++i) {
		k_sleep(K_MSEC(100));
	}
	zassert_equal(atomic_get(&attempt_state), CLOUD_UPDATE_ATTEMPT_CONFIRMED);
	atomic_set(&retry_not_ready, 1);
	atomic_set(&source_active, 1);
	zassert_ok(k_sem_take(&retry_step, K_SECONDS(4)));
	zassert_ok(k_sem_take(&retry_step, K_MSEC(700)));
	atomic_set(&retry_not_ready, 0);
	zassert_ok(k_sem_take(&step_started, K_SECONDS(4)));
	zassert_equal(cloud_update_service_cancel(stale_id), -ESTALE);
	zassert_ok(cloud_update_service_cancel(id));
	zassert_ok(cloud_update_service_get(&status));
	zassert_true(status.cancelling);
	zassert_equal(status.cancel_result, -EINPROGRESS);
	zassert_equal(cloud_update_service_cancel(id), -EALREADY);
	k_sem_give(&finish_step);
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (!status.cancelling) {
			break;
		}
	}
	zassert_false(status.cancelling);
	zassert_equal(status.phase, CLOUD_UPDATE_IDLE);
	zassert_equal(status.cancel_result, 0);

	atomic_set(&finish_as_pending, 1);
	atomic_set(&source_active, 1);
	zassert_ok(k_sem_take(&step_started, K_SECONDS(4)));
	zassert_ok(cloud_update_service_cancel(id));
	k_sem_give(&finish_step);
	for (int i = 0; i < 50; ++i) {
		k_sleep(K_MSEC(100));
		zassert_ok(cloud_update_service_get(&status));
		if (!status.cancelling) {
			break;
		}
	}
	zassert_false(status.cancelling);
	zassert_equal(status.phase, CLOUD_UPDATE_STAGED);
	zassert_equal(status.cancel_result, -EBUSY);
	k_sleep(K_MSEC(1200));
	zassert_ok(cloud_update_service_get(&status));
	zassert_equal(status.cancel_result, -EBUSY);
	zassert_ok(cloud_update_service_cancel(id));
}

ZTEST_SUITE(update_service, NULL, NULL, NULL, NULL, NULL);
