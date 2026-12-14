#include "acquisition.h"
#include "record_delivery.h"
#include "record_store.h"
#include "mock_delivery.h"
#include "ifl/ifl.h"
#include "initialization/power_on_payload.h"
#include "periodic_acquisition.h"
#include "error_handling/error_handling.h"
#include "sensor_power_on.h"

#include <errno.h>
#include <ff.h>
#include <string.h>
#include <zephyr/fs/fs.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

static FATFS filesystem;
static struct fs_mount_t mount_point = {
	.type = FS_FATFS,
	.fs_data = &filesystem,
	.mnt_point = "/SD:",
	.flags = FS_MOUNT_FLAG_NO_FORMAT,
};
static int write_quota = -1;
static bool fail_close;
static unsigned int audio_reads;
static unsigned int audio_stops;
static unsigned int cancel_after;
static bool fail_audio_read;
static struct mock_delivery mock_backend;
static bool mock_online;
static bool lose_finish_response;
static bool corrupt_finish_response;
static bool corrupt_resume_response;
static unsigned int mock_appends;
static unsigned int disconnect_after;
static bool stop_on_append;
static const struct record_delivery *stop_delivery_session;
static int stopped_delivery_result;
static bool test_utc_valid;
static int utc_status_error;

int ifl_cloud_status_get(struct cloud_connectivity_status *status, struct ifl_tx_result *result)
{
	ARG_UNUSED(result);
	*status = (struct cloud_connectivity_status) {
		.utc_valid = test_utc_valid,
		.utc_ms = test_utc_valid ? 1700000000000LL : 0,
	};
	return utc_status_error;
}

int error_handling_report(enum easnfw_error error)
{
	zassert_equal(error, ERR_ACQUISITION_BUSY);
	return 0;
}

int init_get_fw_info(struct init_fw_info *info)
{
	*info = (struct init_fw_info) {.version = "sensor-test", .reset_cause = 0x12345678};
	return 0;
}

enum ifl_tx_request_status ifl_transmit_sync(const struct ifl_tx_params *params,
					    struct ifl_tx_result *result)
{
	int err;

	zassert_equal(params->command, IFL_CMD_MOCK_DELIVERY);
	memset(result, 0, sizeof(*result));
	result->cmd_acked = true;
	err = mock_delivery_process(&mock_backend, params->payload, params->payload_len,
				    mock_online, (uint64_t)k_uptime_get(), result->response);
	result->cmd_accepted = err == 0;
	if (err == 0) {
		result->response_len = MOCK_DELIVERY_RESPONSE_SIZE;
		if (params->payload[0] == MOCK_DELIVERY_APPEND) {
			++mock_appends;
			if (stop_on_append) {
				acquisition_stop();
			}
			if (mock_appends == disconnect_after) {
				mock_online = false;
			}
		}
		if (params->payload[0] == MOCK_DELIVERY_FINISH && lose_finish_response) {
			lose_finish_response = false;
			result->response_timed_out = true;
		}
		if (params->payload[0] == MOCK_DELIVERY_FINISH && corrupt_finish_response) {
			result->response[5] = 0;
		}
		if (params->payload[0] == MOCK_DELIVERY_BEGIN && corrupt_resume_response) {
			sys_put_le32(UINT32_MAX, result->response + 1);
		}
	}
	return IFL_TX_REQ_STATUS_SUCCESS;
}

int sensors_environment_read(struct sensors_environment *sample)
{
	*sample = (struct sensors_environment) {
		.temperature_milli_c = 20000,
		.pressure_pa = 101325,
		.humidity_milli_pct = 45000,
		.gas_resistance_ohms = 73000,
	};
	return 0;
}

int sensors_audio_start(void)
{
	audio_reads = 0;
	return 0;
}

