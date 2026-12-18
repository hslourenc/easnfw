/**
 * @file resource_monitor.c
 * @brief Report natural verification stack, CPU and memory-pool usage.
 */
#include "resource_monitor.h"

#include <inttypes.h>
#include <zephyr/debug/thread_analyzer.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/sys_heap.h>

LOG_MODULE_REGISTER(easnfw_resources, LOG_LEVEL_INF);

/** Time between resource reports, in seconds. */
#define RESOURCE_REPORT_INTERVAL_SECONDS 60
/** Stack size for the low-priority reporting thread, in bytes. */
#define RESOURCE_REPORT_STACK_SIZE 2048

BUILD_ASSERT(!IS_ENABLED(CONFIG_SMP), "Heap snapshots require a single application CPU");

void resource_monitor_name_thread(k_tid_t thread, const char *name)
{
	int err = k_thread_name_set(thread, name);

	if (err != 0) {
		LOG_WRN("Cannot name thread %p (%s): %d", (void *)thread, name, err);
	}
}

/** @brief Snapshot every registered sys_heap without holding IRQs during logging. */
static void report_heaps(void)
{
	struct sys_heap **heaps;
	unsigned int key = irq_lock();
	int count = sys_heap_array_get(&heaps);

	irq_unlock(key);
	if (count < 0) {
		LOG_ERR("Cannot enumerate heaps: %d", count);
		return;
	}
	if (count == CONFIG_SYS_HEAP_ARRAY_SIZE) {
		LOG_WRN("Heap registry full; resource report may omit heaps");
	}
	for (int i = 0; i < count; ++i) {
		struct sys_memory_stats stats;
		int err;

		/* sys_heap has no internal lock; three counters need a coherent UP snapshot. */
		key = irq_lock();
		err = sys_heap_runtime_stats_get(heaps[i], &stats);
		irq_unlock(key);
		if (err != 0) {
			LOG_WRN("Cannot read heap %p: %d", (void *)heaps[i], err);
			continue;
		}
		LOG_INF("RESOURCE_HEAP id=%p allocated=%zu free=%zu peak=%zu",
			(void *)heaps[i], stats.allocated_bytes, stats.free_bytes,
			stats.max_allocated_bytes);
	}
}

/** @brief Report usage and lifetime high-water marks of statically defined slabs. */
static void report_slabs(void)
{
	STRUCT_SECTION_FOREACH(k_mem_slab, slab) {
		struct sys_memory_stats stats;
		int err = k_mem_slab_runtime_stats_get(slab, &stats);

		if (err != 0) {
			LOG_WRN("Cannot read slab %p: %d", (void *)slab, err);
			continue;
		}
		LOG_INF("RESOURCE_SLAB id=%p block_size=%zu allocated=%zu free=%zu peak=%zu",
			(void *)slab, slab->info.block_size, stats.allocated_bytes,
			stats.free_bytes, stats.max_allocated_bytes);
	}
}

/** @brief Run interruptible resource scans below application worker priorities. */
static void resource_monitor_entry(void *arg1, void *arg2, void *arg3)
{
	uint32_t sequence = 0;

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	for (;;) {
		k_sleep(K_SECONDS(RESOURCE_REPORT_INTERVAL_SECONDS));
		LOG_INF("RESOURCE_REPORT seq=%" PRIu32 " uptime_ms=%" PRId64,
			sequence++, k_uptime_get());
		thread_analyzer_print(0);
		report_heaps();
		report_slabs();
	}
}

K_THREAD_DEFINE(resource_monitor, RESOURCE_REPORT_STACK_SIZE, resource_monitor_entry,
		NULL, NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, 0);
