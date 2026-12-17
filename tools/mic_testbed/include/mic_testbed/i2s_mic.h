/**
 * @file i2s_mic.h
 * @brief I2S microphone driver interface for the testbed.
 */
#ifndef MIC_TESTBED_I2S_MIC_H_
#define MIC_TESTBED_I2S_MIC_H_

#include <stddef.h>

/** A raw audio block received from the I2S microphone. */
struct mic_testbed_raw_block {
	void *data;
	size_t size;
};

/**
 * @brief Initialize the I2S microphone interface.
 *
 * @return 0 on success or a negative error code.
 */
int i2s_mic_init(void);
/**
 * @brief Start microphone audio capture.
 *
 * @return 0 on success or a negative error code.
 */
int i2s_mic_start(void);
/**
 * @brief Read the next microphone audio block.
 *
 * @param block Receives the block data and size.
 * @return 0 on success or a negative error code.
 */
int i2s_mic_read(struct mic_testbed_raw_block *block);
/**
 * @brief Release a block previously returned by \ref i2s_mic_read.
 *
 * @param block Block to release.
 */
void i2s_mic_release(struct mic_testbed_raw_block *block);
/**
 * @brief Stop microphone audio capture.
 *
 * @return 0 on success or a negative error code.
 */
int i2s_mic_stop(void);

#endif /* MIC_TESTBED_I2S_MIC_H_ */
