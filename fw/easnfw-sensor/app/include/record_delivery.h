/**
 * @file record_delivery.h
 * @brief EASNFW-SENSOR stored-record delivery interface.
 */
#ifndef EASNFW_RECORD_DELIVERY_H
#define EASNFW_RECORD_DELIVERY_H

#include "record_store.h"
#include "ifl/mock_delivery_protocol.h"

#include <stdint.h>

/** State retained across retries of one record transfer. */
struct record_delivery {
	enum record_store_area area;
	uint32_t record_id;
	uint32_t length;
	uint32_t crc32;
	uint8_t transfer_id[MOCK_DELIVERY_ID_SIZE];
	bool identity_persistent;
};

/**
 * @brief Prepare a validated record for simulated delivery.
 *
 * Version 2 records reuse their persisted identifier across sessions and
 * resets. Version 1 records use a fresh, session-only identifier. The record
 * is not modified or removed.
 *
 * @param session Destination for the transfer session.
 * @param area Record namespace.
 * @param record_id Existing record identifier.
 * @return 0 on success or a negative error code.
 */
int record_delivery_prepare(struct record_delivery *session, enum record_store_area area,
			    uint32_t record_id);

/**
 * @brief Stream a prepared record to the simulated backend.
 *
 * The peer's simulated completion acknowledgment is required for success.
 * A failed attempt can be retried with the same session. This function never
 * removes the local record; a simulated acknowledgment creates no cloud copy.
 *
 * @param session Previously prepared transfer session.
 * @return 0 on simulated completion or a negative error code.
 */
int record_delivery_send(const struct record_delivery *session);

/**
 * @brief Send a version 2 record and remove it after simulated acknowledgment.
 *
 * No cloud copy is created. Version 1 records cannot use this operation.
 *
 * @param session Prepared transfer session.
 * @return 0 after removal or a negative error code; failures retain the record
 *         unless the filesystem reports an ambiguous unlink failure.
 */
int record_delivery_send_and_remove(const struct record_delivery *session);

/**
 * @brief Deliver and remove one pending version 2 product record, if present.
 *
 * Invalid and version 1 records are retained. The simulated backend creates
 * no cloud copy.
 *
 * @return 0 after removal, -ENODATA when no eligible record is found, or a
 *         negative filesystem or delivery error.
 */
int record_delivery_process_pending(void);

/**
 * @brief Discover pending product records and schedule automatic delivery.
 *
 * Verification images do not automatically deliver product records, to
 * prevent test runs from modifying them.
 *
 * @return 0 on success or a negative error code.
 */
int record_delivery_start(void);

/**
 * @brief Cancel an incomplete simulated transfer.
 *
 * A cancellation is permitted when the backend is offline, provided IFL
 * remains available. A completed transfer cannot be cancelled.
 *
 * @param session Prepared transfer session.
 * @return 0 on success or a negative error code.
 */
int record_delivery_cancel(const struct record_delivery *session);

#endif
