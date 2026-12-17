/**
 * @file ifl_uart.c
 * @brief Transport inter-firmware link frames over UART.
 */
#include "ifl_uart.h"

#include "error_handling/error_handling.h"
#include "objects/msgqueues.h"

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/logging/log.h>
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
#include <zephyr/random/random.h>
#endif

LOG_MODULE_REGISTER(easnfw_ifl_uart, LOG_LEVEL_INF);

/** UART inactivity timeout for delivery of a partial receive buffer, in us. */
#define IFL_UART_RX_TIMEOUT_US 1000

K_MUTEX_DEFINE(ifl_uart_tx_mutex);
K_SEM_DEFINE(ifl_uart_tx_event_sem, 0, 1);
K_SEM_DEFINE(ifl_uart_rx_stopped_sem, 0, 1);

static const struct device *uart_dev;
static struct k_spinlock state_lock;
static uint8_t rx_buffer_a[CONFIG_IFL_UART_RX_BUF_SIZE];
static uint8_t rx_buffer_b[CONFIG_IFL_UART_RX_BUF_SIZE];
static uint8_t tx_buffer[IFL_MAX_WIRE_FRAME_SIZE];
static uint8_t *next_rx_buffer;
static uint64_t rx_loss_count;
static bool rx_cleanup;
static bool rx_maybe_busy;
static bool tx_available;
static bool tx_active;
static bool checking_tx_stop;
static enum uart_event_type tx_terminal_event;
static bool tx_terminal_valid;

#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
/** Period between cumulative queue reports, in seconds. */
#define IFL_TELEMETRY_INTERVAL_SECONDS 30
static struct ifl_uart_telemetry rx_telemetry;
static uint32_t telemetry_boot_id;
static uint32_t telemetry_sequence;

void ifl_uart_telemetry_get(struct ifl_uart_telemetry *stats)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	*stats = rx_telemetry;
	stats->loss_events = rx_loss_count;
	k_spin_unlock(&state_lock, key);
}

static void telemetry_report(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(telemetry_work, telemetry_report);

/** @brief Report cumulative queue measurements outside the UART callback. */
static void telemetry_report(struct k_work *work)
{
	struct ifl_uart_telemetry stats;
	int err;

	ARG_UNUSED(work);
	ifl_uart_telemetry_get(&stats);
	LOG_INF("IFL_RX boot=%08" PRIx32 " seq=%" PRIu32 " uptime_ms=%" PRId64
		" peak=%" PRIu32 "/%u queue_drops=%" PRIu64 " loss_events=%" PRIu64,
		telemetry_boot_id, telemetry_sequence++, k_uptime_get(), stats.peak,
		CONFIG_IFL_RX_CHUNK_QUEUE_SIZE, stats.queue_drops, stats.loss_events);
	err = k_work_schedule(&telemetry_work, K_SECONDS(IFL_TELEMETRY_INTERVAL_SECONDS));
	if (err < 0) {
		LOG_ERR("Failed to schedule IFL telemetry: %d", err);
	}
}
#endif

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
static struct ifl_uart_buffer_stats rx_buffer_stats;
static uint8_t *last_released_buffer;
static bool stopped_error_queued;
static bool verify_restart_pending;
static bool verify_restart_succeeded;
static bool verify_drop_armed;
static bool verify_drop_occurred;
static bool verify_queue_active;
static uint32_t verify_queue_peak;
static uint64_t verify_queue_loss_start;
K_SEM_DEFINE(ifl_uart_verify_restart_sem, 0, 1);

void ifl_uart_verify_queue_start(void)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	verify_queue_peak = k_msgq_num_used_get(&ifl_rx_chunk_queue);
	verify_queue_loss_start = rx_loss_count;
	verify_queue_active = true;
	k_spin_unlock(&state_lock, key);
}

