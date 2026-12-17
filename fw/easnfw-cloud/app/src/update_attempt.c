/**
 * @file update_attempt.c
 * @brief Persist and reconcile firmware-update attempt state.
 */
#include "update_attempt.h"

#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

/** Format marker, version and size of the coordinator's NVS record. */
#define ATTEMPT_MAGIC 0x54414345U
#define ATTEMPT_FORMAT_VERSION 1U
#define ATTEMPT_SIZE 76U
/** Byte offset of the CRC field in the persistent attempt record. */
#define ATTEMPT_CRC_OFFSET 72U

K_MUTEX_DEFINE(update_attempt_mutex);

/** @brief Compare versions without relying on structure padding. */
static bool same_version(const struct mock_update_version *a, const struct mock_update_version *b)
{
	return a->major == b->major && a->minor == b->minor &&
	       a->revision == b->revision && a->build == b->build;
}

/** @brief Compare the identity of two attempts regardless of their state. */
static bool same_attempt(const struct cloud_update_attempt *a,
			 const struct cloud_update_attempt *b)
{
	return a->target == b->target &&
	       memcmp(a->candidate_id, b->candidate_id, FW_RECEIVER_ID_SIZE) == 0 &&
	       memcmp(a->boot_id, b->boot_id, FW_RECEIVER_ID_SIZE) == 0 &&
	       memcmp(a->session_id, b->session_id, FW_RECEIVER_ID_SIZE) == 0 &&
	       same_version(&a->previous, &b->previous) && same_version(&a->candidate, &b->candidate);
}

/** @brief Reject incomplete or ambiguous attempt identities. */
static bool valid_attempt(const struct cloud_update_attempt *attempt)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];

	return attempt != NULL &&
	       attempt->state >= CLOUD_UPDATE_ATTEMPT_PREPARED &&
	       attempt->state <= CLOUD_UPDATE_ATTEMPT_TRANSFERRING &&
	       (attempt->target == MOCK_UPDATE_SENSOR || attempt->target == MOCK_UPDATE_CLOUD) &&
	       memcmp(attempt->candidate_id, empty, sizeof(empty)) != 0 &&
	       memcmp(attempt->boot_id, empty, sizeof(empty)) != 0 &&
	       memcmp(attempt->session_id, empty, sizeof(empty)) != 0 &&
	       !same_version(&attempt->previous, &attempt->candidate);
}

/** @brief Encode one numeric image version. */
static void put_version(uint8_t *output, const struct mock_update_version *version)
{
	output[0] = version->major;
	output[1] = version->minor;
	sys_put_le16(version->revision, output + 2U);
	sys_put_le32(version->build, output + 4U);
}

/** @brief Decode one numeric image version. */
static void get_version(const uint8_t *input, struct mock_update_version *version)
{
	version->major = input[0];
	version->minor = input[1];
	version->revision = sys_get_le16(input + 2U);
	version->build = sys_get_le32(input + 4U);
}

/** @brief Read an attempt while holding the attempt mutex. */
static int read_attempt(struct cloud_update_attempt *attempt)
{
	uint8_t encoded[ATTEMPT_SIZE];
	int err = nvs_store_read(NVS_STORE_CLOUD_UPDATE_ATTEMPT, encoded, sizeof(encoded));

	if (err == -ENOENT) {
		memset(attempt, 0, sizeof(*attempt));
		return 0;
	}
	if (err != 0) {
		return err;
	}
	if (sys_get_le32(encoded) != ATTEMPT_MAGIC || encoded[4] != ATTEMPT_FORMAT_VERSION ||
	    encoded[7] != 0 ||
	    sys_get_le32(encoded + ATTEMPT_CRC_OFFSET) !=
		    crc32_ieee(encoded, ATTEMPT_CRC_OFFSET)) {
		return -EBADMSG;
	}
	attempt->state = encoded[5];
	attempt->target = encoded[6];
	memcpy(attempt->candidate_id, encoded + 8U, FW_RECEIVER_ID_SIZE);
	memcpy(attempt->boot_id, encoded + 24U, FW_RECEIVER_ID_SIZE);
	memcpy(attempt->session_id, encoded + 40U, FW_RECEIVER_ID_SIZE);
	get_version(encoded + 56U, &attempt->previous);
	get_version(encoded + 64U, &attempt->candidate);
	return valid_attempt(attempt) ? 0 : -EBADMSG;
}

