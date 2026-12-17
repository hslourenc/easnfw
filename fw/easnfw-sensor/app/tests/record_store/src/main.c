/**
 * @file main.c
 * @brief Test persistent sensor record storage and recovery.
 */
#include "acquisition.h"
#include "record_delivery.h"
#include "record_store.h"
#include "mock_delivery.h"
#include "mock_payload.h"
#include "mock_update_service.h"
#include "ifl/ifl.h"
#include "ifl/update_quiesce_protocol.h"
#include "initialization/power_on_payload.h"
#include "periodic_acquisition.h"
#include "error_handling/error_handling.h"
#include "sensor_power_on.h"
#include "update_quiesce.h"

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
static bool fail_unlink;
static int read_error;
static bool replace_after_scan;
static uint8_t replacement_record[RECORD_STORE_HEADER_SIZE + 4U + RECORD_STORE_FOOTER_SIZE];
static unsigned int audio_reads;
static unsigned int audio_stops;
static unsigned int cancel_after;
static unsigned int pause_after;
static bool pause_for_update;
static const uint8_t update_session[FW_RECEIVER_ID_SIZE] = {1};
static bool fail_audio_read;
static struct mock_delivery mock_backend;
static bool mock_online;
static bool backend_unavailable;
static bool lose_finish_response;
static bool corrupt_finish_response;
static bool corrupt_resume_response;
static unsigned int mock_appends;
static unsigned int disconnect_after;
static const struct record_delivery *stop_delivery_session;
static int stopped_delivery_result;
static bool test_utc_valid;
static int utc_status_error;

int __real_backend_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
					bool *complete);
int unavailable_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
					bool *complete);

/** @brief Provide the test wrapper for backend delivery client request. */
int __wrap_backend_delivery_client_request(const uint8_t *request, size_t length, uint32_t *offset,
					bool *complete)
{
	return backend_unavailable ?
		unavailable_delivery_client_request(request, length, offset, complete) :
		__real_backend_delivery_client_request(request, length, offset, complete);
}

/** @brief Provide the ifl cloud status get test fixture. */
int ifl_cloud_status_get(struct cloud_connectivity_status *status, struct ifl_tx_result *result)
{
	ARG_UNUSED(result);
	*status = (struct cloud_connectivity_status) {
		.utc_valid = test_utc_valid,
		.utc_ms = test_utc_valid ? 1700000000000LL : 0,
		.utc_source = test_utc_valid ? IFL_UTC_SOURCE_NTP : IFL_UTC_SOURCE_UNKNOWN,
	};
	return utc_status_error;
}

/** @brief Provide the error handling report test fixture. */
int error_handling_report(enum easnfw_error error)
{
	zassert_equal(error, ERR_ACQUISITION_BUSY);
	return 0;
}

/** @brief Provide the init get fw info test fixture. */
int init_get_fw_info(struct init_fw_info *info)
{
	*info = (struct init_fw_info) {.version = "sensor-test", .reset_cause = 0x12345678};
	return 0;
}

/** @brief Provide the ifl transmit sync test fixture. */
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

/** @brief Provide the sensors environment read test fixture. */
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

/** @brief Provide the sensors audio start test fixture. */
int sensors_audio_start(void)
{
	audio_reads = 0;
	return 0;
}

/** @brief Provide the sensors audio read test fixture. */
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
	if (pause_after != 0 && audio_reads == pause_after) {
		if (pause_for_update) {
			struct update_quiesce_status status;

			zassert_ok(update_quiesce_acquire(update_session,
							  UPDATE_QUIESCE_MAX_LEASE_MS));
			zassert_ok(update_quiesce_get(update_session, &status));
			zassert_false(status.quiescent);
			zassert_equal(update_quiesce_scan(update_session), -EAGAIN);
		} else {
			acquisition_pause();
		}
		zassert_false(acquisition_is_quiescent());
	}
	if (cancel_after != 0 && audio_reads == cancel_after) {
		if (stop_delivery_session != NULL) {
			stopped_delivery_result = record_delivery_send_and_remove(stop_delivery_session);
		}
		acquisition_stop();
	}
	return 0;
}

/** @brief Provide the sensors audio stop test fixture. */
int sensors_audio_stop(void)
{
	audio_stops++;
	return 0;
}

