/**
 * @file mock_delivery.c
 * @brief Test simulated delivery initialization.
 */
#include "mock_delivery.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

ZTEST(mock_delivery, test_resume_retry_and_complete)
{
	const uint8_t data[] = {1, 2, 3, 4, 5};
	const uint8_t changed[] = {1, 2, 4};
	struct mock_delivery delivery = {0};
	struct mock_delivery_description description = {
		.id = {1},
		.length = sizeof(data),
		.crc32 = crc32_ieee(data, sizeof(data)),
	};
	uint32_t offset;
	bool complete;

	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(offset, 0);
	zassert_false(complete);
	zassert_equal(mock_delivery_finish(&delivery), -EAGAIN);
	zassert_ok(mock_delivery_append(&delivery, 0, data, 3));
	zassert_ok(mock_delivery_append(&delivery, 0, data, 3));
	zassert_equal(mock_delivery_append(&delivery, 0, changed, sizeof(changed)), -EINVAL);
	zassert_equal(mock_delivery_append(&delivery, 4, data + 3, 1), -EINVAL);
	zassert_equal(mock_delivery_append(&delivery, 3, data, 3), -EINVAL);
	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(offset, 3);
	zassert_false(complete);
	zassert_ok(mock_delivery_append(&delivery, 3, data + 3, 2));
	zassert_ok(mock_delivery_finish(&delivery));
	zassert_ok(mock_delivery_finish(&delivery));
	zassert_equal(mock_delivery_cancel(&delivery, description.id), -EALREADY);
	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(offset, sizeof(data));
	zassert_true(complete);
	zassert_ok(mock_delivery_append(&delivery, 3, data + 3, 2));
	zassert_equal(mock_delivery_append(&delivery, 0, data, 3), -EINVAL);
}

ZTEST(mock_delivery, test_conflicts_and_checksum)
{
	const uint8_t data[] = {1, 2, 3};
	struct mock_delivery delivery = {0};
	struct mock_delivery_description description = {
		.id = {1}, .length = sizeof(data), .crc32 = 123,
	};
	struct mock_delivery_description other = {.id = {2}, .length = sizeof(data)};
	uint32_t offset;
	bool complete;

	zassert_equal(mock_delivery_finish(&delivery), -ENOENT);
	zassert_equal(mock_delivery_append(&delivery, 0, data, sizeof(data)), -ENOENT);
	zassert_equal(mock_delivery_begin(NULL, &description, &offset, &complete), -EINVAL);
	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(mock_delivery_begin(&delivery, &other, &offset, &complete), -EBUSY);
	other.id[0] = 1;
	zassert_equal(mock_delivery_begin(&delivery, &other, &offset, &complete), -EINVAL);
	zassert_equal(mock_delivery_append(&delivery, 0, data, 0), -EINVAL);
	zassert_ok(mock_delivery_append(&delivery, 0, data, sizeof(data)));
	zassert_equal(mock_delivery_finish(&delivery), -EBADMSG);
	other.id[0] = 2;
	zassert_equal(mock_delivery_cancel(&delivery, other.id), -EINVAL);
	zassert_ok(mock_delivery_cancel(&delivery, description.id));
	zassert_ok(mock_delivery_cancel(&delivery, description.id));

	description.crc32 = crc32_ieee(data, sizeof(data));
	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(offset, 0);
	zassert_ok(mock_delivery_append(&delivery, 0, data, 1));
	/* A backend restart forgets an unacknowledged transfer. */
	memset(&delivery, 0, sizeof(delivery));
	zassert_ok(mock_delivery_begin(&delivery, &description, &offset, &complete));
	zassert_equal(offset, 0);
	zassert_ok(mock_delivery_append(&delivery, 0, data, sizeof(data)));
	zassert_ok(mock_delivery_finish(&delivery));
	other.id[0] = 2;
	zassert_ok(mock_delivery_begin(&delivery, &other, &offset, &complete));
	zassert_equal(offset, 0);
	zassert_false(complete);
}