void ifl_uart_verify_queue_get(struct ifl_uart_queue_stats *stats, bool stop)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	stats->peak = verify_queue_peak;
	stats->loss_count = rx_loss_count - verify_queue_loss_start;
	if (stop) {
		verify_queue_active = false;
	}
	k_spin_unlock(&state_lock, key);
}

void ifl_uart_buffer_stats_get(struct ifl_uart_buffer_stats *stats)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	*stats = rx_buffer_stats;
	k_spin_unlock(&state_lock, key);
}

int ifl_uart_verify_drop_next(void)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);
	int err = 0;

	if (uart_dev == NULL || rx_cleanup || !rx_maybe_busy || verify_drop_armed) {
		err = -EBUSY;
	} else {
		verify_drop_armed = true;
		verify_drop_occurred = false;
	}
	k_spin_unlock(&state_lock, key);
	return err;
}

void ifl_uart_verify_drop_status(struct ifl_uart_drop_status *status)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	*status = (struct ifl_uart_drop_status) {
		.armed = verify_drop_armed,
		.dropped = verify_drop_occurred,
		.loss_count = rx_loss_count,
	};
	k_spin_unlock(&state_lock, key);
}
#endif

/** @brief Report error. */
static int report_error(enum easnfw_error error)
{
	int err = error_handling_report(error);

	if (err != 0) {
		LOG_ERR("Failed to report IFL UART error %d", (int)error);
	}
	return err;
}

/** @brief Increment loss. */
static bool increment_loss(void)
{
	if (rx_loss_count == UINT64_MAX) {
		/* Stop rather than reuse a generation still present in parser state. */
		rx_cleanup = true;
		report_error(ERR_IFL_RX_UART_ERROR);
		return true;
	}
	++rx_loss_count;
	return false;
}

/** @brief Handle uart event. */
static void uart_event(const struct device *dev, struct uart_event *event, void *user_data)
{
	struct ifl_chunk_msgq_data chunk;
	k_spinlock_key_t key;
	bool stop_rx = false;
	bool drop_chunk = false;
	int err = -EIO;

	ARG_UNUSED(user_data);
	if (dev != uart_dev) {
		return;
	}
	key = k_spin_lock(&state_lock);
	switch (event->type) {
	case UART_RX_RDY:
		if (rx_cleanup) {
			break;
		}
		if (event->data.rx.len > sizeof(chunk.data) ||
		    event->data.rx.offset > CONFIG_IFL_UART_RX_BUF_SIZE ||
		    event->data.rx.len > CONFIG_IFL_UART_RX_BUF_SIZE - event->data.rx.offset) {
			stop_rx = increment_loss();
			report_error(ERR_IFL_RX_UART_ERROR);
			break;
		}
		chunk.len = event->data.rx.len;
		chunk.time_ms = k_uptime_get();
		chunk.loss_count = rx_loss_count;
		memcpy(chunk.data, event->data.rx.buf + event->data.rx.offset, chunk.len);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		chunk.verification_cycles = k_cycle_get_32();
		if (verify_drop_armed) {
			verify_drop_armed = false;
			verify_drop_occurred = true;
			drop_chunk = true;
		}
#endif
		if (drop_chunk || k_msgq_put(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT) != 0) {
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
			if (rx_telemetry.queue_drops != UINT64_MAX) {
				++rx_telemetry.queue_drops;
			}
#endif
			stop_rx = increment_loss();
			report_error(ERR_IFL_RX_CHUNK_QUEUE_FULL);
		}
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
		else {
			rx_telemetry.peak = MAX(rx_telemetry.peak,
						k_msgq_num_used_get(&ifl_rx_chunk_queue));
		}
#endif
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		if (!drop_chunk && verify_queue_active) {
			verify_queue_peak = MAX(verify_queue_peak,
						k_msgq_num_used_get(&ifl_rx_chunk_queue));
		}
#endif
		break;
	case UART_RX_BUF_REQUEST:
		if (!rx_cleanup) {
			err = uart_rx_buf_rsp(dev, next_rx_buffer, sizeof(rx_buffer_b));
			if (err != 0) {
				report_error(ERR_IFL_RX_UART_ERROR);
			}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
			else {
				++rx_buffer_stats.given;
				if (last_released_buffer == next_rx_buffer) {
					++rx_buffer_stats.reused;
					last_released_buffer = NULL;
				}
			}
#endif
		}
		break;
	case UART_RX_BUF_RELEASED:
		next_rx_buffer = event->data.rx_buf.buf;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		last_released_buffer = next_rx_buffer;
		++rx_buffer_stats.released;
#endif
		break;
	case UART_RX_STOPPED:
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		stopped_error_queued = report_error(ERR_IFL_RX_UART_ERROR) == 0;
#else
		report_error(ERR_IFL_RX_UART_ERROR);
#endif
		stop_rx = increment_loss();
		break;
	case UART_RX_DISABLED:
		(void)increment_loss();
		rx_maybe_busy = false;
		k_sem_give(&ifl_uart_rx_stopped_sem);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		last_released_buffer = NULL;
#endif
		if (!rx_cleanup) {
			next_rx_buffer = rx_buffer_b;
			rx_maybe_busy = true;
			err = uart_rx_enable(dev, rx_buffer_a, sizeof(rx_buffer_a),
					     IFL_UART_RX_TIMEOUT_US);
			if (err != 0) {
				report_error(ERR_IFL_RX_UART_ENABLE_FAILED);
			}
		}
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		if (verify_restart_pending) {
			verify_restart_succeeded = !rx_cleanup && err == 0;
			verify_restart_pending = false;
			k_sem_give(&ifl_uart_verify_restart_sem);
		}
#endif
		break;
	case UART_TX_DONE:
	case UART_TX_ABORTED:
		if (checking_tx_stop || (tx_active && event->data.tx.buf == tx_buffer)) {
			tx_terminal_event = event->type;
			tx_terminal_valid = true;
			k_sem_give(&ifl_uart_tx_event_sem);
		}
		break;
	default:
		break;
	}
	k_spin_unlock(&state_lock, key);
	if (stop_rx && uart_rx_disable(dev) != 0) {
		LOG_ERR("Failed to stop IFL reception after loss counter exhaustion");
	}
}

