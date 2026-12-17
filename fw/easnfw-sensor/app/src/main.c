/**
 * @file main.c
 * @brief EASNFW-SENSOR application startup and peer coordination.
 */
#include "acquisition.h"
#include "cloud_readiness.h"
#include "error_handling/error_handling.h"
#include "initialization/initialization.h"
#include "mass_storage.h"
#include "sensors.h"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_sensor_main, LOG_LEVEL_INF);

void error_handling_on_fatal(void)
{
	acquisition_stop();
}

int ifl_stop_acquisition(void)
{
	acquisition_stop();
	return 0;
}

/**
 * @brief Initialize EASNFW-SENSOR and confirm its locally healthy image.
 *
 * @return 0 on success, or the image confirmation error.
 */
int main(void)
{
	int err = init_run(INIT_COMPONENT_SENSOR);

	if (err != 0) {
		return err;
	}
	err = mass_storage_init();
	if (err != 0 && error_handling_report(ERR_MASS_STORAGE_INIT_FAILED) != 0) {
		LOG_ERR("Failed to report mass-storage initialization error");
	}
	if (err != 0) {
		return err;
	}
	err = sensors_init();
	if (err != 0 && error_handling_report(ERR_SENSORS_INIT_FAILED) != 0) {
		LOG_ERR("Failed to report sensors initialization error");
	}
	if (err != 0) {
		return err;
	}
	err = cloud_readiness_start();
	if (err != 0) {
		LOG_ERR("Failed to start EASNFW-CLOUD readiness polling: %d", err);
		return err;
	}
	return init_confirm_image();
}