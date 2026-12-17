/**
 * @file nvs_store.h
 * @brief Shared non-volatile settings storage interface.
 */
#ifndef EASNFW_NVS_STORE_H
#define EASNFW_NVS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Persistent entry identifiers shared by both firmware components. */
enum nvs_store_entry {
	NVS_STORE_RESET_HISTORY = 0x100,
	/** Most recent non-reset fatal diagnostic snapshot. */
	NVS_STORE_DIAGNOSTIC = 0x101,
	/** Most recent automatic-update trial and outcome. */
	NVS_STORE_UPDATE_TRIAL = 0x102,
	/** Unresolved EASNFW-CLOUD automatic-update coordinator attempt. */
	NVS_STORE_CLOUD_UPDATE_ATTEMPT = 0x103,
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	/** Isolated diagnostic snapshot for verification fault injection. */
	NVS_STORE_VERIFICATION_DIAGNOSTIC = 0x1f0,
	/** Isolated reset history for verification fault injection. */
	NVS_STORE_VERIFICATION_RESET_HISTORY = 0x1f1,
#endif
};

/**
 * @brief Mount the application's dedicated NVS partition.
 *
 * @return 0 on success or a negative error code.
 */
int nvs_store_init(void);

/**
 * @brief Check whether the NVS partition is mounted.
 *
 * @return True if the partition is ready.
 */
bool nvs_store_is_ready(void);

/**
 * @brief Read an entry of exactly the expected size.
 *
 * @param id Entry identifier.
 * @param data Destination buffer.
 * @param length Expected entry length.
 * @return 0 on success, -ENOENT if absent, or another negative error code.
 */
int nvs_store_read(enum nvs_store_entry id, void *data, size_t length);

/**
 * @brief Write an entry as one NVS transaction.
 *
 * @param id Entry identifier.
 * @param data Entry contents.
 * @param length Entry length.
 * @return 0 on success or a negative error code.
 */
int nvs_store_write(enum nvs_store_entry id, const void *data, size_t length);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Remove an isolated verification entry.
 *
 * @return 0 on success or a negative error code.
 */
int nvs_store_clear_verification_diagnostic(void);

/**
 * @brief Remove the isolated verification reset history.
 *
 * @return 0 on success or a negative error code.
 */
int nvs_store_clear_verification_reset_history(void);
#endif

#endif
