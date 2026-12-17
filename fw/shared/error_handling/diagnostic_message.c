/**
 * @file diagnostic_message.c
 * @brief Encode and decode diagnostic messages.
 */
#include "diagnostic_message.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

int diagnostic_message_encode(const struct error_diagnostic *diagnostic, int persist_error,
			      const uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE], uint8_t *output,
			      size_t capacity)
{
	int err;

	if (diagnostic == NULL || id == NULL || output == NULL ||
	    capacity < DIAGNOSTIC_MESSAGE_SIZE ||
	    diagnostic->error < 0 || diagnostic->error >= ERR_COUNT ||
	    diagnostic->ifl_status < IFL_INIT_STATUS_NOT_STARTED ||
	    diagnostic->ifl_status > IFL_INIT_STATUS_UART_RX_ENABLE_FAILED || persist_error > 0) {
		return -EINVAL;
	}
	err = diagnostic_context_encode(&diagnostic->context, output + 18,
					capacity - 18U);
	if (err != 0) {
		return err;
	}
	output[0] = 1U;
	sys_put_le32((uint32_t)diagnostic->error, output + 1);
	sys_put_le64(diagnostic->uptime_ms, output + 5);
	output[13] = (uint8_t)diagnostic->ifl_status;
	sys_put_le32((uint32_t)persist_error, output + 14);
	memcpy(output + DIAGNOSTIC_MESSAGE_ID_OFFSET, id, DIAGNOSTIC_MESSAGE_ID_SIZE);
	return 0;
}

int diagnostic_message_decode(const uint8_t *input, size_t length,
			      struct error_diagnostic *diagnostic, int *persist_error)
{
	struct error_diagnostic decoded = {0};
	uint32_t error;
	int32_t persistence;

	if (input == NULL || diagnostic == NULL || persist_error == NULL) {
		return -EINVAL;
	}
	if (length != DIAGNOSTIC_MESSAGE_SIZE || input[0] != 1U) {
		return -EBADMSG;
	}
	error = sys_get_le32(input + 1);
	persistence = (int32_t)sys_get_le32(input + 14);
	if (error >= ERR_COUNT || input[13] > IFL_INIT_STATUS_UART_RX_ENABLE_FAILED ||
	    persistence > 0 ||
	    diagnostic_context_decode(input + 18, DIAGNOSTIC_CONTEXT_WIRE_SIZE,
				      &decoded.context) != 0) {
		return -EBADMSG;
	}
	decoded.error = (enum easnfw_error)error;
	decoded.uptime_ms = sys_get_le64(input + 5);
	decoded.ifl_status = (enum ifl_init_status)input[13];
	*diagnostic = decoded;
	*persist_error = persistence;
	return 0;
}