int ifl_uart_init(const struct device *dev)
{
	const struct uart_config config = {
		.baudrate = CONFIG_IFL_UART_BAUDRATE,
		.parity = UART_CFG_PARITY_NONE,
		.stop_bits = UART_CFG_STOP_BITS_1,
		.data_bits = UART_CFG_DATA_BITS_8,
		.flow_ctrl = UART_CFG_FLOW_CTRL_RTS_CTS,
	};
	k_spinlock_key_t key;
	int err;
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
	uint32_t boot_id = sys_rand32_get();
#endif

	if (dev == NULL || !device_is_ready(dev)) {
		return -ENODEV;
	}
	k_mutex_lock(&ifl_uart_tx_mutex, K_FOREVER);
	key = k_spin_lock(&state_lock);
	if (rx_maybe_busy || (uart_dev != NULL && uart_dev != dev)) {
		k_spin_unlock(&state_lock, key);
		k_mutex_unlock(&ifl_uart_tx_mutex);
		return -EBUSY;
	}
	uart_dev = dev;
	rx_cleanup = false;
	rx_loss_count = 0;
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
	memset(&rx_telemetry, 0, sizeof(rx_telemetry));
	telemetry_boot_id = boot_id;
	telemetry_sequence = 0;
#endif
	next_rx_buffer = rx_buffer_b;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	memset(&rx_buffer_stats, 0, sizeof(rx_buffer_stats));
	last_released_buffer = NULL;
	verify_drop_armed = false;
	verify_drop_occurred = false;
	verify_queue_active = false;
	verify_queue_peak = 0;
	verify_queue_loss_start = 0;
#endif
	tx_available = false;
	checking_tx_stop = true;
	tx_terminal_valid = false;
	k_sem_reset(&ifl_uart_tx_event_sem);
	k_spin_unlock(&state_lock, key);

	err = uart_callback_set(dev, uart_event, NULL);
	if (err == 0) {
		err = uart_tx_abort(dev);
		if (err == 0) {
			err = k_sem_take(&ifl_uart_tx_event_sem,
					 K_MSEC(CONFIG_IFL_UART_TX_ABORT_TIMEOUT));
		} else if (err == -EFAULT) {
			err = 0;
		}
	}
	if (err == 0) {
		err = uart_configure(dev, &config);
	}
	key = k_spin_lock(&state_lock);
	checking_tx_stop = false;
	if (err == 0) {
		tx_active = false;
		tx_available = true;
	}
	k_spin_unlock(&state_lock, key);
	k_mutex_unlock(&ifl_uart_tx_mutex);
	return err;
}