/** @brief Write an attempt as one NVS entry while holding the attempt mutex. */
static int write_attempt(const struct cloud_update_attempt *attempt)
{
	uint8_t encoded[ATTEMPT_SIZE] = {0};

	sys_put_le32(ATTEMPT_MAGIC, encoded);
	encoded[4] = ATTEMPT_FORMAT_VERSION;
	encoded[5] = attempt->state;
	encoded[6] = attempt->target;
	memcpy(encoded + 8U, attempt->candidate_id, FW_RECEIVER_ID_SIZE);
	memcpy(encoded + 24U, attempt->boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(encoded + 40U, attempt->session_id, FW_RECEIVER_ID_SIZE);
	put_version(encoded + 56U, &attempt->previous);
	put_version(encoded + 64U, &attempt->candidate);
	sys_put_le32(crc32_ieee(encoded, ATTEMPT_CRC_OFFSET), encoded + ATTEMPT_CRC_OFFSET);
	return nvs_store_write(NVS_STORE_CLOUD_UPDATE_ATTEMPT, encoded, sizeof(encoded));
}

int cloud_update_attempt_get(struct cloud_update_attempt *attempt)
{
	int err;

	if (attempt == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(attempt);
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}

int cloud_update_attempt_start(const struct cloud_update_attempt *attempt)
{
	struct cloud_update_attempt existing;
	int err;

	if (!valid_attempt(attempt) || attempt->state != CLOUD_UPDATE_ATTEMPT_TRANSFERRING) {
		return -EINVAL;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(&existing);
	if (err == 0 && (existing.state == CLOUD_UPDATE_ATTEMPT_CONFIRMED ||
			 existing.state == CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED)) {
		err = same_attempt(&existing, attempt) ? -EALREADY : write_attempt(attempt);
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_NONE) {
		err = existing.state == CLOUD_UPDATE_ATTEMPT_TRANSFERRING &&
		      same_attempt(&existing, attempt) ? 0 : -EBUSY;
	} else if (err == 0) {
		err = write_attempt(attempt);
	}
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}

int cloud_update_attempt_prepare(const struct cloud_update_attempt *attempt)
{
	struct cloud_update_attempt existing;
	int err;

	if (!valid_attempt(attempt) || attempt->state != CLOUD_UPDATE_ATTEMPT_PREPARED) {
		return -EINVAL;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(&existing);
	if (err == 0 && (existing.state == CLOUD_UPDATE_ATTEMPT_CONFIRMED ||
			 existing.state == CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED)) {
		err = same_attempt(&existing, attempt) ? -EALREADY : write_attempt(attempt);
	} else if (err == 0 && existing.state == CLOUD_UPDATE_ATTEMPT_TRANSFERRING) {
		err = same_attempt(&existing, attempt) ? write_attempt(attempt) : -EBUSY;
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_NONE) {
		err = same_attempt(&existing, attempt) ? 0 : -EBUSY;
	} else if (err == 0) {
		err = write_attempt(attempt);
	}
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}

int cloud_update_attempt_pending(const struct cloud_update_attempt *attempt)
{
	struct cloud_update_attempt existing;
	int err;

	if (!valid_attempt(attempt)) {
		return -EINVAL;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(&existing);
	if (err == 0 && existing.state == CLOUD_UPDATE_ATTEMPT_NONE) {
		err = -ENOENT;
	} else if (err == 0 && !same_attempt(&existing, attempt)) {
		err = -ESTALE;
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_PREPARED &&
		   existing.state != CLOUD_UPDATE_ATTEMPT_PENDING) {
		err = -EALREADY;
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_PENDING) {
		existing.state = CLOUD_UPDATE_ATTEMPT_PENDING;
		err = write_attempt(&existing);
	}
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}

int cloud_update_attempt_cancel(const struct cloud_update_attempt *attempt)
{
	struct cloud_update_attempt existing;
	int err;

	if (!valid_attempt(attempt)) {
		return -EINVAL;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(&existing);
	if (err == 0 && (existing.state == CLOUD_UPDATE_ATTEMPT_NONE ||
			 !same_attempt(&existing, attempt))) {
		err = -ESTALE;
	} else if (err == 0 && existing.state == CLOUD_UPDATE_ATTEMPT_PENDING) {
		err = -EBUSY;
	} else if (err == 0 && existing.state == CLOUD_UPDATE_ATTEMPT_CONFIRMED) {
		err = -EALREADY;
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED) {
		existing.state = CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
		err = write_attempt(&existing);
	}
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}

/** @brief Compare a receiver image version to coordinator metadata. */
static bool matching_version(const struct fw_image_version *image,
			     const struct mock_update_version *version)
{
	return image->major == version->major && image->minor == version->minor &&
	       image->revision == version->revision && image->build == version->build;
}

int cloud_update_attempt_resolve(const struct cloud_update_attempt *attempt,
				 const struct fw_receiver_status *status,
				 const struct fw_trial *trial)
{
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	struct cloud_update_attempt existing;
	enum cloud_update_attempt_state outcome;
	int err;

	if (!valid_attempt(attempt) || status == NULL || trial == NULL) {
		return -EINVAL;
	}
	if (memcmp(status->boot_id, empty, sizeof(empty)) == 0) {
		return -EBADMSG;
	}
	if (memcmp(status->boot_id, attempt->boot_id, FW_RECEIVER_ID_SIZE) == 0 ||
	    !status->running_confirmed || trial->result == FW_TRIAL_PENDING ||
	    trial->result == FW_TRIAL_NONE) {
		return -EAGAIN;
	}
	if (memcmp(trial->session_id, attempt->session_id, FW_RECEIVER_ID_SIZE) != 0 ||
	    !matching_version(&trial->previous, &attempt->previous) ||
	    !matching_version(&trial->candidate, &attempt->candidate)) {
		return -ESTALE;
	}
	if (trial->result == FW_TRIAL_CONFIRMED &&
	    matching_version(&status->running_version, &attempt->candidate)) {
		outcome = CLOUD_UPDATE_ATTEMPT_CONFIRMED;
	} else if (trial->result == FW_TRIAL_NOT_INSTALLED &&
		   matching_version(&status->running_version, &attempt->previous)) {
		outcome = CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED;
	} else {
		return -ESTALE;
	}
	k_mutex_lock(&update_attempt_mutex, K_FOREVER);
	err = read_attempt(&existing);
	if (err == 0 && (existing.state == CLOUD_UPDATE_ATTEMPT_NONE ||
			 !same_attempt(&existing, attempt))) {
		err = -ESTALE;
	} else if (err == 0 && (existing.state == CLOUD_UPDATE_ATTEMPT_CONFIRMED ||
				 existing.state == CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED)) {
		err = existing.state == outcome ? 0 : -ESTALE;
	} else if (err == 0 && existing.state != CLOUD_UPDATE_ATTEMPT_PREPARED &&
		   existing.state != CLOUD_UPDATE_ATTEMPT_PENDING) {
		err = -EINVAL;
	} else if (err == 0) {
		existing.state = outcome;
		err = write_attempt(&existing);
	}
	k_mutex_unlock(&update_attempt_mutex);
	return err;
}
