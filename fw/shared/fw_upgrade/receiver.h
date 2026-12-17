/**
 * @file receiver.h
 * @brief Firmware image receiver interface.
 */
#ifndef EASNFW_FW_UPGRADE_RECEIVER_H
#define EASNFW_FW_UPGRADE_RECEIVER_H

#include "fw_upgrade.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of an update session identifier and a per-boot identifier. */
#define FW_RECEIVER_ID_SIZE 16U
/** Maximum unpadded image bytes in one update fragment. */
#define FW_RECEIVER_FRAGMENT_SIZE 128U

/** State of the automatic update receiver. */
enum fw_receiver_phase {
	FW_RECEIVER_IDLE,
	FW_RECEIVER_READY,
	FW_RECEIVER_BUSY,
	FW_RECEIVER_FAILED,
	FW_RECEIVER_PENDING,
	FW_RECEIVER_STAGED,
};

/** Snapshot of one automatic update session. */
struct fw_receiver_status {
	uint8_t boot_id[FW_RECEIVER_ID_SIZE];
	uint8_t session_id[FW_RECEIVER_ID_SIZE];
	enum fw_receiver_phase phase;
	uint32_t next_offset;
	int error;
	struct fw_image_version running_version;
	bool running_confirmed;
};

/**
 * @brief Retrieve the current session and boot identifier.
 *
 * @param status Receives the status.
 * @return 0 on success or a negative error code.
 */
int fw_receiver_status_get(struct fw_receiver_status *status);

/**
 * @brief Start a session for an image with the given length and CRC32.
 *
 * The session is volatile and must be restarted after a reboot.
 *
 * @param boot_id Current receiver boot identifier.
 * @param previous_id Session identifier returned by the idle status.
 * @param session_id Nonzero sender-generated session identifier.
 * @param length Unpadded image length.
 * @param crc32 CRC32 of the unpadded image.
 * @param version Expected numeric version in the candidate image header.
 * @return 0 on acceptance or a negative error code.
 */
int fw_receiver_begin(const uint8_t *boot_id, const uint8_t *previous_id,
		      const uint8_t *session_id, uint32_t length, uint32_t crc32,
		      const struct fw_image_version *version);

/**
 * @brief Queue a contiguous image fragment or acknowledge its exact retry.
 *
 * @param boot_id Current receiver boot identifier.
 * @param session_id Current session identifier.
 * @param offset Unpadded byte offset.
 * @param data Fragment bytes.
 * @param length Number of fragment bytes.
 * @return 0 on acceptance or a negative error code.
 */
int fw_receiver_write(const uint8_t *boot_id, const uint8_t *session_id, uint32_t offset,
		      const uint8_t *data, size_t length);

/**
 * @brief Check the staged image after all bytes pass the CRC check.
 *
 * @param boot_id Current receiver boot identifier.
 * @param session_id Current session identifier.
 * @return 0 on acceptance or a negative error code.
 */
int fw_receiver_finish(const uint8_t *boot_id, const uint8_t *session_id);

/**
 * @brief Queue an MCUboot test upgrade for a staged image without resetting.
 *
 * The worker requires a compatible running watchdog and matching protected
 * watchdog declarations in both slots. MCUboot authentication and trusted
 * signing remain necessary independently of these checks.
 *
 * @param boot_id Current receiver boot identifier.
 * @param session_id Current session identifier.
 * @return 0 on acceptance or a negative error code.
 */
int fw_receiver_activate(const uint8_t *boot_id, const uint8_t *session_id);

/**
 * @brief Schedule a reboot for the identified pending trial.
 *
 * A delayed reboot allows the request response to be transmitted. Repeated
 * requests for the same pending session do not postpone the reboot.
 *
 * @param boot_id Current receiver boot identifier.
 * @param session_id Current session identifier.
 * @return 0 when scheduled, -EBUSY if no upgrade is pending, or another error.
 */
int fw_receiver_reboot(const uint8_t *boot_id, const uint8_t *session_id);

/**
 * @brief Secure the target for a pending trial reboot.
 *
 * A successful implementation keeps any relevant resources locked until the
 * immediately following reboot. The default implementation refuses reset.
 *
 * @param session_id Current pending session identifier.
 * @return 0 when reset is safe, or a negative error.
 */
int fw_receiver_reboot_guard(const uint8_t *session_id);

/**
 * @brief Queue cancellation of a session without erasing its staged image.
 *
 * @param boot_id Current receiver boot identifier.
 * @param session_id Current session identifier.
 * @return 0 on acceptance or a negative error code.
 */
int fw_receiver_cancel(const uint8_t *boot_id, const uint8_t *session_id);

/** @brief Process queued flash operations outside the IFL receive thread. */
void fw_receiver_thread_entry(void *arg1, void *arg2, void *arg3);

#endif
