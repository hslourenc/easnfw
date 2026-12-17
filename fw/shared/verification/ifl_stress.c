/** @file Verification-only IFL burst and receive-load instrumentation. */
#include "ifl_stress.h"

#include "ifl/ifl_uart.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

LOG_MODULE_REGISTER(easnfw_ifl_stress, LOG_LEVEL_INF);

/** Sender duration excludes its initial delay, which allows the control reply to finish. */
#define STRESS_SEND_MS 15000U
/** Delay before starting the sender so a control response can complete. */
#define STRESS_SEND_DELAY_MS 500U
/** Receiver interference is deliberately bounded, even if the host disconnects. */
#define STRESS_LOAD_LIMIT_MS 25000U
#define STRESS_LOAD_BUSY_US 5000U
#define STRESS_LOAD_SLEEP_MS 15U
/** Payload sizes used by the large and small stress frames. */
#define STRESS_LARGE_PAYLOAD 1024U
#define STRESS_SMALL_PAYLOAD 64U

/** State and observations for one local burst or receiver measurement. */
struct stress_state {
	bool receiving;
	bool sending;
	bool loading;
	bool load_started;
	uint32_t sent;
	uint32_t send_ms;
	int send_error;
	uint32_t received;
	uint32_t next_sequence;
	uint32_t sequence_errors;
	uint32_t payload_errors;
	uint32_t parser_errors;
	uint32_t max_delay_us;
	uint32_t load_runs;
	uint64_t load_busy_us;
	struct ifl_uart_queue_stats queue;
};

static struct stress_state state;
static struct k_spinlock state_lock;
static size_t send_payload_len;
static uint8_t send_payload[STRESS_LARGE_PAYLOAD];
K_MUTEX_DEFINE(stress_control_mutex);
K_SEM_DEFINE(stress_send_sem, 0, 1);
K_SEM_DEFINE(stress_load_sem, 0, 1);
K_SEM_DEFINE(stress_load_done_sem, 0, 1);

/** @brief Generate bounded unacknowledged traffic using the normal UART TX lock. */
static void send_thread(void *a, void *b, void *c)
{
	struct ifl_frame frame = {
		.type = IFL_FRAME_COMMAND,
		.command = IFL_STRESS_COMMAND,
		.payload = send_payload,
	};

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		uint32_t sequence = 0;
		int err = 0;
		int64_t start;
		k_spinlock_key_t key;

		k_sem_take(&stress_send_sem, K_FOREVER);
		k_sleep(K_MSEC(STRESS_SEND_DELAY_MS));
		frame.payload_len = send_payload_len;
		start = k_uptime_get();
		while (k_uptime_get() - start < STRESS_SEND_MS) {
			sys_put_le32(sequence, send_payload);
			for (size_t i = 4; i < frame.payload_len; ++i) {
				send_payload[i] = (uint8_t)(i + sequence);
			}
			err = ifl_uart_send(&frame);
			if (err != 0) {
				break;
			}
			++sequence;
		}
		key = k_spin_lock(&state_lock);
		state.sent = sequence;
		state.send_ms = (uint32_t)(k_uptime_get() - start);
		state.send_error = err;
		state.sending = false;
		k_spin_unlock(&state_lock, key);
		if (err != 0) {
			LOG_ERR("IFL stress sender failed: %d", err);
		}
	}
}

/** @brief Preempt the parser periodically without disabling UART interrupts. */
static void load_thread(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		int64_t start;

		k_sem_take(&stress_load_sem, K_FOREVER);
		start = k_uptime_get();
		for (;;) {
			k_spinlock_key_t key = k_spin_lock(&state_lock);
			bool active = state.loading;
			uint32_t cycles;

			k_spin_unlock(&state_lock, key);
			if (!active || k_uptime_get() - start >= STRESS_LOAD_LIMIT_MS) {
				break;
			}
			cycles = k_cycle_get_32();
			k_busy_wait(STRESS_LOAD_BUSY_US);
			cycles = k_cycle_get_32() - cycles;
			key = k_spin_lock(&state_lock);
			++state.load_runs;
			state.load_busy_us += k_cyc_to_us_floor64(cycles);
			k_spin_unlock(&state_lock, key);
			k_sleep(K_MSEC(STRESS_LOAD_SLEEP_MS));
		}
		k_spinlock_key_t key = k_spin_lock(&state_lock);

		state.loading = false;
		k_spin_unlock(&state_lock, key);
		k_sem_give(&stress_load_done_sem);
	}
}

K_THREAD_DEFINE(ifl_stress_send_thread, 2048, send_thread, NULL, NULL, NULL, 5, 0, 0);
K_THREAD_DEFINE(ifl_stress_load_thread, 1024, load_thread, NULL, NULL, NULL, 2, 0, 0);

