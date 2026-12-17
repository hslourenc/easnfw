/**
 * @file diagnostic_store.c
 * @brief Encode and persist diagnostic context and messages.
 */
#include "diagnostic_store.h"

#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

/** Versioned diagnostic snapshot identifier. */
#define DIAGNOSTIC_MAGIC 0x45414944U
/** Current and legacy serialized snapshot versions. */
#define DIAGNOSTIC_VERSION 2U
#define DIAGNOSTIC_LEGACY_VERSION 1U
/** Snapshot lengths, including their trailing CRC. */
#define DIAGNOSTIC_SIZE 48U
#define DIAGNOSTIC_LEGACY_SIZE 28U

int diagnostic_context_encode(const struct diagnostic_context *context, uint8_t *output,
			      size_t capacity)
{
	if (context == NULL || output == NULL || capacity < DIAGNOSTIC_CONTEXT_WIRE_SIZE) {
		return -EINVAL;
	}
	output[0] = 1;
	output[1] = (uint8_t)context->component;
	if (context->component == DIAGNOSTIC_COMPONENT_SENSOR) {
		if (context->sensor.mass_storage_state > 2 || context->sensor.sensors_state > 2 ||
		    context->sensor.cloud_readiness_state > 2 ||
		    context->sensor.acquisition_stopped > 1) {
			return -EINVAL;
		}
		sys_put_le32(context->sensor.mass_storage_state, output + 2);
		sys_put_le32(context->sensor.sensors_state, output + 6);
		sys_put_le32(context->sensor.cloud_readiness_state, output + 10);
		sys_put_le32(context->sensor.acquisition_stopped, output + 14);
	} else if (context->component == DIAGNOSTIC_COMPONENT_CLOUD) {
		if (context->cloud.connectivity_state > CLOUD_CONNECTIVITY_MODEM_ERROR ||
		    context->cloud.utc_valid > 1) {
			return -EINVAL;
		}
		sys_put_le32(context->cloud.connectivity_state, output + 2);
		sys_put_le32((uint32_t)context->cloud.connectivity_error, output + 6);
		sys_put_le32(context->cloud.utc_valid, output + 10);
		sys_put_le32((uint32_t)context->cloud.status_error, output + 14);
	} else {
		return -EINVAL;
	}
	return 0;
}

int diagnostic_context_decode(const uint8_t *payload, size_t length,
			      struct diagnostic_context *context)
{
	struct diagnostic_context result = {0};
	uint8_t check[DIAGNOSTIC_CONTEXT_WIRE_SIZE];

	if (payload == NULL || context == NULL) {
		return -EINVAL;
	}
	if (length != DIAGNOSTIC_CONTEXT_WIRE_SIZE || payload[0] != 1) {
		return -EBADMSG;
	}
	result.component = payload[1];
	if (result.component == DIAGNOSTIC_COMPONENT_SENSOR) {
		result.sensor.mass_storage_state = sys_get_le32(payload + 2);
		result.sensor.sensors_state = sys_get_le32(payload + 6);
		result.sensor.cloud_readiness_state = sys_get_le32(payload + 10);
		result.sensor.acquisition_stopped = sys_get_le32(payload + 14);
	} else if (result.component == DIAGNOSTIC_COMPONENT_CLOUD) {
		result.cloud.connectivity_state = sys_get_le32(payload + 2);
		result.cloud.connectivity_error = (int32_t)sys_get_le32(payload + 6);
		result.cloud.utc_valid = sys_get_le32(payload + 10);
		result.cloud.status_error = (int32_t)sys_get_le32(payload + 14);
	} else {
		return -EBADMSG;
	}
	if (diagnostic_context_encode(&result, check, sizeof(check)) != 0) {
		return -EBADMSG;
	}
	*context = result;
	return 0;
}

/** @brief Validate a stored diagnostic message. */
static bool diagnostic_valid(const struct error_diagnostic *diagnostic)
{
	return diagnostic->error >= 0 && diagnostic->error < ERR_COUNT &&
	       diagnostic->ifl_status >= IFL_INIT_STATUS_NOT_STARTED &&
	       diagnostic->ifl_status <= IFL_INIT_STATUS_UART_RX_ENABLE_FAILED &&
	       diagnostic->context.component >= DIAGNOSTIC_COMPONENT_UNKNOWN &&
	       diagnostic->context.component <= DIAGNOSTIC_COMPONENT_CLOUD &&
	       (diagnostic->context.component != DIAGNOSTIC_COMPONENT_SENSOR ||
		diagnostic->context.sensor.acquisition_stopped <= 1) &&
	       (diagnostic->context.component != DIAGNOSTIC_COMPONENT_CLOUD ||
		diagnostic->context.cloud.utc_valid <= 1);
}