int ifl_uart_rx_start(void)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);
	int err;

	if (uart_dev == NULL || rx_cleanup || rx_maybe_busy) {
		k_spin_unlock(&state_lock, key);
		return -EBUSY;
	}
	next_rx_buffer = rx_buffer_b;
	rx_maybe_busy = true;
	err = uart_rx_enable(uart_dev, rx_buffer_a, sizeof(rx_buffer_a),
			     IFL_UART_RX_TIMEOUT_US);
	k_spin_unlock(&state_lock, key);
#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
	if (err == 0) {
		int schedule_err = k_work_reschedule(&telemetry_work, K_NO_WAIT);

		if (schedule_err < 0) {
			LOG_ERR("Failed to start IFL telemetry: %d", schedule_err);
		}
	}
#endif
	return err;
}

int ifl_uart_rx_cleanup(k_timeout_t timeout)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);
	bool busy = rx_maybe_busy;
	int err;

#ifdef CONFIG_EASNFW_NATURAL_TELEMETRY
	(void)k_work_cancel_delayable(&telemetry_work);
#endif
	rx_cleanup = true;
	k_sem_reset(&ifl_uart_rx_stopped_sem);
	k_spin_unlock(&state_lock, key);
	if (!busy) {
		return 0;
	}
	err = uart_rx_disable(uart_dev);
	if (err != 0 && err != -EFAULT) {
		return err;
	}
	return k_sem_take(&ifl_uart_rx_stopped_sem, timeout);
}

