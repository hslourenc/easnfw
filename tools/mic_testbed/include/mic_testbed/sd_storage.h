/**
 * @file sd_storage.h
 * @brief SD-card audio capture storage interface.
 */
#ifndef MIC_TESTBED_SD_STORAGE_H_
#define MIC_TESTBED_SD_STORAGE_H_

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Initialize SD-card capture storage.
 *
 * @return 0 on success or a negative error code.
 */
int sd_storage_init(void);
/**
 * @brief Start a capture file with the specified audio format.
 *
 * @param sample_rate Audio sample rate in hertz.
 * @param channels Number of audio channels.
 * @param bits_per_sample Bits per audio sample.
 * @return 0 on success or a negative error code.
 */
int sd_storage_begin_capture(uint32_t sample_rate, uint16_t channels,
	uint16_t bits_per_sample);
/**
 * @brief Append audio sample data to the current capture.
 *
 * @param data Audio sample bytes.
 * @param size Number of bytes to append.
 * @return 0 on success or a negative error code.
 */
int sd_storage_append_audio(const void *data, size_t size);
/**
 * @brief Finalize the current capture file.
 *
 * @return 0 on success or a negative error code.
 */
int sd_storage_commit_capture(void);
/**
 * @brief Abort and remove the current capture file.
 *
 * @return 0 on success or a negative error code.
 */
int sd_storage_abort_capture(void);
/**
 * @brief Get the path of the most recently committed capture.
 *
 * @return Capture path, or NULL when no capture is available.
 */
const char *sd_storage_capture_path(void);

#endif /* MIC_TESTBED_SD_STORAGE_H_ */
