/**
 * @file mock_delivery_injection.c
 * @brief Exercise natural-image simulated delivery failures deterministically.
 */
#include <stdint.h>
#include <zephyr/random/random.h>
#include <zephyr/ztest.h>
#include <zephyr/sys/crc.h>

static uint32_t random_values[4];
static unsigned int random_index;
static bool test_online;
static int64_t test_now;

/** @brief Supply deterministic random values to the injection policy. */
uint32_t injection_test_random(void)
{
	return random_index < ARRAY_SIZE(random_values) ?
		random_values[random_index++] : UINT32_MAX;
}

/** @brief Supply controlled uptime to the simulated backend. */
static int64_t injection_test_uptime(void)
{
	return test_now;
}

#define CONFIG_EASNFW_IMG_TYPE_NATURAL 1
#define sys_rand32_get injection_test_random
#define k_uptime_get injection_test_uptime
#define cloud_connectivity_get injection_test_connectivity_get
#define cloud_backend_delivery_request injection_test_request
#define mock_delivery_mutex injection_test_mutex
#include "../../../../easnfw-cloud/app/src/mock_delivery_service.c"

/** @brief Return controlled connectivity for injection tests. */
int injection_test_connectivity_get(struct cloud_connectivity_status *status)
{
	status->state = test_online ? CLOUD_CONNECTIVITY_REGISTERED : CLOUD_CONNECTIVITY_SEARCHING;
	return 0;
}

/** @brief Supply one selected slot and pre/post choice, then disable further selections. */
static void select_slot(uint32_t slot, bool after)
{
	random_values[0] = 0;
	random_values[1] = 0;
	random_values[2] = slot;
	random_values[3] = after;
	random_index = 0;
}

/** @brief Reset the simulated backend and injection controls. */
static void reset_test(void)
{
	memset(&delivery, 0, sizeof(delivery));
	memset(&injection, 0, sizeof(injection));
	random_index = ARRAY_SIZE(random_values);
	test_online = true;
	test_now = 0;
}

ZTEST(mock_delivery_injection, test_rate_and_position_selection)
{
	struct mock_delivery candidate = {.description.length = 3};
	unsigned int selected = 0;

	for (uint32_t i = 0; i < 1000; ++i) {
		random_values[0] = (uint32_t)(((uint64_t)i * 2U + 1U) * UINT32_MAX / 2000U);
		random_values[1] = 0;
		random_values[2] = 0;
		random_values[3] = 0;
		random_index = 0;
		injection_select(&candidate);
		selected += injection.selected;
	}
	zassert_equal(selected, 100);
	random_values[0] = 429496729U;
	random_index = 0;
	injection_select(&candidate);
	zassert_true(injection.selected);
	random_values[0] = 429496730U;
	random_index = 0;
	injection_select(&candidate);
	zassert_false(injection.selected);
	for (uint32_t slot = 0; slot < 5; ++slot) {
		select_slot(slot, true);
		injection_select(&candidate);
		zassert_true(injection.selected);
		zassert_true(injection.after);
		zassert_equal(injection.operation, slot == 0 ? MOCK_DELIVERY_BEGIN :
			      slot == 4 ? MOCK_DELIVERY_FINISH : MOCK_DELIVERY_APPEND);
		if (slot > 0 && slot < 4) {
			zassert_equal(injection.position, slot - 1);
		}
	}
	candidate.received = 2;
	select_slot(1, false);
	injection_select(&candidate);
	zassert_equal(injection.position, 2);
}

ZTEST(mock_delivery_injection, test_each_operation_recovers)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	const uint8_t payload[] = {7, 8, 9};
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 8U] = {0};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];

	for (uint32_t slot = 0; slot < 5; slot += 2) {
		for (unsigned int after = 0; after < 2; ++after) {
			int err;

			reset_test();
			select_slot(slot, after);
			memset(request, 0, sizeof(request));
			request[0] = MOCK_DELIVERY_BEGIN;
			request[1] = 1;
			sys_put_le32(sizeof(payload), request + header);
			sys_put_le32(crc32_ieee(payload, sizeof(payload)), request + header + 4);
			err = injection_test_request(request, header + 8, response);
			zassert_equal(err, slot == 0 ? -EAGAIN : 0);
			if (slot == 0) {
				zassert_equal(delivery.active, after != 0);
				zassert_ok(injection_test_request(request, header + 8, response));
			}
			request[0] = MOCK_DELIVERY_APPEND;
			sys_put_le32(0, request + header);
			memcpy(request + header + 4, payload, sizeof(payload));
			err = injection_test_request(request, header + 4 + sizeof(payload), response);
			zassert_equal(err, slot == 2 ? -EAGAIN : 0);
			if (slot == 2) {
				zassert_equal(delivery.received, after ? sizeof(payload) : 0);
				zassert_ok(injection_test_request(request, header + 4 + sizeof(payload),
								  response));
			}
			request[0] = MOCK_DELIVERY_FINISH;
			err = injection_test_request(request, header, response);
			zassert_equal(err, slot == 4 ? -EAGAIN : 0);
			if (slot == 4) {
				zassert_equal(delivery.complete, after != 0);
				zassert_ok(injection_test_request(request, header, response));
			}
			zassert_true(delivery.complete);
			zassert_equal(delivery.received, sizeof(payload));
		}
	}
}

