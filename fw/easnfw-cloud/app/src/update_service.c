/**
 * @file update_service.c
 * @brief Run and coordinate firmware updates on EASNFW-CLOUD.
 */
#include "update_service.h"

#include "connectivity.h"
#include "mock_update_service.h"
#include "update_peer.h"
#include "update_attempt.h"
#include "fw_upgrade/receiver_protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
#include <zephyr/sys/reboot.h>
#endif

LOG_MODULE_REGISTER(easnfw_update_service, LOG_LEVEL_INF);

/** Stack size for update discovery and streaming, in bytes. */
#define UPDATE_SERVICE_STACK_SIZE 2048
/** Priority of the update discovery and streaming worker. */
#define UPDATE_SERVICE_PRIORITY 5
/** Retry interval for a receiver or source that is temporarily not ready. */
#define UPDATE_WAIT_POLL_MS 100

#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
/** Pause duration and minimum remaining time for a reset decision. */
#define UPDATE_PAUSE_LEASE_MS 60000U
#define UPDATE_PAUSE_MARGIN_MS 5000
#endif

K_THREAD_STACK_DEFINE(update_stack, UPDATE_SERVICE_STACK_SIZE);
K_MUTEX_DEFINE(update_status_mutex);
static struct k_thread update_thread;
static atomic_t started;
static atomic_t cancel_requested;
static struct cloud_update_service_status published;

/** @brief Send a request to the selected local or remote receiver. */
static int exchange(enum mock_update_target target, const uint8_t *request, size_t length,
		    struct fw_receiver_status *status, int *operation_error, void *context)
{
	uint8_t response[FW_RECEIVER_RESPONSE_SIZE];
	int err;

	ARG_UNUSED(context);
	if (target == MOCK_UPDATE_SENSOR) {
		return cloud_update_peer_request(request, length, status, operation_error);
	}
	if (target != MOCK_UPDATE_CLOUD) {
		return -EINVAL;
	}
	err = fw_receiver_protocol_handle(request, length, response);
	if (err != 0) {
		return err;
	}
	return fw_receiver_protocol_decode(request[0], response, sizeof(response), status,
					   operation_error);
}

/** @brief Query the target's active MCUboot image version. */
static int installed_version(enum mock_update_target target, struct mock_update_version *version)
{
	struct fw_image_version image;
	struct fw_receiver_status status;
	const uint8_t request = FW_RECEIVER_STATUS;
	int operation_error;
	int err;

	if (target == MOCK_UPDATE_SENSOR) {
		err = cloud_update_peer_request(&request, 1, &status, &operation_error);
		if (err != 0 || operation_error != 0) {
			return err != 0 ? err : operation_error;
		}
		image = status.running_version;
	} else if (target == MOCK_UPDATE_CLOUD) {
		err = fw_upgrade_image_version(false, &image);
		if (err != 0) {
			return err;
		}
	} else {
		return -EINVAL;
	}
	*version = (struct mock_update_version) {
		.major = image.major, .minor = image.minor, .revision = image.revision,
		.build = image.build,
	};
	return 0;
}

#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
/** @brief Renew the pause and wait for acquisition and pending records. */
static int prepare_pause(const uint8_t *session_id)
{
	int64_t started_ms = k_uptime_get();
	uint8_t flags;
	int scan_error;
	int previous_scan_error;
	int operation_error;
	int err;

	err = cloud_update_peer_quiesce(IFL_UPDATE_QUIESCE_ACQUIRE, session_id,
					UPDATE_PAUSE_LEASE_MS, &flags, &scan_error,
					&operation_error);
	if (err != 0 || operation_error != 0) {
		return err != 0 ? err : operation_error;
	}
	if ((flags & IFL_UPDATE_QUIESCE_QUIESCENT) == 0) {
		return -EAGAIN;
	}
	if ((flags & IFL_UPDATE_QUIESCE_FATAL_STOP) != 0 ||
	    ((flags & IFL_UPDATE_QUIESCE_SCAN_COMPLETE) != 0 && scan_error == 0 &&
	     (flags & IFL_UPDATE_QUIESCE_RECORDS_PRESENT) == 0)) {
		return k_uptime_get() - started_ms <
			       UPDATE_PAUSE_LEASE_MS - UPDATE_PAUSE_MARGIN_MS ? 0 : -ETIMEDOUT;
	}
	previous_scan_error = scan_error;
	err = cloud_update_peer_quiesce(IFL_UPDATE_QUIESCE_SCAN, session_id, 0,
					&flags, &scan_error, &operation_error);
	if (err != 0) {
		return err;
	}
	if (operation_error != 0 && operation_error != -EALREADY) {
		return operation_error;
	}
	return previous_scan_error != 0 ? previous_scan_error : -EAGAIN;
}