ssize_t __real_fs_write(struct fs_file_t *file, const void *data, size_t length);
ssize_t __real_fs_read(struct fs_file_t *file, void *data, size_t length);
int __real_fs_close(struct fs_file_t *file);
int __real_fs_unlink(const char *path);
int __real_fs_closedir(struct fs_dir_t *directory);

/** @brief Provide the test wrapper for fs closedir. */
int __wrap_fs_closedir(struct fs_dir_t *directory)
{
	int result = __real_fs_closedir(directory);

	if (result == 0 && replace_after_scan) {
		struct fs_file_t file;

		replace_after_scan = false;
		fs_file_t_init(&file);
		zassert_ok(fs_open(&file, "/SD:/EASNFW/00000002.REC", FS_O_WRITE));
		zassert_equal(fs_write(&file, replacement_record, sizeof(replacement_record)),
			      sizeof(replacement_record));
		zassert_ok(fs_close(&file));
	}
	return result;
}

/** @brief Provide the test wrapper for fs unlink. */
int __wrap_fs_unlink(const char *path)
{
	return fail_unlink ? -EIO : __real_fs_unlink(path);
}

/** @brief Provide the test wrapper for fs read. */
ssize_t __wrap_fs_read(struct fs_file_t *file, void *data, size_t length)
{
	return read_error != 0 ? read_error : __real_fs_read(file, data, length);
}

/** @brief Provide the test wrapper for fs close. */
int __wrap_fs_close(struct fs_file_t *file)
{
	int result = __real_fs_close(file);

	if (result == 0 && fail_close) {
		fail_close = false;
		return -EIO;
	}
	return result;
}

/** @brief Provide the test wrapper for fs write. */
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

/** Results collected while exercising record-store scan behavior. */
struct scan_results {
	unsigned int valid;
	unsigned int invalid;
};

/** @brief Visit a stored-record entry during the test. */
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

/** @brief Prepare the record-store test state. */
static void before(void *fixture)
{
	ARG_UNUSED(fixture);
	acquisition_resume();
	pause_after = 0;
	pause_for_update = false;
	audio_reads = 0;
	audio_stops = 0;
	cancel_after = 0;
	fail_audio_read = false;
	fail_unlink = false;
	read_error = 0;
	replace_after_scan = false;
	memset(&mock_backend, 0, sizeof(mock_backend));
	mock_online = true;
	backend_unavailable = false;
	lose_finish_response = false;
	corrupt_finish_response = false;
	corrupt_resume_response = false;
	mock_appends = 0;
	disconnect_after = 0;
	stop_delivery_session = NULL;
	test_utc_valid = false;
	utc_status_error = 0;
	/* Only the dedicated in-memory test disk is formatted. */
	zassert_ok(fs_mkfs(FS_FATFS, (uintptr_t)"SD:", NULL, 0));
	zassert_ok(fs_mount(&mount_point));
}

/** @brief Provide the periodic record visit test fixture. */
static int periodic_record_visit(uint32_t id, int result, const struct record_metadata *metadata,
				 void *context)
{
	struct record_metadata *actual = context;

	zassert_ok(result);
	zassert_equal(metadata->id, id);
	*actual = *metadata;
	return 0;
}

ZTEST(record_store, test_verification_workloads_isolate_storage_and_audio)
{
	struct record_metadata metadata;
	struct record_metadata actual;
	bool present;
	int cleanup_err;

	zassert_ok(acquisition_verification_run(ACQUISITION_VERIFICATION_DISCARD, 1, &metadata,
						&cleanup_err));
	zassert_ok(cleanup_err);
	zassert_true(audio_reads > 0);
	zassert_ok(record_store_has_files(RECORD_STORE_VERIFICATION, &present));
	zassert_false(present);
	audio_reads = 0;
	zassert_ok(acquisition_verification_run(ACQUISITION_VERIFICATION_STORE, 1, &metadata,
						&cleanup_err));
	zassert_equal(audio_reads, 0);
	zassert_ok(record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual));
	zassert_equal(actual.audio_bytes, CONFIG_EASNFW_AUDIO_SAMPLE_RATE_HZ * 2U);
	zassert_ok(record_store_verification_remove(metadata.id));
	zassert_ok(acquisition_verification_run(ACQUISITION_VERIFICATION_CAPTURE, 1, &metadata,
						&cleanup_err));
	zassert_true(audio_reads > 0);
	zassert_ok(record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &actual));
	zassert_ok(record_store_verification_remove(metadata.id));
}

