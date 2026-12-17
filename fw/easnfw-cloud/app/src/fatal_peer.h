/**
 * @file fatal_peer.h
 * @brief EASNFW-CLOUD fatal-event peer notifications.
 */
#ifndef EASNFW_CLOUD_FATAL_PEER_H
#define EASNFW_CLOUD_FATAL_PEER_H

/**
 * @brief Request that EASNFW-SENSOR stop acquisition.
 *
 * @return 0 when the peer acknowledged the request, or a negative error.
 */
int cloud_request_peer_stop(void);

#endif
