/**
 * @file ifl.c
 * @brief Encode, decode and manage the inter-firmware link.
 */
#include "ifl.h"
#include "resource_monitor/resource_monitor.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

/** Start-of-frame byte used in the decoded IFL frame. */
#define IFL_SOF 0xa5U
/** Size of the fixed decoded IFL frame header. */
#define IFL_HEADER_SIZE 22U
/** CRC size appended to each decoded IFL frame. */
#define IFL_CRC_SIZE 2U
/** Initial value and polynomial for the CRC-16/CCITT calculation. */
#define IFL_CRC_INIT 0xffffU
#define IFL_CRC_POLY 0x1021U

/** Writer state used to construct a COBS-encoded frame. */
struct cobs_writer {
	uint8_t *output;
	size_t capacity;
	size_t next;
	size_t code_index;
	uint8_t code;
};

/** @brief Validate UTF-8 encoded firmware-version text. */
static bool valid_version(const uint8_t *version, size_t len)
{
	size_t i = 0;

	while (i < len) {
		uint8_t first = version[i++];
		size_t continuation;
		uint32_t codepoint;
		uint32_t minimum;

		if (first < 0x80) {
			continue;
		}
		if (first >= 0xc2 && first <= 0xdf) {
			continuation = 1;
			codepoint = first & 0x1fU;
			minimum = 0x80U;
		} else if (first >= 0xe0 && first <= 0xef) {
			continuation = 2;
			codepoint = first & 0x0fU;
			minimum = 0x800U;
		} else if (first >= 0xf0 && first <= 0xf4) {
			continuation = 3;
			codepoint = first & 0x07U;
			minimum = 0x10000U;
		} else {
			return false;
		}
		if (continuation > len - i) {
			return false;
		}
		for (size_t j = 0; j < continuation; ++j) {
			uint8_t byte = version[i++];

			if ((byte & 0xc0U) != 0x80U) {
				return false;
			}
			codepoint = (codepoint << 6) | (byte & 0x3fU);
		}
		if (codepoint < minimum || codepoint > 0x10ffffU ||
		    (codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
			return false;
		}
	}
	return true;
}

int ifl_fw_info_encode(const struct ifl_fw_info *info, uint8_t *output,
		       size_t capacity, size_t *output_len)
{
	size_t offset;

	if (info == NULL || info->version == NULL || output == NULL ||
	    output_len == NULL || info->version_len == 0 ||
	    info->version_len > IFL_FW_VERSION_MAX_SIZE ||
	    !valid_version(info->version, info->version_len)) {
		return -EINVAL;
	}
	if (capacity < info->version_len + 5U) {
		return -ENOSPC;
	}
	output[0] = (uint8_t)info->version_len;
	memcpy(output + 1, info->version, info->version_len);
	offset = info->version_len + 1U;
	for (size_t i = 0; i < 4; ++i) {
		output[offset + i] = (uint8_t)(info->reset_cause >> (8 * i));
	}
	*output_len = info->version_len + 5U;
	return 0;
}

int ifl_fw_info_decode(const uint8_t *payload, size_t payload_len,
		       struct ifl_fw_info *info)
{
	size_t version_len;
	size_t offset;
	uint32_t reset_cause = 0;

	if (payload == NULL || info == NULL) {
		return -EINVAL;
	}
	if (payload_len < 6U) {
		return -EBADMSG;
	}
	version_len = payload[0];
	if (version_len == 0 || payload_len != version_len + 5U ||
	    !valid_version(payload + 1, version_len)) {
		return -EBADMSG;
	}
	offset = version_len + 1U;
	for (size_t i = 0; i < 4; ++i) {
		reset_cause |= (uint32_t)payload[offset + i] << (8 * i);
	}
	info->version = payload + 1;
	info->version_len = version_len;
	info->reset_cause = reset_cause;
	return 0;
}

int ifl_cloud_status_encode(const struct cloud_connectivity_status *status,
			    uint8_t *output, size_t capacity)
{
	uint32_t error;
	uint64_t utc;

	if (status == NULL || output == NULL ||
	    status->state < CLOUD_CONNECTIVITY_NOT_STARTED ||
	    status->state > CLOUD_CONNECTIVITY_MODEM_ERROR ||
	    status->error > 0 || status->utc_ms < 0 ||
	    status->utc_source < IFL_UTC_SOURCE_UNKNOWN ||
	    status->utc_source > IFL_UTC_SOURCE_EXTERNAL ||
	    (!status->utc_valid && (status->utc_ms != 0 ||
				    status->utc_source != IFL_UTC_SOURCE_UNKNOWN))) {
		return -EINVAL;
	}
	if (capacity < IFL_CLOUD_STATUS_SIZE) {
		return -ENOSPC;
	}
	output[0] = 2;
	output[1] = (uint8_t)status->state;
	output[2] = status->utc_valid;
	error = (uint32_t)status->error;
	utc = (uint64_t)status->utc_ms;
	for (size_t i = 0; i < 4; ++i) {
		output[3 + i] = (uint8_t)(error >> (8 * i));
	}
	for (size_t i = 0; i < 8; ++i) {
		output[7 + i] = (uint8_t)(utc >> (8 * i));
	}
	output[15] = (uint8_t)status->utc_source;
	return 0;
}

int ifl_cloud_status_decode(const uint8_t *payload, size_t length,
			    struct cloud_connectivity_status *status)
{
	uint32_t error = 0;
	uint64_t utc = 0;

	if (payload == NULL || status == NULL) {
		return -EINVAL;
	}
	if (length != IFL_CLOUD_STATUS_SIZE || payload[0] != 2 ||
	    payload[1] > CLOUD_CONNECTIVITY_MODEM_ERROR || payload[2] > 1 ||
	    payload[15] > IFL_UTC_SOURCE_EXTERNAL) {
		return -EBADMSG;
	}
	for (size_t i = 0; i < 4; ++i) {
		error |= (uint32_t)payload[3 + i] << (8 * i);
	}
	for (size_t i = 0; i < 8; ++i) {
		utc |= (uint64_t)payload[7 + i] << (8 * i);
	}
	if ((error != 0 && error < 0x80000000U) || utc > INT64_MAX ||
	    (payload[2] == 0 && (utc != 0 || payload[15] != IFL_UTC_SOURCE_UNKNOWN))) {
		return -EBADMSG;
	}
	status->state = (enum cloud_connectivity_state)payload[1];
	status->error = error == 0 ? 0 : (int32_t)(-1 - (int32_t)(UINT32_MAX - error));
	status->utc_valid = payload[2] != 0;
	status->utc_ms = (int64_t)utc;
	status->utc_source = (enum ifl_utc_source)payload[15];
	return 0;
}

/** @brief Update the CRC-16 checksum. */
static uint16_t crc_update(uint16_t crc, uint8_t byte)
{
	crc ^= (uint16_t)byte << 8;
	for (unsigned int i = 0; i < 8; ++i) {
		crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ IFL_CRC_POLY) :
					 (uint16_t)(crc << 1);
	}
	return crc;
}