ZTEST(record_store, test_verification_capture_cleans_partial_record)
{
	struct record_metadata metadata;
	bool present;
	int cleanup_err;

	fail_audio_read = true;
	zassert_equal(acquisition_verification_run(ACQUISITION_VERIFICATION_CAPTURE, 1,
						   &metadata, &cleanup_err), -EIO);
	zassert_ok(cleanup_err);
	zassert_ok(record_store_has_files(RECORD_STORE_VERIFICATION, &present));
	zassert_false(present);
	fail_audio_read = false;
	write_quota = 0;
	zassert_equal(acquisition_verification_run(ACQUISITION_VERIFICATION_STORE, 1,
						   &metadata, &cleanup_err), -ENOSPC);
	write_quota = -1;
	zassert_ok(cleanup_err);
	zassert_ok(record_store_has_files(RECORD_STORE_VERIFICATION, &present));
	zassert_false(present);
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
	zassert_equal(actual.utc_source, IFL_UTC_SOURCE_NTP);
	zassert_equal(actual.algorithm_version, 1U);
	zassert_not_equal(memcmp(actual.config_fingerprint,
				 ((uint8_t[RECORD_CONFIG_FINGERPRINT_SIZE]){0}),
				 RECORD_CONFIG_FINGERPRINT_SIZE), 0);
	zassert_equal(actual.audio_bytes, 96000U);
	zassert_ok(record_store_verification_remove(actual.id));
}

ZTEST(record_store, test_validation_defers_all_records_during_capture)
{
	struct record_metadata metadata = {
		.id = 1, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_metadata actual;
	struct record_writer writer;
	const uint8_t audio[] = {1, 2, 3, 4};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	metadata.id = 2;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	read_error = -ECANCELED;
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual), -EBUSY);
	zassert_equal(record_store_cleanup_invalid(), -EBUSY);
	read_error = 0;
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual));
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 2, &actual));
	zassert_ok(record_store_cleanup_invalid());
}

ZTEST(record_store, test_cleanup_retains_valid_and_unsupported_records)
{
	struct record_metadata metadata = {
		.id = 1, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_metadata actual;
	struct record_writer writer;
	struct fs_file_t file;
	struct fs_dirent entry;
	const uint8_t audio[] = {1, 2, 3, 4};
	uint8_t unsupported_version[4];

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	metadata.id = 2;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_abort(&writer));
	metadata.id = 3;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	sys_put_le32(99U, unsupported_version);
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/00000003.REC", FS_O_WRITE));
	zassert_ok(fs_seek(&file, 4, FS_SEEK_SET));
	zassert_equal(fs_write(&file, unsupported_version, sizeof(unsupported_version)),
		      sizeof(unsupported_version));
	zassert_ok(fs_close(&file));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 3, &actual), -ENOTSUP);
	metadata.id = 5;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/00000005.REC", FS_O_WRITE));
	zassert_ok(fs_seek(&file, RECORD_STORE_HEADER_SIZE, FS_SEEK_SET));
	zassert_equal(fs_write(&file, audio + 1, 1), 1);
	zassert_ok(fs_close(&file));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 5, &actual), -EBADMSG);
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/00000006.REC", FS_O_CREATE | FS_O_WRITE));
	zassert_equal(fs_write(&file, audio, sizeof(audio)), sizeof(audio));
	zassert_equal(fs_write(&file, unsupported_version, sizeof(unsupported_version)),
		      sizeof(unsupported_version));
	zassert_ok(fs_close(&file));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 6, &actual), -ENOTSUP);

	metadata.id = 4;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_equal(record_store_cleanup_invalid(), -EBUSY);
	zassert_ok(record_store_abort(&writer));
	read_error = -ECANCELED;
	zassert_equal(record_store_cleanup_invalid(), -ECANCELED);
	zassert_ok(fs_stat("/SD:/EASNFW/00000002.REC", &entry));
	read_error = -EBADMSG;
	zassert_equal(record_store_cleanup_invalid(), -EIO);
	zassert_ok(fs_stat("/SD:/EASNFW/00000002.REC", &entry));
	read_error = 0;
	fail_unlink = true;
	zassert_equal(record_store_cleanup_invalid(), -EIO);
	zassert_ok(fs_stat("/SD:/EASNFW/00000002.REC", &entry));
	fail_unlink = false;
	zassert_ok(record_store_cleanup_invalid());
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 1, &actual));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 2, &actual), -ENOENT);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 3, &actual), -ENOTSUP);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 4, &actual), -ENOENT);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 5, &actual), -ENOENT);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 6, &actual), -ENOTSUP);
}

