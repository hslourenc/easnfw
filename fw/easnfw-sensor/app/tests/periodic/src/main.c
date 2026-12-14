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
static int64_t capture_times[4];
K_SEM_DEFINE(fatal_reported, 0, 1);

bool acquisition_is_stopped(void)
{
	return atomic_get(&stopped) != 0;
}

void acquisition_stop(void)
{
	atomic_set(&stopped, 1);
}

int ifl_cloud_status_get(struct cloud_connectivity_status *status, struct ifl_tx_result *result)
{
	ARG_UNUSED(result);
	if (atomic_inc(&utc_calls) == 0) {
		return -EIO;
	}
	*status = (struct cloud_connectivity_status) {
		.utc_valid = true,
		.utc_ms = 1700000000000LL,
	};
	return 0;
}

int acquisition_capture(enum record_store_area area, uint64_t utc_ms, uint32_t duration_seconds,
			struct record_metadata *metadata)
{
	int index = atomic_inc(&captures);

	ARG_UNUSED(metadata);
	zassert_equal(area, RECORD_STORE_PRODUCT);
	zassert_equal(utc_ms, 1700000000000ULL);
	zassert_equal(duration_seconds, CONFIG_EASNFW_TRACK_LEN_SECONDS);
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
	zassert_ok(periodic_acquisition_start());
	zassert_equal(periodic_acquisition_start(), -EALREADY);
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