int sensors_audio_read(int16_t *samples, size_t capacity, size_t *count)
{
	if (fail_audio_read) {
		return -EIO;
	}
	zassert_equal(capacity, CONFIG_EASNFW_AUDIO_SAMPLES_PER_BLOCK);
	for (size_t i = 0; i < capacity; ++i) {
		samples[i] = (int16_t)((audio_reads * capacity + i) % 30000);
	}
	*count = capacity;
	audio_reads++;
	if (cancel_after != 0 && audio_reads == cancel_after) {
		if (stop_delivery_session != NULL) {
			stop_on_append = true;
			stopped_delivery_result = record_delivery_send_and_remove(stop_delivery_session);
		} else {
			acquisition_stop();
		}
	}
	return 0;
}

int sensors_audio_stop(void)
{
	audio_stops++;
	return 0;
}

ssize_t __real_fs_write(struct fs_file_t *file, const void *data, size_t length);
int __real_fs_close(struct fs_file_t *file);

int __wrap_fs_close(struct fs_file_t *file)
{
	int result = __real_fs_close(file);

	if (result == 0 && fail_close) {
		fail_close = false;
		return -EIO;
	}
	return result;
}

ssize_t __wrap_fs_write(struct fs_file_t *file, const void *data, size_t length)
{
	ssize_t result;

	if (write_quota == 0) {
		return -ENOSPC;
	}
	if (write_quota > 0) {
		length = MIN(length, (size_t)write_quota);
	}
	result = __real_fs_write(file, data, length);
	if (result > 0 && write_quota > 0) {
		write_quota -= (int)result;
	}
	return result;
}

struct scan_results {
	unsigned int valid;
	unsigned int invalid;
};

static int visit(uint32_t id, int result, const struct record_metadata *metadata, void *context)
{
	struct scan_results *results = context;

	if (result == 0) {
		zassert_equal(id, 1);
		zassert_not_null(metadata);
		results->valid++;
	} else {
		zassert_equal(result, -EBADMSG);
		zassert_is_null(metadata);
		results->invalid++;
	}
	return 0;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	audio_reads = 0;
	audio_stops = 0;
	cancel_after = 0;
	fail_audio_read = false;
	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	lose_finish_response = false;
	corrupt_finish_response = false;
	corrupt_resume_response = false;
	mock_appends = 0;
	disconnect_after = 0;
	stop_on_append = false;
	stop_delivery_session = NULL;
	test_utc_valid = false;
	utc_status_error = 0;
	/* Only the dedicated in-memory test disk is formatted. */
	zassert_ok(fs_mkfs(FS_FATFS, (uintptr_t)"SD:", NULL, 0));
	zassert_ok(fs_mount(&mount_point));
}

static int periodic_record_visit(uint32_t id, int result, const struct record_metadata *metadata,
				 void *context)
{
	struct record_metadata *actual = context;

	zassert_ok(result);
	zassert_equal(metadata->id, id);
	*actual = *metadata;
	return 0;
}

ZTEST(record_store, test_periodic_capture_requires_utc_and_stores_timestamp)
{
	struct record_metadata actual = {0};

	zassert_equal(periodic_acquisition_once(RECORD_STORE_VERIFICATION, &actual), -EAGAIN);
	utc_status_error = -EIO;
	zassert_equal(periodic_acquisition_once(RECORD_STORE_VERIFICATION, &actual), -EAGAIN);
	zassert_equal(audio_reads, 0);
	utc_status_error = 0;
	test_utc_valid = true;
	zassert_ok(periodic_acquisition_once(RECORD_STORE_VERIFICATION, &actual));
	zassert_ok(record_store_scan(RECORD_STORE_VERIFICATION, periodic_record_visit, &actual));
	zassert_equal(actual.utc_ms, 1700000000000ULL);
	zassert_equal(actual.audio_bytes, 96000U);
	zassert_ok(record_store_verification_remove(actual.id));
}