ZTEST(record_store, test_cleanup_revalidates_replaced_record)
{
	struct record_metadata metadata = {
		.id = 2, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_writer writer;
	struct fs_file_t file;
	const uint8_t audio[] = {1, 2, 3, 4};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/00000002.REC", FS_O_READ));
	zassert_equal(fs_read(&file, replacement_record, sizeof(replacement_record)),
		      sizeof(replacement_record));
	zassert_ok(fs_close(&file));
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/00000002.REC", FS_O_WRITE));
	zassert_ok(fs_seek(&file, RECORD_STORE_HEADER_SIZE, FS_SEEK_SET));
	zassert_equal(fs_write(&file, audio + 1, 1), 1);
	zassert_ok(fs_close(&file));
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 2, &metadata), -EBADMSG);
	replace_after_scan = true;
	zassert_ok(record_store_cleanup_invalid());
	zassert_false(replace_after_scan);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, 2, &metadata));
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

ZTEST(record_store, test_version_two_records_remain_readable)
{
	uint8_t contents[RECORD_STORE_V2_HEADER_SIZE + 4U + RECORD_STORE_FOOTER_SIZE] = {0};
	struct record_metadata metadata;
	struct record_reader reader;
	struct fs_file_t file;
	uint32_t crc;

	sys_put_le32(0x52534145U, contents);
	sys_put_le32(2U, contents + 4);
	sys_put_le32(42U, contents + 8);
	sys_put_le32(48000U, contents + 12);
	sys_put_le32(4U, contents + 40);
	contents[RECORD_STORE_V1_HEADER_SIZE] = 0x5a;
	crc = crc32_ieee(contents, RECORD_STORE_V2_HEADER_SIZE + 4U);
	sys_put_le32(0x54494d43U, contents + RECORD_STORE_V2_HEADER_SIZE + 4U);
	sys_put_le32(4U, contents + RECORD_STORE_V2_HEADER_SIZE + 8U);
	sys_put_le32(crc, contents + RECORD_STORE_V2_HEADER_SIZE + 12U);
	zassert_ok(fs_mkdir("/SD:/EASNFW"));
	fs_file_t_init(&file);
	zassert_ok(fs_open(&file, "/SD:/EASNFW/0000002A.REC", FS_O_CREATE | FS_O_WRITE));
	zassert_equal(fs_write(&file, contents, sizeof(contents)), sizeof(contents));
	zassert_ok(fs_close(&file));
	zassert_ok(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 42, &metadata));
	zassert_equal(reader.length, sizeof(contents));
	zassert_true(metadata.has_stable_id);
	zassert_equal(metadata.stable_id[0], 0x5a);
	zassert_equal(metadata.format_version, 2U);
	zassert_equal(metadata.utc_source, IFL_UTC_SOURCE_UNKNOWN);
	zassert_ok(record_store_reader_close(&reader));
	zassert_ok(record_store_cleanup_invalid());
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
	bool present;

	zassert_ok(record_store_has_files(RECORD_STORE_PRODUCT, &present));
	zassert_false(present);
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_has_files(RECORD_STORE_PRODUCT, &present));
	zassert_true(present);
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	mock_online = false;
	zassert_equal(record_delivery_process_pending(), -EIO);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
	mock_online = true;
	zassert_ok(record_delivery_process_pending());
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual), -ENOENT);
	zassert_ok(record_store_has_files(RECORD_STORE_PRODUCT, &present));
	zassert_false(present);
	zassert_equal(record_delivery_process_pending(), -ENODATA);
}

