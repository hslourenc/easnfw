/**
 * @file capture.h
 * @brief Microphone testbed capture workflow interface.
 */
#ifndef MIC_TESTBED_CAPTURE_H_
#define MIC_TESTBED_CAPTURE_H_

/**
 * @brief Capture microphone audio and save it to SD storage.
 *
 * @return 0 on success or a negative error code.
 */
int mic_testbed_capture_run(void);

#endif /* MIC_TESTBED_CAPTURE_H_ */