ZTEST(record_store, test_persistent_identity_is_reused_and_distinguishes_records)
{
	const uint8_t audio[] = {1, 2, 3, 4};
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .audio_bytes = sizeof(audio),
	};
	struct record_metadata actual;
	struct record_delivery first;
	struct record_delivery second;
	struct record_writer writer;

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
	zassert_true(actual.has_stable_id);
	zassert_mem_equal(actual.stable_id, writer.metadata.stable_id, RECORD_STORE_ID_SIZE);
	zassert_ok(record_delivery_prepare(&first, RECORD_STORE_PRODUCT, metadata.id));
	zassert_ok(record_delivery_prepare(&second, RECORD_STORE_PRODUCT, metadata.id));
	zassert_true(first.identity_persistent);
	zassert_mem_equal(first.transfer_id, actual.stable_id, RECORD_STORE_ID_SIZE);
	zassert_mem_equal(first.transfer_id, second.transfer_id, RECORD_STORE_ID_SIZE);

	metadata.id = 43;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&second, RECORD_STORE_PRODUCT, metadata.id));
	zassert_not_equal(memcmp(first.transfer_id, second.transfer_id, RECORD_STORE_ID_SIZE), 0);
}

ZTEST(record_store, test_sensor_power_on_retries_and_encodes_payload)
{
	zassert_equal(sensor_power_on_get(), SENSOR_POWER_ON_NOT_QUEUED);
	zassert_ok(sensor_power_on_queue());
	zassert_equal(sensor_power_on_get(), SENSOR_POWER_ON_PENDING);
	zassert_equal(sensor_power_on_queue(), -EALREADY);
	mock_online = false;
	zassert_equal(sensor_power_on_poll(), -EIO);
	zassert_equal(sensor_power_on_get(), SENSOR_POWER_ON_PENDING);
	mock_online = true;
	lose_finish_response = true;
	zassert_equal(sensor_power_on_poll(), -EIO);
	zassert_true(mock_backend.complete);
	zassert_equal(sensor_power_on_get(), SENSOR_POWER_ON_PENDING);
	zassert_ok(sensor_power_on_poll());
	zassert_equal(sensor_power_on_get(), SENSOR_POWER_ON_ACKNOWLEDGED);
	zassert_equal(mock_backend.last_length, POWER_ON_PAYLOAD_HEADER_SIZE + strlen("sensor-test"));
	zassert_equal(mock_backend.last_block[0], 1U);
	zassert_equal(mock_backend.last_block[1], INIT_COMPONENT_SENSOR);
	zassert_equal(mock_backend.last_block[2], strlen("sensor-test"));
	zassert_equal(sys_get_le32(mock_backend.last_block + 3), 0x12345678);
	zassert_mem_equal(mock_backend.last_block + POWER_ON_PAYLOAD_HEADER_SIZE,
			  "sensor-test", strlen("sensor-test"));
}

ZTEST(record_store, test_version_one_records_remain_readable)
{
	uint8_t contents[RECORD_STORE_V1_HEADER_SIZE + 4U + RECORD_STORE_FOOTER_SIZE] = {0};
	struct record_metadata metadata;
	struct record_delivery session;
	struct record_reader reader;
	struct fs_file_t file;
	uint32_t crc;

	sys_put_le32(0x52534145U, contents);
	sys_put_le32(1U, contents + 4);
	sys_put_le32(42U, contents + 8);
	sys_put_le32(48000U, contents + 12);
	sys_put_le32(4U, contents + 40);
	contents[RECORD_STORE_V1_HEADER_SIZE] = 0x12;
	crc = crc32_ieee(contents, RECORD_STORE_V1_HEADER_SIZE + 4U);
	sys_put_le32(0x54494d43U, contents + RECORD_STORE_V1_HEADER_SIZE + 4U);
	sys_put_le32(4U, contents + RECORD_STORE_V1_HEADER_SIZE + 8U);
	sys_put_le32(crc, contents + RECORD_STORE_V1_HEADER_SIZE + 12U);
	zassert_ok(fs_mkdir("/SD:/EASNFW"));
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/0000002A.REC", FS_O_CREATE | FS_O_WRITE));
	zassert_equal(fs_write(&file, contents, sizeof(contents)), sizeof(contents));
	zassert_ok(fs_close(&file));

	zassert_ok(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 42, &metadata));
	zassert_false(metadata.has_stable_id);
	zassert_equal(reader.length, sizeof(contents));
	zassert_ok(record_store_reader_close(&reader));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_PRODUCT, 42));
	zassert_false(session.identity_persistent);
	zassert_equal(session.length, sizeof(contents));
	zassert_equal(record_delivery_process_pending(), -ENODATA);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 42, &metadata));
}

