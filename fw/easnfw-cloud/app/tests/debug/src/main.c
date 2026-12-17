/**
 * @file main.c
 * @brief Test diagnostic payload collection and publishing.
 */
#include "debug_payload.h"
#include "mock_delivery.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/ztest.h>

static struct mock_delivery backend;
static atomic_t online;
static atomic_t attempts;
static uint8_t observed[2][MOCK_DELIVERY_BLOCK_MAX];
static size_t observed_length[2];
static unsigned int finished;
K_SEM_DEFINE(delivered, 0, 2);

/** @brief Provide the nvs store write test fixture. */
int nvs_store_write(enum nvs_store_entry id, const void *data, size_t length)
{
	ARG_UNUSED(id);
	ARG_UNUSED(data);
	ARG_UNUSED(length);
	return -ENOTSUP;
}

/** @brief Provide the nvs store read test fixture. */
int nvs_store_read(enum nvs_store_entry id, void *data, size_t length)
{
	ARG_UNUSED(id);
	ARG_UNUSED(data);
	ARG_UNUSED(length);
	return -ENOTSUP;
}

/** @brief Provide the diagnostic context get test fixture. */
void diagnostic_context_get(struct diagnostic_context *context)
{
	context->component = DIAGNOSTIC_COMPONENT_CLOUD;
	context->cloud.connectivity_state = CLOUD_CONNECTIVITY_REGISTERED;
	context->cloud.utc_valid = 1;
}

/** @brief Provide the diagnostic context query test fixture. */
int diagnostic_context_query(struct diagnostic_context *context, struct ifl_tx_result *result)
{
	ARG_UNUSED(context);
	ARG_UNUSED(result);
	return -ETIMEDOUT;
}

/** @brief Provide the cloud backend delivery request test fixture. */
int cloud_backend_delivery_request(const uint8_t *request, size_t length,
				uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE])
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE + 4U;
	int err;

	atomic_inc(&attempts);
	err = mock_delivery_process(&backend, request, length, atomic_get(&online),
				    (uint64_t)k_uptime_get(), response);
	if (err == 0 && request[0] == MOCK_DELIVERY_APPEND) {
		zassert_true(finished < ARRAY_SIZE(observed));
		observed_length[finished] = length - header;
		memcpy(observed[finished], request + header, length - header);
	} else if (err == 0 && request[0] == MOCK_DELIVERY_FINISH) {
		++finished;
		k_sem_give(&delivered);
	}
	return err;
}

ZTEST(debug_payload, test_queue_dedup_retry_and_partial_peer)
{
	struct error_diagnostic sensor = {
		.error = ERR_ACQUISITION_BLOCKED,
		.uptime_ms = 42,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context = {.component = DIAGNOSTIC_COMPONENT_SENSOR,
			    .sensor = {.mass_storage_state = 1, .sensors_state = 1,
				       .cloud_readiness_state = 1, .acquisition_stopped = 1}},
	};
	struct error_diagnostic cloud = {
		.error = ERR_NVS_INIT_FAILED,
		.uptime_ms = 99,
		.ifl_status = IFL_INIT_STATUS_SUCCESS,
		.context = {.component = DIAGNOSTIC_COMPONENT_CLOUD,
			    .cloud = {.connectivity_state = CLOUD_CONNECTIVITY_SEARCHING}},
	};
	uint8_t first[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t second[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t third[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE] = {1};
	struct diagnostic_context peer;

	zassert_ok(diagnostic_message_encode(&sensor, 0, id, first, sizeof(first)));
	id[0] = 2;
	zassert_ok(diagnostic_message_encode(&cloud, -EIO, id, second, sizeof(second)));
	id[0] = 3;
	zassert_ok(diagnostic_message_encode(&sensor, 0, id, third, sizeof(third)));
	zassert_ok(cloud_debug_enqueue(first, sizeof(first)));
	zassert_ok(cloud_debug_enqueue(first, sizeof(first)));
	first[1] ^= 1U;
	zassert_equal(cloud_debug_enqueue(first, sizeof(first)), -EBADMSG);
	first[1] ^= 1U;
	zassert_ok(cloud_debug_enqueue(second, sizeof(second)));
	zassert_equal(cloud_debug_enqueue(third, sizeof(third)), -EBUSY);
	zassert_ok(cloud_debug_start());
	for (int i = 0; i < 50 && atomic_get(&attempts) == 0; ++i) {
		k_sleep(K_MSEC(10));
	}
	zassert_true(atomic_get(&attempts) > 0);
	zassert_equal(finished, 0);
	atomic_set(&online, 1);
	zassert_ok(k_sem_take(&delivered, K_SECONDS(3)));
	zassert_ok(k_sem_take(&delivered, K_SECONDS(3)));
	zassert_equal(finished, 2);
	zassert_equal(observed_length[0], 6U + DIAGNOSTIC_MESSAGE_SIZE +
					    DIAGNOSTIC_CONTEXT_WIRE_SIZE);
	zassert_equal(observed[0][0], 1);
	zassert_equal(observed[0][1], 1);
	zassert_mem_equal(observed[0] + 6, first, sizeof(first));
	zassert_ok(diagnostic_context_decode(observed[0] + 6 + sizeof(first),
					     DIAGNOSTIC_CONTEXT_WIRE_SIZE, &peer));
	zassert_equal(peer.component, DIAGNOSTIC_COMPONENT_CLOUD);
	zassert_equal(observed[1][1], 0);
	zassert_equal((int32_t)sys_get_le32(observed[1] + 2), -ETIMEDOUT);
	zassert_mem_equal(observed[1] + 6, second, sizeof(second));
	zassert_ok(cloud_debug_enqueue(first, sizeof(first)));
	zassert_equal(k_sem_take(&delivered, K_MSEC(100)), -EAGAIN);
}

ZTEST_SUITE(debug_payload, NULL, NULL, NULL, NULL, NULL);
