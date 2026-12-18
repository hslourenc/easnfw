/**
 * @file record_store.h
 * @brief EASNFW-SENSOR persistent record-store interface.
 */
#ifndef EASNFW_RECORD_STORE_H
#define EASNFW_RECORD_STORE_H

#include "sensors.h"
#include "ifl/ifl.h"

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <zephyr/fs/fs.h>

/** Encoded version 1 record header size, in bytes. */
#define RECORD_STORE_V1_HEADER_SIZE 44U
/** Length of the version 2 durable record identity, in bytes. */
#define RECORD_STORE_ID_SIZE 16U
/** Encoded version 2 record header size, in bytes. */
#define RECORD_STORE_V2_HEADER_SIZE (RECORD_STORE_V1_HEADER_SIZE + RECORD_STORE_ID_SIZE)
/** SHA-256 acquisition configuration fingerprint size, in bytes. */
#define RECORD_CONFIG_FINGERPRINT_SIZE 32U
/** Encoded current record header size, in bytes. */
#define RECORD_STORE_HEADER_SIZE (RECORD_STORE_V2_HEADER_SIZE + RECORD_CONFIG_FINGERPRINT_SIZE + 8U)
/** Encoded version 1 commit footer size, in bytes. */
#define RECORD_STORE_FOOTER_SIZE 12U

/** Separate namespaces for product and disposable verification records. */
enum record_store_area {
	RECORD_STORE_PRODUCT,
	RECORD_STORE_VERIFICATION,
};

/** Metadata associated with a mono PCM16 record. */
struct record_metadata {
	uint32_t id;
	/** On-disk record format version. */
	uint32_t format_version;
	/** Persistent random identity, present from version 2 onward. */
	uint8_t stable_id[RECORD_STORE_ID_SIZE];
	bool has_stable_id;
	uint32_t sample_rate_hz;
	uint64_t utc_ms;
	/** Best-effort synchronization source; unknown for synthetic timestamps. */
	enum ifl_utc_source utc_source;
	/** SHA-256 of the canonical acquisition configuration. */
	uint8_t config_fingerprint[RECORD_CONFIG_FINGERPRINT_SIZE];
	/** Processing algorithm revision, or zero when unknown. */
	uint32_t algorithm_version;
	struct sensors_environment environment;
	uint32_t audio_bytes;
};

/** State of an incremental record write. */
struct record_writer {
	struct fs_file_t file;
	struct record_metadata metadata;
	enum record_store_area area;
	uint32_t written;
	uint32_t crc;
};

/** State of a sequential read of a validated record. */
struct record_reader {
	struct fs_file_t file;
	uint32_t length;
	uint32_t remaining;
};

/**
 * @brief Start a new record without replacing an existing file.
 *
 * Only one record writer may be active. All writers of the EASNFW directory
 * must use this interface; the filesystem does not provide exclusive create.
 * The expected audio length must be nonzero and contain whole PCM16 samples.
 * If closing a file or directory fails, new operations are rejected until reset.
 * A valid record and successful sync do not guarantee FAT power-loss safety.
 * A fresh durable identity is generated and stored in writer->metadata.
 *
 * @param writer Writer state, retained until finish or abort.
 * @param area Record namespace.
 * @param metadata Record identification and expected contents.
 * @return 0 on success or a negative error code.
 */
int record_store_begin(struct record_writer *writer, enum record_store_area area,
		       const struct record_metadata *metadata);

/**
 * @brief Append little-endian PCM16 bytes to the record.
 *
 * A failed write closes the record and leaves the incomplete file in place.
 *
 * @param writer Active writer.
 * @param data Audio bytes.
 * @param length Number of bytes, a nonzero multiple of two.
 * @return 0 on success or a negative error code.
 */
int record_store_append(struct record_writer *writer, const uint8_t *data, size_t length);

/**
 * @brief Commit a complete record and close it.
 *
 * If the expected audio length has not been written, the writer remains open
 * and retains exclusive writer ownership. Append the remaining audio and retry,
 * or call record_store_abort() to release it.
 *
 * @param writer Active writer.
 * @return 0 on success, -ENODATA for incomplete audio with the writer still open,
 * or another negative error code.
 */
int record_store_finish(struct record_writer *writer);

/**
 * @brief Close an incomplete record without deleting it.
 *
 * @param writer Active writer.
 * @return 0 on success or a negative error code.
 */
int record_store_abort(struct record_writer *writer);

/**
 * @brief Validate the length and CRC of a stored record.
 *
 * Validation is deferred while any record writer is active, so full-record
 * reads cannot block streaming audio writes.
 *
 * @param id Record identifier.
 * @param area Record namespace.
 * @param metadata Destination, updated only for a valid complete record.
 * @return 0 on success, -EBADMSG for an incomplete or invalid record,
 * -ENOTSUP for an unsupported version, -EBUSY while a writer is active, or
 * another negative error code.
 */
