/**
 * @file record_store.c
 * @brief Store, validate and manage persistent sensor records.
 */
#include "record_store.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

LOG_MODULE_REGISTER(easnfw_record_store, LOG_LEVEL_INF);

/** Mount point and directory reserved for application records. */
#define RECORD_MOUNT_POINT "/SD:"
#define RECORD_DIRECTORY RECORD_MOUNT_POINT "/EASNFW"
/** Verification records never share the product record namespace. */
#define RECORD_VERIFICATION_DIRECTORY RECORD_MOUNT_POINT "/EASNTST"
/** Maximum absolute record path, including its terminating zero. */
#define RECORD_PATH_SIZE sizeof(RECORD_VERIFICATION_DIRECTORY "/FFFFFFFF.REC")
/** Encoded file header and commit footer sizes. */
#define RECORD_HEADER_SIZE RECORD_STORE_HEADER_SIZE
#define RECORD_FOOTER_SIZE RECORD_STORE_FOOTER_SIZE
/** Versioned record and commit markers. */
#define RECORD_MAGIC 0x52534145U
#define RECORD_VERSION 3U
#define RECORD_COMMIT_MAGIC 0x54494d43U

K_MUTEX_DEFINE(record_mutex);
static struct record_writer *active_writer;
static struct record_reader *active_reader;
static unsigned int active_scans;
static bool storage_unavailable;
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
static bool verification_owned;
static uint32_t verification_id;
#endif

/** @brief Return the persistent record directory path. */
static const char *record_directory(enum record_store_area area)
{
	switch (area) {
	case RECORD_STORE_PRODUCT:
		return RECORD_DIRECTORY;
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
	case RECORD_STORE_VERIFICATION:
		return RECORD_VERIFICATION_DIRECTORY;
#endif
	default:
		return NULL;
	}
}

/** @brief Build the path for a sensor record. */
static void record_path(const char *directory, uint32_t id, char *path, size_t size)
{
	(void)snprintf(path, size, "%s/%08" PRIX32 ".REC", directory, id);
}

/** @brief Ensure that the record directory exists. */
static int ensure_directory(const char *directory)
{
	struct fs_dirent entry;
	int err = fs_stat(directory, &entry);

	if (err == -ENOENT) {
		return fs_mkdir(directory);
	}
	if (err != 0) {
		return err;
	}
	return entry.type == FS_DIR_ENTRY_DIR ? 0 : -ENOTDIR;
}

/** @brief Encode a persistent record header. */
static void encode_header(const struct record_metadata *metadata, uint8_t *header)
{
	memset(header, 0, RECORD_HEADER_SIZE);
	sys_put_le32(RECORD_MAGIC, header);
	sys_put_le32(RECORD_VERSION, header + 4);
	sys_put_le32(metadata->id, header + 8);
	sys_put_le32(metadata->sample_rate_hz, header + 12);
	sys_put_le64(metadata->utc_ms, header + 16);
	sys_put_le32((uint32_t)metadata->environment.temperature_milli_c, header + 24);
	sys_put_le32(metadata->environment.pressure_pa, header + 28);
	sys_put_le32(metadata->environment.humidity_milli_pct, header + 32);
	sys_put_le32(metadata->environment.gas_resistance_ohms, header + 36);
	sys_put_le32(metadata->audio_bytes, header + 40);
	memcpy(header + RECORD_STORE_V1_HEADER_SIZE, metadata->stable_id, RECORD_STORE_ID_SIZE);
	memcpy(header + RECORD_STORE_V2_HEADER_SIZE, metadata->config_fingerprint,
	       RECORD_CONFIG_FINGERPRINT_SIZE);
	sys_put_le32(metadata->algorithm_version,
		     header + RECORD_STORE_V2_HEADER_SIZE + RECORD_CONFIG_FINGERPRINT_SIZE);
	header[RECORD_STORE_V2_HEADER_SIZE + RECORD_CONFIG_FINGERPRINT_SIZE + 4U] =
		(uint8_t)metadata->utc_source;
}

