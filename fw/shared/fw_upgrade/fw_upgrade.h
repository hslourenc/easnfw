/**
 * @file fw_upgrade.h
 * @brief Shared firmware-upgrade interface.
 */
#ifndef EASNFW_FW_UPGRADE_H
#define EASNFW_FW_UPGRADE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Numeric version stored in an MCUboot image header. */
struct fw_image_version {
	uint8_t major;
	uint8_t minor;
	uint16_t revision;
	uint32_t build;
};

/** Vendor-reserved protected MCUboot TLV for the trial-watchdog contract. */
#define FW_UPGRADE_WATCHDOG_CONTRACT_TLV 0x00a0U

/** Components identified by a trial-watchdog image contract. */
enum fw_upgrade_contract_component {
	/** EASNFW-SENSOR application image. */
	FW_UPGRADE_CONTRACT_SENSOR = 1,
	/** EASNFW-CLOUD application image. */
	FW_UPGRADE_CONTRACT_CLOUD = 2,
};

/** Trial-watchdog settings declared by an image's protected metadata. */
struct fw_upgrade_watchdog_contract {
	enum fw_upgrade_contract_component component;
	uint32_t timeout_ms;
};

/** Independent clients that can stage an image in the secondary slot. */
enum fw_upgrade_owner {
	FW_UPGRADE_OWNER_VERIFICATION,
	FW_UPGRADE_OWNER_AUTOMATIC,
};

/**
 * @brief Confirm the running image with MCUboot.
 *
 * @return 0 on success, or a negative error code.
 */
int fw_upgrade_confirm(void);

/** @brief Report whether MCUboot considers the running image confirmed. */
bool fw_upgrade_is_confirmed(void);

/**
 * @brief Read the numeric version of the active or secondary MCUboot image.
 *
 * Header parsing does not authenticate the image.
 *
 * @param secondary Select the secondary rather than the active slot.
 * @param version Receives the decoded version.
 * @return 0 on success or a negative error code.
 */
int fw_upgrade_image_version(bool secondary, struct fw_image_version *version);

/**
 * @brief Read the trial-watchdog contract in a protected MCUboot TLV.
 *
 * This only parses flash. It does not authenticate the image or establish
 * that its firmware honors the declared contract. MCUboot must validate the
 * image, and the signing process must enforce the contract independently.
 *
 * @param secondary Select the secondary rather than the active slot.
 * @param contract Receives the decoded contract on success.
 * @return 0 on success, -ENOENT if absent, or another negative error.
 */
int fw_upgrade_watchdog_contract_read(bool secondary,
				      struct fw_upgrade_watchdog_contract *contract);

/**
 * @brief Compare both image contracts with the expected watchdog settings.
 *
 * This parses metadata only; it does not authenticate either image or check
 * the running watchdog. Callers must establish those guarantees separately.
 *
 * @param component Expected component for both images.
 * @param timeout_ms Expected watchdog timeout.
 * @return 0 if both declarations match, -ENOTSUP on mismatch, or another error.
 */
int fw_upgrade_watchdog_contract_check(enum fw_upgrade_contract_component component,
				       uint32_t timeout_ms);

/**
 * @brief Write a contiguous image fragment to the secondary slot.
 *
 * An offset of zero erases the slot and starts a new upload. Fragments must
 * be flash-aligned and must not overlap the MCUboot trailer. Writes are
 * rejected while the running image is unconfirmed, a swap is pending, or
 * another client owns the upload. The owner retains the slot across fragments
 * until cancellation or reboot; callers of the same owner must serialize
 * their own sessions.
 *
 * @param owner Upload client.
 * @param offset Byte offset in the secondary slot.
 * @param data Fragment data.
 * @param length Fragment length in bytes.
 * @return 0 on success, -EBUSY if the slot is needed for a swap or rollback,
 *         or another negative error code.
 */
int fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
		     size_t length);

/**
 * @brief Request a test upgrade using the uploaded secondary-slot image.
 *
 * @param owner Upload client.
 * @return 0 on success, -EBUSY if a swap or rollback is pending,
 *         or another negative error code.
 */
int fw_upgrade_request(enum fw_upgrade_owner owner);

/**
 * @brief Release an incomplete upload without erasing the secondary slot.
 *
 * @param owner Upload client.
 * @return 0 on success, -ENOENT if this client owns no upload, -EBUSY if
 *         the slot is needed for a swap or rollback, or another error.
 */
int fw_upgrade_cancel(enum fw_upgrade_owner owner);

/**
 * @brief Cancel a prepared automatic trial before releasing its upload.
 *
 * The slot remains owned if the trial cannot be recorded or a swap is
 * pending. Available when the automatic update receiver is enabled.
 *
 * @param session_id Receiver session whose trial was prepared.
 * @return 0 on success or a negative error.
 */
int fw_upgrade_cancel_trial(const uint8_t *session_id);

#endif