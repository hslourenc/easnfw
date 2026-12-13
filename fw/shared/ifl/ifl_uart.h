#ifndef EASNFW_IFL_UART_H
#define EASNFW_IFL_UART_H

#include "ifl.h"

#include <zephyr/device.h>
#include <zephyr/kernel.h>

/**
 * @brief Prepare an asynchronous UART without enabling reception.
 *
 * @param dev Dedicated IFL UART device.
 * @return 0 on success, or a negative error code.
 */
int ifl_uart_init(const struct device *dev);

/**
 * @brief Start IFL UART reception using the first module-owned buffer.
 *
 * @return 0 on success, or a negative error code.
 */
int ifl_uart_rx_start(void);

/**
 * @brief Prevent reception from restarting and wait for driver buffer release.
 *
 * @param timeout Maximum time to wait for reception to stop.
 * @return 0 if reception stopped, or a negative error code.
 */
int ifl_uart_rx_cleanup(k_timeout_t timeout);

/**
 * @brief Encode and transmit one frame, waiting for a terminal UART event.
 *
 * @param frame Frame to transmit.
 * @return 0 on success, or a negative error code.
 */
int ifl_uart_send(const struct ifl_frame *frame);

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
/** Verification counters for receive buffer handoff. */
struct ifl_uart_buffer_stats {
	uint32_t given;
	uint32_t released;
	uint32_t reused;
};

/** Snapshot of a verification-only injected receive-chunk loss. */
struct ifl_uart_drop_status {
	bool armed;
	bool dropped;
	uint64_t loss_count;
};

/** UART event paths available to verification images. */
enum ifl_uart_verification_event {
	IFL_UART_VERIFY_RX_STOPPED,
	IFL_UART_VERIFY_RX_DISABLED,
	IFL_UART_VERIFY_TX_ABORTED,
};

/**
 * @brief Obtain a synchronized snapshot of receive buffer handoff counters.
 *
 * @param stats Destination for the counters.
 */
void ifl_uart_buffer_stats_get(struct ifl_uart_buffer_stats *stats);

/**
 * @brief Inject a queue-full loss for the next received UART chunk.
 *
 * @return 0 if armed, or a negative error if reception is unavailable or
 *         an injection is already armed.
 */
int ifl_uart_verify_drop_next(void);

/**
 * @brief Obtain the injection state and receive loss counter.
 *
 * @param status Destination for the synchronized snapshot.
 */
void ifl_uart_verify_drop_status(struct ifl_uart_drop_status *status);

/**
 * @brief Exercise a UART event path and check its required effects.
 *
 * RX disabled uses the driver; RX stopped and TX aborted are simulated.
 *
 * @param event Event path to exercise.
 * @return 0 when the expected effects were observed, or a negative error.
 */
int ifl_uart_verify_event(enum ifl_uart_verification_event event);
#endif

#endif
