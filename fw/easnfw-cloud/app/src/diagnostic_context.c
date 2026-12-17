/**
 * @file diagnostic_context.c
 * @brief Provide the shared diagnostic context for EASNFW-CLOUD.
 */
#include "error_handling/diagnostic_store.h"

#include "connectivity.h"

void diagnostic_context_get(struct diagnostic_context *context)
{
	struct cloud_connectivity_status status = {0};
	int err = cloud_connectivity_get(&status);

	context->component = DIAGNOSTIC_COMPONENT_CLOUD;
	context->cloud.connectivity_state = status.state;
	context->cloud.connectivity_error = status.error;
	context->cloud.utc_valid = status.utc_valid;
	context->cloud.status_error = err;
}