/** @brief Decode and validate a persistent record header. */
static int decode_header(const uint8_t *header, uint32_t id, struct record_metadata *metadata)
{
	struct record_metadata result = {0};
	uint32_t version = sys_get_le32(header + 4);

	if (version != 1U && version != 2U && version != RECORD_VERSION) {
		return -ENOTSUP;
	}
	if (sys_get_le32(header) != RECORD_MAGIC || sys_get_le32(header + 8) != id) {
		return -EBADMSG;
	}
	result = (struct record_metadata) {
		.id = id,
		.format_version = version,
		.sample_rate_hz = sys_get_le32(header + 12),
		.utc_ms = sys_get_le64(header + 16),
		.environment = {
			.temperature_milli_c = (int32_t)sys_get_le32(header + 24),
			.pressure_pa = sys_get_le32(header + 28),
			.humidity_milli_pct = sys_get_le32(header + 32),
			.gas_resistance_ohms = sys_get_le32(header + 36),
		},
		.audio_bytes = sys_get_le32(header + 40),
	};
	if (version >= 2U) {
		result.has_stable_id = true;
		memcpy(result.stable_id, header + RECORD_STORE_V1_HEADER_SIZE, RECORD_STORE_ID_SIZE);
	}
	if (version == RECORD_VERSION) {
		memcpy(result.config_fingerprint, header + RECORD_STORE_V2_HEADER_SIZE,
		       RECORD_CONFIG_FINGERPRINT_SIZE);
		result.algorithm_version = sys_get_le32(header + RECORD_STORE_V2_HEADER_SIZE +
							RECORD_CONFIG_FINGERPRINT_SIZE);
		result.utc_source = header[RECORD_STORE_V2_HEADER_SIZE +
					   RECORD_CONFIG_FINGERPRINT_SIZE + 4U];
		if (result.utc_source > IFL_UTC_SOURCE_EXTERNAL) {
			return -EBADMSG;
		}
	}
	if (result.sample_rate_hz == 0 || result.audio_bytes == 0 ||
	    result.audio_bytes > UINT32_MAX - (version == RECORD_VERSION ? RECORD_HEADER_SIZE :
					       version == 2U ? RECORD_STORE_V2_HEADER_SIZE :
					       RECORD_STORE_V1_HEADER_SIZE) - RECORD_FOOTER_SIZE ||
	    (result.audio_bytes & 1U) != 0) {
		return -EBADMSG;
	}
	*metadata = result;
	return 0;
}

/** @brief Write all bytes to the open record file. */
static int write_all(struct fs_file_t *file, const uint8_t *data, size_t length)
{
	while (length > 0) {
		ssize_t written = fs_write(file, data, length);

		if (written < 0) {
			return (int)written;
		}
		if (written == 0) {
			return -EIO;
		}
		data += written;
		length -= (size_t)written;
	}
	return 0;
}

/** @brief Close the current record writer. */
static int close_writer(struct record_writer *writer, int result)
{
	int err = fs_close(&writer->file);

	active_writer = NULL;
	if (err != 0) {
		storage_unavailable = true;
		LOG_ERR("Failed to close record: %d", err);
	}
	return result != 0 ? result : err;
}

int record_store_begin(struct record_writer *writer, enum record_store_area area,
		       const struct record_metadata *metadata)
{
	char path[RECORD_PATH_SIZE];
	const char *directory = record_directory(area);
	uint8_t header[RECORD_HEADER_SIZE];
	struct fs_dirent entry;
	int err;

	if (writer == NULL || metadata == NULL || directory == NULL || metadata->sample_rate_hz == 0 ||
	    metadata->audio_bytes == 0 ||
	    metadata->audio_bytes > UINT32_MAX - RECORD_HEADER_SIZE - RECORD_FOOTER_SIZE ||
	    (metadata->audio_bytes & 1U) != 0 ||
	    metadata->utc_source < IFL_UTC_SOURCE_UNKNOWN ||
	    metadata->utc_source > IFL_UTC_SOURCE_EXTERNAL) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
		goto out;
	}
	if (active_writer != NULL) {
		err = -EBUSY;
		goto out;
	}
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
	if (area == RECORD_STORE_VERIFICATION && verification_owned) {
		err = -EBUSY;
		goto out;
	}
#endif
	err = ensure_directory(directory);
	if (err != 0) {
		goto out;
	}
	record_path(directory, metadata->id, path, sizeof(path));
	err = fs_stat(path, &entry);
	if (err == 0) {
		err = -EEXIST;
		goto out;
	}
	if (err != -ENOENT) {
		goto out;
	}
	writer->metadata = *metadata;
	writer->metadata.format_version = RECORD_VERSION;
	err = sys_csrand_get(writer->metadata.stable_id, sizeof(writer->metadata.stable_id));
	if (err != 0) {
		goto out;
	}
	writer->metadata.has_stable_id = true;
	fs_file_t_init(&writer->file);
	err = fs_open(&writer->file, path, FS_O_CREATE | FS_O_WRITE);
	if (err != 0) {
		goto out;
	}
	active_writer = writer;
	writer->area = area;
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
	if (area == RECORD_STORE_VERIFICATION) {
		verification_owned = true;
		verification_id = metadata->id;
	}
