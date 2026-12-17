/**
 * @file connectivity.h
 * @brief EASNFW-CLOUD connectivity status interface.
 */
#ifndef EASNFW_CLOUD_CONNECTIVITY_H
#define EASNFW_CLOUD_CONNECTIVITY_H

#include "ifl/ifl.h"

#include <stdbool.h>

/**
 * @brief Start the asynchronous modem and connectivity service.
 *
 * @param confirm_image Confirm the image after local connectivity setup.
 * @return 0 on success or -EALREADY if already started.
 */
int cloud_connectivity_start(bool confirm_image);

/**
 * @brief Read the current connectivity status.
 *
 * @param status Receives the status.
 * @return 0 on success or -EINVAL for a null pointer.
 */
int cloud_connectivity_get(struct cloud_connectivity_status *status);

#endif