/** @brief Write a byte using COBS encoding. */
static int cobs_write(struct cobs_writer *writer, uint8_t byte)
{
	if (byte == 0) {
		writer->output[writer->code_index] = writer->code;
		if (writer->next == writer->capacity) {
			return -ENOSPC;
		}
		writer->code_index = writer->next++;
		writer->code = 1;
		return 0;
	}

	if (writer->next == writer->capacity) {
		return -ENOSPC;
	}
	writer->output[writer->next++] = byte;
	++writer->code;
	if (writer->code == 0xffU) {
		writer->output[writer->code_index] = writer->code;
		if (writer->next == writer->capacity) {
			return -ENOSPC;
		}
		writer->code_index = writer->next++;
		writer->code = 1;
	}
	return 0;
}

int ifl_frame_encode(const struct ifl_frame *frame, uint8_t *output,
		     size_t capacity, size_t *output_len)
{
	uint8_t header[IFL_HEADER_SIZE] = {0};
	struct cobs_writer writer;
	uint16_t crc = IFL_CRC_INIT;
	int err;

	if (frame == NULL || output == NULL || output_len == NULL ||
	    frame->payload_len > IFL_MAX_PAYLOAD_SIZE ||
	    (frame->payload_len != 0 && frame->payload == NULL) ||
	    frame->flags != 0) {
		return -EINVAL;
	}
	if (capacity < 3) {
		return -ENOSPC;
	}

	header[0] = IFL_SOF;
	header[1] = frame->type;
	header[2] = frame->command;
	memcpy(&header[3], frame->request_id, IFL_REQUEST_ID_SIZE);
	header[19] = frame->flags;
	header[20] = (uint8_t)frame->payload_len;
	header[21] = (uint8_t)(frame->payload_len >> 8);

	output[0] = 0;
	writer = (struct cobs_writer) {
		.output = output, .capacity = capacity, .next = 2,
		.code_index = 1, .code = 1,
	};
	for (size_t i = 0; i < sizeof(header); ++i) {
		if (i != 0) {
			crc = crc_update(crc, header[i]);
		}
		err = cobs_write(&writer, header[i]);
		if (err != 0) {
			return err;
		}
	}
	for (size_t i = 0; i < frame->payload_len; ++i) {
		crc = crc_update(crc, frame->payload[i]);
		err = cobs_write(&writer, frame->payload[i]);
		if (err != 0) {
			return err;
		}
	}
	err = cobs_write(&writer, (uint8_t)crc);
	if (err == 0) {
		err = cobs_write(&writer, (uint8_t)(crc >> 8));
	}
	if (err != 0) {
		return err;
	}
	writer.output[writer.code_index] = writer.code;
	if (writer.next == writer.capacity) {
		return -ENOSPC;
	}
	writer.output[writer.next++] = 0;
	*output_len = writer.next;
	return 0;
}

