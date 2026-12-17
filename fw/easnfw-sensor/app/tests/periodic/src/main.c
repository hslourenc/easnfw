/**
 * @file main.c
 * @brief Test periodic acquisition behavior.
 */
#include "acquisition.h"
#include "error_handling/error_handling.h"
#include "ifl/ifl.h"
#include "periodic_acquisition.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

static atomic_t stopped;
static atomic_t utc_calls;
static atomic_t captures;
static atomic_t reports;
static atomic_t paused;
static atomic_t paused_attempts;
static int64_t capture_times[4];
K_SEM_DEFINE(fatal_reported, 0, 1);

/** @brief Provide the acquisition is stopped test fixture. */
bool acquisition_is_stopped(void)
{
	return atomic_get(&stopped) != 0;
}

/** @brief Provide the acquisition is paused test fixture. */
bool acquisition_is_paused(void)
{
	return atomic_get(&paused) != 0;
}

/** @brief Provide the acquisition stop test fixture. */
void acquisition_stop(void)
{
	atomic_set(&stopped, 1);
}

/** @brief Provide the ifl cloud status get test fixture. */
int ifl_cloud_status_get(struct cloud_connectivity_status *status, struct ifl_tx_result *result)
{
	ARG_UNUSED(result);
	if (atomic_inc(&utc_calls) == 0) {
		return -EIO;
	}
	*status = (struct cloud_connectivity_status) {
		.utc_valid = true,
		.utc_ms = 1700000000000LL,
		.utc_source = IFL_UTC_SOURCE_NTP,
	};
	return 0;
}

/** @brief Provide the acquisition capture with source test fixture. */
int acquisition_capture_with_source(enum record_store_area area, uint64_t utc_ms,
				    enum ifl_utc_source utc_source, uint32_t duration_seconds,
				    struct record_metadata *metadata)
{
	int index;

	ARG_UNUSED(metadata);
	zassert_equal(area, RECORD_STORE_PRODUCT);
	zassert_equal(utc_ms, 1700000000000ULL);
	zassert_equal(utc_source, IFL_UTC_SOURCE_NTP);
	zassert_equal(duration_seconds, CONFIG_EASNFW_TRACK_LEN_SECONDS);
	if (atomic_get(&paused)) {
		atomic_inc(&paused_attempts);
		return -EAGAIN;
	}
	index = atomic_inc(&captures);
	zassert_true(index < ARRAY_SIZE(capture_times));
	capture_times[index] = k_uptime_get();
	if (index == 0) {
		return -EBUSY;
	}
	if (index == 3) {
		return -ENOSPC;
	}
	return 0;
}

/** @brief Provide the error handling report test fixture. */
int error_handling_report(enum easnfw_error error)
{
	atomic_inc(&reports);
	if (error == ERR_ACQUISITION_BLOCKED) {
		acquisition_stop();
		k_sem_give(&fatal_reported);
	} else {
		zassert_equal(error, ERR_ACQUISITION_BUSY);
	}
	return 0;
}

ZTEST(periodic, test_retry_interval_track_interval_and_stop)
{
	atomic_set(&paused, 1);
	zassert_ok(periodic_acquisition_start());
	zassert_equal(periodic_acquisition_start(), -EALREADY);
	for (int i = 0; i < 500 && atomic_get(&paused_attempts) == 0; ++i) {
		k_sleep(K_MSEC(10));
	}
	zassert_true(atomic_get(&paused_attempts) > 0);
	zassert_equal(atomic_get(&reports), 0);
	zassert_equal(atomic_get(&captures), 0);
	atomic_set(&paused, 0);
	zassert_ok(k_sem_take(&fatal_reported, K_SECONDS(14)));
	zassert_equal(atomic_get(&reports), 2);
	zassert_true(capture_times[1] - capture_times[0] >=
		     CONFIG_EASNFW_UTC_SYNC_RETRY_SECONDS * 1000);
	zassert_true(capture_times[2] - capture_times[1] >=
		     CONFIG_EASNFW_INTER_TRACK_INTERVAL_SECONDS * 1000);
	k_sleep(K_SECONDS(CONFIG_EASNFW_INTER_TRACK_INTERVAL_SECONDS + 1));
	zassert_equal(atomic_get(&captures), 4);
}

ZTEST_SUITE(periodic, NULL, NULL, NULL, NULL, NULL);
