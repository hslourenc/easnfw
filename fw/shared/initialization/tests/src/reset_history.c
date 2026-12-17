/**
 * @file reset_history.c
 * @brief Test reset-history initialization.
 */
#include "error_handling/reset_history.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

ZTEST(reset_history, test_bootstrap_limit_and_ring_wrap)
{
	struct reset_history history = {0};
	struct reset_history unchanged;
	bool allowed;

	for (uint32_t i = 1; i <= RESET_HISTORY_CAPACITY; i++) {
		zassert_ok(reset_history_prepare(&history, i, 100, i, &allowed));
		zassert_true(allowed);
	}
	zassert_equal(history.count, RESET_HISTORY_CAPACITY);
	zassert_equal(history.next, 0);

	unchanged = history;
	zassert_ok(reset_history_prepare(&history, 86, 100, 6, &allowed));
	zassert_false(allowed);
	zassert_mem_equal(&history, &unchanged, sizeof(history));

	zassert_ok(reset_history_prepare(&history, 87, 100, 6, &allowed));
	zassert_true(allowed);
	zassert_equal(history.uptimes_ms[0], 87);
	zassert_equal(history.next, 1);
	zassert_equal(history.last_error, 6);

	zassert_ok(reset_history_prepare(&history, 2, 100, 7, &allowed));
	zassert_true(allowed);
	zassert_equal(history.uptimes_ms[1], 2);
	zassert_equal(history.next, 2);
}

ZTEST(reset_history, test_large_uptime_cannot_overflow_limit)
{
	struct reset_history history = {
		.uptimes_ms = {0, UINT64_MAX, 1, 1, 1},
		.count = RESET_HISTORY_CAPACITY,
	};
	bool allowed;

	zassert_ok(reset_history_prepare(&history, 1, UINT64_MAX, 1, &allowed));
	zassert_true(allowed);
}

ZTEST(reset_history, test_serialization_and_corruption)
{
	struct reset_history history = {0};
	struct reset_history decoded = {0};
	uint8_t bytes[RESET_HISTORY_ENCODED_SIZE];
	bool allowed;

	zassert_ok(reset_history_prepare(&history, 123, 1000, 42, &allowed));
	zassert_true(allowed);
	zassert_ok(reset_history_encode(&history, bytes));
	zassert_ok(reset_history_decode(bytes, sizeof(bytes), &decoded));
	zassert_equal(decoded.count, history.count);
	zassert_equal(decoded.next, history.next);
	zassert_equal(decoded.last_error, history.last_error);
	zassert_mem_equal(decoded.uptimes_ms, history.uptimes_ms,
			  sizeof(decoded.uptimes_ms));

	bytes[12] ^= 1;
	zassert_equal(reset_history_decode(bytes, sizeof(bytes), &decoded), -EBADMSG);
	zassert_equal(reset_history_decode(bytes, sizeof(bytes) - 1, &decoded), -EBADMSG);
}

ZTEST(reset_history, test_invalid_history_rejected)
{
	struct reset_history history = {.count = 1, .next = 0};
	uint8_t bytes[RESET_HISTORY_ENCODED_SIZE];
	bool allowed;

	zassert_equal(reset_history_prepare(&history, 1, 2, 0, &allowed), -EINVAL);
	zassert_equal(reset_history_encode(&history, bytes), -EINVAL);
	zassert_equal(reset_history_decode(NULL, sizeof(bytes), &history), -EINVAL);
}

ZTEST_SUITE(reset_history, NULL, NULL, NULL, NULL, NULL);