ZTEST(record_store, test_unavailable_backend_retains_records_and_rejects_delivery)
{
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_metadata actual;
	struct record_writer writer;
	struct mock_update_status status = {.active = true};
	uint8_t audio[] = {1, 2, 3, 4};

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	backend_unavailable = true;
	zassert_equal(record_delivery_process_pending(), -ENOTSUP);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, metadata.id, &actual));
	zassert_equal(cloud_backend_payload_send(NULL, NULL, 0), -ENOTSUP);
	zassert_equal(cloud_update_source_status(&status), -ENOTSUP);
	zassert_true(status.active);
}

ZTEST(record_store, test_record_presence_requires_a_mounted_store)
{
	bool present = true;
	struct update_quiesce_status status;
	uint8_t request[1U + FW_RECEIVER_ID_SIZE] = {IFL_UPDATE_QUIESCE_STATUS};
	uint8_t response[IFL_UPDATE_QUIESCE_RESPONSE_SIZE];

	zassert_ok(record_store_has_files(RECORD_STORE_PRODUCT, &present));
	zassert_false(present);
	zassert_ok(fs_unmount(&mount_point));
	present = true;
	zassert_equal(record_store_has_files(RECORD_STORE_PRODUCT, &present), -ENODEV);
	zassert_true(present);
	zassert_equal(record_store_cleanup_invalid(), -ENODEV);
	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MAX_LEASE_MS));
	zassert_ok(update_quiesce_scan(update_session));
	for (int i = 0; i < 500; ++i) {
		zassert_ok(update_quiesce_get(update_session, &status));
		if (status.scan_complete) {
			break;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_true(status.scan_complete);
	zassert_equal(status.scan_error, -ENODEV);
	zassert_false(status.records_present);
	memcpy(request + 1U, update_session, sizeof(update_session));
	zassert_ok(update_quiesce_handle(request, sizeof(request), response));
	zassert_true(ifl_update_quiesce_response_valid(request[0], response, sizeof(response)));
	zassert_true((response[5] & IFL_UPDATE_QUIESCE_SCAN_COMPLETE) != 0);
	zassert_equal((int32_t)sys_get_le32(response + 6U), -ENODEV);
	zassert_ok(update_quiesce_release(update_session));
	zassert_ok(fs_mount(&mount_point));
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

ZTEST(record_store, test_graceful_pause_finishes_capture_and_blocks_new_capture)
{
	struct record_metadata metadata = {0};
	struct record_metadata saved;

	pause_after = 2;
	zassert_ok(acquisition_capture(RECORD_STORE_VERIFICATION, 123456, 1, &metadata));
	zassert_equal(audio_reads, 32);
	zassert_true(acquisition_is_paused());
	zassert_true(acquisition_is_quiescent());
	zassert_ok(record_store_validate(RECORD_STORE_VERIFICATION, metadata.id, &saved));
	zassert_equal(acquisition_capture(RECORD_STORE_VERIFICATION, 123456, 1, &saved),
		      -EAGAIN);
	zassert_ok(record_store_verification_remove(metadata.id));
	pause_after = 0;
	acquisition_resume();
	zassert_false(acquisition_is_quiescent());
	zassert_ok(acquisition_capture(RECORD_STORE_VERIFICATION, 123456, 1, &metadata));
	zassert_ok(record_store_verification_remove(metadata.id));
}

ZTEST(record_store, test_update_pause_owner_and_quiescence)
{
	const uint8_t other[FW_RECEIVER_ID_SIZE] = {2};
	struct update_quiesce_status status;
	struct record_metadata metadata = {0};

	pause_after = 2;
	pause_for_update = true;
	zassert_ok(acquisition_capture(RECORD_STORE_VERIFICATION, 123456, 1, &metadata));
	zassert_ok(update_quiesce_get(update_session, &status));
	zassert_true(status.quiescent);
	zassert_false(status.fatal_stop);
	zassert_equal(acquisition_capture(RECORD_STORE_VERIFICATION, 123456, 1, &metadata),
		      -EAGAIN);
	zassert_equal(update_quiesce_acquire(other, UPDATE_QUIESCE_MIN_LEASE_MS), -EBUSY);
	zassert_equal(update_quiesce_release(other), -ESTALE);
	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MAX_LEASE_MS));
	zassert_ok(update_quiesce_release(update_session));
	zassert_false(acquisition_is_paused());
	zassert_equal(update_quiesce_get(update_session, &status), -ESTALE);
	zassert_ok(record_store_verification_remove(metadata.id));
}