/** @brief Write one diagnostic store entry. */
static int diagnostic_store_write_entry(enum nvs_store_entry entry,
					const struct error_diagnostic *diagnostic)
{
	uint8_t snapshot[DIAGNOSTIC_SIZE];

	if (diagnostic == NULL || !diagnostic_valid(diagnostic)) {
		return -EINVAL;
	}
	sys_put_le32(DIAGNOSTIC_MAGIC, snapshot);
	sys_put_le32(DIAGNOSTIC_VERSION, snapshot + 4);
	sys_put_le32((uint32_t)diagnostic->error, snapshot + 8);
	sys_put_le64(diagnostic->uptime_ms, snapshot + 12);
	sys_put_le32((uint32_t)diagnostic->ifl_status, snapshot + 20);
	sys_put_le32(diagnostic->context.component, snapshot + 24);
	if (diagnostic->context.component == DIAGNOSTIC_COMPONENT_SENSOR) {
		sys_put_le32(diagnostic->context.sensor.mass_storage_state, snapshot + 28);
		sys_put_le32(diagnostic->context.sensor.sensors_state, snapshot + 32);
		sys_put_le32(diagnostic->context.sensor.cloud_readiness_state, snapshot + 36);
		sys_put_le32(diagnostic->context.sensor.acquisition_stopped, snapshot + 40);
	} else if (diagnostic->context.component == DIAGNOSTIC_COMPONENT_CLOUD) {
		sys_put_le32(diagnostic->context.cloud.connectivity_state, snapshot + 28);
		sys_put_le32((uint32_t)diagnostic->context.cloud.connectivity_error, snapshot + 32);
		sys_put_le32(diagnostic->context.cloud.utc_valid, snapshot + 36);
		sys_put_le32((uint32_t)diagnostic->context.cloud.status_error, snapshot + 40);
	} else {
		memset(snapshot + 28, 0, 16);
	}
	sys_put_le32(crc32_ieee(snapshot, DIAGNOSTIC_SIZE - 4), snapshot + DIAGNOSTIC_SIZE - 4);
	return nvs_store_write(entry, snapshot, sizeof(snapshot));
}

int diagnostic_store_write(const struct error_diagnostic *diagnostic)
{
	return diagnostic_store_write_entry(NVS_STORE_DIAGNOSTIC, diagnostic);
}

/** @brief Read one diagnostic store entry. */
static int diagnostic_store_read_entry(enum nvs_store_entry entry,
				       struct error_diagnostic *diagnostic)
{
	uint8_t snapshot[DIAGNOSTIC_SIZE];
	struct error_diagnostic result = {0};
	uint32_t error;
	uint32_t ifl_status;
	size_t length = DIAGNOSTIC_SIZE;
	int err;

	if (diagnostic == NULL) {
		return -EINVAL;
	}
	err = nvs_store_read(entry, snapshot, sizeof(snapshot));
	if (err == -EBADMSG) {
		length = DIAGNOSTIC_LEGACY_SIZE;
		err = nvs_store_read(entry, snapshot, length);
	}
	if (err != 0) {
		return err;
	}
	error = sys_get_le32(snapshot + 8);
	ifl_status = sys_get_le32(snapshot + 20);
	if (sys_get_le32(snapshot) != DIAGNOSTIC_MAGIC ||
	    sys_get_le32(snapshot + 4) !=
		    (length == DIAGNOSTIC_SIZE ? DIAGNOSTIC_VERSION : DIAGNOSTIC_LEGACY_VERSION) ||
	    sys_get_le32(snapshot + length - 4) != crc32_ieee(snapshot, length - 4) ||
	    error >= ERR_COUNT || ifl_status > IFL_INIT_STATUS_UART_RX_ENABLE_FAILED) {
		return -EBADMSG;
	}
	result.error = (enum easnfw_error)error;
	result.uptime_ms = sys_get_le64(snapshot + 12);
	result.ifl_status = (enum ifl_init_status)ifl_status;
	if (length == DIAGNOSTIC_SIZE) {
		result.context.component = sys_get_le32(snapshot + 24);
		if (result.context.component == DIAGNOSTIC_COMPONENT_SENSOR) {
			result.context.sensor.mass_storage_state = sys_get_le32(snapshot + 28);
			result.context.sensor.sensors_state = sys_get_le32(snapshot + 32);
			result.context.sensor.cloud_readiness_state = sys_get_le32(snapshot + 36);
			result.context.sensor.acquisition_stopped = sys_get_le32(snapshot + 40);
		} else if (result.context.component == DIAGNOSTIC_COMPONENT_CLOUD) {
			result.context.cloud.connectivity_state = sys_get_le32(snapshot + 28);
			result.context.cloud.connectivity_error = (int32_t)sys_get_le32(snapshot + 32);
			result.context.cloud.utc_valid = sys_get_le32(snapshot + 36);
			result.context.cloud.status_error = (int32_t)sys_get_le32(snapshot + 40);
		}
		if (!diagnostic_valid(&result)) {
			return -EBADMSG;
		}
	}
	*diagnostic = result;
	return 0;
}

int diagnostic_store_read(struct error_diagnostic *diagnostic)
{
	return diagnostic_store_read_entry(NVS_STORE_DIAGNOSTIC, diagnostic);
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
int diagnostic_store_write_verification(const struct error_diagnostic *diagnostic)
{
	return diagnostic_store_write_entry(NVS_STORE_VERIFICATION_DIAGNOSTIC, diagnostic);
}

int diagnostic_store_read_verification(struct error_diagnostic *diagnostic)
{
	return diagnostic_store_read_entry(NVS_STORE_VERIFICATION_DIAGNOSTIC, diagnostic);
}
#endif