ZTEST(record_store, test_pending_product_records_retry_and_remove_after_acknowledgment)
{
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_metadata actual;
	struct record_writer writer;
	uint8_t audio[] = {1, 2, 3, 4};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	mock_online = false;
	zassert_equal(record_delivery_process_pending(), -EIO);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
	mock_online = true;
	zassert_ok(record_delivery_process_pending());
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual), -ENOENT);
	zassert_equal(record_delivery_process_pending(), -ENODATA);
}

ZTEST(record_store, test_acquisition_streams_exact_pcm_and_retains_failed_record)
{
	struct record_metadata metadata = {.id = 42};
	struct record_metadata actual;
	struct record_reader reader;
	uint8_t block[512];
	uint32_t position = 0;
	size_t count;

	fail_audio_read = true;
	zassert_equal(acquisition_capture(RECORD_STORE_PRODUCT, 123456, 1, &metadata), -EIO);
	zassert_equal(metadata.id, 42);
	zassert_equal(audio_stops, 1);
	fail_audio_read = false;
	zassert_ok(acquisition_capture(RECORD_STORE_PRODUCT, 123456, 1, &metadata));
	zassert_equal(metadata.audio_bytes, 96000);
	zassert_equal(metadata.environment.pressure_pa, 101325);
	zassert_equal(audio_reads, 32);
	zassert_equal(audio_stops, 2);
	zassert_ok(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, metadata.id, &actual));
	do {
		zassert_ok(record_store_read(&reader, block, sizeof(block), &count));
		for (size_t i = 0; i < count; i += 2) {
			uint32_t absolute = position + (uint32_t)i;

			if (absolute >= RECORD_STORE_HEADER_SIZE &&
			    absolute < RECORD_STORE_HEADER_SIZE + metadata.audio_bytes) {
				uint32_t sample = (absolute - RECORD_STORE_HEADER_SIZE) / 2U;

				zassert_equal(sys_get_le16(block + i), sample % 30000);
			}
		}
		position += (uint32_t)count;
	} while (count != 0);
	zassert_equal(position, RECORD_STORE_HEADER_SIZE + metadata.audio_bytes +
				RECORD_STORE_FOOTER_SIZE);
	zassert_ok(record_store_reader_close(&reader));
}

ZTEST(record_store, test_simulated_delivery_retries_without_removing_record)
{
	struct record_metadata metadata = {
		.id = 1, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 600,
	};
	struct record_metadata actual;
	struct record_delivery session;
	struct record_writer writer;
	uint8_t audio[600];

	memset(audio, 42, sizeof(audio));
	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	mock_appends = 0;
	disconnect_after = 1;
	lose_finish_response = false;
	corrupt_finish_response = false;
	corrupt_resume_response = false;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_PRODUCT, metadata.id));
	zassert_equal(session.length, RECORD_STORE_HEADER_SIZE + sizeof(audio) +
				      RECORD_STORE_FOOTER_SIZE);
	zassert_equal(record_delivery_send(&session), -EIO);
	zassert_true(mock_backend.active);
	zassert_false(mock_backend.complete);
	zassert_equal(mock_backend.received, MOCK_DELIVERY_BLOCK_MAX);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));

	mock_online = true;
	disconnect_after = 0;
	lose_finish_response = true;
	zassert_equal(record_delivery_send(&session), -EIO);
	zassert_true(mock_backend.complete);
	zassert_ok(record_delivery_send(&session));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));

	memset(&mock_backend, 0, sizeof(mock_backend));
	zassert_ok(record_delivery_send(&session));
	zassert_true(mock_backend.complete);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));

	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	mock_appends = 0;
	disconnect_after = 1;
	zassert_equal(record_delivery_send(&session), -EIO);
	zassert_ok(record_delivery_cancel(&session));
	zassert_ok(record_delivery_cancel(&session));
	zassert_false(mock_backend.active);
}

