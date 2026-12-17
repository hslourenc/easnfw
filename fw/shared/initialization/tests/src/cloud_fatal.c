/**
 * @file cloud_fatal.c
 * @brief Test EASNFW-CLOUD fatal-event initialization.
 */
#include "error_handling/error_handling.h"
#include "fatal_peer.h"
#include "ifl/ifl.h"

#include <errno.h>
#include <zephyr/ztest.h>

enum ifl_init_status __real_ifl_init_status_get(void);
enum ifl_tx_request_status __real_ifl_transmit_sync(const struct ifl_tx_params *params,
						    struct ifl_tx_result *result);

static bool peer_test;
static enum ifl_init_status local_status;
static unsigned int requests;
static bool acknowledged;
static bool response_timeout;
static size_t response_length;
static enum ifl_tx_request_status transmit_status;

/** @brief Provide the test wrapper for ifl init status get. */
enum ifl_init_status __wrap_ifl_init_status_get(void)
{
	return peer_test ? local_status : __real_ifl_init_status_get();
}

/** @brief Provide the test wrapper for ifl transmit sync. */
enum ifl_tx_request_status __wrap_ifl_transmit_sync(const struct ifl_tx_params *params,
						    struct ifl_tx_result *result)
{
	if (!peer_test) {
		return __real_ifl_transmit_sync(params, result);
	}
	zassert_equal(params->command, IFL_CMD_STOP_ACQUISITION);
	zassert_equal(params->payload_len, 0);
	zassert_true(params->wait_for_response);
	requests++;
	*result = (struct ifl_tx_result) {
		.cmd_acked = acknowledged,
		.cmd_accepted = acknowledged,
		.response_timed_out = response_timeout,
		.response_len = response_length,
	};
	return transmit_status;
}

ZTEST(cloud_fatal, test_peer_stop_requires_initialized_ifl)
{
	peer_test = true;
	local_status = IFL_INIT_STATUS_UART_INIT_FAILED;
	requests = 0;
	transmit_status = IFL_TX_REQ_STATUS_SUCCESS;
	response_timeout = false;
	response_length = 0;
	zassert_equal(cloud_request_peer_stop(), -ENODEV);
	zassert_equal(requests, 0);
	local_status = IFL_INIT_STATUS_SUCCESS;
	acknowledged = false;
	zassert_equal(cloud_request_peer_stop(), -EIO);
	zassert_equal(requests, 1);
	acknowledged = true;
	zassert_ok(cloud_request_peer_stop());
	zassert_equal(requests, 2);
	response_timeout = true;
	zassert_equal(cloud_request_peer_stop(), -EIO);
	response_timeout = false;
	response_length = 1;
	zassert_equal(cloud_request_peer_stop(), -EIO);
	response_length = 0;
	transmit_status = IFL_TX_REQ_STATUS_UNAVAILABLE;
	zassert_equal(cloud_request_peer_stop(), -EIO);
	peer_test = false;
}

ZTEST_SUITE(cloud_fatal, NULL, NULL, NULL, NULL, NULL);
