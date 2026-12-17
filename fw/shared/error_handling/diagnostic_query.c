/**
 * @file diagnostic_query.c
 * @brief Provide the shared diagnostic context query.
 */
#include "diagnostic_store.h"

#include <errno.h>

int diagnostic_context_query(struct diagnostic_context *context, struct ifl_tx_result *result)
{
	const struct ifl_tx_params params = {
		.command = IFL_CMD_DIAGNOSTIC_CONTEXT,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};

	if (context == NULL || result == NULL) {
		return -EINVAL;
	}
	if (ifl_transmit_sync(&params, result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !result->cmd_acked || !result->cmd_accepted || result->response_timed_out) {
		return -EIO;
	}
	return diagnostic_context_decode(result->response, result->response_len, context);
}