/** @brief Release a pause after cancellation or an activation failure. */
static void release_pause(const uint8_t *session_id)
{
	uint8_t flags;
	int scan_error;
	int operation_error;
	int err = cloud_update_peer_quiesce(IFL_UPDATE_QUIESCE_RELEASE, session_id, 0,
					    &flags, &scan_error, &operation_error);

	if (err == 0) {
		err = operation_error;
	}
	if (err != 0 && err != -ESTALE) {
		LOG_WRN("Update pause release failed: %d", err);
	}
}

/** @brief Reset a pending target only after reconfirming its pause. */
static int reboot_pending(const struct cloud_update_attempt *attempt,
			  const struct fw_receiver_status *status)
{
	uint8_t request[1U + 2U * FW_RECEIVER_ID_SIZE] = {FW_RECEIVER_REBOOT};
	struct fw_receiver_status response;
	int operation_error;
	int err;

	if (status->phase != FW_RECEIVER_PENDING ||
	    memcmp(status->session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0 ||
	    !status->running_confirmed ||
	    status->running_version.major != attempt->previous.major ||
	    status->running_version.minor != attempt->previous.minor ||
	    status->running_version.revision != attempt->previous.revision ||
	    status->running_version.build != attempt->previous.build) {
		return -ESTALE;
	}
	err = prepare_pause(attempt->session_id);
	if (err != 0) {
		return err;
	}
	if (attempt->target == MOCK_UPDATE_CLOUD) {
		sys_reboot(SYS_REBOOT_COLD);
	}
	memcpy(request + 1U, attempt->boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(request + 1U + FW_RECEIVER_ID_SIZE, attempt->session_id, FW_RECEIVER_ID_SIZE);
	err = exchange(attempt->target, request, sizeof(request), &response, &operation_error,
		       NULL);
	if (err != 0 || operation_error != 0) {
		return err != 0 ? err : operation_error;
	}
	if (response.phase != FW_RECEIVER_PENDING ||
	    memcmp(response.boot_id, attempt->boot_id, FW_RECEIVER_ID_SIZE) != 0 ||
	    memcmp(response.session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0) {
		return -ESTALE;
	}
	return response.error != 0 ? response.error : -EAGAIN;
}
#endif

/** @brief Cancel an identified interrupted transfer or prepared attempt. */
static int cancel_recoverable_attempt(const struct cloud_update_attempt *attempt,
				      const struct fw_receiver_status *status)
{
	uint8_t request[1U + 2U * FW_RECEIVER_ID_SIZE] = {FW_RECEIVER_CANCEL};
	struct fw_receiver_status cancelled;
	int operation_error;
	int err;

	if ((attempt->state != CLOUD_UPDATE_ATTEMPT_PREPARED &&
	     attempt->state != CLOUD_UPDATE_ATTEMPT_TRANSFERRING) ||
	    status->phase == FW_RECEIVER_BUSY || status->phase == FW_RECEIVER_PENDING) {
		return -EAGAIN;
	}
	if (!status->running_confirmed ||
	    status->running_version.major != attempt->previous.major ||
	    status->running_version.minor != attempt->previous.minor ||
	    status->running_version.revision != attempt->previous.revision ||
	    status->running_version.build != attempt->previous.build) {
		return -ESTALE;
	}
	if (status->phase == FW_RECEIVER_IDLE) {
		if (attempt->state == CLOUD_UPDATE_ATTEMPT_PREPARED &&
		    memcmp(status->session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0) {
			return -ESTALE;
		}
		return cloud_update_attempt_cancel(attempt);
	}
	if (memcmp(status->session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0) {
		return -ESTALE;
	}
	if (status->phase != FW_RECEIVER_READY && status->phase != FW_RECEIVER_STAGED &&
	    status->phase != FW_RECEIVER_FAILED) {
		return -EPROTO;
	}
	memcpy(request + 1U, attempt->boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(request + 1U + FW_RECEIVER_ID_SIZE, attempt->session_id, FW_RECEIVER_ID_SIZE);
	err = exchange(attempt->target, request, sizeof(request), &cancelled, &operation_error,
		       NULL);
	if (err != 0 || operation_error != 0) {
		return err != 0 ? err : operation_error;
	}
	return -EAGAIN;
}

/** @brief Reconcile an interrupted transfer or a trial with stable boot observations. */
static int reconcile_attempt(const struct cloud_update_attempt *attempt)
{
	const uint8_t request = FW_RECEIVER_STATUS;
	struct fw_receiver_status before;
	struct fw_receiver_status after;
	struct fw_trial trial;
	int operation_error;
	int err;

	err = exchange(attempt->target, &request, sizeof(request), &before, &operation_error, NULL);
	if (err != 0 || operation_error != 0) {
		return err != 0 ? err : operation_error;
	}
	if (memcmp(before.boot_id, attempt->boot_id, FW_RECEIVER_ID_SIZE) == 0) {
		if (attempt->state == CLOUD_UPDATE_ATTEMPT_PREPARED &&
		    before.phase == FW_RECEIVER_PENDING) {
			if (memcmp(before.session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0 ||
			    !before.running_confirmed ||
			    before.running_version.major != attempt->previous.major ||
			    before.running_version.minor != attempt->previous.minor ||
			    before.running_version.revision != attempt->previous.revision ||
			    before.running_version.build != attempt->previous.build) {
				return -ESTALE;
			}
			return cloud_update_attempt_pending(attempt);
		}
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
		if (attempt->state == CLOUD_UPDATE_ATTEMPT_PENDING) {
			return reboot_pending(attempt, &before);
		}
#endif
		return cancel_recoverable_attempt(attempt, &before);
	}
	if (attempt->state == CLOUD_UPDATE_ATTEMPT_TRANSFERRING) {
		if (!before.running_confirmed ||
		    before.running_version.major != attempt->previous.major ||
		    before.running_version.minor != attempt->previous.minor ||
		    before.running_version.revision != attempt->previous.revision ||
		    before.running_version.build != attempt->previous.build) {
			return -ESTALE;
		}
		return cloud_update_attempt_cancel(attempt);
	}
	if (attempt->target == MOCK_UPDATE_SENSOR) {
		err = cloud_update_peer_trial_get(&trial, &operation_error);
		if (err == 0) {
			err = operation_error;
		}
	} else {
		err = fw_trial_get(&trial);
	}
	if (err != 0) {
		return err;
	}
	err = exchange(attempt->target, &request, sizeof(request), &after, &operation_error, NULL);
	if (err != 0 || operation_error != 0) {
		return err != 0 ? err : operation_error;
	}
	if (memcmp(before.boot_id, after.boot_id, FW_RECEIVER_ID_SIZE) != 0 ||
	    before.running_version.major != after.running_version.major ||
	    before.running_version.minor != after.running_version.minor ||
	    before.running_version.revision != after.running_version.revision ||
	    before.running_version.build != after.running_version.build ||
	    before.running_confirmed != after.running_confirmed) {
		return -ESTALE;
	}
	return cloud_update_attempt_resolve(attempt, &after, &trial);
}

/** @brief Publish bounded state without holding a lock across IFL exchanges. */
static void publish(const struct cloud_update_transfer *transfer, int err, bool cancelling,
		    bool cancel_finished)
{
	k_mutex_lock(&update_status_mutex, K_FOREVER);
	published.phase = transfer->phase;
	published.target = transfer->manifest.target;
	memcpy(published.candidate_id, transfer->manifest.id, sizeof(published.candidate_id));
	published.offset = transfer->offset;
	published.length = transfer->manifest.length;
	published.error = err;
	if (cancel_finished) {
		published.cancel_result = err;
	}
	published.cancelling = cancelling || atomic_get(&cancel_requested);
	k_mutex_unlock(&update_status_mutex);
}

/** @brief Discover and stage a candidate without resetting either board. */
static void update_entry(void *arg1, void *arg2, void *arg3)
{
	struct cloud_update_transfer transfer = {0};
	struct mock_update_status source;
	struct mock_update_version installed;
	struct cloud_connectivity_status connectivity;
	struct cloud_update_attempt attempt;
	bool cancelling = false;
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
	bool pause_in_use = false;
#endif
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		bool cancel_finished = false;

		err = cloud_update_attempt_get(&attempt);
		if (err != 0) {
			publish(&transfer, err, false, false);
			k_sleep(K_SECONDS(1));
			continue;
		}
		if ((transfer.phase == CLOUD_UPDATE_IDLE ||
		     transfer.phase == CLOUD_UPDATE_RECOVERING) &&
		    (attempt.state == CLOUD_UPDATE_ATTEMPT_TRANSFERRING ||
		     attempt.state == CLOUD_UPDATE_ATTEMPT_PREPARED ||
		     attempt.state == CLOUD_UPDATE_ATTEMPT_PENDING)) {
			transfer.phase = CLOUD_UPDATE_RECOVERING;
			transfer.manifest.target = attempt.target;
			memcpy(transfer.manifest.id, attempt.candidate_id, FW_RECEIVER_ID_SIZE);
			err = reconcile_attempt(&attempt);
			publish(&transfer, err, false, false);
			if (err == 0) {
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
				struct cloud_update_attempt updated;
				int read_err = cloud_update_attempt_get(&updated);

				if (read_err != 0) {
					LOG_WRN("Could not read reconciled update attempt: %d", read_err);
				} else if (updated.state == CLOUD_UPDATE_ATTEMPT_CONFIRMED ||
					   updated.state == CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED) {
					release_pause(attempt.session_id);
					pause_in_use = false;
				}
#endif
				memset(&transfer, 0, sizeof(transfer));
			}
			k_sleep(K_SECONDS(1));
			continue;
		}
		if (atomic_cas(&cancel_requested, 1, 0)) {
			cancelling = true;
		}
		if (cancelling) {
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			uint8_t cancelled_session[FW_RECEIVER_ID_SIZE];

			memcpy(cancelled_session, transfer.session_id, sizeof(cancelled_session));
#endif
			err = cloud_update_transfer_cancel(&transfer, exchange, NULL);
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			if (err == 0 && pause_in_use) {
				release_pause(cancelled_session);
				pause_in_use = false;
			}
#endif
			if (err == 0 || err == -ESTALE || err == -EBUSY || err == -EINVAL) {
				cancelling = false;
				cancel_finished = true;
			}
		} else if (transfer.phase == CLOUD_UPDATE_IDLE) {
			err = cloud_update_source_status(&source);
			if (err == 0 && source.active && !source.complete) {
				err = cloud_connectivity_get(&connectivity);
				if (err == 0 && connectivity.state != CLOUD_CONNECTIVITY_REGISTERED) {
					err = -ENETDOWN;
				}
				if (err == 0) {
					err = installed_version(source.manifest.target, &installed);
				}
				if (err == 0) {
					err = cloud_update_transfer_start(&transfer, source.manifest.target,
									  &installed);
				}
				if (err == -ENOENT) {
					err = 0;
				}
			}
		} else if (transfer.phase == CLOUD_UPDATE_STAGED) {
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			pause_in_use = true;
			err = prepare_pause(transfer.session_id);
			if (err == 0) {
				err = cloud_update_transfer_activate(&transfer);
			}
#else
			err = 0;
#endif
		} else if (transfer.phase == CLOUD_UPDATE_PENDING) {
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			transfer.phase = CLOUD_UPDATE_RECOVERING;
#endif
			err = 0;
		} else if (transfer.phase == CLOUD_UPDATE_FAILED) {
			err = transfer.error;
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			if (pause_in_use) {
				release_pause(transfer.session_id);
				pause_in_use = false;
			}
#endif
		} else {
#if defined(CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION)
			if (transfer.phase == CLOUD_UPDATE_ACTIVATE ||
			    transfer.phase == CLOUD_UPDATE_WAIT_ACTIVATE) {
				err = prepare_pause(transfer.session_id);
			} else {
				err = 0;
			}
			if (err == 0) {
				err = cloud_update_transfer_step(&transfer, exchange, NULL);
			}
#else
			err = cloud_update_transfer_step(&transfer, exchange, NULL);
#endif
		}
		publish(&transfer, err, cancelling, cancel_finished);
		if (!cancelling && err == -EAGAIN &&
		    (transfer.phase == CLOUD_UPDATE_READ ||
		     transfer.phase == CLOUD_UPDATE_WAIT_WRITE ||
		     transfer.phase == CLOUD_UPDATE_WAIT_FINISH ||
		     transfer.phase == CLOUD_UPDATE_WAIT_ACTIVATE)) {
			k_sleep(K_MSEC(UPDATE_WAIT_POLL_MS));
		} else {
			k_sleep(err == 0 && transfer.phase != CLOUD_UPDATE_IDLE &&
				transfer.phase != CLOUD_UPDATE_STAGED &&
				transfer.phase != CLOUD_UPDATE_PENDING && !cancelling ?
				K_MSEC(10) : K_SECONDS(1));
		}
	}
}

int cloud_update_service_start(void)
{
	struct cloud_update_attempt attempt;
	int err = cloud_update_attempt_get(&attempt);

	if (err != 0) {
		return err;
	}
	if (!atomic_cas(&started, 0, 1)) {
		return -EALREADY;
	}
	if (k_thread_create(&update_thread, update_stack, K_THREAD_STACK_SIZEOF(update_stack),
			    update_entry, NULL, NULL, NULL, UPDATE_SERVICE_PRIORITY, 0,
			    K_NO_WAIT) == NULL) {
		atomic_set(&started, 0);
		return -ENOMEM;
	}
	return 0;
}

int cloud_update_service_get(struct cloud_update_service_status *status)
{
	if (status == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&update_status_mutex, K_FOREVER);
	*status = published;
	k_mutex_unlock(&update_status_mutex);
	return 0;
}

int cloud_update_service_cancel(const uint8_t *candidate_id)
{
	int err = 0;

	if (candidate_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&update_status_mutex, K_FOREVER);
	if (published.cancelling) {
		err = -EALREADY;
	} else if (published.phase == CLOUD_UPDATE_IDLE) {
		err = -ENOENT;
	} else if (memcmp(published.candidate_id, candidate_id, FW_RECEIVER_ID_SIZE) != 0) {
		err = -ESTALE;
	} else if (published.phase == CLOUD_UPDATE_PENDING ||
		   published.phase == CLOUD_UPDATE_RECOVERING) {
		err = -EBUSY;
	} else if (!atomic_cas(&cancel_requested, 0, 1)) {
		err = -EALREADY;
	} else {
		published.cancelling = true;
		published.cancel_result = -EINPROGRESS;
	}
	k_mutex_unlock(&update_status_mutex);
	return err;
}
