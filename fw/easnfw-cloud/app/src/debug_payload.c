/**
 * @file debug_payload.c
 * @brief Collect and publish diagnostic payloads on EASNFW-CLOUD.
 */
#include "debug_payload.h"

#include "error_handling/error_policy.h"
#include "mock_payload.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(easnfw_debug_payload, LOG_LEVEL_INF);

/** Queue and recent-identity capacities for the two components' fatal events. */
#define DEBUG_QUEUE_CAPACITY 2U
#define DEBUG_RECENT_CAPACITY 4U
/** Debug worker resources and encoded aggregate size. */
#define DEBUG_STACK_SIZE 4096
#define DEBUG_PRIORITY 6
#define DEBUG_PAYLOAD_SIZE (6U + DIAGNOSTIC_MESSAGE_SIZE + DIAGNOSTIC_CONTEXT_WIRE_SIZE)

BUILD_ASSERT(DEBUG_PAYLOAD_SIZE <= MOCK_DELIVERY_BLOCK_MAX);
BUILD_ASSERT(DIAGNOSTIC_MESSAGE_ID_SIZE == MOCK_DELIVERY_ID_SIZE);

K_MSGQ_DEFINE(debug_queue, DIAGNOSTIC_MESSAGE_SIZE, DEBUG_QUEUE_CAPACITY, 4);
K_MUTEX_DEFINE(debug_queue_mutex);
K_THREAD_STACK_DEFINE(debug_stack, DEBUG_STACK_SIZE);
static struct k_thread debug_thread;
static atomic_t started;
static uint8_t recent[DEBUG_RECENT_CAPACITY][DIAGNOSTIC_MESSAGE_SIZE];
static size_t recent_count;
static size_t recent_next;
static struct ifl_tx_result peer_result;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
K_MUTEX_DEFINE(debug_observation_mutex);
static struct cloud_debug_observation last_observation;
static bool observation_valid;

