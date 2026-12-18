/**
 * @file error_policy.c
 * @brief Apply fatal-error and verification error policies.
 */
#include "error_policy.h"

#include "diagnostic_store.h"
#include "ifl/ifl.h"
#include "reset_store.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(easnfw_error_policy, LOG_LEVEL_INF);

__weak int error_handling_publish_diagnostic(const struct error_diagnostic *snapshot,
					     int persist_error)
{
	ARG_UNUSED(snapshot);
	ARG_UNUSED(persist_error);
	return -ENOTSUP;
}

int error_policy_get(enum easnfw_error error, enum error_policy *policy)
{
	if (policy == NULL || error < 0 || error >= ERR_COUNT) {
		return -EINVAL;
	}
	switch (error) {
	case ERR_NVS_INIT_FAILED:
	case ERR_ACQUISITION_BLOCKED:
	case ERR_MODEM_INIT_FAILED:
		*policy = ERROR_POLICY_FATAL_DIAGNOSTIC;
		break;
	case ERR_IFL_INIT_FAILED:
	case ERR_IFL_RX_UART_ENABLE_FAILED:
	case ERR_MASS_STORAGE_INIT_FAILED:
	case ERR_SENSORS_INIT_FAILED:
	case ERR_ACQUISITION_FAILED:
		*policy = ERROR_POLICY_FATAL_RESET;
		break;
	case ERR_PEER_HANDSHAKE_FAILED:
	case ERR_IFL_RX_FRAME_INVALID_CRC:
	case ERR_IFL_TX_THREAD_UNEXPECTED_ACK:
	case ERR_IFL_TX_THREAD_UNEXPECTED_RSP:
	case ERR_IFL_TX_REQUEST_ID_FAILED:
	case ERR_IFL_UART_TX_MUTEX_TIMEOUT:
	case ERR_IFL_UART_TX_FAILED:
	case ERR_IFL_UART_TX_UNAVAILABLE:
	case ERR_IFL_RX_THREAD_UNKNOWN_FRAME_TYPE:
	case ERR_IFL_RX_FRAME_INVALID:
	case ERR_IFL_RX_CHUNK_QUEUE_FULL:
	case ERR_IFL_RX_MSGQ_FULL:
	case ERR_IFL_RX_ORDER_EXHAUSTED:
	case ERR_IFL_RX_UART_ERROR:
	case ERR_ACQUISITION_BUSY:
		*policy = ERROR_POLICY_NONFATAL;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

/** @brief Apply the fatal-error policy. */
static int handle_fatal(enum easnfw_error error, bool verification)
{
	struct error_diagnostic snapshot;
	enum error_policy policy;
	uint64_t uptime_ms = (uint64_t)k_uptime_get();
	bool allowed = false;
	int err;
	int persist_err;
	int reset_err = 0;

	err = error_policy_get(error, &policy);
	if (err != 0 || policy == ERROR_POLICY_NONFATAL) {
		LOG_ERR("Invalid fatal error: %d", (int)error);
		return -EINVAL;
	}
	error_handling_notify_peer();
	if (policy == ERROR_POLICY_FATAL_RESET) {
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
		err = verification ?
			reset_store_verification_prepare(uptime_ms, CONFIG_BOUNDED_RESET_MIN_INTERVAL,
							 (uint32_t)error, &allowed) :
			reset_store_prepare(uptime_ms, CONFIG_BOUNDED_RESET_MIN_INTERVAL,
					    (uint32_t)error, &allowed);
#else
		err = reset_store_prepare(uptime_ms, CONFIG_BOUNDED_RESET_MIN_INTERVAL,
					  (uint32_t)error, &allowed);
#endif
		if (err != 0) {
			LOG_ERR("Cannot persist recovery reset: %d", err);
			reset_err = err;
		} else if (allowed) {
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
			if (verification && !error_handling_verification_is_current(error)) {
				return -ECANCELED;
			}
#endif
			LOG_ERR("Resetting after fatal error %d", (int)error);
			error_policy_reboot();
			LOG_ERR("Recovery reset returned unexpectedly");
			if (verification) {
				return -EIO;
			}
		} else {
			LOG_ERR("Recovery reset limit reached");
			reset_err = -EAGAIN;
		}
	}
	snapshot = (struct error_diagnostic) {
		.error = error,
		.uptime_ms = uptime_ms,
		.ifl_status = ifl_init_status_get(),
	};
	diagnostic_context_get(&snapshot.context);
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	err = verification ? diagnostic_store_write_verification(&snapshot) :
			     diagnostic_store_write(&snapshot);
#else
	err = diagnostic_store_write(&snapshot);
#endif
	if (err != 0) {
		LOG_ERR("Cannot persist fatal diagnostic snapshot: %d", err);
	}
	persist_err = err;
	err = error_handling_publish_diagnostic(&snapshot, persist_err);
	if (err != 0) {
		LOG_ERR("Cannot queue fatal debug payload: %d", err);
	}
	return persist_err != 0 ? persist_err : (verification ? reset_err : 0);
}

void error_policy_handle_fatal(enum easnfw_error error)
{
	(void)handle_fatal(error, false);
}

#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
int error_policy_handle_verification_fatal(enum easnfw_error error)
{
	return handle_fatal(error, true);
}
#endif