ZTEST(record_store, test_update_pause_expires_without_a_request)
{
	const uint8_t other[FW_RECEIVER_ID_SIZE] = {2};
	const uint8_t empty[FW_RECEIVER_ID_SIZE] = {0};
	struct update_quiesce_status status;

	zassert_equal(update_quiesce_acquire(empty, UPDATE_QUIESCE_MIN_LEASE_MS), -EINVAL);
	zassert_equal(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MIN_LEASE_MS - 1),
		      -EINVAL);
	zassert_equal(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MAX_LEASE_MS + 1),
		      -EINVAL);
	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MIN_LEASE_MS));
	zassert_true(acquisition_is_paused());
	k_sleep(K_MSEC(600));
	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MIN_LEASE_MS));
	k_sleep(K_MSEC(600));
	zassert_true(acquisition_is_paused());
	k_sleep(K_MSEC(500));
	zassert_false(acquisition_is_paused());
	zassert_equal(update_quiesce_get(update_session, &status), -ESTALE);
	zassert_ok(update_quiesce_acquire(other, UPDATE_QUIESCE_MIN_LEASE_MS));
	zassert_equal(update_quiesce_release(update_session), -ESTALE);
	zassert_ok(update_quiesce_release(other));
}

/** @brief Provide the reboot during scan test fixture. */
static int reboot_during_scan(uint32_t id, int result, const struct record_metadata *metadata,
			      void *user_data)
{
	ARG_UNUSED(id);
	ARG_UNUSED(result);
	ARG_UNUSED(metadata);
	ARG_UNUSED(user_data);
	zassert_equal(record_store_reboot_lock(), -EBUSY);
	return 0;
}

