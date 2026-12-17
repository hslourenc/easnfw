/**
 * @file audio_config.h
 * @brief Audio capture configuration for the microphone testbed.
 */
#ifndef MIC_TESTBED_AUDIO_CONFIG_H_
#define MIC_TESTBED_AUDIO_CONFIG_H_

#include <stdint.h>

/** Audio sample rate in hertz (REQ-005 initial baseline). */
#define MIC_TESTBED_SAMPLE_RATE_HZ 48000U
/** Bit depth of stored PCM samples. */
#define MIC_TESTBED_PCM_BITS       16U
/** Number of channels in each captured audio sample. */
#define MIC_TESTBED_CHANNELS       1U

/** Samples in a capture block (32 ms at 48 kHz). */
#define MIC_TESTBED_SAMPLES_PER_BLOCK 1536U
/** PCM16 bytes in one block; this is a multiple of the SD sector size. */
#define MIC_TESTBED_PCM_BLOCK_BYTES \
	(MIC_TESTBED_SAMPLES_PER_BLOCK * sizeof(int16_t))
/** PCM32 bytes in one raw I2S block. */
#define MIC_TESTBED_RAW_BLOCK_BYTES \
	(MIC_TESTBED_SAMPLES_PER_BLOCK * sizeof(int32_t))

/** Total samples in a capture, based on the configured track duration. */
#define MIC_TESTBED_TOTAL_SAMPLES \
	(MIC_TESTBED_SAMPLE_RATE_HZ * CONFIG_MIC_TESTBED_TRACK_SECONDS)
/** Number of blocks required for the configured capture duration. */
#define MIC_TESTBED_TOTAL_BLOCKS \
	(MIC_TESTBED_TOTAL_SAMPLES / MIC_TESTBED_SAMPLES_PER_BLOCK)

#if (MIC_TESTBED_TOTAL_SAMPLES % MIC_TESTBED_SAMPLES_PER_BLOCK) != 0
#error "Capture length must contain an integer number of 32-ms blocks"
#endif

#endif /* MIC_TESTBED_AUDIO_CONFIG_H_ */
