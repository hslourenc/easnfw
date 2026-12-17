/**
 * @file mutexes.h
 * @brief Declare shared firmware mutexes.
 */
#ifndef EASNFW_MUTEXES_H
#define EASNFW_MUTEXES_H

#include <zephyr/kernel.h>

/** Serializes synchronous IFL requests. */
extern struct k_mutex ifl_sync_tx_mutex;
/** Serializes frame transmissions on the IFL UART. */
extern struct k_mutex ifl_uart_tx_mutex;

#endif