int ifl_uart_send(const struct ifl_frame *frame)
{
	k_spinlock_key_t key;
	size_t len;
	int err;
	bool aborted;

	err = k_mutex_lock(&ifl_uart_tx_mutex, K_MSEC(CONFIG_IFL_UART_TX_MUTEX_TIMEOUT));
	if (err != 0) {
		report_error(ERR_IFL_UART_TX_MUTEX_TIMEOUT);
		return err;
	}

	if (!tx_available) {
		report_error(ERR_IFL_UART_TX_UNAVAILABLE);
		err = -EIO;
		goto unlock;
	}
	err = ifl_frame_encode(frame, tx_buffer, sizeof(tx_buffer), &len);
	if (err != 0) {
		report_error(ERR_IFL_UART_TX_FAILED);
		goto unlock;
	}
	key = k_spin_lock(&state_lock);
	k_sem_reset(&ifl_uart_tx_event_sem);
	tx_terminal_valid = false;
	tx_active = true;
	k_spin_unlock(&state_lock, key);
	err = uart_tx(uart_dev, tx_buffer, len, SYS_FOREVER_US);
	if (err != 0) {
		tx_available = false;
		report_error(ERR_IFL_UART_TX_UNAVAILABLE);
		goto unlock;
	}
	err = k_sem_take(&ifl_uart_tx_event_sem, K_MSEC(CONFIG_IFL_UART_TX_TIMEOUT));
	aborted = err != 0;
	if (aborted) {
		int abort_err = uart_tx_abort(uart_dev);

		if (abort_err != 0 && abort_err != -EFAULT) {
			LOG_ERR("Failed to abort IFL UART transmission: %d", abort_err);
		}
		err = k_sem_take(&ifl_uart_tx_event_sem,
				 K_MSEC(CONFIG_IFL_UART_TX_ABORT_TIMEOUT));
		if (err != 0) {
			tx_available = false;
			report_error(ERR_IFL_UART_TX_UNAVAILABLE);
			goto unlock;
		}
	}
	key = k_spin_lock(&state_lock);
	if (!tx_terminal_valid || tx_terminal_event == UART_TX_ABORTED) {
		aborted = true;
	}
	tx_active = false;
	k_spin_unlock(&state_lock, key);
	if (aborted) {
		report_error(ERR_IFL_UART_TX_FAILED);
		err = -EIO;
	}
unlock:
	k_mutex_unlock(&ifl_uart_tx_mutex);
	return err;
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
int ifl_uart_verify_event(enum ifl_uart_verification_event event)
{
	struct uart_event simulated;
	k_spinlock_key_t key;
	uint64_t before;
	bool observed;
	int err;

	if (uart_dev == NULL) {
		return -ENODEV;
	}
	switch (event) {
	case IFL_UART_VERIFY_RX_STOPPED:
		key = k_spin_lock(&state_lock);
		before = rx_loss_count;
		stopped_error_queued = false;
		k_spin_unlock(&state_lock, key);
		simulated = (struct uart_event) {.type = UART_RX_STOPPED};
		uart_event(uart_dev, &simulated, NULL);
		key = k_spin_lock(&state_lock);
		observed = rx_loss_count != before && stopped_error_queued;
		k_spin_unlock(&state_lock, key);
		return observed ? 0 : -EIO;
	case IFL_UART_VERIFY_RX_DISABLED:
		key = k_spin_lock(&state_lock);
		if (rx_cleanup || !rx_maybe_busy || verify_restart_pending) {
			k_spin_unlock(&state_lock, key);
			return -EBUSY;
		}
		before = rx_loss_count;
		verify_restart_pending = true;
		verify_restart_succeeded = false;
		k_sem_reset(&ifl_uart_verify_restart_sem);
		k_spin_unlock(&state_lock, key);
		err = uart_rx_disable(uart_dev);
		if (err == 0) {
			err = k_sem_take(&ifl_uart_verify_restart_sem, K_SECONDS(1));
		}
		key = k_spin_lock(&state_lock);
		observed = err == 0 && verify_restart_succeeded && rx_loss_count != before;
		verify_restart_pending = false;
		k_spin_unlock(&state_lock, key);
		return observed ? 0 : (err != 0 ? err : -EIO);
	case IFL_UART_VERIFY_TX_ABORTED:
		err = k_mutex_lock(&ifl_uart_tx_mutex,
				   K_MSEC(CONFIG_IFL_UART_TX_MUTEX_TIMEOUT));
		if (err != 0) {
			return err;
		}
		key = k_spin_lock(&state_lock);
		if (!tx_available || tx_active) {
			k_spin_unlock(&state_lock, key);
			k_mutex_unlock(&ifl_uart_tx_mutex);
			return -EBUSY;
		}
		k_sem_reset(&ifl_uart_tx_event_sem);
		tx_terminal_valid = false;
		tx_active = true;
		k_spin_unlock(&state_lock, key);
		simulated = (struct uart_event) {
			.type = UART_TX_ABORTED, .data.tx.buf = tx_buffer,
		};
		uart_event(uart_dev, &simulated, NULL);
		err = k_sem_take(&ifl_uart_tx_event_sem, K_NO_WAIT);
		key = k_spin_lock(&state_lock);
		observed = tx_terminal_valid && tx_terminal_event == UART_TX_ABORTED;
		tx_active = false;
		k_spin_unlock(&state_lock, key);
		k_mutex_unlock(&ifl_uart_tx_mutex);
		return err == 0 && observed ? 0 : -EIO;
	default:
		return -EINVAL;
	}
}
#endif