ZTEST(record_store, test_delivery_rejects_invalid_backend_acknowledgment)
{
	struct record_metadata metadata = {
		.id = 1, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_delivery session;
	struct record_writer writer;
	uint8_t audio[] = {1, 2, 3, 4};

	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	disconnect_after = 0;
	lose_finish_response = false;
	corrupt_resume_response = true;
	corrupt_finish_response = false;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_PRODUCT, metadata.id));
	zassert_equal(record_delivery_send(&session), -EBADMSG);
	corrupt_resume_response = false;
	corrupt_finish_response = true;
	zassert_equal(record_delivery_send(&session), -EBADMSG);
	zassert_true(mock_backend.complete);
	corrupt_finish_response = false;
	zassert_ok(record_delivery_send(&session));
}

ZTEST(record_store, test_delivery_rejects_replaced_record)
{
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_delivery session;
	struct record_writer writer;
	uint8_t audio[] = {1, 2, 3, 4};

	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_VERIFICATION, metadata.id));
	session.transfer_id[0] ^= 1U;
	zassert_equal(record_delivery_send(&session), -EBADMSG);
	zassert_false(mock_backend.active);
	session.transfer_id[0] ^= 1U;
	zassert_ok(record_store_verification_remove(metadata.id));
	audio[0]++;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_equal(record_delivery_send(&session), -EBADMSG);
	zassert_false(mock_backend.active);
	zassert_ok(record_store_verification_remove(metadata.id));
}

ZTEST(record_store, test_remove_only_after_acknowledgment_and_identity_check)
{
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_metadata actual;
	struct record_delivery session;
	struct record_writer writer;
	uint8_t audio[] = {1, 2, 3, 4};
	uint8_t wrong_id[RECORD_STORE_ID_SIZE];

	zassert_ok(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_VERIFICATION, metadata.id));
	memcpy(wrong_id, session.transfer_id, sizeof(wrong_id));
	wrong_id[0] ^= 1U;
	zassert_equal(record_store_remove_delivered(RECORD_STORE_VERIFICATION, metadata.id,
						   wrong_id), -EBADMSG);
	lose_finish_response = true;
	zassert_equal(record_delivery_send_and_remove(&session), -EIO);
	zassert_ok(record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual));
	zassert_ok(record_delivery_send_and_remove(&session));
	zassert_equal(record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual),
		      -ENOENT);
}

static void after(void *fixture)
{
	ARG_UNUSED(fixture);
	zassert_ok(fs_unmount(&mount_point));
}

