/**
 * @file configuration.h
 * @brief Trial watchdog configuration shared with the bootloader.
 */
#ifndef EASNFW_TRIAL_WATCHDOG_CONFIGURATION_H
#define EASNFW_TRIAL_WATCHDOG_CONFIGURATION_H

#include <hal/nrf_wdt.h>
#include <stdbool.h>
#include <stdint.h>

/** @brief Check the shared MCUboot and application watchdog configuration. */
static inline bool trial_watchdog_configuration_valid(NRF_WDT_Type *registers)
{
	if (!nrf_wdt_started_check(registers) ||
	    !nrf_wdt_reload_request_enable_check(registers, NRF_WDT_RR0) ||
	    nrf_wdt_reload_value_get(registers) !=
		    ((uint64_t)CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS * 32768U) / 1000U ||
	    (nrf_wdt_behaviour_get(registers) &
	     (NRF_WDT_BEHAVIOUR_RUN_SLEEP_MASK | NRF_WDT_BEHAVIOUR_RUN_HALT_MASK)) !=
		    NRF_WDT_BEHAVIOUR_RUN_SLEEP_MASK) {
		return false;
	}
	for (int i = 1; i < NRF_WDT_CHANNEL_NUMBER; ++i) {
		if (nrf_wdt_reload_request_enable_check(registers, NRF_WDT_RR0 + i)) {
			return false;
		}
	}
	return true;
}

#endif
