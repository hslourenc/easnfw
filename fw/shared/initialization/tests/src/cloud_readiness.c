/**
 * @file cloud_readiness.c
 * @brief Test EASNFW-SENSOR cloud-readiness initialization.
 */
#include "cloud_readiness.h"
#include "ifl/ifl.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

int __real_ifl_cloud_status_get(struct cloud_connectivity_status *status,
				struct ifl_tx_result *result);

static atomic_t readiness_test;
static atomic_t attempts;
static atomic_t queue_attempts;
static atomic_t scheduling_attempts;
static atomic_t acquisition_attempts;
static atomic_t delivery_attempts;
K_SEM_DEFINE(poll_completed, 0, 4);
K_SEM_DEFINE(power_on_completed, 0, 1);

/** @brief Provide the sensor power on queue test fixture. */
int sensor_power_on_queue(void)
{
	zassert_true(atomic_get(&attempts) >= 4);
	zassert_equal(cloud_readiness_get(), CLOUD_READINESS_REACHED);
	return atomic_inc(&queue_attempts) == 0 ? -EIO : 0;
}

/** @brief Provide the sensor power on poll test fixture. */
int sensor_power_on_poll(void)
{
	zassert_true(atomic_get(&queue_attempts) >= 2);
	zassert_true(atomic_get(&scheduling_attempts) >= 2);
	zassert_true(atomic_get(&acquisition_attempts) >= 2);
	if (atomic_inc(&delivery_attempts) == 0) {
		return -EIO;
	}
	k_sem_give(&power_on_completed);
	return 0;
}

/** @brief Provide the record delivery start test fixture. */
int record_delivery_start(void)
{
	zassert_true(atomic_get(&queue_attempts) >= 2);
	return atomic_inc(&scheduling_attempts) == 0 ? -EIO : 0;
}

/** @brief Provide the periodic acquisition start test fixture. */
int periodic_acquisition_start(void)
{
	zassert_true(atomic_get(&scheduling_attempts) >= 2);
	return atomic_inc(&acquisition_attempts) == 0 ? -EIO : 0;
}

/** @brief Provide the test wrapper for ifl cloud status get. */
int __wrap_ifl_cloud_status_get(struct cloud_connectivity_status *status,
				struct ifl_tx_result *result)
{
	atomic_val_t attempt;

	if (!atomic_get(&readiness_test)) {
		return __real_ifl_cloud_status_get(status, result);
	}
	attempt = atomic_inc(&attempts);
	*status = (struct cloud_connectivity_status) {
		.state = attempt < 2 ? CLOUD_CONNECTIVITY_SEARCHING :
				       CLOUD_CONNECTIVITY_REGISTERED,
		.utc_valid = attempt >= 3,
		.utc_ms = attempt >= 3 ? 1700000000000LL : 0,
	};
	k_sem_give(&poll_completed);
	return attempt == 0 ? -EIO : 0;
}

ZTEST(cloud_readiness, test_retries_until_registered_with_utc)
{
	atomic_set(&readiness_test, 1);
	zassert_equal(cloud_readiness_get(), CLOUD_READINESS_NOT_STARTED);
	zassert_ok(cloud_readiness_start());
	for (int i = 0; i < 3; i++) {
		zassert_ok(k_sem_take(&poll_completed, K_SECONDS(2)));
		zassert_equal(cloud_readiness_get(), CLOUD_READINESS_WAITING);
		zassert_equal(atomic_get(&queue_attempts), 0);
	}
	zassert_ok(k_sem_take(&poll_completed, K_SECONDS(2)));
	for (int i = 0; i < 10 && cloud_readiness_get() != CLOUD_READINESS_REACHED; i++) {
		k_sleep(K_MSEC(10));
	}
	zassert_equal(cloud_readiness_get(), CLOUD_READINESS_REACHED);
	zassert_equal(cloud_readiness_start(), -EALREADY);
	zassert_ok(k_sem_take(&power_on_completed, K_SECONDS(6)));
	zassert_equal(atomic_get(&queue_attempts), 2);
	zassert_equal(atomic_get(&scheduling_attempts), 2);
	zassert_equal(atomic_get(&acquisition_attempts), 2);
	zassert_equal(atomic_get(&delivery_attempts), 2);
	atomic_set(&readiness_test, 0);
}

ZTEST_SUITE(cloud_readiness, NULL, NULL, NULL, NULL, NULL);