int cloud_debug_last(struct cloud_debug_observation *observation)
{
	int err = 0;

	if (observation == NULL) {
		return -EINVAL;
	}
	if (k_mutex_lock(&debug_observation_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	if (!observation_valid) {
		err = -ENOENT;
	} else {
		*observation = last_observation;
	}
	k_mutex_unlock(&debug_observation_mutex);
	return err;
}

/** @brief Observe a completed delivery and update diagnostic state. */
static void observe_delivery(const uint8_t *message, const uint8_t *payload)
{
	struct error_diagnostic snapshot;
	int persist_error;

	if (diagnostic_message_decode(message, DIAGNOSTIC_MESSAGE_SIZE, &snapshot,
				      &persist_error) != 0) {
		LOG_ERR("Cannot observe acknowledged debug payload");
		return;
	}
	k_mutex_lock(&debug_observation_mutex, K_FOREVER);
	memcpy(last_observation.id, message + DIAGNOSTIC_MESSAGE_ID_OFFSET,
	       DIAGNOSTIC_MESSAGE_ID_SIZE);
	last_observation.source = snapshot.context.component;
	last_observation.error = snapshot.error;
	last_observation.uptime_ms = snapshot.uptime_ms;
	last_observation.persist_error = persist_error;
	last_observation.peer_available = payload[1] != 0;
	last_observation.peer_error = (int32_t)sys_get_le32(payload + 2);
	observation_valid = true;
	k_mutex_unlock(&debug_observation_mutex);
}
#endif

int cloud_debug_enqueue(const uint8_t *message, size_t length)
{
	struct error_diagnostic decoded;
	int persist_error;
	int err;

	err = diagnostic_message_decode(message, length, &decoded, &persist_error);
	if (err != 0) {
		return err;
	}
	if (k_mutex_lock(&debug_queue_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	for (size_t i = 0; i < recent_count; ++i) {
		if (memcmp(recent[i] + DIAGNOSTIC_MESSAGE_ID_OFFSET,
			   message + DIAGNOSTIC_MESSAGE_ID_OFFSET, DIAGNOSTIC_MESSAGE_ID_SIZE) == 0) {
			err = memcmp(recent[i], message, DIAGNOSTIC_MESSAGE_SIZE) == 0 ? 0 : -EBADMSG;
			k_mutex_unlock(&debug_queue_mutex);
			return err;
		}
	}
	err = k_msgq_put(&debug_queue, message, K_NO_WAIT);
	if (err == 0) {
		memcpy(recent[recent_next], message, DIAGNOSTIC_MESSAGE_SIZE);
		recent_next = (recent_next + 1U) % DEBUG_RECENT_CAPACITY;
		recent_count = MIN(recent_count + 1U, DEBUG_RECENT_CAPACITY);
	} else {
		err = -EBUSY;
	}
	k_mutex_unlock(&debug_queue_mutex);
	return err;
}

int error_handling_publish_diagnostic(const struct error_diagnostic *snapshot, int persist_error)
{
	uint8_t message[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t id[DIAGNOSTIC_MESSAGE_ID_SIZE];
	int err;

	err = sys_csrand_get(id, sizeof(id));
	if (err == 0) {
		err = diagnostic_message_encode(snapshot, persist_error, id, message, sizeof(message));
	}
	return err == 0 ? cloud_debug_enqueue(message, sizeof(message)) : err;
}

/** @brief Add live peer state, or an explicit error when it is unavailable. */
static int build_payload(const uint8_t *message, uint8_t payload[DEBUG_PAYLOAD_SIZE])
{
	struct error_diagnostic snapshot;
	struct diagnostic_context peer = {0};
	int persist_error;
	int peer_error;
	int err;

	err = diagnostic_message_decode(message, DIAGNOSTIC_MESSAGE_SIZE, &snapshot, &persist_error);
	if (err != 0) {
		return err;
	}
	if (snapshot.context.component == DIAGNOSTIC_COMPONENT_SENSOR) {
		diagnostic_context_get(&peer);
		peer_error = peer.component == DIAGNOSTIC_COMPONENT_CLOUD ? 0 : -EBADMSG;
	} else if (snapshot.ifl_status != IFL_INIT_STATUS_SUCCESS) {
		peer_error = -ENODEV;
	} else {
		peer_error = diagnostic_context_query(&peer, &peer_result);
		if (peer_error == 0 && peer.component != DIAGNOSTIC_COMPONENT_SENSOR) {
			peer_error = -EBADMSG;
		}
	}
	memset(payload, 0, DEBUG_PAYLOAD_SIZE);
	if (peer_error == 0) {
		peer_error = diagnostic_context_encode(&peer, payload + 6U + DIAGNOSTIC_MESSAGE_SIZE,
						       DIAGNOSTIC_CONTEXT_WIRE_SIZE);
	}
	payload[0] = 1U;
	payload[1] = peer_error == 0 ? 1U : 0U;
	sys_put_le32((uint32_t)peer_error, payload + 2);
	memcpy(payload + 6, message, DIAGNOSTIC_MESSAGE_SIZE);
	if (peer_error != 0) {
		LOG_WRN("Peer diagnostic context unavailable: %d", peer_error);
	}
	return 0;
}

/** @brief Process one queued debug event. */
static void debug_entry(void *arg1, void *arg2, void *arg3)
{
	uint8_t message[DIAGNOSTIC_MESSAGE_SIZE];
	uint8_t payload[DEBUG_PAYLOAD_SIZE];
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		err = k_msgq_get(&debug_queue, message, K_FOREVER);
		if (err != 0) {
			LOG_ERR("Failed to receive debug event: %d", err);
			continue;
		}
		err = build_payload(message, payload);
		if (err != 0) {
			LOG_ERR("Cannot aggregate debug payload: %d", err);
			continue;
		}
		do {
			err = cloud_backend_payload_send(message + DIAGNOSTIC_MESSAGE_ID_OFFSET,
						      payload, sizeof(payload));
			if (err != 0) {
				LOG_WRN("Debug delivery pending: %d", err);
				k_sleep(K_SECONDS(CONFIG_EASNFW_CONNECTIVITY_RETRY_SECONDS));
			}
		} while (err != 0);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		observe_delivery(message, payload);
#endif
		LOG_INF("Debug payload simulated; no cloud copy exists");
	}
}

int cloud_debug_start(void)
{
	if (!atomic_cas(&started, 0, 1)) {
		return -EALREADY;
	}
	if (k_thread_create(&debug_thread, debug_stack, K_THREAD_STACK_SIZEOF(debug_stack),
			    debug_entry, NULL, NULL, NULL, DEBUG_PRIORITY, 0, K_NO_WAIT) == NULL) {
		atomic_set(&started, 0);
		return -ENOMEM;
	}
	resource_monitor_name_thread(&debug_thread, "debug_payload");
	return 0;
}
