/**
 * @file sensor_startup.c
 * @brief Test EASNFW-SENSOR startup sequencing.
 */
#include "error_handling/error_handling.h"
#include "error_handling/diagnostic_store.h"
#include "initialization/initialization.h"
#include "cloud_readiness.h"
#include "mass_storage.h"
#include "sensors.h"

#include <errno.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

int sensor_app_main(void);
int __real_init_run(enum init_component component);
int __real_mass_storage_init(void);
int __real_error_handling_report(enum easnfw_error error);
int __real_sensors_init(void);
int __real_cloud_readiness_start(void);

static bool startup_test;
static int init_result;
static int storage_result;
static int sensors_result;
static int report_result;
static unsigned int storage_calls;
static unsigned int sensors_calls;
static unsigned int report_calls;
static unsigned int readiness_calls;
static enum easnfw_error expected_error;
unsigned int sensor_stop_calls;
extern bool cloud_startup_test;
extern int cloud_startup_init_result;
extern atomic_t test_confirmation_calls;
extern atomic_t test_confirmation_result;
extern atomic_t test_watchdog_result;

void sensor_diagnostic_context_get(struct diagnostic_context *context);
void test_set_fatal_latched(bool latched);
void test_set_fatal_query_error(int error);
int test_modem_init_failure_report(void);

/** @brief Provide the acquisition stop test fixture. */
void acquisition_stop(void)
{
	sensor_stop_calls++;
}

/** @brief Provide the acquisition is stopped test fixture. */
bool acquisition_is_stopped(void)
{
	return sensor_stop_calls != 0;
}

ZTEST(sensor_startup, test_diagnostic_context)
{
	struct diagnostic_context context = {0};

	sensor_diagnostic_context_get(&context);
	zassert_equal(context.component, DIAGNOSTIC_COMPONENT_SENSOR);
	zassert_equal(context.sensor.mass_storage_state, mass_storage_state_get());
	zassert_equal(context.sensor.sensors_state, sensors_state_get());
	zassert_equal(context.sensor.cloud_readiness_state, cloud_readiness_get());
	zassert_equal(context.sensor.acquisition_stopped, acquisition_is_stopped());
}

/** @brief Provide the test wrapper for init run. */
int __wrap_init_run(enum init_component component)
{
	if (cloud_startup_test) {
		zassert_equal(component, INIT_COMPONENT_CLOUD);
		return cloud_startup_init_result;
	}
	if (!startup_test) {
		return __real_init_run(component);
	}
	zassert_equal(component, INIT_COMPONENT_SENSOR);
	return init_result;
}

/** @brief Provide the test wrapper for mass storage init. */
int __wrap_mass_storage_init(void)
{
	if (!startup_test) {
		return __real_mass_storage_init();
	}
	storage_calls++;
	return storage_result;
}

/** @brief Provide the test wrapper for error handling report. */
int __wrap_error_handling_report(enum easnfw_error error)
{
	if (error == ERR_MODEM_INIT_FAILED) {
		return test_modem_init_failure_report();
	}
	if (!startup_test) {
		return __real_error_handling_report(error);
	}
	zassert_equal(error, expected_error);
	report_calls++;
	return report_result;
}

/** @brief Provide the test wrapper for sensors init. */
int __wrap_sensors_init(void)
{
	if (!startup_test) {
		return __real_sensors_init();
	}
	sensors_calls++;
	return sensors_result;
}

/** @brief Provide the test wrapper for cloud readiness start. */
int __wrap_cloud_readiness_start(void)
{
	if (!startup_test) {
		return __real_cloud_readiness_start();
	}
	readiness_calls++;
	return 0;
}

ZTEST(sensor_startup, test_storage_mount_and_error_reporting)
{
	startup_test = true;
	atomic_clear(&test_confirmation_calls);
	atomic_clear(&test_confirmation_result);
	init_result = -ENODEV;
	zassert_equal(sensor_app_main(), -ENODEV);
	zassert_equal(storage_calls, 0);
	zassert_equal(atomic_get(&test_confirmation_calls), 0);

	init_result = 0;
	storage_result = -EIO;
	expected_error = ERR_MASS_STORAGE_INIT_FAILED;
	zassert_equal(sensor_app_main(), -EIO);
	zassert_equal(storage_calls, 1);
	zassert_equal(sensors_calls, 0);
	zassert_equal(report_calls, 1);

	report_result = -ENOSPC;
	zassert_equal(sensor_app_main(), -EIO);
	zassert_equal(report_calls, 2);

	storage_result = 0;
	sensors_result = -ENODEV;
	expected_error = ERR_SENSORS_INIT_FAILED;
	zassert_equal(sensor_app_main(), -ENODEV);
	zassert_equal(sensors_calls, 1);
	zassert_equal(report_calls, 3);
	zassert_equal(atomic_get(&test_confirmation_calls), 0);

	sensors_result = 0;
	zassert_ok(sensor_app_main());
	zassert_equal(storage_calls, 4);
	zassert_equal(sensors_calls, 2);
	zassert_equal(report_calls, 3);
	zassert_equal(readiness_calls, 1);
	zassert_equal(atomic_get(&test_confirmation_calls), 1);

	test_set_fatal_latched(true);
	zassert_equal(sensor_app_main(), -ECANCELED);
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	test_set_fatal_latched(false);
	test_set_fatal_query_error(-EIO);
	zassert_equal(sensor_app_main(), -EIO);
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	test_set_fatal_query_error(0);
	atomic_set(&test_watchdog_result, -EINVAL);
	zassert_equal(sensor_app_main(), -EINVAL);
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	atomic_clear(&test_watchdog_result);
	atomic_set(&test_confirmation_result, -EIO);
	zassert_equal(sensor_app_main(), -EIO);
	zassert_equal(atomic_get(&test_confirmation_calls), 2);
	atomic_clear(&test_confirmation_result);
	startup_test = false;
}

ZTEST_SUITE(sensor_startup, NULL, NULL, NULL, NULL, NULL);
