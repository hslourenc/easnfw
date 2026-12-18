/**
 * @file record_delivery.c
 * @brief Deliver stored sensor records to EASNFW-CLOUD.
 */
#include "record_delivery.h"

#include "acquisition.h"
#include "mock_delivery_client.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <inttypes.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

LOG_MODULE_REGISTER(easnfw_record_delivery, LOG_LEVEL_INF);

K_MUTEX_DEFINE(delivery_mutex);
/** Stack size for the pending-record delivery thread, in bytes. */
#define RECORD_DELIVERY_STACK_SIZE 4096
/** Priority of the pending-record delivery thread. */
#define RECORD_DELIVERY_PRIORITY 5

#if !defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
K_THREAD_STACK_DEFINE(delivery_stack, RECORD_DELIVERY_STACK_SIZE);
static struct k_thread delivery_thread;
#endif
static atomic_t delivery_started;

/** Pending record-store scan and delivery worker state. */
struct pending_scan {
	uint32_t id;
	unsigned int eligible;
	unsigned int legacy;
	unsigned int invalid;
};

/** @brief Count pending records before enabling the delivery worker. */
static int count_pending(uint32_t id, int result, const struct record_metadata *metadata,
			 void *user_data)
{
	struct pending_scan *scan = user_data;

	ARG_UNUSED(id);
	if (result == -ENOTSUP) {
		++scan->legacy;
	} else if (result != 0) {
		++scan->invalid;
	} else if (!metadata->has_stable_id) {
		++scan->legacy;
	} else {
		++scan->eligible;
	}
	return 0;
}

/** @brief Select one eligible record without modifying an open directory. */
static int select_pending(uint32_t id, int result, const struct record_metadata *metadata,
			  void *user_data)
{
	struct pending_scan *scan = user_data;

	if (result == -ENOTSUP) {
		++scan->legacy;
	} else if (result != 0) {
		++scan->invalid;
	} else if (!metadata->has_stable_id) {
		++scan->legacy;
	} else {
		scan->id = id;
		scan->eligible = 1U;
		return -ECANCELED;
	}
	return 0;
}

/** @brief Calculate the checksum of an open record using bounded memory. */
static int record_checksum(struct record_reader *reader, uint32_t *length, uint32_t *crc)
{
	uint8_t block[MOCK_DELIVERY_BLOCK_MAX];
	size_t count;
	int err;

	*length = 0;
	*crc = 0;
	do {
		err = record_store_read(reader, block, sizeof(block), &count);
		if (err == 0) {
			*crc = crc32_ieee_update(*crc, block, count);
			*length += (uint32_t)count;
		}
	} while (err == 0 && count != 0);
	return err;
}

int record_delivery_prepare(struct record_delivery *session, enum record_store_area area,
			    uint32_t record_id)
{
	struct record_delivery prepared = {.area = area, .record_id = record_id};
	struct record_metadata metadata;
	struct record_reader reader;
	int err;
	int close_err;

	if (session == NULL) {
		return -EINVAL;
	}
	err = record_store_reader_open(&reader, area, record_id, &metadata);
	if (err != 0) {
		return err;
	}
	err = record_checksum(&reader, &prepared.length, &prepared.crc32);
	close_err = record_store_reader_close(&reader);
	if (close_err != 0) {
		LOG_ERR("Failed to close prepared record: %d", close_err);
	}
	if (err == 0) {
		err = close_err;
	}
	if (err == 0 && metadata.has_stable_id) {
		BUILD_ASSERT(RECORD_STORE_ID_SIZE == MOCK_DELIVERY_ID_SIZE);
		memcpy(prepared.transfer_id, metadata.stable_id, sizeof(prepared.transfer_id));
		prepared.identity_persistent = true;
	} else if (err == 0) {
		err = sys_csrand_get(prepared.transfer_id, sizeof(prepared.transfer_id));
	}
	if (err == 0) {
		*session = prepared;
	}
	return err;
}

