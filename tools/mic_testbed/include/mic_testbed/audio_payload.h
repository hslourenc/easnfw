/**
 * @file audio_payload.h
 * @brief Audio payload conversion and statistics interface.
 */
#ifndef MIC_TESTBED_AUDIO_PAYLOAD_H_
#define MIC_TESTBED_AUDIO_PAYLOAD_H_

#include <stddef.h>
#include <stdint.h>

/** Statistics collected while converting captured audio samples. */
struct mic_testbed_audio_stats {
	int16_t minimum;
	int16_t maximum;
	uint32_t zero_samples;
	uint32_t clipped_samples;
	uint32_t sample_count;
};

/**
 * @brief Initialize audio conversion statistics.
 *
 * @param stats Statistics to initialize.
 */
void audio_payload_stats_init(struct mic_testbed_audio_stats *stats);
/**
 * @brief Convert signed 32-bit PCM samples to 16-bit samples.
 *
 * @param input Input sample bytes.
 * @param input_bytes Number of input bytes.
 * @param output Destination for converted samples.
 * @param stats Optional statistics to update.
 * @return Number of output samples.
 */
size_t audio_payload_pcm32_to_pcm16(const int32_t *input, size_t input_bytes,
	int16_t *output, struct mic_testbed_audio_stats *stats);
/**
 * @brief Get the absolute peak sample from collected statistics.
 *
 * @param stats Statistics to inspect.
 * @return Absolute peak amplitude.
 */
uint16_t audio_payload_absolute_peak(const struct mic_testbed_audio_stats *stats);

#endif /* MIC_TESTBED_AUDIO_PAYLOAD_H_ */
