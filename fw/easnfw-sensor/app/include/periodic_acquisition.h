/**
 * @file periodic_acquisition.h
 * @brief EASNFW-SENSOR periodic acquisition interface.
 */
#ifndef EASNFW_PERIODIC_ACQUISITION_H
#define EASNFW_PERIODIC_ACQUISITION_H

#include "record_store.h"

/**
 * @brief Capture one record using the current EASNFW-CLOUD UTC time.
 *
 * @param area Product or verification record namespace.
 * @param metadata Destination for the committed record metadata.
 * @return 0 on success, -EAGAIN when UTC is unavailable, or a negative error.
 */
int periodic_acquisition_once(enum record_store_area area, struct record_metadata *metadata);

/**
 * @brief Start periodic product acquisition.
 *
 * Verification images do not automatically create product records.
 *
 * @return 0 on success or a negative error code.
 */
int periodic_acquisition_start(void);

#endif