int ifl_frame_decode(const uint8_t *encoded, size_t encoded_len,
		     uint8_t *decoded, size_t capacity, struct ifl_frame *frame)
{
	size_t in = 0;
	size_t out = 0;
	size_t payload_len;
	uint16_t crc = IFL_CRC_INIT;
	uint16_t received_crc;

	if (encoded == NULL || decoded == NULL || frame == NULL) {
		return -EINVAL;
	}
	if (encoded_len == 0 || encoded_len > IFL_MAX_ENCODED_FRAME_SIZE) {
		return -EBADMSG;
	}
	while (in < encoded_len) {
		uint8_t code = encoded[in++];
		size_t count;

		if (code == 0) {
			return -EBADMSG;
		}
		count = (size_t)code - 1;
		if (count > encoded_len - in) {
			return -EBADMSG;
		}
		if (count > IFL_MAX_DECODED_FRAME_SIZE - out || count > capacity - out) {
			return -ENOSPC;
		}
		for (size_t i = 0; i < count; ++i) {
			if (encoded[in] == 0) {
				return -EBADMSG;
			}
			decoded[out++] = encoded[in++];
		}
		if (code != 0xffU && in < encoded_len) {
			if (out == IFL_MAX_DECODED_FRAME_SIZE || out == capacity) {
				return -ENOSPC;
			}
			decoded[out++] = 0;
		}
	}

	if (out < IFL_HEADER_SIZE + IFL_CRC_SIZE || decoded[0] != IFL_SOF) {
		return -EBADMSG;
	}
	payload_len = (size_t)decoded[20] | ((size_t)decoded[21] << 8);
	if (payload_len > IFL_MAX_PAYLOAD_SIZE ||
	    out != IFL_HEADER_SIZE + payload_len + IFL_CRC_SIZE) {
		return -EBADMSG;
	}
	for (size_t i = 1; i < out - IFL_CRC_SIZE; ++i) {
		crc = crc_update(crc, decoded[i]);
	}
	received_crc = (uint16_t)decoded[out - 2] | ((uint16_t)decoded[out - 1] << 8);
	if (crc != received_crc) {
		return -EILSEQ;
	}

	frame->type = decoded[1];
	frame->command = decoded[2];
	memcpy(frame->request_id, &decoded[3], IFL_REQUEST_ID_SIZE);
	frame->flags = decoded[19];
	frame->payload = &decoded[IFL_HEADER_SIZE];
	frame->payload_len = payload_len;
	return 0;
}

#ifdef __ZEPHYR__
#include "ifl_tx_internal.h"
#include "ifl_uart.h"
#include "initialization/initialization.h"
#include "objects/msgqueues.h"
#include "objects/mutexes.h"
#include "objects/semaphores.h"
#include "objects/threads.h"

#include <zephyr/logging/log.h>
#include <zephyr/sys/clock.h>

#if !defined(CONFIG_CSPRNG_ENABLED) && !defined(CONFIG_ZTEST)
#error "IFL requires a cryptographically secure random source"
#endif

