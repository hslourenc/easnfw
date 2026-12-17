/**
 * @file mock_delivery_protocol.h
 * @brief Inter-firmware protocol for simulated delivery.
 */
#ifndef EASNFW_MOCK_DELIVERY_PROTOCOL_H
#define EASNFW_MOCK_DELIVERY_PROTOCOL_H

/** Maximum simulated backend block size. */
#define MOCK_DELIVERY_BLOCK_MAX 256U
/** Size of a transfer identifier. */
#define MOCK_DELIVERY_ID_SIZE 16U
/** Length of a simulated delivery response. */
#define MOCK_DELIVERY_RESPONSE_SIZE 6U
/** Inactivity before an incomplete simulated transfer may be replaced. */
#define MOCK_DELIVERY_LEASE_MS 120000ULL

/** Operations of the simulated delivery IFL protocol. */
enum mock_delivery_operation {
	MOCK_DELIVERY_BEGIN = 1,
	MOCK_DELIVERY_APPEND,
	MOCK_DELIVERY_FINISH,
	MOCK_DELIVERY_CANCEL,
};

#endif