int record_store_validate(enum record_store_area area, uint32_t id,
			  struct record_metadata *metadata);

/**
 * @brief Open a complete, validated record for sequential transfer.
 *
 * The stream includes the record header, audio and commit footer. Only one
 * reader may be active. External modification of the filesystem while it is
 * mounted is not supported.
 *
 * @param reader Reader state, retained until close.
 * @param area Record namespace.
 * @param id Record identifier.
 * @param metadata Destination, updated only on success.
 * @return 0 on success or a negative error code.
 */
int record_store_reader_open(struct record_reader *reader, enum record_store_area area, uint32_t id,
			     struct record_metadata *metadata);

/**
 * @brief Read the next bounded block from a validated record.
 *
 * @param reader Active reader.
 * @param data Destination buffer.
 * @param capacity Buffer size in bytes, greater than zero.
 * @param count Receives the number of bytes read; zero indicates end of record.
 * @return 0 on success or a negative error code.
 */
int record_store_read(struct record_reader *reader, uint8_t *data, size_t capacity,
		      size_t *count);

/**
 * @brief Rewind an active reader to the start of the validated record.
 *
 * @param reader Active reader.
 * @return 0 on success or a negative error code.
 */
int record_store_reader_rewind(struct record_reader *reader);

/**
 * @brief Close an active record reader.
 *
 * @param reader Active reader.
 * @return 0 on success or a negative error code.
 */
int record_store_reader_close(struct record_reader *reader);

/**
 * @brief Callback for one recognized record encountered during a scan.
 *
 * @param id Record identifier.
 * @param result 0 for a valid complete record, -EBADMSG if invalid, or
 * -ENOTSUP if its version is unsupported.
 * @param metadata Valid only when result is 0.
 * @param user_data Caller-provided context.
 * @return 0 to continue or a negative error code to stop scanning.
 */
typedef int (*record_store_visit_fn)(uint32_t id, int result,
				     const struct record_metadata *metadata, void *user_data);

/**
 * @brief Visit existing records, reporting incomplete and invalid records.
 *
 * This does not delete or alter any files. Unrelated names are ignored.
 *
 * @param visit Callback invoked for each recognized file.
 * @param area Record namespace.
 * @param user_data Caller-provided context.
 * @return 0 on success or a negative error code.
 */
int record_store_scan(enum record_store_area area, record_store_visit_fn visit, void *user_data);

/**
 * @brief Remove definitively invalid product records.
 *
 * Unsupported records and valid records are retained. The operation returns
 * an error if storage is busy or a scan, validation, or removal fails.
 *
 * @return 0 on success or a negative error code.
 */
int record_store_cleanup_invalid(void);

/**
 * @brief Check for any recognized record file without validating its contents.
 *
 * Complete, incomplete, legacy and invalid record files all count. Unrelated
 * names are ignored. This operation does not modify the filesystem.
 *
 * @param area Record namespace.
 * @param present Receives whether a record file exists.
 * @return 0 on success or a negative filesystem error.
 */
int record_store_has_files(enum record_store_area area, bool *present);

/**
 * @brief Lock an idle record store immediately before a reboot.
 *
 * A successful call holds the store mutex, preventing new filesystem activity.
 * The calling thread must reboot immediately or call record_store_reboot_unlock().
 *
 * @return 0 when locked, -EBUSY while an operation is active, or -EIO if a
 * previous close failed.
 */
int record_store_reboot_lock(void);

/** @brief Release a reboot lock when reboot is abandoned. */
void record_store_reboot_unlock(void);

/**
 * @brief Remove a validated version 2 record with the expected identity.
 *
 * This operation is intended only after a simulated delivery acknowledgment.
 * The simulated backend does not create a cloud copy. The verification area
 * permits removal only of a record owned by the current boot.
 *
 * @param area Record namespace.
 * @param id Filename identifier.
 * @param stable_id Expected persistent record identity.
 * @return 0 on success or a negative error code.
 */
int record_store_remove_delivered(enum record_store_area area, uint32_t id,
				  const uint8_t stable_id[RECORD_STORE_ID_SIZE]);

#if defined(CONFIG_EASNFW_IMG_TYPE_VERIF) || defined(CONFIG_ZTEST)
/**
 * @brief Remove a verification record created by this boot.
 *
 * A record that already existed or was created before reset is never removed.
 *
 * @param id Identifier of the record created by this boot.
 * @return 0 on success or a negative error code.
 */
int record_store_verification_remove(uint32_t id);
#endif

#endif