LOG_MODULE_REGISTER(easnfw_ifl, LOG_LEVEL_INF);

/** IFL worker stack size in bytes. */
#define IFL_THREAD_STACK_SIZE 2048
/** Parser priority is higher to limit UART receive backlog. */
#define IFL_PARSER_PRIORITY 3
/** Command thread priority. */
#define IFL_COMMAND_PRIORITY 5
/** Maximum wait for a worker or UART to stop during failed initialization. */
#define IFL_CLEANUP_TIMEOUT_MS 1000

K_MUTEX_DEFINE(ifl_sync_tx_mutex);
K_MSGQ_DEFINE(ifl_command_tx_queue, sizeof(struct ifl_tx_record *),
	      CONFIG_IFL_TX_QUEUE_SIZE, __alignof__(struct ifl_tx_record *));
K_MEM_SLAB_DEFINE(ifl_tx_records, sizeof(struct ifl_tx_record),
		  CONFIG_IFL_TX_QUEUE_SIZE + 2, __alignof__(struct ifl_tx_record));

atomic_t ifl_request_admission;
static atomic_t init_status = ATOMIC_INIT(IFL_INIT_STATUS_NOT_STARTED);
static atomic_t initializing;
static bool cleanup_incomplete;
static struct ifl_startup_gate startup_gate;
static struct k_thread tx_thread;
static struct k_thread rx_thread;
static struct k_thread parser_thread;
K_THREAD_STACK_DEFINE(ifl_tx_stack, IFL_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(ifl_rx_stack, IFL_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(ifl_parser_stack, IFL_THREAD_STACK_SIZE);

enum ifl_init_status ifl_init_status_get(void)
{
	return (enum ifl_init_status)atomic_get(&init_status);
}

int ifl_init(const struct device *dev)
{
	struct k_thread *created[3];
	size_t count = 0;
	bool uart_initialized = false;
	bool rx_attempted = false;
	enum ifl_init_status failure = IFL_INIT_STATUS_UART_INIT_FAILED;
	int err;

	if (!atomic_cas(&initializing, 0, 1)) {
		return -EBUSY;
	}
	if (atomic_get(&ifl_request_admission) || cleanup_incomplete) {
		atomic_clear(&initializing);
		return -EBUSY;
	}
	err = ifl_uart_init(dev);
	if (err != 0) {
		goto failed;
	}
	uart_initialized = true;
	failure = IFL_INIT_STATUS_QUEUE_INIT_FAILED;
	err = ifl_parser_thread_prepare();
	if (err != 0) {
		goto failed;
	}
	k_msgq_purge(&ifl_command_tx_queue);
	failure = IFL_INIT_STATUS_SYNC_OBJ_CREATE_FAILED;
	err = k_sem_init(&startup_gate.sem, 0, ARRAY_SIZE(created));
	if (err != 0) {
		goto failed;
	}
	atomic_clear(&startup_gate.succeeded);
	init_peer_info_reset();

	failure = IFL_INIT_STATUS_TX_THREAD_FAILED;
	if (k_thread_create(&tx_thread, ifl_tx_stack, K_THREAD_STACK_SIZEOF(ifl_tx_stack),
			    ifl_command_tx_thread_entry, &startup_gate, NULL, NULL,
			    IFL_COMMAND_PRIORITY, 0, K_NO_WAIT) == NULL) {
		err = -ENOMEM;
		goto failed;
	}
	created[count++] = &tx_thread;
	resource_monitor_name_thread(&tx_thread, "ifl_tx");
	failure = IFL_INIT_STATUS_RX_THREAD_FAILED;
	if (k_thread_create(&rx_thread, ifl_rx_stack, K_THREAD_STACK_SIZEOF(ifl_rx_stack),
			    ifl_command_rx_thread_entry, &startup_gate, NULL, NULL,
			    IFL_COMMAND_PRIORITY, 0, K_NO_WAIT) == NULL) {
		err = -ENOMEM;
		goto failed;
	}
	created[count++] = &rx_thread;
	resource_monitor_name_thread(&rx_thread, "ifl_rx");
	failure = IFL_INIT_STATUS_FRAME_PARSER_THREAD_FAILED;
	if (k_thread_create(&parser_thread, ifl_parser_stack,
			    K_THREAD_STACK_SIZEOF(ifl_parser_stack), ifl_parser_thread_entry,
			    &startup_gate, NULL, NULL, IFL_PARSER_PRIORITY, 0, K_NO_WAIT) == NULL) {
		err = -ENOMEM;
		goto failed;
	}
	created[count++] = &parser_thread;
	resource_monitor_name_thread(&parser_thread, "ifl_parser");
	failure = IFL_INIT_STATUS_UART_RX_ENABLE_FAILED;
	rx_attempted = true;
	err = ifl_uart_rx_start();
	if (err != 0) {
		goto failed;
	}
	atomic_set(&init_status, IFL_INIT_STATUS_SUCCESS);
	atomic_set(&startup_gate.succeeded, 1);
	atomic_set(&ifl_request_admission, 1);
	for (size_t i = 0; i < count; ++i) {
		k_sem_give(&startup_gate.sem);
	}
	atomic_clear(&initializing);
	return 0;

failed:
	atomic_set(&init_status, failure);
	atomic_clear(&ifl_request_admission);
	for (size_t i = 0; i < count; ++i) {
		k_sem_give(&startup_gate.sem);
	}
	if (uart_initialized && rx_attempted &&
	    ifl_uart_rx_cleanup(K_MSEC(IFL_CLEANUP_TIMEOUT_MS)) != 0) {
		LOG_ERR("IFL UART receive buffers could not be released");
	}
	for (size_t i = 0; i < count; ++i) {
		if (k_thread_join(created[i], K_MSEC(IFL_CLEANUP_TIMEOUT_MS)) != 0) {
			LOG_ERR("IFL worker did not exit after initialization failure");
			cleanup_incomplete = true;
		}
	}
	if (!cleanup_incomplete && uart_initialized) {
		k_msgq_purge(&ifl_rx_chunk_queue);
		k_msgq_purge(&ifl_command_rx_queue);
		k_msgq_purge(&ifl_command_reply_queue);
		k_msgq_purge(&ifl_command_tx_queue);
	}
	atomic_clear(&initializing);
	return err;
}

/** @brief Validate command transmission parameters. */
static bool valid_tx_params(const struct ifl_tx_params *params)
{
	if (params == NULL) {
		return false;
	}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	if (params->verification_ack_timeout_ms != 0 &&
	    params->command != IFL_CMD_VERIFICATION) {
		return false;
	}
	if (params->verification_drop_limit != 0 &&
	    (params->command != IFL_CMD_FW_INFO ||
	     (params->verification_drop_type != IFL_FRAME_ACK &&
	      params->verification_drop_type != IFL_FRAME_RESPONSE) ||
	     (params->verification_drop_type == IFL_FRAME_RESPONSE &&
	      !params->wait_for_response))) {
		return false;
	}
#endif
	return params->max_attempts != 0 &&
	       params->payload_len <= IFL_MAX_PAYLOAD_SIZE &&
	       (params->payload_len == 0 || params->payload != NULL);
}

/** @brief Create a transmission record from a request. */
static struct ifl_tx_record *create_record(const struct ifl_tx_params *params,
					   bool synchronous, k_timeout_t timeout)
{
	struct ifl_tx_record *record;

	if (k_mem_slab_alloc(&ifl_tx_records, (void **)&record, timeout) != 0) {
		return NULL;
	}
	memset(record, 0, sizeof(*record));
	record->params = *params;
	if (params->payload_len != 0) {
		memcpy(record->payload, params->payload, params->payload_len);
	}
	record->params.payload = record->payload;
	record->synchronous = synchronous;
	record->references = synchronous ? 2 : 1;
	record->status = IFL_TX_REQ_STATUS_SUCCESS;
	k_sem_init(&record->started, 0, 1);
	k_sem_init(&record->finished, 0, 1);
	return record;
}

void ifl_tx_record_release(struct ifl_tx_record *record)
{
	k_spinlock_key_t key = k_spin_lock(&record->lock);
	bool last = --record->references == 0;

	k_spin_unlock(&record->lock, key);
	if (last) {
		k_mem_slab_free(&ifl_tx_records, record);
	}
}

void ifl_tx_record_signal(struct ifl_tx_record *record, struct k_sem *sem)
{
	k_spinlock_key_t key = k_spin_lock(&record->lock);

	if (!record->timed_out) {
		k_sem_give(sem);
	}
	k_spin_unlock(&record->lock, key);
}

/** @brief Mark an expired transmission record. */
static void mark_timed_out(struct ifl_tx_record *record)
{
	k_spinlock_key_t key = k_spin_lock(&record->lock);

	record->timed_out = true;
	k_spin_unlock(&record->lock, key);
}

enum ifl_tx_request_status ifl_transmit_sync(const struct ifl_tx_params *params,
					    struct ifl_tx_result *result)
{
	struct ifl_tx_record *record;
	enum ifl_tx_request_status status;
	int64_t finish_timeout;

	if (!atomic_get(&ifl_request_admission)) {
		return IFL_TX_REQ_STATUS_UNAVAILABLE;
	}
	if (!valid_tx_params(params) || result == NULL) {
		return IFL_TX_REQ_STATUS_INVALID_PARAM;
	}
	if (k_mutex_lock(&ifl_sync_tx_mutex, K_MSEC(CONFIG_IFL_TX_SYNC_MUTEX_TIMEOUT)) != 0) {
		return IFL_TX_REQ_STATUS_MUTEX_TIMEOUT;
	}
	record = create_record(params, true, K_NO_WAIT);
	if (record == NULL) {
		status = IFL_TX_REQ_STATUS_NO_RESOURCES;
		goto unlock;
	}
	if (k_msgq_put(&ifl_command_tx_queue, &record,
		       K_MSEC(CONFIG_IFL_TX_SYNC_MSGQ_PUT_TIMEOUT)) != 0) {
		ifl_tx_record_release(record);
		ifl_tx_record_release(record);
		status = IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT;
		goto unlock;
	}
	if (k_sem_take(&record->started, K_MSEC(CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT)) != 0) {
		mark_timed_out(record);
		status = IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT;
		goto release;
	}
	finish_timeout = (int64_t)params->max_attempts *
		((int64_t)params->response_timeout_ms + ifl_tx_ack_timeout_ms(params) +
		 CONFIG_IFL_UART_TX_MUTEX_TIMEOUT + CONFIG_IFL_UART_TX_TIMEOUT +
		 CONFIG_IFL_UART_TX_ABORT_TIMEOUT + CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN);
	if (k_sem_take(&record->finished, K_MSEC(finish_timeout)) != 0) {
		mark_timed_out(record);
		status = IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT;
		goto release;
	}
	status = record->status;
	if (status == IFL_TX_REQ_STATUS_SUCCESS) {
		*result = record->result;
	}
release:
	ifl_tx_record_release(record);
unlock:
	k_mutex_unlock(&ifl_sync_tx_mutex);
	return status;
}

enum ifl_tx_request_status ifl_transmit_async(const struct ifl_tx_params *params)
{
	k_timepoint_t deadline;
	struct ifl_tx_record *record;

	if (!atomic_get(&ifl_request_admission)) {
		return IFL_TX_REQ_STATUS_UNAVAILABLE;
	}
	if (!valid_tx_params(params)) {
		return IFL_TX_REQ_STATUS_INVALID_PARAM;
	}
	deadline = sys_timepoint_calc(K_MSEC(CONFIG_IFL_TX_ASYNC_MSGQ_PUT_TIMEOUT));
	record = create_record(params, false, sys_timepoint_timeout(deadline));
	if (record == NULL) {
		return IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT;
	}
	if (k_msgq_put(&ifl_command_tx_queue, &record, sys_timepoint_timeout(deadline)) != 0) {
		ifl_tx_record_release(record);
		return IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT;
	}
	return IFL_TX_REQ_STATUS_SUCCESS;
}

int ifl_cloud_status_get(struct cloud_connectivity_status *status,
			 struct ifl_tx_result *result)
{
	const struct ifl_tx_params params = {
		.command = IFL_CMD_CLOUD_STATUS,
		.max_attempts = CONFIG_IFL_CMD_FW_INFO_MAX_ATTEMPTS,
		.wait_for_response = true,
		.response_timeout_ms = CONFIG_IFL_CMD_FW_INFO_RESPONSE_TIMEOUT,
	};

	if (status == NULL || result == NULL) {
		return -EINVAL;
	}
	if (ifl_transmit_sync(&params, result) != IFL_TX_REQ_STATUS_SUCCESS ||
	    !result->cmd_acked || !result->cmd_accepted || result->response_timed_out) {
		return -EIO;
	}
	return ifl_cloud_status_decode(result->response, result->response_len, status);
}
#endif