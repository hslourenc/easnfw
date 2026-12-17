/**
 * @file mass_storage.h
 * @brief EASNFW-SENSOR mass-storage initialization interface.
 */
#ifndef EASNFW_MASS_STORAGE_H
#define EASNFW_MASS_STORAGE_H

/** Current state of the SD filesystem mount. */
enum mass_storage_state {
	MASS_STORAGE_PENDING,
	MASS_STORAGE_READY,
	MASS_STORAGE_FAILED,
};

/**
 * @brief Initialize and mount the existing SD filesystem without formatting it.
 *
 * A failed mount is not retried until reset.
 *
 * @return 0 on success or a negative error code.
 */
int mass_storage_init(void);

/**
 * @brief Get the current mount state.
 *
 * @return The current mass storage state.
 */
enum mass_storage_state mass_storage_state_get(void);

#endif
