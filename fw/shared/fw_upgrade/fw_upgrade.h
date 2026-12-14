#ifndef EASNFW_FW_UPGRADE_H
#define EASNFW_FW_UPGRADE_H

#include <stddef.h>
#include <stdint.h>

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
 * @return 0 on success or a negative error code.
 */
int fw_upgrade_cancel(enum fw_upgrade_owner owner);

#endif