#ifndef EASNFW_FW_UPGRADE_H
#define EASNFW_FW_UPGRADE_H

#include <stddef.h>
#include <stdint.h>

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
 * be flash-aligned and must not overlap the MCUboot trailer.
 *
 * @param offset Byte offset in the secondary slot.
 * @param data Fragment data.
 * @param length Fragment length in bytes.
 * @return 0 on success, or a negative error code.
 */
int fw_upgrade_write(size_t offset, const uint8_t *data, size_t length);

/**
 * @brief Request a test upgrade using the uploaded secondary-slot image.
 *
 * @return 0 on success, or a negative error code.
 */
int fw_upgrade_request(void);

#endif