/**
 * @file receiver.c
 * @brief Receive, verify and activate a firmware image.
 */
#include "receiver.h"
#include "fw_upgrade.h"
#include "trial.h"

#if defined(CONFIG_EASNFW_TRIAL_WATCHDOG_APPLICATION)
#include "trial_watchdog/application.h"
#endif

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(easnfw_receiver, LOG_LEVEL_INF);

/** Delay reset briefly so a remote requester can receive the response. */
#define RECEIVER_REBOOT_DELAY_MS 1000

K_MUTEX_DEFINE(receiver_mutex);
K_SEM_DEFINE(receiver_sem, 0, 1);

/** Operations queued to the firmware receiver worker. */
enum receiver_job {
	RECEIVER_WRITE,
	RECEIVER_FINISH,
	RECEIVER_ACTIVATE,
	RECEIVER_CANCEL,
};

static struct fw_receiver_status current;
static bool boot_valid;
static bool attempted_write;
static bool prepared_trial;
static uint32_t image_length;
static uint32_t expected_crc;
static struct fw_image_version expected_version;
static uint32_t running_crc;
static uint8_t fragment[FW_RECEIVER_FRAGMENT_SIZE];
static uint8_t previous[FW_RECEIVER_FRAGMENT_SIZE];
static size_t fragment_length;
static size_t previous_length;
static uint32_t fragment_offset;
static uint32_t previous_offset;
static enum receiver_job job;

__weak int fw_receiver_reboot_guard(const uint8_t *session_id)
{
	ARG_UNUSED(session_id);
	return -ENOTSUP;
}

/** @brief Restart only if the target can still be secured for this session. */
static void receiver_reboot_work_handler(struct k_work *work)
{
	int err;

	ARG_UNUSED(work);
	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = current.phase == FW_RECEIVER_PENDING ?
	      fw_receiver_reboot_guard(current.session_id) : -ESTALE;
	if (err == 0) {
		sys_reboot(SYS_REBOOT_COLD);
	}
	current.error = err;
	k_mutex_unlock(&receiver_mutex);
	LOG_WRN("Pending trial reboot deferred: %d", err);
}

K_WORK_DELAYABLE_DEFINE(fw_receiver_reboot_work, receiver_reboot_work_handler);

/** @brief Check watchdog settings and both image declarations before a trial. */
static int activation_check(void)
{
#if defined(CONFIG_EASNFW_TRIAL_WATCHDOG_APPLICATION)
	int err = trial_watchdog_check();

	if (err != 0) {
		return err;
	}
#if defined(CONFIG_EASNFW_CLOUD)
	return fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_CLOUD,
						  CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS);
#else
	return fw_upgrade_watchdog_contract_check(FW_UPGRADE_CONTRACT_SENSOR,
						  CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS);
#endif
#else
	return -ENOTSUP;
#endif
}

/** @brief Compare numeric versions without comparing struct padding. */
static bool same_version(const struct fw_image_version *a, const struct fw_image_version *b)
{
	return a->major == b->major && a->minor == b->minor &&
	       a->revision == b->revision && a->build == b->build;
}

/** @brief Check both identifiers while holding the receiver mutex. */
static int check_session(const uint8_t *boot_id, const uint8_t *session_id)
{
	if (boot_id == NULL || session_id == NULL) {
		return -EINVAL;
	}
	if (!boot_valid || memcmp(current.boot_id, boot_id, FW_RECEIVER_ID_SIZE) != 0 ||
	    current.phase == FW_RECEIVER_IDLE ||
	    memcmp(current.session_id, session_id, FW_RECEIVER_ID_SIZE) != 0) {
		return -ESTALE;
	}
	return 0;
}

