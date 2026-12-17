/**
 * @file mock_delivery_client.c
 * @brief Simulate EASNFW-SENSOR backend delivery requests.
 */
#include "mock_delivery_client.h"

#include "ifl/ifl.h"
#include "ifl/mock_delivery_protocol.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>

K_MUTEX_DEFINE(mock_delivery_client_mutex);
static struct ifl_tx_result delivery_result;

int backend_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
				 bool *complete)
{
	const struct ifl_tx_params params = {
		.command = IFL_CMD_MOCK_DELIVERY,
		.payload = request,
		.payload_len = length,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};
	int err = 0;

	if (request == NULL || length == 0 || offset == NULL || complete == NULL) {
		return -EINVAL;
	}
	if (k_mutex_lock(&mock_delivery_client_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	if (ifl_transmit_sync(&params, &delivery_result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !delivery_result.cmd_acked || !delivery_result.cmd_accepted ||
	    delivery_result.response_timed_out) {
		err = -EIO;
	} else if (delivery_result.response_len != MOCK_DELIVERY_RESPONSE_SIZE ||
		   delivery_result.response[0] != request[0] || delivery_result.response[5] > 1U) {
		err = -EBADMSG;
	} else {
		*offset = sys_get_le32(delivery_result.response + 1);
		*complete = delivery_result.response[5] != 0;
	}
	k_mutex_unlock(&mock_delivery_client_mutex);
	return err;
}
