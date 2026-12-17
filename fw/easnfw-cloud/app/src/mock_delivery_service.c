/**
 * @file mock_delivery_service.c
 * @brief Adapt simulated delivery to the backend delivery interface.
 */
#include "mock_delivery_service.h"

#include "connectivity.h"

#include <errno.h>
#include <zephyr/kernel.h>

#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
#include <inttypes.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(easnfw_delivery_injection, LOG_LEVEL_INF);

/** One decision for a begin-to-retry attempt, protected by mock_delivery_mutex. */
struct delivery_injection {
	struct mock_delivery_description description;
	uint32_t position;
	uint8_t operation;
	bool valid;
	bool selected;
	bool after;
	bool consumed;
	bool progressed;
};

static struct delivery_injection injection;

/** @brief Select at most one failure, distributed over the remaining byte positions. */
static void injection_select(const struct mock_delivery *candidate)
{
	uint64_t slots = (uint64_t)candidate->description.length - candidate->received + 2U;
	uint64_t random;
	uint64_t choice;

	memset(&injection, 0, sizeof(injection));
	injection.valid = true;
	injection.description = candidate->description;
	/* 429496730 out of 2^32 outcomes is approximately 10%. */
	injection.selected = sys_rand32_get() < 429496730U;
	if (!injection.selected) {
		return;
	}
	random = (uint64_t)sys_rand32_get() << 32;
	random |= sys_rand32_get();
	choice = random % slots;
	injection.after = (sys_rand32_get() & 1U) != 0U;
	if (choice == 0U) {
		injection.operation = MOCK_DELIVERY_BEGIN;
	} else if (choice == slots - 1U) {
		injection.operation = MOCK_DELIVERY_FINISH;
	} else {
		injection.operation = MOCK_DELIVERY_APPEND;
		injection.position = candidate->received + (uint32_t)(choice - 1U);
	}
}

/** @brief Decide whether this valid request is the selected operation. */
static bool injection_matches(const uint8_t *request, size_t length)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint32_t offset;

	if (!injection.valid || !injection.selected || injection.consumed ||
	    request[0] != injection.operation ||
	    memcmp(request + 1, injection.description.id, MOCK_DELIVERY_ID_SIZE) != 0) {
		return false;
	}
	if (request[0] != MOCK_DELIVERY_APPEND) {
		return true;
	}
	offset = sys_get_le32(request + header);
	return offset <= injection.position &&
	       (uint64_t)injection.position < (uint64_t)offset + length - header - 4U;
}
#endif

K_MUTEX_DEFINE(mock_delivery_mutex);
static struct mock_delivery delivery;

int cloud_backend_delivery_request(const uint8_t *request, size_t length,
				uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE])
{
	struct cloud_connectivity_status status;
	bool online;
	int err;
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
	struct mock_delivery candidate;
	uint64_t now;
	bool inject;
#endif

	if (k_mutex_lock(&mock_delivery_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	online = cloud_connectivity_get(&status) == 0 &&
		 status.state == CLOUD_CONNECTIVITY_REGISTERED;
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
	/* Validate against a copy first: invalid/offline requests cannot consume a decision. */
	now = (uint64_t)k_uptime_get();
	candidate = delivery;
	err = mock_delivery_process(&candidate, request, length, online, now, response);
	if (err == 0) {
		if (request[0] == MOCK_DELIVERY_BEGIN && !candidate.complete &&
		    (!injection.valid || injection.progressed ||
		     memcmp(&injection.description, &candidate.description,
			    sizeof(injection.description)) != 0)) {
			injection_select(&candidate);
		}
		inject = injection_matches(request, length);
		if (inject) {
			injection.consumed = true;
			LOG_WRN("Injected %s failure op=%u id=%08" PRIx32 "%08" PRIx32
				"%08" PRIx32 "%08" PRIx32 " offset=%" PRIu32
				" length=%" PRIu32,
				injection.after ? "post-processing" : "pre-processing",
				request[0], sys_get_be32(request + 1), sys_get_be32(request + 5),
				sys_get_be32(request + 9), sys_get_be32(request + 13),
				request[0] == MOCK_DELIVERY_APPEND ?
					sys_get_le32(request + 1U + MOCK_DELIVERY_ID_SIZE) :
					candidate.received,
				candidate.description.length);
		}
		if (!inject || injection.after) {
			delivery = candidate;
		}
		if ((request[0] == MOCK_DELIVERY_APPEND || request[0] == MOCK_DELIVERY_FINISH) &&
		    injection.valid &&
		    memcmp(request + 1, injection.description.id, MOCK_DELIVERY_ID_SIZE) == 0) {
			injection.progressed = true;
		} else if (request[0] == MOCK_DELIVERY_CANCEL && injection.valid &&
			   memcmp(request + 1, injection.description.id,
				  MOCK_DELIVERY_ID_SIZE) == 0) {
			injection.valid = false;
		}
		if (inject) {
			err = -EAGAIN;
		}
	}
#else
	err = mock_delivery_process(&delivery, request, length, online,
				    (uint64_t)k_uptime_get(), response);
#endif
	k_mutex_unlock(&mock_delivery_mutex);
	return err;
}
