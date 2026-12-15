#include "mock_delivery_service.h"

#include "connectivity.h"

#include <errno.h>
#include <zephyr/kernel.h>

K_MUTEX_DEFINE(mock_delivery_mutex);
static struct mock_delivery delivery;

int cloud_backend_delivery_request(const uint8_t *request, size_t length,
				uint8_t response[MOCK_DELIVERY_RESPONSE_SIZE])
{
	struct cloud_connectivity_status status;
	bool online;
	int err;

	if (k_mutex_lock(&mock_delivery_mutex, K_NO_WAIT) != 0) {
		return -EBUSY;
	}
	online = cloud_connectivity_get(&status) == 0 &&
		 status.state == CLOUD_CONNECTIVITY_REGISTERED;
	err = mock_delivery_process(&delivery, request, length, online,
				    (uint64_t)k_uptime_get(), response);
	k_mutex_unlock(&mock_delivery_mutex);
	return err;
}
