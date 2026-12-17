/**
 * @file diagnostic_store.h
 * @brief Diagnostic context and message storage interface.
 */
#ifndef EASNFW_DIAGNOSTIC_STORE_H
#define EASNFW_DIAGNOSTIC_STORE_H

#include "error_handling.h"
#include "ifl/ifl.h"

#include <stdint.h>

/** Size of a version 1 diagnostic context exchanged over IFL. */
#define DIAGNOSTIC_CONTEXT_WIRE_SIZE 18U

/** Component whose state is included in a diagnostic snapshot. */
enum diagnostic_component {
	/** Legacy snapshot without component state. */
	DIAGNOSTIC_COMPONENT_UNKNOWN,
	/** EASNFW-SENSOR component state. */
	DIAGNOSTIC_COMPONENT_SENSOR,
	/** EASNFW-CLOUD component state. */
	DIAGNOSTIC_COMPONENT_CLOUD,
};

/** Component-specific initialization and runtime state. */
struct diagnostic_context {
	enum diagnostic_component component;
	union {
		/** Values from the EASNFW-SENSOR initialization and acquisition modules. */
		struct {
			/** Mass-storage initialization state. */
			uint32_t mass_storage_state;
			/** Sensor initialization state. */
			uint32_t sensors_state;
			/** Initial EASNFW-CLOUD readiness polling state. */
			uint32_t cloud_readiness_state;
			/** Whether the acquisition stop request is latched. */
			uint32_t acquisition_stopped;
		} sensor;
		/** Values from the EASNFW-CLOUD connectivity module. */
		struct {
			/** Cellular connectivity state. */
			uint32_t connectivity_state;
			/** Most recent connection setup error. */
			int32_t connectivity_error;
			/** Whether UTC is valid. */
			uint32_t utc_valid;
			/** Error returned by the connectivity status query. */
			int32_t status_error;
		} cloud;
	};
};

/** Snapshot captured when a fatal error cannot be recovered by reset. */
struct error_diagnostic {
	enum easnfw_error error;
	uint64_t uptime_ms;
	enum ifl_init_status ifl_status;
	struct diagnostic_context context;
};

/**
 * @brief Capture the local component state from the Error Handling Thread.
 *
 * @param context Destination, initialized to zero by the caller.
 */
void diagnostic_context_get(struct diagnostic_context *context);

/**
 * @brief Encode component state for an IFL response.
 *
 * @param context State to encode.
 * @param output Destination buffer.
 * @param capacity Available bytes.
 * @return 0 on success or a negative error code.
 */
int diagnostic_context_encode(const struct diagnostic_context *context, uint8_t *output,
			      size_t capacity);

/**
 * @brief Decode and validate component state from an IFL response.
 *
 * @param payload Encoded state.
 * @param length Encoded byte count.
 * @param context Destination, updated only on success.
 * @return 0 on success or a negative error code.
 */
int diagnostic_context_decode(const uint8_t *payload, size_t length,
			      struct diagnostic_context *context);

/**
 * @brief Request the peer's current component state.
 *
 * @param context Receives the decoded state.
 * @param result Caller-owned IFL transmission result storage.
 * @return 0 on success or a negative error code.
 */
int diagnostic_context_query(struct diagnostic_context *context, struct ifl_tx_result *result);

/**
 * @brief Persist a versioned diagnostic snapshot with an integrity check.
 *
 * @param diagnostic Snapshot to store.
 * @return 0 on success or a negative error code.
 */
int diagnostic_store_write(const struct error_diagnostic *diagnostic);

/**
 * @brief Read and validate the last persisted diagnostic snapshot.
 *
 * @param diagnostic Receives the snapshot on success.
 * @return 0 on success, -ENOENT if absent, or another negative error code.
 */
int diagnostic_store_read(struct error_diagnostic *diagnostic);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/**
 * @brief Store a fault-injection snapshot in the isolated verification entry.
 *
 * @param diagnostic Snapshot to store.
 * @return 0 on success or a negative error code.
 */
int diagnostic_store_write_verification(const struct error_diagnostic *diagnostic);

/**
 * @brief Read the isolated fault-injection snapshot.
 *
 * @param diagnostic Receives the snapshot on success.
 * @return 0 on success, -ENOENT if absent, or another negative error code.
 */
int diagnostic_store_read_verification(struct error_diagnostic *diagnostic);
#endif

#endif