#endif
	writer->written = 0;
	encode_header(&writer->metadata, header);
	writer->crc = crc32_ieee(header, sizeof(header));
	err = write_all(&writer->file, header, sizeof(header));
	if (err != 0) {
		err = close_writer(writer, err);
	}
out:
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_append(struct record_writer *writer, const uint8_t *data, size_t length)
{
	int err;

	if (writer == NULL || data == NULL || length == 0 || (length & 1U) != 0) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
	} else if (active_writer != writer) {
		err = -EINVAL;
	} else if (length > writer->metadata.audio_bytes - writer->written) {
		err = -EFBIG;
	} else {
		err = write_all(&writer->file, data, length);
		if (err == 0) {
			writer->crc = crc32_ieee_update(writer->crc, data, length);
			writer->written += (uint32_t)length;
		} else {
			err = close_writer(writer, err);
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_finish(struct record_writer *writer)
{
	uint8_t footer[RECORD_FOOTER_SIZE];
	int err;

	k_mutex_lock(&record_mutex, K_FOREVER);
	if (writer == NULL || active_writer != writer) {
		err = -EINVAL;
	} else if (storage_unavailable) {
		err = close_writer(writer, -EIO);
	} else if (writer->written != writer->metadata.audio_bytes) {
		err = -ENODATA;
	} else {
		sys_put_le32(RECORD_COMMIT_MAGIC, footer);
		sys_put_le32(writer->written, footer + 4);
		sys_put_le32(writer->crc, footer + 8);
		err = write_all(&writer->file, footer, sizeof(footer));
		if (err == 0) {
			err = fs_sync(&writer->file);
		}
		err = close_writer(writer, err);
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_abort(struct record_writer *writer)
{
	int err;

	k_mutex_lock(&record_mutex, K_FOREVER);
	err = writer != NULL && active_writer == writer ? close_writer(writer, 0) : -EINVAL;
	k_mutex_unlock(&record_mutex);
	return err;
}

/** @brief Keep filesystem failures distinct from format classifications. */
static int validation_fs_error(int err)
{
	if (err == -EBADMSG || err == -ENOTSUP) {
		LOG_ERR("Filesystem returned ambiguous validation error: %d", err);
		return -EIO;
	}
	return err;
}

/** @brief Read an exact number of bytes from the record file. */
static int read_exact(struct fs_file_t *file, uint8_t *data, size_t length)
{
	while (length > 0) {
		ssize_t count = fs_read(file, data, length);

		if (count < 0) {
			return validation_fs_error((int)count);
		}
		if (count == 0) {
			return -EBADMSG;
		}
		data += count;
		length -= (size_t)count;
	}
	return 0;
}

int record_store_validate(enum record_store_area area, uint32_t id,
			  struct record_metadata *metadata)
{
	char path[RECORD_PATH_SIZE];
	const char *directory = record_directory(area);
	uint8_t buffer[512];
	struct record_metadata result;
	struct fs_file_t file;
	struct fs_dirent entry;
	uint32_t remaining;
	uint32_t crc;
	size_t header_size;
	int err;
	int close_err;

	if (metadata == NULL || directory == NULL) {
		return -EINVAL;
	}
	record_path(directory, id, path, sizeof(path));
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
		goto out;
	}
	/* Whole-record CRC reads must not stall the streaming audio writer. */
	if (active_writer != NULL) {
		err = -EBUSY;
		goto out;
	}
	err = fs_stat(path, &entry);
	if (err != 0) {
		err = validation_fs_error(err);
		goto out;
	}
	if (entry.type != FS_DIR_ENTRY_FILE) {
		err = -EBADMSG;
		goto out;
	}
	fs_file_t_init(&file);
	err = fs_open(&file, path, FS_O_READ);
	if (err != 0) {
		err = validation_fs_error(err);
		goto out;
	}
	err = read_exact(&file, buffer, 8U);
	if (err == 0 && sys_get_le32(buffer + 4) != 1U &&
	    sys_get_le32(buffer + 4) != 2U && sys_get_le32(buffer + 4) != RECORD_VERSION) {
		err = -ENOTSUP;
	}
	if (err == 0) {
		err = read_exact(&file, buffer + 8U, RECORD_STORE_V1_HEADER_SIZE - 8U);
	}
	header_size = RECORD_STORE_V1_HEADER_SIZE;
	if (err == 0 && (sys_get_le32(buffer + 4) == 2U ||
			 sys_get_le32(buffer + 4) == RECORD_VERSION)) {
		header_size = sys_get_le32(buffer + 4) == 2U ? RECORD_STORE_V2_HEADER_SIZE :
							       RECORD_HEADER_SIZE;
		err = read_exact(&file, buffer + RECORD_STORE_V1_HEADER_SIZE,
				 header_size - RECORD_STORE_V1_HEADER_SIZE);
	}
	if (err == 0) {
		err = decode_header(buffer, id, &result);
	}
	if (err == 0 && (uint64_t)entry.size != (uint64_t)header_size +
					      result.audio_bytes + RECORD_FOOTER_SIZE) {
		err = -EBADMSG;
	}
	if (err == 0) {
		crc = crc32_ieee(buffer, header_size);
		remaining = result.audio_bytes;
		while (remaining > 0 && err == 0) {
			size_t chunk = MIN(remaining, sizeof(buffer));

			err = read_exact(&file, buffer, chunk);
			if (err == 0) {
				crc = crc32_ieee_update(crc, buffer, chunk);
				remaining -= (uint32_t)chunk;
			}
		}
	}
	if (err == 0) {
		err = read_exact(&file, buffer, RECORD_FOOTER_SIZE);
		if (err == 0 && (sys_get_le32(buffer) != RECORD_COMMIT_MAGIC ||
				 sys_get_le32(buffer + 4) != result.audio_bytes ||
				 sys_get_le32(buffer + 8) != crc)) {
			err = -EBADMSG;
		}
	}
	close_err = fs_close(&file);
	if (close_err != 0) {
		storage_unavailable = true;
		err = validation_fs_error(close_err);
		LOG_ERR("Failed to close record after validation: %d", close_err);
	}
	if (err == 0) {
		*metadata = result;
	}
out:
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_reader_open(struct record_reader *reader, enum record_store_area area, uint32_t id,
			     struct record_metadata *metadata)
{
	char path[RECORD_PATH_SIZE];
	const char *directory = record_directory(area);
	struct record_metadata result;
	int err;

	if (reader == NULL || metadata == NULL || directory == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
		goto out;
	}
	if (active_reader != NULL) {
		err = -EBUSY;
		goto out;
	}
	err = record_store_validate(area, id, &result);
	if (err != 0) {
		goto out;
	}
	record_path(directory, id, path, sizeof(path));
	fs_file_t_init(&reader->file);
	err = fs_open(&reader->file, path, FS_O_READ);
	if (err == 0) {
		reader->length = (result.format_version == RECORD_VERSION ? RECORD_HEADER_SIZE :
				  result.format_version == 2U ? RECORD_STORE_V2_HEADER_SIZE :
				  RECORD_STORE_V1_HEADER_SIZE) +
				 result.audio_bytes + RECORD_FOOTER_SIZE;
		reader->remaining = reader->length;
		active_reader = reader;
		*metadata = result;
	}
out:
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_read(struct record_reader *reader, uint8_t *data, size_t capacity, size_t *count)
{
	ssize_t received;
	int err = 0;

	if (reader == NULL || data == NULL || capacity == 0 || count == NULL) {
		return -EINVAL;
	}
	*count = 0;
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
	} else if (active_reader != reader) {
		err = -EINVAL;
	} else if (reader->remaining != 0) {
		received = fs_read(&reader->file, data, MIN(capacity, reader->remaining));
		if (received < 0) {
			err = (int)received;
		} else if (received == 0) {
			err = -EBADMSG;
		} else {
			reader->remaining -= (uint32_t)received;
			*count = (size_t)received;
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_reader_rewind(struct record_reader *reader)
{
	int err;

	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
	} else if (reader == NULL || active_reader != reader) {
		err = -EINVAL;
	} else {
		err = fs_seek(&reader->file, 0, FS_SEEK_SET);
		if (err == 0) {
			reader->remaining = reader->length;
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

int record_store_reader_close(struct record_reader *reader)
{
	int err;

	k_mutex_lock(&record_mutex, K_FOREVER);
	if (reader == NULL || active_reader != reader) {
		err = -EINVAL;
	} else {
		err = fs_close(&reader->file);
		active_reader = NULL;
		if (err != 0) {
			storage_unavailable = true;
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

/** @brief Extract a record identifier from its filename. */
static bool record_name_id(const char *name, uint32_t *id)
{
	uint32_t value = 0;

	if (strlen(name) != 12 || strcmp(name + 8, ".REC") != 0) {
		return false;
	}
	for (size_t i = 0; i < 8; i++) {
		char c = name[i];
		uint32_t digit;

		if (c >= '0' && c <= '9') {
			digit = (uint32_t)(c - '0');
		} else if (c >= 'A' && c <= 'F') {
			digit = (uint32_t)(c - 'A') + 10U;
		} else {
			return false;
		}
		value = (value << 4) | digit;
	}
	*id = value;
	return true;
}

int record_store_has_files(enum record_store_area area, bool *present)
{
	const char *path = record_directory(area);
	struct fs_dir_t directory;
	struct fs_dirent entry;
	bool found = false;
	int close_err;
	int err;

	if (path == NULL || present == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	err = storage_unavailable ? -EIO : fs_stat(path, &entry);
	if (err == -ENOENT) {
		struct fs_statvfs filesystem;

		/* A missing mount also returns -ENOENT; it is not an empty store. */
		err = fs_statvfs(RECORD_MOUNT_POINT, &filesystem);
		if (err == -ENOENT) {
			err = -ENODEV;
		}
		goto out;
	}
	if (err != 0) {
		goto out;
	}
	if (entry.type != FS_DIR_ENTRY_DIR) {
		err = -ENOTDIR;
		goto out;
	}
	fs_dir_t_init(&directory);
	err = fs_opendir(&directory, path);
	if (err != 0) {
		goto out;
	}
	for (;;) {
		uint32_t id;

		err = fs_readdir(&directory, &entry);
		if (err != 0 || entry.name[0] == '\0') {
			break;
		}
		if (entry.type == FS_DIR_ENTRY_FILE && record_name_id(entry.name, &id)) {
			found = true;
			break;
		}
	}
	close_err = fs_closedir(&directory);
	if (close_err != 0) {
		storage_unavailable = true;
		if (err != 0) {
			LOG_ERR("Failed to close record directory: %d", close_err);
		} else {
			err = close_err;
		}
	}
out:
	k_mutex_unlock(&record_mutex);
	if (err == 0) {
		*present = found;
	}
	return err;
}

int record_store_scan(enum record_store_area area, record_store_visit_fn visit, void *user_data)
{
	const char *path = record_directory(area);
	struct fs_dir_t directory;
	struct fs_dirent entry;
	bool opened = false;
	int err;
	int close_err;

	if (visit == NULL || path == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	err = storage_unavailable ? -EIO : fs_stat(path, &entry);
	if (err == -ENOENT) {
		struct fs_statvfs filesystem;

		/* Distinguish an empty store from a missing mount. */
		err = fs_statvfs(RECORD_MOUNT_POINT, &filesystem);
		if (err == -ENOENT) {
			err = -ENODEV;
		}
		goto open_out;
	}
	if (err != 0) {
		goto open_out;
	}
	if (entry.type != FS_DIR_ENTRY_DIR) {
		err = -ENOTDIR;
		goto open_out;
	}
	fs_dir_t_init(&directory);
	err = fs_opendir(&directory, path);
	opened = err == 0;
	if (opened) {
		++active_scans;
	}
open_out:
	k_mutex_unlock(&record_mutex);
	if (err != 0) {
		return err;
	}
	if (!opened) {
		return 0;
	}
	for (;;) {
		struct record_metadata metadata;
		uint32_t id;
		int result;

		k_mutex_lock(&record_mutex, K_FOREVER);
		err = storage_unavailable ? -EIO : fs_readdir(&directory, &entry);
		k_mutex_unlock(&record_mutex);
		if (err != 0 || entry.name[0] == '\0') {
			break;
		}
		if (entry.type != FS_DIR_ENTRY_FILE || !record_name_id(entry.name, &id)) {
			continue;
		}
		result = record_store_validate(area, id, &metadata);
		if (result != 0 && result != -EBADMSG && result != -ENOTSUP) {
			err = result;
			break;
		}
		err = visit(id, result, result == 0 ? &metadata : NULL, user_data);
		if (err != 0) {
			break;
		}
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	close_err = fs_closedir(&directory);
	--active_scans;
	if (close_err != 0) {
		storage_unavailable = true;
	}
	k_mutex_unlock(&record_mutex);
	if (err == 0) {
		err = close_err;
	} else if (close_err != 0) {
		LOG_ERR("Failed to close record directory: %d", close_err);
	}
	return err;
}

/** Selected candidate and indication that the callback stopped the scan. */
struct cleanup_selection {
	uint32_t id;
	bool found;
};

/** @brief Select one invalid record without modifying an open directory. */
static int select_invalid(uint32_t id, int result, const struct record_metadata *metadata,
			  void *user_data)
{
	struct cleanup_selection *selected = user_data;

	ARG_UNUSED(metadata);
	if (result == -EBADMSG) {
		selected->id = id;
		selected->found = true;
		return -ECANCELED;
	}
	return 0;
}

int record_store_cleanup_invalid(void)
{
	struct record_metadata metadata;
	char path[RECORD_PATH_SIZE];
	int err;

	for (;;) {
		struct cleanup_selection selected = {0};

		err = record_store_scan(RECORD_STORE_PRODUCT, select_invalid, &selected);
		if (err != -ECANCELED || !selected.found) {
			if (err == -EBUSY) {
				LOG_DBG("Product record cleanup deferred while storage is busy");
			} else if (err != 0) {
				LOG_ERR("Failed to scan product records for cleanup: %d", err);
			}
			return err;
		}
		k_mutex_lock(&record_mutex, K_FOREVER);
		if (storage_unavailable) {
			err = -EIO;
		} else if (active_writer != NULL || active_reader != NULL || active_scans != 0U) {
			err = -EBUSY;
		} else {
			err = record_store_validate(RECORD_STORE_PRODUCT, selected.id, &metadata);
			if (err == -EBADMSG && !storage_unavailable) {
				record_path(RECORD_DIRECTORY, selected.id, path, sizeof(path));
				err = fs_unlink(path);
				if (err == 0) {
					LOG_WRN("Removed invalid product record %08" PRIx32,
						selected.id);
				}
			} else if (err == 0 || err == -ENOTSUP || err == -ENOENT) {
				/* The file changed after the directory scan. */
				err = 0;
			}
		}
		k_mutex_unlock(&record_mutex);
		if (err != 0) {
			LOG_ERR("Failed to clean invalid product record %08" PRIx32 ": %d",
				selected.id, err);
			return err;
		}
	}
}

int record_store_reboot_lock(void)
{
	int err = k_mutex_lock(&record_mutex, K_NO_WAIT);

	if (err != 0) {
		return -EBUSY;
	}
	if (storage_unavailable || active_writer != NULL || active_reader != NULL ||
	    active_scans != 0U) {
		err = storage_unavailable ? -EIO : -EBUSY;
		k_mutex_unlock(&record_mutex);
	}
	return err;
}

void record_store_reboot_unlock(void)
{
	k_mutex_unlock(&record_mutex);
}

int record_store_remove_delivered(enum record_store_area area, uint32_t id,
				  const uint8_t stable_id[RECORD_STORE_ID_SIZE])
{
	const char *directory = record_directory(area);
	struct record_metadata metadata;
	char path[RECORD_PATH_SIZE];
	int err;

	if (directory == NULL || stable_id == NULL) {
		return -EINVAL;
	}
	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
	} else if (active_writer != NULL || active_reader != NULL) {
		err = -EBUSY;
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
	} else if (area == RECORD_STORE_VERIFICATION &&
		   (!verification_owned || id != verification_id)) {
		err = -EPERM;
#endif
	} else {
		err = record_store_validate(area, id, &metadata);
		if (err == 0 && (!metadata.has_stable_id ||
		    memcmp(metadata.stable_id, stable_id, RECORD_STORE_ID_SIZE) != 0)) {
			err = -EBADMSG;
		}
		if (err == 0) {
			record_path(directory, id, path, sizeof(path));
			err = fs_unlink(path);
#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
			if (err == 0 && area == RECORD_STORE_VERIFICATION) {
				verification_owned = false;
			}
#endif
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}

#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
int record_store_verification_remove(uint32_t id)
{
	char path[RECORD_PATH_SIZE];
	int err;

	k_mutex_lock(&record_mutex, K_FOREVER);
	if (storage_unavailable) {
		err = -EIO;
	} else if (!verification_owned || id != verification_id) {
		err = -EPERM;
	} else if (active_writer != NULL || active_reader != NULL) {
		err = -EBUSY;
	} else {
		record_path(RECORD_VERIFICATION_DIRECTORY, id, path, sizeof(path));
		err = fs_unlink(path);
		if (err == 0) {
			verification_owned = false;
		}
	}
	k_mutex_unlock(&record_mutex);
	return err;
}
#endif
