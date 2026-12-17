/**
 * @file semaphores.h
 * @brief Declare shared firmware semaphores.
 */
#ifndef EASNFW_SEMAPHORES_H
#define EASNFW_SEMAPHORES_H

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

/** Gate held until IFL initialization succeeds or fails. */
struct ifl_startup_gate {
	struct k_sem sem;
	atomic_t succeeded;
};

/** Signals a terminal event for the active IFL UART transmission. */
extern struct k_sem ifl_uart_tx_event_sem;

#endif