ZTEST(record_store, test_write_validate_scan_and_preserve_existing_files)
{
	struct record_metadata metadata = {
		.id = 1,
		.sample_rate_hz = 48000,
		.utc_ms = 123456,
		.environment = {
			.temperature_milli_c = -1234,
			.pressure_pa = 101325,
			.humidity_milli_pct = 45200,
			.gas_resistance_ohms = 73000,
		},
		.audio_bytes = 8,
	};
	struct record_metadata actual;
	struct record_writer writer;
	struct record_writer other;
	struct record_reader reader;
	struct record_reader other_reader;
	struct fs_file_t unrelated;
	struct scan_results results = {0};
	const uint8_t audio[] = {0, 1, 2, 3, 4, 5, 6, 7};
	uint8_t contents[sizeof(audio)];
	uint8_t stream[RECORD_STORE_HEADER_SIZE + sizeof(audio) + RECORD_STORE_FOOTER_SIZE];
	size_t offset = 0;
	size_t count;

	zassert_ok(record_store_scan(RECORD_STORE_PRODUCT, visit, &results));
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_equal(record_store_begin(&other, RECORD_STORE_PRODUCT, &metadata), -EBUSY);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual), -EBUSY);
	zassert_ok(record_store_append(&writer, audio, 4));
	zassert_equal(record_store_finish(&writer), -ENODATA);
	zassert_equal(record_store_append(&writer, audio, 6), -EFBIG);
	zassert_ok(record_store_append(&writer, audio + 4, 4));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual));
	zassert_equal(actual.id, metadata.id);
	zassert_equal(actual.utc_ms, metadata.utc_ms);
	zassert_equal(actual.sample_rate_hz, metadata.sample_rate_hz);
	zassert_equal(actual.audio_bytes, metadata.audio_bytes);
	zassert_equal(actual.environment.temperature_milli_c, -1234);
	zassert_equal(actual.environment.pressure_pa, 101325);
	zassert_equal(actual.environment.humidity_milli_pct, 45200);
	zassert_equal(actual.environment.gas_resistance_ohms, 73000);
	zassert_ok(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 1, &actual));
	zassert_equal(record_store_reader_open(&other_reader, RECORD_STORE_PRODUCT, 1, &actual),
		      -EBUSY);
	while (offset < sizeof(stream)) {
		zassert_ok(record_store_read(&reader, stream + offset,
					     MIN(7U, sizeof(stream) - offset), &count));
		zassert_true(count > 0);
		offset += count;
	}
	zassert_equal(offset, sizeof(stream));
	zassert_mem_equal(stream + RECORD_STORE_HEADER_SIZE, audio, sizeof(audio));
	zassert_ok(record_store_read(&reader, contents, sizeof(contents), &count));
	zassert_equal(count, 0);
	zassert_ok(record_store_reader_close(&reader));
	zassert_equal(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata), -EEXIST);

	metadata.id = 2;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, 4));
	zassert_ok(record_store_abort(&writer));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 2, &actual), -EBADMSG);
	zassert_equal(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata), -EEXIST);

	fs_file_t_init(&unrelated);
	zassert_ok(fs_open(&unrelated, "/SD:/EASNFW/OTHER.TXT", FS_O_CREATE | FS_O_WRITE));
	zassert_equal(fs_write(&unrelated, audio, sizeof(audio)), sizeof(audio));
	zassert_ok(fs_close(&unrelated));
	zassert_ok(record_store_scan(RECORD_STORE_PRODUCT, visit, &results));
	zassert_equal(results.valid, 1);
	zassert_equal(results.invalid, 1);
	fs_file_t_init(&unrelated);
	zassert_ok(fs_open(&unrelated, "/SD:/EASNFW/OTHER.TXT", FS_O_READ));
	zassert_equal(fs_read(&unrelated, contents, sizeof(contents)), sizeof(contents));
	zassert_mem_equal(contents, audio, sizeof(audio));
	zassert_ok(fs_close(&unrelated));

	fs_file_t_init(&unrelated);
	zassert_ok(fs_open(&unrelated, "/SD:/EASNFW/00000001.REC", FS_O_WRITE));
	zassert_ok(fs_seek(&unrelated, RECORD_STORE_HEADER_SIZE, FS_SEEK_SET));
	zassert_equal(fs_write(&unrelated, audio + 1, 1), 1);
	zassert_ok(fs_close(&unrelated));
	actual.id = 42;
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual), -EBADMSG);
	zassert_equal(actual.id, 42);
	zassert_equal(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 1, &actual),
		      -EBADMSG);

	metadata.id = 3;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	write_quota = 2;
	zassert_equal(record_store_append(&writer, audio, sizeof(audio)), -ENOSPC);
	write_quota = -1;
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 3, &actual), -EBADMSG);
	zassert_equal(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata), -EEXIST);
}

ZTEST(record_store, test_full_track_is_streamed_in_blocks)
{
	struct record_metadata metadata = {
		.id = 0x100,
		.sample_rate_hz = 48000,
		.utc_ms = 123456,
		.audio_bytes = 48000U * 60U * 2U,
	};
	struct record_metadata actual;
	struct record_delivery session;
	struct record_writer writer;
	uint8_t block[3072];

	memset(block, 0x5a, sizeof(block));
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	for (uint32_t written = 0; written < metadata.audio_bytes; written += sizeof(block)) {
		zassert_ok(record_store_append(&writer, block, sizeof(block)));
	}
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
	zassert_equal(actual.audio_bytes, metadata.audio_bytes);
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_PRODUCT, metadata.id));
	zassert_ok(record_delivery_send(&session));
	zassert_true(mock_backend.complete);
	zassert_equal(mock_backend.received, session.length);
	zassert_true(mock_appends > 20000U);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
}