int record_delivery_send(const struct record_delivery *session)
{
	const size_t header = 1U + MOCK_DELIVERY_ID_SIZE;
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE + 4U + MOCK_DELIVERY_BLOCK_MAX];
	struct record_metadata metadata;
	struct record_reader reader;
	uint32_t offset;
	uint32_t position = 0;
	uint32_t acknowledged;
	uint32_t actual_length;
	uint32_t actual_crc;
	bool complete;
	bool begin_attempted = false;
	size_t count;
	int err;
	int close_err;

	if (session == NULL || session->length == 0) {
		return -EINVAL;
	}
	if (session->area == RECORD_STORE_PRODUCT && acquisition_is_stopped()) {
		return -ECANCELED;
	}
	if (k_mutex_lock(&delivery_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	err = record_store_reader_open(&reader, session->area, session->record_id, &metadata);
	if (err != 0) {
		goto unlock;
	}
	if (session->identity_persistent != metadata.has_stable_id ||
	    (metadata.has_stable_id &&
	     memcmp(session->transfer_id, metadata.stable_id, sizeof(session->transfer_id)) != 0)) {
		err = -EBADMSG;
		goto close;
	}
	err = record_checksum(&reader, &actual_length, &actual_crc);
	if (err != 0) {
		goto close;
	}
	if (session->length != actual_length || session->crc32 != actual_crc) {
		err = -EBADMSG;
		goto close;
	}
	err = record_store_reader_rewind(&reader);
	if (err != 0) {
		goto close;
	}
	request[0] = MOCK_DELIVERY_BEGIN;
	memcpy(request + 1, session->transfer_id, MOCK_DELIVERY_ID_SIZE);
	sys_put_le32(session->length, request + header);
	sys_put_le32(session->crc32, request + header + 4U);
	begin_attempted = true;
	err = backend_delivery_client_request(request, header + 8U, &offset, &complete);
	if (err != 0) {
		goto close;
	}
	if (offset > session->length || (complete && offset != session->length)) {
		err = -EBADMSG;
		goto close;
	}
	if (complete) {
		goto close;
	}
	while (position < session->length) {
		size_t capacity = MIN((uint32_t)MOCK_DELIVERY_BLOCK_MAX, session->length - position);

		if (session->area == RECORD_STORE_PRODUCT && acquisition_is_stopped()) {
			err = -ECANCELED;
			goto close;
		}
		if (position < offset) {
			capacity = MIN(capacity, offset - position);
		}
		err = record_store_read(&reader, request + header + 4U, capacity, &count);
		if (err != 0 || count == 0) {
			err = err != 0 ? err : -EBADMSG;
			goto close;
		}
		if (position < offset) {
			position += (uint32_t)count;
			continue;
		}
		request[0] = MOCK_DELIVERY_APPEND;
		sys_put_le32(position, request + header);
		err = backend_delivery_client_request(request, header + 4U + count, &acknowledged,
						   &complete);
		if (err != 0) {
			goto close;
		}
		position += (uint32_t)count;
		if (acknowledged != position || complete) {
			err = -EBADMSG;
			goto close;
		}
	}
	if (session->area == RECORD_STORE_PRODUCT && acquisition_is_stopped()) {
		err = -ECANCELED;
		goto close;
	}
	request[0] = MOCK_DELIVERY_FINISH;
	err = backend_delivery_client_request(request, header, &acknowledged, &complete);
	if (err == 0 && (!complete || acknowledged != session->length)) {
		err = -EBADMSG;
	}
close:
	if (err != 0 && begin_attempted && session->area == RECORD_STORE_PRODUCT &&
	    acquisition_is_stopped()) {
		int cancel_err;

		request[0] = MOCK_DELIVERY_CANCEL;
		cancel_err = backend_delivery_client_request(request, header, &acknowledged, &complete);
		if (cancel_err != 0) {
			LOG_WRN("Could not cancel interrupted record delivery: %d", cancel_err);
		}
	}
	close_err = record_store_reader_close(&reader);
	if (close_err != 0) {
		LOG_ERR("Failed to close delivered record: %d", close_err);
	}
	if (err == 0) {
		err = close_err;
	}
unlock:
	k_mutex_unlock(&delivery_mutex);
	return err;
}

int record_delivery_cancel(const struct record_delivery *session)
{
	uint8_t request[1U + MOCK_DELIVERY_ID_SIZE];
	uint32_t offset;
	bool complete;
	int err;

	if (session == NULL || session->length == 0) {
		return -EINVAL;
	}
	if (k_mutex_lock(&delivery_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	request[0] = MOCK_DELIVERY_CANCEL;
	memcpy(request + 1, session->transfer_id, MOCK_DELIVERY_ID_SIZE);
	err = backend_delivery_client_request(request, sizeof(request), &offset, &complete);
	if (err == 0 && (offset != 0 || complete)) {
		err = -EBADMSG;
	}
	k_mutex_unlock(&delivery_mutex);
	return err;
}

int record_delivery_send_and_remove(const struct record_delivery *session)
{
	int err;

	if (session == NULL) {
		return -EINVAL;
	}
	if (!session->identity_persistent) {
		return -ENOTSUP;
	}
	err = record_delivery_send(session);
	if (err != 0) {
		return err;
	}
	return record_store_remove_delivered(session->area, session->record_id, session->transfer_id);
}

int record_delivery_process_pending(void)
{
	struct pending_scan scan = {0};
	struct record_delivery session;
	int err = record_store_cleanup_invalid();

	if (err != 0) {
		return err;
	}
	err = record_store_scan(RECORD_STORE_PRODUCT, select_pending, &scan);

	if (err != 0 && !(err == -ECANCELED && scan.eligible != 0)) {
		return err;
	}
	if (scan.legacy != 0 || scan.invalid != 0) {
		LOG_WRN("Retaining %u legacy and %u invalid records", scan.legacy, scan.invalid);
	}
	if (scan.eligible == 0) {
		return -ENODATA;
	}
	err = record_delivery_prepare(&session, RECORD_STORE_PRODUCT, scan.id);
	if (err == 0) {
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
		LOG_INF("RECORD_DELIVERY_START record=%08" PRIx32 " bytes=%" PRIu32,
			scan.id, session.length);
#endif
		err = record_delivery_send_and_remove(&session);
	}
	if (err == 0) {
		LOG_INF("Record %08" PRIx32 " removed after simulated acknowledgment; no cloud copy",
			scan.id);
	}
	return err;
}

/** @brief Retry pending product records without blocking acquisition. */
#if !defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
static void delivery_entry(void *arg1, void *arg2, void *arg3)
{
	int err;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		err = record_delivery_process_pending();
		if (acquisition_is_stopped()) {
			LOG_INF("Automatic record delivery stopped after a fatal error");
			return;
		}
		if (err != 0) {
			if (err == -EBUSY) {
				LOG_DBG("Pending record delivery deferred while storage is busy");
			} else if (err != -ENODATA) {
				LOG_WRN("Pending record delivery failed: %d", err);
			}
			k_sleep(K_SECONDS(CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS));
		}
	}
}
#endif

int record_delivery_start(void)
{
	struct pending_scan scan = {0};
	int err;

	if (!atomic_cas(&delivery_started, 0, 1)) {
		return -EALREADY;
	}
	err = record_store_cleanup_invalid();
	if (err == 0) {
		err = record_store_scan(RECORD_STORE_PRODUCT, count_pending, &scan);
	}
	if (err != 0) {
		atomic_set(&delivery_started, 0);
		return err;
	}
	LOG_INF("Pending records: %u eligible, %u legacy, %u invalid",
		scan.eligible, scan.legacy, scan.invalid);
	if (scan.legacy != 0 || scan.invalid != 0) {
		LOG_WRN("Legacy and invalid records are retained without automatic delivery");
	}
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF)
	LOG_WRN("Automatic product record delivery disabled in verification images");
#else
	if (k_thread_create(&delivery_thread, delivery_stack, K_THREAD_STACK_SIZEOF(delivery_stack),
			    delivery_entry, NULL, NULL, NULL, RECORD_DELIVERY_PRIORITY, 0,
			    K_NO_WAIT) == NULL) {
		atomic_set(&delivery_started, 0);
		return -ENOMEM;
	}
	resource_monitor_name_thread(&delivery_thread, "record_delivery");
#endif
	return 0;
}
