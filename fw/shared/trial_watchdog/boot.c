/**
 * @file boot.c
 * @brief Configure the bootloader trial watchdog contract.
 */
#include "configuration.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/** @brief Start the trial watchdog before MCUboot selects an application. */
static int trial_watchdog_start(void)
{
	const struct device *const device = DEVICE_DT_GET(DT_ALIAS(watchdog0));
	NRF_WDT_Type *const registers = (NRF_WDT_Type *)DT_REG_ADDR(DT_ALIAS(watchdog0));
	const struct wdt_timeout_cfg config = {
		.flags = WDT_FLAG_RESET_SOC,
		.window = {.min = 0, .max = CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS},
	};
	int err;

	if (!device_is_ready(device)) {
		printk("Trial watchdog device is not ready\n");
		k_panic();
	}
	if (nrf_wdt_started_check(registers)) {
		if (!trial_watchdog_configuration_valid(registers)) {
			printk("Incompatible running trial watchdog\n");
			k_panic();
		}
		nrf_wdt_reload_request_set(registers, NRF_WDT_RR0);
		return 0;
	}
	err = wdt_install_timeout(device, &config);
	if (err != 0) {
		printk("Trial watchdog channel setup failed: %d\n", err);
		k_panic();
	}
	err = wdt_setup(device, WDT_OPT_PAUSE_HALTED_BY_DBG);
	if (err != 0) {
		printk("Trial watchdog setup failed: %d\n", err);
		k_panic();
	}
	return 0;
}

SYS_INIT(trial_watchdog_start, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