ZTEST(record_store, test_verification_namespace_and_owned_cleanup)
{
	struct record_metadata metadata = {
		.id = 7,
		.sample_rate_hz = 48000,
		.audio_bytes = 2,
	};
	struct record_metadata actual;
	struct record_writer writer;
	struct fs_file_t file;
	struct fs_dirent entry;
	const uint8_t sample[] = {1, 2};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, sample, sizeof(sample)));
	zassert_ok(record_store_finish(&writer));
	zassert_equal(record_store_verification_remove(metadata.id), -EPERM);
	zassert_ok(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata));
	zassert_equal(record_store_verification_remove(metadata.id), -EBUSY);
	zassert_ok(record_store_append(&writer, sample, sizeof(sample)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_store_validate(RECORD_STORE_VERIFICATION, 7, &actual));
	zassert_ok(record_store_verification_remove(7));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 7, &actual));
	zassert_equal(record_store_verification_remove(7), -EPERM);

	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNTST/00000008.REC", FS_O_CREATE | FS_O_WRITE));
	zassert_equal(fs_write(&file, sample, sizeof(sample)), sizeof(sample));
	zassert_ok(fs_close(&file));
	metadata.id = 8;
	zassert_equal(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata), -EEXIST);
	zassert_equal(record_store_verification_remove(8), -EPERM);
	zassert_ok(fs_stat("/SD:/EASNTST/00000008.REC", &entry));
	zassert_equal(entry.size, sizeof(sample));
}

ZTEST(record_store, test_z_close_failure_prevents_further_operations)
{
	struct record_metadata metadata = {
		.id = 5,
		.sample_rate_hz = 48000,
		.audio_bytes = 2,
	};
	struct record_writer writer;
	struct record_reader reader;
	struct scan_results results = {0};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	fail_close = true;
	zassert_equal(record_store_abort(&writer), -EIO);
	zassert_equal(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata), -EIO);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 5, &metadata), -EIO);
	zassert_equal(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 5, &metadata), -EIO);
	zassert_equal(record_store_scan(RECORD_STORE_PRODUCT, visit, &results), -EIO);
}

static int count_invalid(uint32_t id, int result, const struct record_metadata *metadata,
			 void *context)
{
	unsigned int *invalid = context;

	ARG_UNUSED(id);
	ARG_UNUSED(metadata);
	if (result == -EBADMSG) {
		(*invalid)++;
	}
	return 0;
}

ZTEST(record_store, test_y_stop_during_acquisition_retains_incomplete_record)
{
	struct record_metadata pending = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 600,
	};
	struct record_metadata metadata = {.id = 777};
	struct record_metadata validated;
	struct record_delivery session;
	struct record_writer writer;
	uint8_t audio[600] = {0};
	unsigned int invalid = 0;

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &pending));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_delivery_prepare(&session, RECORD_STORE_PRODUCT, pending.id));
	stop_delivery_session = &session;
	cancel_after = 3;
	zassert_equal(acquisition_capture(RECORD_STORE_PRODUCT, 123456, 1, &metadata), -ECANCELED);
	zassert_equal(stopped_delivery_result, -ECANCELED);
	zassert_true(mock_backend.cancelled);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, pending.id, &validated));
	zassert_equal(audio_stops, 1);
	zassert_equal(metadata.id, 777);
	zassert_ok(record_store_scan(RECORD_STORE_PRODUCT, count_invalid, &invalid));
	zassert_equal(invalid, 1);
	zassert_equal(acquisition_capture(RECORD_STORE_PRODUCT, 123456, 1, &metadata), -ECANCELED);
}

ZTEST_SUITE(record_store, NULL, NULL, before, after, NULL);
