/**
 * @file application.c
 * @brief Check trial watchdog state in the running application.
 */
#include "application.h"
#include "configuration.h"

#include <errno.h>
#include <zephyr/devicetree.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_trial_watchdog, LOG_LEVEL_INF);

int trial_watchdog_check(void)
{
	NRF_WDT_Type *const registers = (NRF_WDT_Type *)DT_REG_ADDR(DT_ALIAS(watchdog0));

	return trial_watchdog_configuration_valid(registers) ? 0 : -EINVAL;
}

/** @brief Feed only a confirmed image; an unconfirmed trial must finish startup. */
static void trial_watchdog_entry(void *arg1, void *arg2, void *arg3)
{
	NRF_WDT_Type *const registers = (NRF_WDT_Type *)DT_REG_ADDR(DT_ALIAS(watchdog0));

	ARG_UNUSED(arg1);
	ARG_UNUSED(arg2);
	ARG_UNUSED(arg3);
	if (trial_watchdog_check() != 0) {
		LOG_ERR("Trial watchdog is missing or incompatible");
		return;
	}
	for (;;) {
		if (boot_is_img_confirmed()) {
			nrf_wdt_reload_request_set(registers, NRF_WDT_RR0);
		}
		k_sleep(K_MSEC(CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS / 6U));
	}
}

K_THREAD_DEFINE(trial_watchdog_thread, 1024, trial_watchdog_entry, NULL, NULL, NULL, 6, 0, 0);
