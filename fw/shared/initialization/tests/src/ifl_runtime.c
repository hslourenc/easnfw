/**
 * @file ifl_runtime.c
 * @brief Test inter-firmware link runtime initialization.
 */
#include "initialization/initialization.h"
#include "uart_mock.h"

#include <errno.h>
#include <zephyr/ztest.h>

void test_set_hwinfo_result(int result);

ZTEST(zz_ifl_runtime, test_startup_and_handshake)
{
	struct init_peer_handshake handshake;
	struct init_peer_info peer;

	zassert_ok(test_uart_prepare(TX_DONE));
	test_uart_set_reply_mode(REPLY_OK);
	test_set_hwinfo_result(0);
	zassert_ok(ifl_init(test_uart_device()));
	zassert_equal(ifl_init_status_get(), IFL_INIT_STATUS_SUCCESS);
	zassert_equal(ifl_init(test_uart_device()), -EBUSY);
	zassert_ok(init_peer_handshake());
	zassert_ok(init_peer_handshake_get(&handshake));
	zassert_equal(handshake.status, PEER_HANDSHAKE_STATUS_SUCCESS);
	zassert_ok(init_peer_info_get(&peer));
	zassert_true(peer.valid);
	zassert_equal(peer.reset_cause, 7);
	zassert_mem_equal(peer.version, "peer", 4);
}

ZTEST_SUITE(zz_ifl_runtime, NULL, NULL, NULL, NULL, NULL);
