#include "fw_upgrade.h"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_sensor, LOG_LEVEL_INF);

/**
 * @brief Report the reset event and confirm the running image.
 *
 * @return 0 on success, or the image confirmation error.
 */
int main(void)
{
	int err;

	LOG_INF("EASNFW-CLI:EVT:BEGIN EVTNAME=EASNFW-SENSOR_Reset EASNFW-CLI:EVT:END");
	err = fw_upgrade_confirm();
	if (err != 0) {
		LOG_ERR("Failed to confirm running image: %d", err);
		return err;
	}
	return 0;
}