ZTEST(mock_delivery, test_wire_requests_and_disconnect)
{
	const uint8_t data[] = {7, 8, 9};
	struct mock_delivery delivery = {0};
	uint8_t request[1 + MOCK_DELIVERY_ID_SIZE + 8] = {0};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;

	request[0] = MOCK_DELIVERY_BEGIN;
	request[1] = 42;
	sys_put_le32(sizeof(data), request + header);
	sys_put_le32(crc32_ieee(data, sizeof(data)), request + header + 4U);
	zassert_equal(mock_delivery_process(&delivery, request, header + 8, false, 0, response),
		      -EAGAIN);
	zassert_equal(mock_delivery_process(&delivery, request, header + 7, true, 0, response),
		      -EINVAL);
	zassert_ok(mock_delivery_process(&delivery, request, header + 8, true, 0, response));
	zassert_equal(response[0], MOCK_DELIVERY_BEGIN);
	zassert_equal(sys_get_le32(response + 1), 0);
	zassert_equal(response[5], 0);

	request[0] = MOCK_DELIVERY_APPEND;
	sys_put_le32(0, request + header);
	memcpy(request + header + 4U, data, sizeof(data));
	zassert_equal(mock_delivery_process(&delivery, request, header + 7, false, 0, response),
		      -EAGAIN);
	zassert_ok(mock_delivery_process(&delivery, request, header + 7, true, 0, response));
	zassert_ok(mock_delivery_process(&delivery, request, header + 7, true, 0, response));
	zassert_equal(sys_get_le32(response + 1), sizeof(data));
	request[1]++;
	zassert_equal(mock_delivery_process(&delivery, request, header + 7, true, 0, response),
		      -ENOENT);
	request[1]--;
	request[0] = MOCK_DELIVERY_FINISH;
	zassert_equal(mock_delivery_process(&delivery, request, header, false, 0, response), -EAGAIN);
	zassert_ok(mock_delivery_process(&delivery, request, header, true, 0, response));
	zassert_equal(response[5], 1);
	zassert_ok(mock_delivery_process(&delivery, request, header, true, 0, response));

	request[0] = MOCK_DELIVERY_BEGIN;
	request[1]++;
	sys_put_le32(sizeof(data), request + header);
	sys_put_le32(crc32_ieee(data, sizeof(data)), request + header + 4U);
	zassert_ok(mock_delivery_process(&delivery, request, header + 8, true, 0, response));
	request[0] = MOCK_DELIVERY_CANCEL;
	zassert_ok(mock_delivery_process(&delivery, request, header, false, 0, response));
	zassert_ok(mock_delivery_process(&delivery, request, header, false, 0, response));
	zassert_equal(sys_get_le32(response + 1), 0);
	zassert_equal(response[5], 0);
}

ZTEST(mock_delivery, test_incomplete_transfer_lease)
{
	struct mock_delivery delivery = {0};
	uint8_t request[1 + MOCK_DELIVERY_ID_SIZE + 8] = {MOCK_DELIVERY_BEGIN, 1};
	uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE];
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;

	sys_put_le32(10, request + header);
	zassert_ok(mock_delivery_process(&delivery, request, sizeof(request), true, 10, response));
	request[1] = 2;
	zassert_equal(mock_delivery_process(&delivery, request, sizeof(request), true,
					    10 + MOCK_DELIVERY_LEASE_MS - 1, response), -EBUSY);
	zassert_equal(mock_delivery_process(&delivery, request, sizeof(request), false,
					    10 + MOCK_DELIVERY_LEASE_MS, response), -EAGAIN);
	sys_put_le32(0, request + header);
	zassert_equal(mock_delivery_process(&delivery, request, sizeof(request), true,
					    10 + MOCK_DELIVERY_LEASE_MS, response), -EINVAL);
	zassert_equal(delivery.description.id[0], 1);
	sys_put_le32(10, request + header);
	zassert_ok(mock_delivery_process(&delivery, request, sizeof(request), true,
					 10 + MOCK_DELIVERY_LEASE_MS, response));
	zassert_equal(delivery.description.id[0], 2);
}

ZTEST_SUITE(mock_delivery, NULL, NULL, NULL, NULL, NULL);
