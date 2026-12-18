/**
 * @file resource_monitor.h
 * @brief Identify workers in natural verification resource reports.
 */
#ifndef EASNFW_RESOURCE_MONITOR_H
#define EASNFW_RESOURCE_MONITOR_H

#include <zephyr/kernel.h>

/**
 * @brief Name a worker for diagnostics, without affecting other image types.
 *
 * Naming failures are logged and do not prevent the worker from running.
 *
 * @param thread Initialized worker thread.
 * @param name Diagnostic name, copied by Zephyr.
 */
#ifdef CONFIG_EASNFW_IMG_TYPE_NATURAL
void resource_monitor_name_thread(k_tid_t thread, const char *name);
#else
static inline void resource_monitor_name_thread(k_tid_t thread, const char *name)
{
	ARG_UNUSED(thread);
	ARG_UNUSED(name);
}
#endif

#endif