ZTEST(mock_delivery_injection, test_resume_after_lost_append_or_finish)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	const uint8_t payload[] = {7, 8, 9};
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 8U] = {0};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];

	for (uint32_t slot = 2; slot <= 4; slot += 2) {
		for (unsigned int after = 0; after < 2; ++after) {
			reset_test();
			select_slot(slot, after);
			request[0] = MOCK_DELIVERY_BEGIN;
			request[1] = 1;
			sys_put_le32(sizeof(payload), request + header);
			sys_put_le32(crc32_ieee(payload, sizeof(payload)), request + header + 4);
			zassert_ok(injection_test_request(request, header + 8, response));
			request[0] = MOCK_DELIVERY_APPEND;
			sys_put_le32(0, request + header);
			memcpy(request + header + 4, payload, sizeof(payload));
			zassert_equal(injection_test_request(request, header + 4 + sizeof(payload),
							  response), slot == 2 ? -EAGAIN : 0);
			if (slot == 4) {
				request[0] = MOCK_DELIVERY_FINISH;
				zassert_equal(injection_test_request(request, header, response), -EAGAIN);
			}
			/* The next attempt resumes by identity, not by resending blindly. */
			request[0] = MOCK_DELIVERY_BEGIN;
			sys_put_le32(sizeof(payload), request + header);
			sys_put_le32(crc32_ieee(payload, sizeof(payload)), request + header + 4);
			zassert_ok(injection_test_request(request, header + 8, response));
			zassert_equal(sys_get_le32(response + 1),
				      slot == 2 && !after ? 0 : sizeof(payload));
			zassert_equal(response[5], slot == 4 && after);
			if (sys_get_le32(response + 1) == 0) {
				request[0] = MOCK_DELIVERY_APPEND;
				sys_put_le32(0, request + header);
				memcpy(request + header + 4, payload, sizeof(payload));
				zassert_ok(injection_test_request(request, header + 4 + sizeof(payload),
								  response));
			}
			if (!delivery.complete) {
				request[0] = MOCK_DELIVERY_FINISH;
				zassert_ok(injection_test_request(request, header, response));
			}
			zassert_true(delivery.complete);
		}
	}
}

ZTEST(mock_delivery_injection, test_offline_invalid_and_competing_requests)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 8U] = {MOCK_DELIVERY_BEGIN, 1};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];

	reset_test();
	select_slot(2, false);
	sys_put_le32(3, request + header);
	test_online = false;
	zassert_equal(injection_test_request(request, sizeof(request), response), -EAGAIN);
	zassert_equal(random_index, 0);
	test_online = true;
	zassert_equal(injection_test_request(request, sizeof(request) - 1, response), -EINVAL);
	zassert_equal(random_index, 0);
	zassert_ok(injection_test_request(request, sizeof(request), response));
	zassert_ok(injection_test_request(request, sizeof(request), response));
	zassert_equal(random_index, 4);
	sys_put_le32(1, request + header + 4);
	zassert_equal(injection_test_request(request, sizeof(request), response), -EINVAL);
	zassert_false(injection.consumed);
	sys_put_le32(0, request + header + 4);
	request[1] = 2;
	zassert_equal(injection_test_request(request, sizeof(request), response), -EBUSY);
	zassert_equal(random_index, 4);
	request[1] = 1;
	request[0] = MOCK_DELIVERY_APPEND;
	sys_put_le32(1, request + header);
	request[header + 4] = 7;
	zassert_equal(injection_test_request(request, header + 5, response), -EINVAL);
	zassert_false(injection.consumed);
}

ZTEST(mock_delivery_injection, test_competing_client_and_expired_lease)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 8U] = {MOCK_DELIVERY_BEGIN, 1};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];

	reset_test();
	select_slot(2, false);
	sys_put_le32(3, request + header);
	zassert_ok(injection_test_request(request, sizeof(request), response));
	request[1] = 2;
	zassert_equal(injection_test_request(request, sizeof(request), response), -EBUSY);
	zassert_equal(injection.description.id[0], 1);
	test_now = MOCK_DELIVERY_LEASE_MS;
	select_slot(0, false);
	zassert_equal(injection_test_request(request, sizeof(request), response), -EAGAIN);
	zassert_equal(delivery.description.id[0], 1);
	/* The old owner can still renew its lease after a pre-processing failure. */
	request[0] = MOCK_DELIVERY_APPEND;
	request[1] = 1;
	sys_put_le32(0, request + header);
	request[header + 4] = 9;
	zassert_ok(injection_test_request(request, header + 5, response));
	zassert_false(injection.progressed);
	request[0] = MOCK_DELIVERY_BEGIN;
	request[1] = 2;
	sys_put_le32(3, request + header);
	zassert_equal(injection_test_request(request, sizeof(request), response), -EBUSY);
	test_now += MOCK_DELIVERY_LEASE_MS;
	zassert_ok(injection_test_request(request, sizeof(request), response));
	zassert_equal(delivery.description.id[0], 2);
}

ZTEST_SUITE(mock_delivery_injection, NULL, NULL, NULL, NULL, NULL);
