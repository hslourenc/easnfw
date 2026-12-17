/**
 * @file initialization.h
 * @brief Shared firmware initialization interface.
 */
#ifndef EASNFW_INITIALIZATION_H
#define EASNFW_INITIALIZATION_H

#include "ifl/ifl.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Firmware version and Zephyr hardware-information reset-cause bitmask. */
struct init_fw_info {
	const char *version;
	uint32_t reset_cause;
};

/** Most recently received peer information and its local receive order. */
struct init_peer_info {
	uint8_t version[IFL_FW_VERSION_MAX_SIZE];
	size_t version_len;
	uint32_t reset_cause;
	uint64_t receive_order;
	bool valid;
};

/** Result of the local peer firmware handshake. */
enum init_peer_handshake_status {
	PEER_HANDSHAKE_STATUS_NOT_STARTED,
	PEER_HANDSHAKE_STATUS_SUCCESS,
	PEER_HANDSHAKE_STATUS_FAILED,
};

/** Snapshot of the local handshake attempt and its transmission results. */
struct init_peer_handshake {
	enum init_peer_handshake_status status;
	bool request_made;
	enum ifl_tx_request_status tx_status;
	bool ack_timed_out;
	bool cmd_acked;
	bool cmd_accepted;
	bool response_timed_out;
};

/** Firmware component performing initialization. */
enum init_component {
	INIT_COMPONENT_SENSOR,
	INIT_COMPONENT_CLOUD,
};

/**
 * @brief Perform the application's startup initialization.
 *
 * @param component Firmware component being initialized.
 * @return 0 on success, or a negative NVS, error-handling or IFL
 *         initialization error code. A peer handshake failure is reported
 *         separately and does not change this return value.
 */
int init_run(enum init_component component);

/**
 * @brief Confirm the running image if no fatal error is latched.
 *
 * Call only after the component's required local initialization succeeds.
 *
 * @return 0 on success, -ECANCELED if a fatal error is latched, or another
 *         negative error code.
 */
int init_confirm_image(void);

/**
 * @brief Obtain the running firmware version and SoC reset cause.
 *
 * @param info Destination for the firmware information.
 * @return 0 on success, or a negative error code.
 */
int init_get_fw_info(struct init_fw_info *info);

/**
 * @brief Exchange firmware information with the peer over IFL.
 *
 * @return 0 on success, or a negative error code.
 */
int init_peer_handshake(void);

/**
 * @brief Obtain a consistent copy of the local handshake result.
 *
 * @param result Destination for the handshake result.
 * @return 0 on success, or a negative error code.
 */
int init_peer_handshake_get(struct init_peer_handshake *result);

/**
 * @brief Clear the peer information snapshot before enabling IFL reception.
 */
void init_peer_info_reset(void);

/**
 * @brief Update the peer snapshot if the received information is newer.
 *
 * @param info Validated firmware information from the peer.
 * @param receive_order Frame order assigned by the IFL Frame Parser Thread.
 * @return 0 on success, or a negative error code.
 */
int init_peer_info_update(const struct ifl_fw_info *info, uint64_t receive_order);

/**
 * @brief Obtain a consistent copy of the peer information snapshot.
 *
 * @param info Destination for the snapshot, including its validity flag.
 * @return 0 on success, or a negative error code.
 */
int init_peer_info_get(struct init_peer_info *info);

/**
 * @brief Handle a validated firmware-information command.
 *
 * @param peer Information supplied by the peer.
 * @param receive_order Frame order assigned by the IFL Frame Parser Thread.
 * @param response Destination for the local firmware-information payload.
 * @param capacity Available response bytes.
 * @param response_len Receives the number of response bytes, or zero on failure.
 * @return 0 on success, or a negative error code.
 */
int init_handle_fw_info(const struct ifl_fw_info *peer, uint64_t receive_order,
			uint8_t *response, size_t capacity, size_t *response_len);

#endif
