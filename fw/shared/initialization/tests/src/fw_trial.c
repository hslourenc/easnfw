/**
 * @file fw_trial.c
 * @brief Test firmware trial initialization and confirmation.
 */
#include "fw_upgrade/trial.h"
#include "fw_upgrade/receiver_protocol.h"
#include "initialization/initialization.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/drivers/flash/flash_simulator.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

extern atomic_t test_confirmation_calls;
extern atomic_t test_confirmation_result;

/** @brief Force flash write to fail in the test. */
static int fail_flash_write(const struct device *dev, off_t offset, uint8_t data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(offset);
	ARG_UNUSED(data);
	return -EIO;
}

ZTEST(fw_trial, test_trial_outcomes_and_corruption)
{
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_flash_write};
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {1};
	const uint8_t other_id[FW_RECEIVER_ID_SIZE] = {2};
	const struct fw_image_version previous = {.major = 1};
	const struct fw_image_version candidate = {.major = 2, .revision = 3, .build = 4};
	const struct fw_image_version unexpected = {.major = 3};
	struct fw_trial trial;
	uint8_t saved[44];
	uint8_t corrupt[44];
	uint8_t response[FW_RECEIVER_RESPONSE_SIZE];
	const uint8_t request = FW_RECEIVER_TRIAL_STATUS;
	int operation_error;

	zassert_ok(nvs_store_init());
	zassert_ok(fw_trial_prepare(id, &previous, &candidate));
	zassert_ok(fw_trial_prepare(id, &previous, &candidate));
	zassert_equal(fw_trial_prepare(other_id, &previous, &candidate), -EBUSY);
	zassert_equal(fw_trial_cancel(other_id), -ESTALE);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	zassert_equal(fw_trial_observe(&unexpected, true), -ESTALE);
	zassert_ok(fw_trial_observe(&previous, false));
	atomic_clear(&test_confirmation_calls);
	atomic_clear(&test_confirmation_result);
	zassert_ok(init_confirm_image());
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	zassert_ok(fw_trial_observe(&candidate, false));
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	zassert_ok(fw_receiver_protocol_handle(&request, 1, response));
	zassert_ok(fw_receiver_trial_decode(response, sizeof(response), &trial, &operation_error));
	zassert_equal(operation_error, 0);
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	zassert_mem_equal(trial.session_id, id, sizeof(id));
	zassert_equal(trial.candidate.revision, 3);
	response[1] = FW_TRIAL_NOT_INSTALLED + 1;
	zassert_equal(fw_receiver_trial_decode(response, sizeof(response), &trial, &operation_error),
		      -EINVAL);
	zassert_ok(fw_trial_observe(&candidate, true));
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_CONFIRMED);
	zassert_equal(fw_trial_cancel(id), -EALREADY);
	zassert_equal(trial.candidate.revision, 3);
	zassert_equal(trial.candidate.build, 4);

	zassert_ok(fw_trial_prepare(other_id, &previous, &candidate));
	zassert_ok(fw_trial_observe(&previous, true));
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_NOT_INSTALLED);

	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_equal(fw_trial_prepare(id, &previous, &candidate), -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_NOT_INSTALLED);
	zassert_ok(fw_trial_prepare(id, &previous, &candidate));
	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_equal(fw_trial_observe(&candidate, true), -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	zassert_ok(fw_trial_observe(&candidate, true));

	zassert_ok(nvs_store_read(NVS_STORE_UPDATE_TRIAL, saved, sizeof(saved)));
	memcpy(corrupt, saved, sizeof(corrupt));
	corrupt[8] ^= 1U;
	zassert_ok(nvs_store_write(NVS_STORE_UPDATE_TRIAL, corrupt, sizeof(corrupt)));
	zassert_equal(fw_trial_get(&trial), -EBADMSG);
	zassert_ok(fw_receiver_protocol_handle(&request, 1, response));
	zassert_ok(fw_receiver_trial_decode(response, sizeof(response), &trial, &operation_error));
	zassert_equal(operation_error, -EBADMSG);
	zassert_equal(fw_trial_prepare(id, &previous, &candidate), -EBADMSG);
	atomic_clear(&test_confirmation_calls);
	atomic_clear(&test_confirmation_result);
	zassert_equal(init_confirm_image(), -EBADMSG);
	zassert_equal(atomic_get(&test_confirmation_calls), 0);
	zassert_ok(nvs_store_write(NVS_STORE_UPDATE_TRIAL, saved, sizeof(saved)));

	zassert_ok(fw_trial_prepare(id, &candidate, &previous));
	zassert_ok(init_confirm_image());
	zassert_equal(atomic_get(&test_confirmation_calls), 1);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_CONFIRMED);
}

ZTEST_SUITE(fw_trial, NULL, NULL, NULL, NULL, NULL);
