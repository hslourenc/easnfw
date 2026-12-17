/**
 * @file application.h
 * @brief Application-side trial watchdog interface.
 */
#ifndef EASNFW_TRIAL_WATCHDOG_APPLICATION_H
#define EASNFW_TRIAL_WATCHDOG_APPLICATION_H

/**
 * @brief Check that the MCUboot-started watchdog matches this application.
 *
 * @return 0 if compatible, or a negative error code.
 */
int trial_watchdog_check(void);

#endif
