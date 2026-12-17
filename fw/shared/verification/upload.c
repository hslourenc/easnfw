/**
 * @file upload.c
 * @brief Prepare and submit verification firmware uploads.
 */
#include "upload.h"

#include "fw_upgrade/fw_upgrade.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_verification_upload, LOG_LEVEL_INF);

K_MUTEX_DEFINE(upload_mutex);
K_SEM_DEFINE(upload_work_sem, 0, 1);
static struct verification_upload_status current;
static uint8_t job_data[VERIFICATION_UPLOAD_FRAGMENT_SIZE];
static uint8_t last_data[VERIFICATION_UPLOAD_FRAGMENT_SIZE];
static uint32_t job_offset;
static uint32_t last_offset;
static size_t job_len;
static size_t last_len;
static bool upgrade_job;
static bool last_valid;

void verification_upload_status_get(struct verification_upload_status *status)
{
	k_mutex_lock(&upload_mutex, K_FOREVER);
	*status = current;
	if (last_valid) {
		status->last_offset = last_offset;
		status->last_len = last_len;
		memcpy(status->last_data, last_data, last_len);
	}
	k_mutex_unlock(&upload_mutex);
}

int verification_upload_write(const uint8_t *expected, const uint8_t *session,
			      uint32_t offset, const uint8_t *data, size_t len)
{
	static const uint8_t empty_session[VERIFICATION_RESET_TOKEN_SIZE];
	bool same;
	int err = 0;

	if (expected == NULL || session == NULL || data == NULL || len == 0 ||
	    len > sizeof(job_data) || offset > UINT32_MAX - len ||
	    memcmp(session, empty_session, sizeof(empty_session)) == 0) {
		return -EINVAL;
	}
	k_mutex_lock(&upload_mutex, K_FOREVER);
	same = memcmp(current.session, session, sizeof(current.session)) == 0;
	if (same && current.phase == VERIFICATION_UPLOAD_BUSY && !upgrade_job &&
	    job_offset == offset && job_len == len && memcmp(job_data, data, len) == 0) {
		goto out;
	}
	if (same && last_valid && last_offset == offset && last_len == len &&
	    memcmp(last_data, data, len) == 0 && current.phase != VERIFICATION_UPLOAD_FAILED) {
		goto out;
	}
	if (current.phase == VERIFICATION_UPLOAD_BUSY) {
		err = -EBUSY;
		goto out;
	}
	if (offset == 0) {
		if (same || memcmp(current.session, expected, sizeof(current.session)) != 0) {
			err = -ESTALE;
			goto out;
		}
		memcpy(current.session, session, sizeof(current.session));
		current.next_offset = 0;
		last_valid = false;
	} else if (!same || current.phase != VERIFICATION_UPLOAD_READY ||
		   current.next_offset != offset) {
		err = -ESTALE;
		goto out;
	}
	job_offset = offset;
	job_len = len;
	memcpy(job_data, data, len);
	upgrade_job = false;
	current.phase = VERIFICATION_UPLOAD_BUSY;
	k_sem_give(&upload_work_sem);
out:
	k_mutex_unlock(&upload_mutex);
	return err;
}

int verification_upload_upgrade(const uint8_t *session)
{
	int err = 0;

	if (session == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&upload_mutex, K_FOREVER);
	if (memcmp(current.session, session, sizeof(current.session)) != 0) {
		err = -ESTALE;
	} else if (current.phase == VERIFICATION_UPLOAD_PENDING ||
		   (current.phase == VERIFICATION_UPLOAD_BUSY && upgrade_job)) {
		/* A repeated request must not repeat the flash operation. */
	} else if (current.phase != VERIFICATION_UPLOAD_READY || current.next_offset == 0) {
		err = -EBUSY;
	} else {
		upgrade_job = true;
		current.phase = VERIFICATION_UPLOAD_BUSY;
		k_sem_give(&upload_work_sem);
	}
	k_mutex_unlock(&upload_mutex);
	return err;
}

void verification_upload_thread_entry(void *arg1, void *arg2, void *arg3)
{
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		k_sem_take(&upload_work_sem, K_FOREVER);
		err = upgrade_job ? fw_upgrade_request(FW_UPGRADE_OWNER_VERIFICATION) :
			fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, job_offset,
					 job_data, job_len);
		k_mutex_lock(&upload_mutex, K_FOREVER);
		if (err != 0) {
			current.phase = VERIFICATION_UPLOAD_FAILED;
			LOG_ERR("Verification flash operation failed: %d", err);
		} else if (upgrade_job) {
			current.phase = VERIFICATION_UPLOAD_PENDING;
		} else {
			current.next_offset = job_offset + job_len;
			last_offset = job_offset;
			last_len = job_len;
			memcpy(last_data, job_data, job_len);
			last_valid = true;
			current.phase = VERIFICATION_UPLOAD_READY;
		}
		k_mutex_unlock(&upload_mutex);
	}
}
