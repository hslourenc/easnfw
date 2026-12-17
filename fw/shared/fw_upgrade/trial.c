/**
 * @file trial.c
 * @brief Track and confirm trial firmware images.
 */
#include "trial.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

/** Magic, version and encoded size of the NVS trial record. */
#define TRIAL_MAGIC 0x4c525445U
#define TRIAL_VERSION 1U
#define TRIAL_SIZE 44U
/** Byte offset of the CRC field in the persistent trial record. */
#define TRIAL_CRC_OFFSET 40U

K_MUTEX_DEFINE(fw_trial_mutex);

/** @brief Compare numeric versions without comparing structure padding. */
static bool same_version(const struct fw_image_version *a, const struct fw_image_version *b)
{
	return a->major == b->major && a->minor == b->minor &&
	       a->revision == b->revision && a->build == b->build;
}

/** @brief Encode one numeric image version. */
static void put_version(uint8_t *output, const struct fw_image_version *version)
{
	output[0] = version->major;
	output[1] = version->minor;
	sys_put_le16(version->revision, output + 2U);
	sys_put_le32(version->build, output + 4U);
}

/** @brief Decode one numeric image version. */
static void get_version(const uint8_t *input, struct fw_image_version *version)
{
	version->major = input[0];
	version->minor = input[1];
	version->revision = sys_get_le16(input + 2U);
	version->build = sys_get_le32(input + 4U);
}

/** @brief Read and validate a trial while holding the trial mutex. */
static int read_trial(struct fw_trial *trial)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	uint8_t encoded[TRIAL_SIZE];
	int err = nvs_store_read(NVS_STORE_UPDATE_TRIAL, encoded, sizeof(encoded));

	if (err == -ENOENT) {
		memset(trial, 0, sizeof(*trial));
		return 0;
	}
	if (err != 0) {
		return err;
	}
	if (sys_get_le32(encoded) != TRIAL_MAGIC || encoded[4] != TRIAL_VERSION ||
	    encoded[5] < FW_TRIAL_PENDING || encoded[5] > FW_TRIAL_NOT_INSTALLED ||
	    encoded[6] != 0 || encoded[7] != 0 ||
	    sys_get_le32(encoded + TRIAL_CRC_OFFSET) != crc32_ieee(encoded, TRIAL_CRC_OFFSET)) {
		return -EBADMSG;
	}
	trial->result = encoded[5];
	memcpy(trial->session_id, encoded + 8U, sizeof(trial->session_id));
	get_version(encoded + 24U, &trial->previous);
	get_version(encoded + 32U, &trial->candidate);
	if (memcmp(trial->session_id, empty, sizeof(empty)) == 0 ||
	    same_version(&trial->previous, &trial->candidate)) {
		return -EBADMSG;
	}
	return 0;
}

/** @brief Write a trial as one NVS transaction while holding the trial mutex. */
static int write_trial(const struct fw_trial *trial)
{
	uint8_t encoded[TRIAL_SIZE] = {0};

	sys_put_le32(TRIAL_MAGIC, encoded);
	encoded[4] = TRIAL_VERSION;
	encoded[5] = trial->result;
	memcpy(encoded + 8U, trial->session_id, sizeof(trial->session_id));
	put_version(encoded + 24U, &trial->previous);
	put_version(encoded + 32U, &trial->candidate);
	sys_put_le32(crc32_ieee(encoded, TRIAL_CRC_OFFSET), encoded + TRIAL_CRC_OFFSET);
	return nvs_store_write(NVS_STORE_UPDATE_TRIAL, encoded, sizeof(encoded));
}

int fw_trial_get(struct fw_trial *trial)
{
	int err;

	if (trial == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&fw_trial_mutex, K_FOREVER);
	err = read_trial(trial);
	k_mutex_unlock(&fw_trial_mutex);
	return err;
}

int fw_trial_prepare(const uint8_t *session_id, const struct fw_image_version *previous,
		     const struct fw_image_version *candidate)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	struct fw_trial trial;
	int err;

	if (session_id == NULL || previous == NULL || candidate == NULL ||
	    memcmp(session_id, empty, sizeof(empty)) == 0 || same_version(previous, candidate)) {
		return -EINVAL;
	}
	k_mutex_lock(&fw_trial_mutex, K_FOREVER);
	err = read_trial(&trial);
	if (err == 0 && trial.result == FW_TRIAL_PENDING) {
		err = memcmp(trial.session_id, session_id, sizeof(trial.session_id)) == 0 &&
		      same_version(&trial.previous, previous) &&
		      same_version(&trial.candidate, candidate) ? 0 : -EBUSY;
	} else if (err == 0) {
		trial.result = FW_TRIAL_PENDING;
		memcpy(trial.session_id, session_id, sizeof(trial.session_id));
		trial.previous = *previous;
		trial.candidate = *candidate;
		err = write_trial(&trial);
	}
	k_mutex_unlock(&fw_trial_mutex);
	return err;
}

/** @brief Resolve a pending trial when the observation is conclusive. */
static int observe(const struct fw_image_version *running, bool confirmed, bool after_boot)
{
	struct fw_trial trial;
	int err;

	if (running == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&fw_trial_mutex, K_FOREVER);
	err = read_trial(&trial);
	if (err == 0 && trial.result == FW_TRIAL_PENDING) {
		if (!same_version(running, &trial.previous) &&
		    !same_version(running, &trial.candidate)) {
			err = -ESTALE;
		} else if (confirmed && (after_boot || same_version(running, &trial.candidate))) {
			trial.result = same_version(running, &trial.candidate) ?
				       FW_TRIAL_CONFIRMED : FW_TRIAL_NOT_INSTALLED;
			err = write_trial(&trial);
		}
	}
	k_mutex_unlock(&fw_trial_mutex);
	return err;
}

int fw_trial_observe(const struct fw_image_version *running, bool confirmed)
{
	return observe(running, confirmed, true);
}

int fw_trial_confirmed(const struct fw_image_version *running)
{
	return observe(running, true, false);
}

int fw_trial_cancel(const uint8_t *session_id)
{
	struct fw_trial trial;
	int err;

	if (session_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&fw_trial_mutex, K_FOREVER);
	err = read_trial(&trial);
	if (err == 0 && (trial.result == FW_TRIAL_NONE ||
			 memcmp(trial.session_id, session_id, sizeof(trial.session_id)) != 0)) {
		err = -ESTALE;
	} else if (err == 0 && trial.result == FW_TRIAL_CONFIRMED) {
		err = -EALREADY;
	} else if (err == 0 && trial.result == FW_TRIAL_PENDING) {
		trial.result = FW_TRIAL_NOT_INSTALLED;
		err = write_trial(&trial);
	}
	k_mutex_unlock(&fw_trial_mutex);
	return err;
}