int fw_receiver_status_get(struct fw_receiver_status *status)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	int err = 0;

	if (status == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&receiver_mutex, K_FOREVER);
	if (!boot_valid) {
		err = fw_upgrade_image_version(false, &current.running_version);
		if (err == 0) {
			err = sys_csrand_get(current.boot_id, sizeof(current.boot_id));
		}
		if (err == 0 && memcmp(current.boot_id, empty, sizeof(empty)) == 0) {
			err = -EIO;
		}
		if (err == 0) {
			boot_valid = true;
		}
	}
	if (err == 0) {
		current.running_confirmed = fw_upgrade_is_confirmed();
		*status = current;
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_begin(const uint8_t *boot_id, const uint8_t *previous_id,
		      const uint8_t *session_id, uint32_t length, uint32_t crc32,
		      const struct fw_image_version *version)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	int err = 0;

	if (boot_id == NULL || previous_id == NULL || session_id == NULL || version == NULL ||
	    length == 0 ||
	    length > UINT32_MAX - 3U ||
	    memcmp(session_id, empty, sizeof(empty)) == 0 ||
	    memcmp(previous_id, session_id, FW_RECEIVER_ID_SIZE) == 0) {
		return -EINVAL;
	}
	k_mutex_lock(&receiver_mutex, K_FOREVER);
	if (!boot_valid || memcmp(current.boot_id, boot_id, sizeof(current.boot_id)) != 0) {
		err = -ESTALE;
	} else if (current.phase != FW_RECEIVER_IDLE) {
		err = memcmp(current.session_id, session_id, FW_RECEIVER_ID_SIZE) == 0 &&
		      image_length == length && expected_crc == crc32 &&
		      same_version(&expected_version, version) ? 0 : -EBUSY;
	} else if (memcmp(current.session_id, previous_id, FW_RECEIVER_ID_SIZE) != 0) {
		err = -ESTALE;
	} else {
		memcpy(current.session_id, session_id, FW_RECEIVER_ID_SIZE);
		current.phase = FW_RECEIVER_READY;
		current.next_offset = 0;
		current.error = 0;
		image_length = length;
		expected_crc = crc32;
		expected_version = *version;
		running_crc = 0;
		previous_length = 0;
		attempted_write = false;
		prepared_trial = false;
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_write(const uint8_t *boot_id, const uint8_t *session_id, uint32_t offset,
		      const uint8_t *data, size_t length)
{
	int err;

	if (data == NULL || length == 0 || length > sizeof(fragment)) {
		return -EINVAL;
	}
	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = check_session(boot_id, session_id);
	if (err != 0) {
		goto out;
	}
	if (current.phase == FW_RECEIVER_BUSY && job == RECEIVER_WRITE &&
	    offset == fragment_offset && length == fragment_length &&
	    memcmp(data, fragment, length) == 0) {
		goto out;
	}
	if (previous_length != 0 && current.phase == FW_RECEIVER_READY &&
	    offset == previous_offset && length == previous_length &&
	    memcmp(data, previous, length) == 0) {
		goto out;
	}
	if (current.phase != FW_RECEIVER_READY) {
		err = -EBUSY;
	} else if (offset != current.next_offset || offset > image_length ||
		   length > image_length - offset ||
		   (length % 4U != 0 && length != image_length - offset)) {
		err = -EINVAL;
	} else {
		memcpy(fragment, data, length);
		fragment_length = length;
		fragment_offset = offset;
		job = RECEIVER_WRITE;
		current.phase = FW_RECEIVER_BUSY;
		k_sem_give(&receiver_sem);
	}
out:
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_finish(const uint8_t *boot_id, const uint8_t *session_id)
{
	int err;

	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = check_session(boot_id, session_id);
	if (err == 0 && current.phase != FW_RECEIVER_PENDING &&
	    current.phase != FW_RECEIVER_STAGED &&
	    !(current.phase == FW_RECEIVER_BUSY && job == RECEIVER_FINISH)) {
		if (current.phase != FW_RECEIVER_READY) {
			err = -EBUSY;
		} else if (current.next_offset != image_length) {
			err = -EAGAIN;
		} else if (running_crc != expected_crc) {
			err = -EBADMSG;
		} else {
			job = RECEIVER_FINISH;
			current.phase = FW_RECEIVER_BUSY;
			k_sem_give(&receiver_sem);
		}
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_activate(const uint8_t *boot_id, const uint8_t *session_id)
{
	int err;

	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = check_session(boot_id, session_id);
	if (err == 0 && current.phase != FW_RECEIVER_PENDING &&
	    !(current.phase == FW_RECEIVER_BUSY && job == RECEIVER_ACTIVATE)) {
		if (current.phase != FW_RECEIVER_STAGED) {
			err = -EBUSY;
		} else {
			job = RECEIVER_ACTIVATE;
			current.phase = FW_RECEIVER_BUSY;
			k_sem_give(&receiver_sem);
		}
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_reboot(const uint8_t *boot_id, const uint8_t *session_id)
{
	int err;

	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = check_session(boot_id, session_id);
	if (err == 0 && current.phase != FW_RECEIVER_PENDING) {
		err = -EBUSY;
	}
	if (err == 0) {
		err = k_work_schedule(&fw_receiver_reboot_work, K_MSEC(RECEIVER_REBOOT_DELAY_MS));
		if (err >= 0) {
			err = 0;
		}
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

int fw_receiver_cancel(const uint8_t *boot_id, const uint8_t *session_id)
{
	int err;

	k_mutex_lock(&receiver_mutex, K_FOREVER);
	err = check_session(boot_id, session_id);
	if (err == 0 && !(current.phase == FW_RECEIVER_BUSY && job == RECEIVER_CANCEL)) {
		if (current.phase == FW_RECEIVER_BUSY || current.phase == FW_RECEIVER_PENDING) {
			err = -EBUSY;
		} else {
			job = RECEIVER_CANCEL;
			current.phase = FW_RECEIVER_BUSY;
			k_sem_give(&receiver_sem);
		}
	}
	k_mutex_unlock(&receiver_mutex);
	return err;
}

void fw_receiver_thread_entry(void *arg1, void *arg2, void *arg3)
{
	struct fw_image_version version;
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		k_sem_take(&receiver_sem, K_FOREVER);
		if (job == RECEIVER_WRITE) {
			size_t padded = ROUND_UP(fragment_length, 4U);

			memset(fragment + fragment_length, 0xff, padded - fragment_length);
			attempted_write = true;
			err = fw_upgrade_write(FW_UPGRADE_OWNER_AUTOMATIC, fragment_offset,
					       fragment, padded);
		} else if (job == RECEIVER_FINISH) {
			err = fw_upgrade_image_version(true, &version);
			if (err == 0 && !same_version(&version, &expected_version)) {
				err = -EBADMSG;
			}
		} else if (job == RECEIVER_ACTIVATE) {
			err = activation_check();
			if (err == 0) {
				err = fw_trial_prepare(current.session_id, &current.running_version,
						       &expected_version);
			}
			if (err == 0) {
				prepared_trial = true;
				err = fw_upgrade_request(FW_UPGRADE_OWNER_AUTOMATIC);
			}
		} else {
			if (prepared_trial) {
				err = fw_upgrade_cancel_trial(current.session_id);
			} else {
				err = attempted_write ? fw_upgrade_cancel(FW_UPGRADE_OWNER_AUTOMATIC) : 0;
				if (err == -ENOENT) {
					err = 0;
				}
			}
		}
		k_mutex_lock(&receiver_mutex, K_FOREVER);
		if (err != 0) {
			current.phase = FW_RECEIVER_FAILED;
			current.error = err;
		} else if (job == RECEIVER_WRITE) {
			running_crc = crc32_ieee_update(running_crc, fragment, fragment_length);
			memcpy(previous, fragment, fragment_length);
			previous_length = fragment_length;
			previous_offset = fragment_offset;
			current.next_offset = fragment_offset + fragment_length;
			current.phase = FW_RECEIVER_READY;
		} else if (job == RECEIVER_FINISH) {
			current.phase = FW_RECEIVER_STAGED;
		} else if (job == RECEIVER_ACTIVATE) {
			current.phase = FW_RECEIVER_PENDING;
		} else {
			current.next_offset = 0;
			current.error = 0;
			current.phase = FW_RECEIVER_IDLE;
		}
		k_mutex_unlock(&receiver_mutex);
	}
}