ZTEST(record_store, test_update_pause_protocol)
{
	const size_t header = 1U + FW_RECEIVER_ID_SIZE;
	uint8_t request[1U + FW_RECEIVER_ID_SIZE + 4U] = {IFL_UPDATE_QUIESCE_ACQUIRE};
	uint8_t response[IFL_UPDATE_QUIESCE_RESPONSE_SIZE];
	struct record_metadata metadata = {
		.id = 42, .sample_rate_hz = 48000, .utc_ms = 123456, .audio_bytes = 4,
	};
	struct record_writer writer;
	uint8_t audio[] = {1, 2, 3, 4};
	struct update_quiesce_status status;

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_append(&writer, audio, sizeof(audio)));
	zassert_ok(record_store_finish(&writer));
	metadata.id = 43;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_abort(&writer));
	metadata.id = 42;
	zassert_ok(record_store_scan(RECORD_STORE_PRODUCT, reboot_during_scan, NULL));
	{
		struct record_reader reader;
		struct record_metadata actual;

		zassert_ok(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, metadata.id,
						    &actual));
		zassert_equal(record_store_reboot_lock(), -EBUSY);
		zassert_ok(record_store_reader_close(&reader));
	}
	memcpy(request + 1U, update_session, sizeof(update_session));
	sys_put_le32(UPDATE_QUIESCE_MAX_LEASE_MS, request + header);
	zassert_equal(update_quiesce_handle(request, sizeof(request) - 1, response), -EINVAL);
	zassert_ok(update_quiesce_handle(request, sizeof(request), response));
	zassert_true(ifl_update_quiesce_response_valid(request[0], response, sizeof(response)));
	zassert_equal((int32_t)sys_get_le32(response + 1U), 0);
	zassert_equal(response[5], IFL_UPDATE_QUIESCE_QUIESCENT);
	request[0] = IFL_UPDATE_QUIESCE_STATUS;
	request[1] = 2;
	zassert_ok(update_quiesce_handle(request, header, response));
	zassert_equal((int32_t)sys_get_le32(response + 1U), -ESTALE);
	zassert_equal(response[5], 0);
	response[5] = IFL_UPDATE_QUIESCE_QUIESCENT;
	zassert_false(ifl_update_quiesce_response_valid(request[0], response, sizeof(response)));
	request[0] = IFL_UPDATE_QUIESCE_RELEASE;
	request[1] = update_session[0];
	zassert_ok(update_quiesce_handle(request, header, response));
	zassert_ok((int32_t)sys_get_le32(response + 1U));
	zassert_false(acquisition_is_paused());

	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MAX_LEASE_MS));
	request[0] = IFL_UPDATE_QUIESCE_SCAN;
	zassert_ok(update_quiesce_handle(request, header, response));
	zassert_ok((int32_t)sys_get_le32(response + 1U));
	for (int i = 0; i < 500; ++i) {
		zassert_ok(update_quiesce_get(update_session, &status));
		if (status.scan_complete) {
			break;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_true(status.scan_complete);
	zassert_ok(status.scan_error);
	zassert_true(status.records_present);
	{
		struct fs_dirent entry;

		zassert_equal(fs_stat("/SD:/EASNFW/0000002B.REC", &entry), -ENOENT);
	}
	zassert_equal(fw_receiver_reboot_guard(update_session), -EAGAIN);
	zassert_ok(record_delivery_process_pending());
	metadata.id = 44;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_abort(&writer));
	fail_unlink = true;
	zassert_ok(update_quiesce_scan(update_session));
	for (int i = 0; i < 500; ++i) {
		zassert_ok(update_quiesce_get(update_session, &status));
		if (status.scan_complete) {
			break;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_true(status.scan_complete);
	zassert_equal(status.scan_error, -EIO);
	zassert_equal(fw_receiver_reboot_guard(update_session), -EIO);
	fail_unlink = false;
	zassert_ok(update_quiesce_scan(update_session));
	for (int i = 0; i < 500; ++i) {
		zassert_ok(update_quiesce_get(update_session, &status));
		if (status.scan_complete) {
			break;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_true(status.scan_complete);
	zassert_ok(status.scan_error);
	zassert_false(status.records_present);
	zassert_equal(fw_receiver_reboot_guard((const uint8_t[FW_RECEIVER_ID_SIZE]){2}), -ESTALE);
	metadata.id = 43;
	zassert_ok(record_store_begin(&writer, RECORD_STORE_VERIFICATION, &metadata));
	zassert_equal(fw_receiver_reboot_guard(update_session), -EBUSY);
	zassert_ok(record_store_abort(&writer));
	zassert_ok(record_store_verification_remove(metadata.id));
	zassert_ok(fw_receiver_reboot_guard(update_session));
	record_store_reboot_unlock();
	/* The successful guard also holds the pause lease until reboot. */
	extern struct k_mutex quiesce_mutex;
	zassert_ok(k_mutex_unlock(&quiesce_mutex));
	zassert_ok(update_quiesce_release(update_session));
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

/** @brief Restore the record-store test state. */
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
	struct fs_dirent entry;

	zassert_ok(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata));
	zassert_ok(record_store_abort(&writer));
	fail_close = true;
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 5, &metadata), -EIO);
	zassert_equal(record_store_cleanup_invalid(), -EIO);
	zassert_ok(fs_stat("/SD:/EASNFW/00000005.REC", &entry));
	zassert_equal(record_store_begin(&writer, RECORD_STORE_PRODUCT, &metadata), -EIO);
	zassert_equal(record_store_validate(RECORD_STORE_PRODUCT, 5, &metadata), -EIO);
	zassert_equal(record_store_reader_open(&reader, RECORD_STORE_PRODUCT, 5, &metadata), -EIO);
	zassert_equal(record_store_scan(RECORD_STORE_PRODUCT, visit, &results), -EIO);
}

/** @brief Count invalid in the test. */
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
	zassert_equal(stopped_delivery_result, -EBUSY);
	zassert_false(mock_backend.cancelled);
	zassert_ok(record_store_validate(RECORD_STORE_PRODUCT, pending.id, &validated));
	zassert_equal(audio_stops, 1);
	zassert_equal(metadata.id, 777);
	zassert_ok(record_store_scan(RECORD_STORE_PRODUCT, count_invalid, &invalid));
	zassert_equal(invalid, 1);
	acquisition_pause();
	acquisition_resume();
	zassert_ok(update_quiesce_acquire(update_session, UPDATE_QUIESCE_MIN_LEASE_MS));
	zassert_ok(update_quiesce_release(update_session));
	zassert_equal(acquisition_capture(RECORD_STORE_PRODUCT, 123456, 1, &metadata), -ECANCELED);
}

ZTEST_SUITE(record_store, NULL, NULL, before, after, NULL);