bool ifl_stress_frame(const struct ifl_frame *frame)
{
	uint32_t sequence;
	bool bad = false;
	k_spinlock_key_t key;

	if (frame->command != IFL_STRESS_COMMAND || frame->type != IFL_FRAME_COMMAND) {
		return false;
	}
	if (frame->payload_len < 4U) {
		key = k_spin_lock(&state_lock);
		if (state.receiving) {
			++state.payload_errors;
		}
		k_spin_unlock(&state_lock, key);
		return true;
	}
	sequence = sys_get_le32(frame->payload);
	for (size_t i = 4; i < frame->payload_len; ++i) {
		if (frame->payload[i] != (uint8_t)(i + sequence)) {
			bad = true;
			break;
		}
	}
	key = k_spin_lock(&state_lock);
	if (!state.receiving) {
		k_spin_unlock(&state_lock, key);
		return true;
	}
	++state.received;
	if (sequence != state.next_sequence) {
		++state.sequence_errors;
	}
	state.next_sequence = sequence + 1U;
	if (bad || (frame->payload_len != STRESS_SMALL_PAYLOAD &&
		    frame->payload_len != STRESS_LARGE_PAYLOAD)) {
		++state.payload_errors;
	}
	k_spin_unlock(&state_lock, key);
	return true;
}

void ifl_stress_parser_error(void)
{
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	if (state.receiving) {
		++state.parser_errors;
	}
	k_spin_unlock(&state_lock, key);
}

void ifl_stress_chunk_received(uint32_t cycles)
{
	uint64_t delay = k_cyc_to_us_floor64((uint32_t)(k_cycle_get_32() - cycles));
	k_spinlock_key_t key = k_spin_lock(&state_lock);

	if (state.receiving && delay > state.max_delay_us) {
		state.max_delay_us = (uint32_t)MIN(delay, UINT32_MAX);
	}
	k_spin_unlock(&state_lock, key);
}

int ifl_stress_control(enum ifl_stress_action action, uint8_t *response, size_t capacity)
{
	struct ifl_uart_queue_stats queue;
	struct stress_state snapshot;
	k_spinlock_key_t key;
	bool stop_load = false;
	bool start_load = false;
	int err = 0;

	if (response == NULL || capacity < IFL_STRESS_STATUS_SIZE ||
	    (unsigned int)action > IFL_STRESS_END) {
		return -EINVAL;
	}
	if (k_mutex_lock(&stress_control_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	key = k_spin_lock(&state_lock);
	switch (action) {
	case IFL_STRESS_BEGIN:
	case IFL_STRESS_BEGIN_LOAD:
		if (state.receiving || state.sending || state.loading) {
			err = -EBUSY;
			break;
		}
		memset(&state, 0, sizeof(state));
		state.receiving = true;
		state.loading = action == IFL_STRESS_BEGIN_LOAD;
		state.load_started = state.loading;
		start_load = state.loading;
		break;
	case IFL_STRESS_SEND:
	case IFL_STRESS_SEND_SMALL:
		if (state.receiving || state.sending || state.loading) {
			err = -EBUSY;
			break;
		}
		state.sent = 0;
		state.send_ms = 0;
		state.send_error = 0;
		state.sending = true;
		send_payload_len = action == IFL_STRESS_SEND ?
				   STRESS_LARGE_PAYLOAD : STRESS_SMALL_PAYLOAD;
		break;
	case IFL_STRESS_END:
		if (!state.receiving) {
			err = -EINVAL;
			break;
		}
		state.receiving = false;
		stop_load = state.load_started;
		state.loading = false;
		break;
	case IFL_STRESS_STATUS:
		break;
	}
	k_spin_unlock(&state_lock, key);
	if (err != 0) {
		goto out;
	}
	if (action == IFL_STRESS_BEGIN || action == IFL_STRESS_BEGIN_LOAD) {
		ifl_uart_verify_queue_start();
		if (start_load) {
			k_sem_reset(&stress_load_done_sem);
			k_sem_give(&stress_load_sem);
		}
	} else if (action == IFL_STRESS_SEND || action == IFL_STRESS_SEND_SMALL) {
		k_sem_give(&stress_send_sem);
	} else if (action == IFL_STRESS_END && stop_load) {
		err = k_sem_take(&stress_load_done_sem, K_MSEC(100));
		if (err != 0) {
			key = k_spin_lock(&state_lock);
			state.receiving = true;
			k_spin_unlock(&state_lock, key);
			LOG_ERR("IFL stress load did not stop: %d", err);
			goto out;
		}
	}
	ifl_uart_verify_queue_get(&queue, action == IFL_STRESS_END);
	key = k_spin_lock(&state_lock);
	if (action == IFL_STRESS_END) {
		state.queue = queue;
	}
	snapshot = state;
	k_spin_unlock(&state_lock, key);
	if (!snapshot.receiving) {
		queue = snapshot.queue;
	}
	response[1] = (snapshot.receiving ? 1U : 0U) |
		      (snapshot.sending ? 2U : 0U) | (snapshot.loading ? 4U : 0U);
	sys_put_le32(snapshot.sent, response + 2U);
	sys_put_le32(snapshot.send_ms, response + 6U);
	sys_put_le32((uint32_t)snapshot.send_error, response + 10U);
	sys_put_le32(snapshot.received, response + 14U);
	sys_put_le32(snapshot.sequence_errors, response + 18U);
	sys_put_le32(snapshot.payload_errors, response + 22U);
	sys_put_le32(snapshot.parser_errors, response + 26U);
	sys_put_le32(snapshot.max_delay_us, response + 30U);
	sys_put_le32(queue.peak, response + 34U);
	sys_put_le64(queue.loss_count, response + 38U);
	sys_put_le32(snapshot.load_runs, response + 46U);
	sys_put_le64(snapshot.load_busy_us, response + 50U);
out:
	k_mutex_unlock(&stress_control_mutex);
	return err;
}
