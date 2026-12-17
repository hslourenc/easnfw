/**
 * @file diagnostic_context.c
 * @brief Provide the shared diagnostic context for EASNFW-SENSOR.
 */
#include "error_handling/diagnostic_store.h"

#include "acquisition.h"
#include "cloud_readiness.h"
#include "mass_storage.h"
#include "sensors.h"

void diagnostic_context_get(struct diagnostic_context *context)
{
	context->component = DIAGNOSTIC_COMPONENT_SENSOR;
	context->sensor.mass_storage_state = mass_storage_state_get();
	context->sensor.sensors_state = sensors_state_get();
	context->sensor.cloud_readiness_state = cloud_readiness_get();
	context->sensor.acquisition_stopped = acquisition_is_stopped();
}
