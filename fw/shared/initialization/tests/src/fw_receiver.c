/**
 * @file fw_receiver.c
 * @brief Test firmware receiver initialization and lifecycle.
 */
#include "fw_upgrade/receiver.h"
#include "fw_upgrade/receiver_protocol.h"
#include "fw_upgrade/fw_upgrade.h"
#include "fw_upgrade/trial.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/flash/flash_simulator.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

K_THREAD_DEFINE(test_receiver, 2048, fw_receiver_thread_entry, NULL, NULL, NULL, 7, 0, 0);

void test_release_automatic_pending(void);
void test_set_image_confirmed(bool value);
void test_set_secondary_major(uint8_t major);
void test_set_upgrade_request_error(int error);
extern atomic_t test_watchdog_result;
extern struct k_work_delayable fw_receiver_reboot_work;
int real_fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
			  size_t length);
int real_fw_upgrade_cancel(enum fw_upgrade_owner owner);
static const struct fw_image_version version = {.major = 1};

/** @brief Prepare simulated primary and candidate watchdog declarations. */
static void prepare_contract_images(uint8_t image[80])
{
	const struct flash_area *area;

	memset(image, 0, 80);
	sys_put_le32(0x96f3b83dU, image);
	sys_put_le16(32, image + 8);
	sys_put_le16(16, image + 10);
	sys_put_le32(16, image + 12);
	sys_put_le16(0x6908, image + 48);
	sys_put_le16(16, image + 50);
	sys_put_le16(FW_UPGRADE_WATCHDOG_CONTRACT_TLV, image + 52);
	sys_put_le16(8, image + 54);
	image[56] = 1;
	image[57] = FW_UPGRADE_CONTRACT_CLOUD;
	sys_put_le32(CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS, image + 60);
	zassert_ok(flash_area_open(PARTITION_ID(slot0_partition), &area));
	zassert_ok(flash_area_erase(area, 0, area->fa_size));
	zassert_ok(flash_area_write(area, 0, image, 80));
	flash_area_close(area);
}

/** @brief Force trial write to fail in the test. */
static int fail_trial_write(const struct device *dev, off_t offset, uint8_t data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(offset);
	ARG_UNUSED(data);
	return -EIO;
}

/** @brief Wait for phase. */
static void await_phase(enum fw_receiver_phase expected, struct fw_receiver_status *status)
{
	for (int i = 0; i < 500; ++i) {
		zassert_ok(fw_receiver_status_get(status));
		if (status->phase != FW_RECEIVER_BUSY) {
			break;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_equal(status->phase, expected, "receiver error %d", status->error);
}

ZTEST(fw_receiver, test_conflicting_owner_can_cancel_failed_session)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {70};
	const uint8_t image[] = {1, 2, 3, 4};
	struct fw_receiver_status status;

	zassert_ok(real_fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, 0, image, sizeof(image)));
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image), 0,
				     &version));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_equal(status.error, -EBUSY);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	zassert_ok(real_fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, sizeof(image), image,
					 sizeof(image)));
	zassert_ok(real_fw_upgrade_cancel(FW_UPGRADE_OWNER_VERIFICATION));
}

ZTEST(fw_receiver, test_fragment_retry_integrity_and_cancel)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {1};
	const uint8_t wrong[FW_RECEIVER_ID_SIZE] = {2};
	const uint8_t empty[FW_RECEIVER_ID_SIZE] = {0};
	const uint8_t first[] = {1, 2, 3, 4};
	const uint8_t last[] = {5, 6, 7};
	const uint8_t full[] = {1, 2, 3, 4, 5, 6, 7};
	uint8_t contents[8];
	const struct flash_area *area;
	struct fw_receiver_status status;

	zassert_ok(fw_receiver_status_get(&status));
	zassert_equal(status.phase, FW_RECEIVER_IDLE);
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(full),
				     crc32_ieee(full, sizeof(full)), &version));
	zassert_equal(fw_receiver_write(wrong, id, 0, first, sizeof(first)), -ESTALE);
	zassert_equal(fw_receiver_finish(status.boot_id, id), -EAGAIN);
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, first, sizeof(first)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, first, sizeof(first)));
	zassert_equal(status.next_offset, sizeof(first));
	zassert_equal(fw_receiver_write(status.boot_id, id, 0, last, sizeof(last)), -EINVAL);
	zassert_ok(fw_receiver_write(status.boot_id, id, sizeof(first), last, sizeof(last)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_equal(status.next_offset, sizeof(full));
	zassert_ok(flash_area_open(PARTITION_ID(slot1_partition), &area));
	zassert_ok(flash_area_read(area, 0, contents, sizeof(contents)));
	zassert_mem_equal(contents, full, sizeof(full));
	zassert_equal(contents[7], 0xff);
	flash_area_close(area);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	zassert_equal(fw_receiver_begin(status.boot_id, empty, wrong, sizeof(first), 0, &version),
		      -ESTALE);
	zassert_ok(fw_receiver_begin(status.boot_id, id, wrong, sizeof(first), 0, &version));
	zassert_ok(fw_receiver_write(status.boot_id, wrong, 0, first, sizeof(first)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_equal(fw_receiver_finish(status.boot_id, wrong), -EBADMSG);
	zassert_ok(fw_receiver_cancel(status.boot_id, wrong));
	await_phase(FW_RECEIVER_IDLE, &status);
}

ZTEST(fw_receiver, test_protocol_checks_sessions_and_reports_errors)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;
	uint8_t response[FW_RECEIVER_RESPONSE_SIZE];
	uint8_t request[1U + 3U * FW_RECEIVER_ID_SIZE + 16U] = {0};
	struct fw_receiver_status status;

	request[0] = FW_RECEIVER_STATUS;
	zassert_ok(fw_receiver_protocol_handle(request, 1, response));
	zassert_true(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							sizeof(response)));
	zassert_false(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							 sizeof(response) - 1));
	zassert_ok(fw_receiver_status_get(&status));
	zassert_true(status.running_confirmed);
	test_set_image_confirmed(false);
	zassert_ok(fw_receiver_protocol_handle(request, 1, response));
	zassert_equal(response[header + 21U], 0);
	test_set_image_confirmed(true);
	request[0] = FW_RECEIVER_BEGIN;
	memcpy(request + 1U, status.boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(request + 1U + FW_RECEIVER_ID_SIZE, status.session_id, FW_RECEIVER_ID_SIZE);
	request[header] = 9;
	sys_put_le32(4, request + header + FW_RECEIVER_ID_SIZE);
	request[header + FW_RECEIVER_ID_SIZE + 8U] = version.major;
	zassert_equal(fw_receiver_protocol_handle(request, sizeof(request) - 1, response), -EINVAL);
	zassert_ok(fw_receiver_protocol_handle(request, sizeof(request), response));
	zassert_equal((int32_t)sys_get_le32(response + header + 9), 0);
	request[0] = FW_RECEIVER_FINISH;
	memcpy(request + 1U + FW_RECEIVER_ID_SIZE, request + header, FW_RECEIVER_ID_SIZE);
	zassert_ok(fw_receiver_protocol_handle(request, header, response));
	zassert_equal((int32_t)sys_get_le32(response + header + 9), -EAGAIN);
	request[0] = FW_RECEIVER_CANCEL;
	zassert_ok(fw_receiver_protocol_handle(request, header, response));
	zassert_equal((int32_t)sys_get_le32(response + header + 9), 0);
	await_phase(FW_RECEIVER_IDLE, &status);
}

ZTEST(fw_receiver, test_protocol_rejects_malformed_error_responses)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;
	uint8_t response[FW_RECEIVER_RESPONSE_SIZE] = {FW_RECEIVER_STATUS};
	struct fw_receiver_status status;
	int operation_error;

	zassert_false(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							  sizeof(response)));
	response[1] = 1;
	sys_put_le32((uint32_t)-EBUSY, response + header + 9U);
	zassert_ok(fw_receiver_protocol_decode(FW_RECEIVER_STATUS, response, sizeof(response),
					       &status, &operation_error));
	zassert_equal(operation_error, -EBUSY);
	sys_put_le32(1, response + header + 9U);
	zassert_equal(fw_receiver_protocol_decode(FW_RECEIVER_STATUS, response, sizeof(response),
						  &status, &operation_error), -EINVAL);
	sys_put_le32(0, response + header + 9U);
	sys_put_le32(1, response + header + 5U);
	zassert_false(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							  sizeof(response)));
	response[header] = FW_RECEIVER_FAILED;
	sys_put_le32(0, response + header + 5U);
	zassert_false(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							  sizeof(response)));
	sys_put_le32((uint32_t)-EIO, response + header + 5U);
	zassert_ok(fw_receiver_protocol_decode(FW_RECEIVER_STATUS, response, sizeof(response),
					       &status, &operation_error));
	zassert_equal(status.error, -EIO);
	response[header + 21U] = 2;
	zassert_false(fw_receiver_protocol_response_valid(FW_RECEIVER_STATUS, response,
							  sizeof(response)));
}

ZTEST(fw_receiver, test_version_mismatch_does_not_request_upgrade)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {19};
	const uint8_t image[] = {1, 2, 3, 4};
	const struct fw_image_version wrong_version = {.major = 2};
	struct fw_receiver_status status;

	zassert_ok(fw_receiver_status_get(&status));
	zassert_equal(status.running_version.major, 1);
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &wrong_version));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_equal(status.error, -EBADMSG);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
}

ZTEST(fw_receiver, test_staged_image_can_be_cancelled)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {22};
	const uint8_t image[] = {42, 43, 44, 45};
	struct fw_receiver_status status;

	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &version));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_equal(fw_receiver_activate(status.boot_id, id), -EBUSY);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	zassert_equal(fw_receiver_reboot(status.boot_id, id), -EBUSY);
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
}

ZTEST(fw_receiver, test_incompatible_contract_does_not_prepare_trial)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {26};
	const struct fw_image_version candidate = {.major = 2};
	struct fw_receiver_status status;
	struct fw_trial before;
	struct fw_trial after;
	uint8_t image[80];

	zassert_ok(nvs_store_init());
	zassert_ok(fw_trial_get(&before));
	prepare_contract_images(image);
	image[57] = FW_UPGRADE_CONTRACT_SENSOR;
	test_set_secondary_major(candidate.major);
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &candidate));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_equal(status.error, -ENOTSUP);
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
	zassert_ok(fw_trial_get(&after));
	zassert_equal(after.result, before.result);
	zassert_mem_equal(after.session_id, before.session_id, sizeof(before.session_id));
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	test_set_secondary_major(1);
}

ZTEST(fw_receiver, test_missing_watchdog_does_not_prepare_trial)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {27};
	const struct fw_image_version candidate = {.major = 2};
	struct fw_receiver_status status;
	struct fw_trial before;
	struct fw_trial after;
	uint8_t image[80];

	zassert_ok(nvs_store_init());
	zassert_ok(fw_trial_get(&before));
	prepare_contract_images(image);
	test_set_secondary_major(candidate.major);
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &candidate));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	atomic_set(&test_watchdog_result, -EINVAL);
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	atomic_set(&test_watchdog_result, 0);
	zassert_equal(status.error, -EINVAL);
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
	zassert_ok(fw_trial_get(&after));
	zassert_equal(after.result, before.result);
	zassert_mem_equal(after.session_id, before.session_id, sizeof(before.session_id));
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	test_set_secondary_major(1);
}

ZTEST(fw_receiver, test_x_cancel_failed_activation_resolves_trial)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {25};
	uint8_t image[80];
	const struct fw_image_version candidate = {.major = 2};
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_trial_write};
	struct fw_receiver_status status;
	struct fw_trial trial;

	prepare_contract_images(image);
	zassert_ok(nvs_store_init());
	test_set_secondary_major(candidate.major);
	test_set_upgrade_request_error(-EIO);
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &candidate));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_equal(status.error, -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_equal(real_fw_upgrade_write(FW_UPGRADE_OWNER_VERIFICATION, 0, image,
					    sizeof(image)), -EBUSY);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_NOT_INSTALLED);
	zassert_mem_equal(trial.session_id, id, sizeof(id));
	test_set_upgrade_request_error(0);
	test_set_secondary_major(1);
}

ZTEST(fw_receiver, test_y_activation_fails_when_trial_record_is_corrupt)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {24};
	uint8_t image[80];
	const struct fw_image_version previous = {.major = 1};
	const struct fw_image_version candidate = {.major = 2};
	struct fw_receiver_status status;
	uint8_t saved[44];
	uint8_t corrupt[44];

	prepare_contract_images(image);
	zassert_ok(nvs_store_init());
	zassert_ok(fw_trial_prepare(id, &previous, &candidate));
	zassert_ok(fw_trial_observe(&previous, true));
	zassert_ok(nvs_store_read(NVS_STORE_UPDATE_TRIAL, saved, sizeof(saved)));
	memcpy(corrupt, saved, sizeof(corrupt));
	corrupt[8] ^= 1U;
	zassert_ok(nvs_store_write(NVS_STORE_UPDATE_TRIAL, corrupt, sizeof(corrupt)));
	test_set_secondary_major(candidate.major);
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &candidate));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	await_phase(FW_RECEIVER_FAILED, &status);
	zassert_equal(status.error, -EBADMSG);
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
	zassert_ok(fw_receiver_cancel(status.boot_id, id));
	await_phase(FW_RECEIVER_IDLE, &status);
	zassert_ok(nvs_store_write(NVS_STORE_UPDATE_TRIAL, saved, sizeof(saved)));
	test_set_secondary_major(1);
}

ZTEST(fw_receiver, test_z_activate_requests_upgrade_once)
{
	const uint8_t id[FW_RECEIVER_ID_SIZE] = {23};
	uint8_t image[80];
	const struct fw_image_version candidate = {.major = 2};
	struct fw_receiver_status status;
	struct fw_trial trial;
	uint8_t reboot_request[1U + 2U * FW_RECEIVER_ID_SIZE] = {FW_RECEIVER_REBOOT};
	uint8_t reboot_response[FW_RECEIVER_RESPONSE_SIZE];
	k_ticks_t remaining;
	int operation_error;

	prepare_contract_images(image);
	zassert_ok(nvs_store_init());
	test_set_secondary_major(candidate.major);
	zassert_ok(fw_receiver_status_get(&status));
	zassert_ok(fw_receiver_begin(status.boot_id, status.session_id, id, sizeof(image),
				     crc32_ieee(image, sizeof(image)), &candidate));
	zassert_ok(fw_receiver_write(status.boot_id, id, 0, image, sizeof(image)));
	await_phase(FW_RECEIVER_READY, &status);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	await_phase(FW_RECEIVER_STAGED, &status);
	zassert_equal(mcuboot_swap_type(), BOOT_SWAP_TYPE_NONE);
	zassert_ok(fw_receiver_finish(status.boot_id, id));
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	await_phase(FW_RECEIVER_PENDING, &status);
	zassert_ok(fw_trial_get(&trial));
	zassert_equal(trial.result, FW_TRIAL_PENDING);
	zassert_mem_equal(trial.session_id, id, sizeof(id));
	zassert_equal(trial.previous.major, 1);
	zassert_equal(trial.candidate.major, 2);
	zassert_ok(fw_receiver_activate(status.boot_id, id));
	zassert_equal(fw_receiver_cancel(status.boot_id, id), -EBUSY);
	memcpy(reboot_request + 1U, status.boot_id, FW_RECEIVER_ID_SIZE);
	memcpy(reboot_request + 1U + FW_RECEIVER_ID_SIZE, id, FW_RECEIVER_ID_SIZE);
	reboot_request[1] ^= 1U;
	zassert_ok(fw_receiver_protocol_handle(reboot_request, sizeof(reboot_request),
					       reboot_response));
	zassert_ok(fw_receiver_protocol_decode(FW_RECEIVER_REBOOT, reboot_response,
					       sizeof(reboot_response), &status, &operation_error));
	zassert_equal(operation_error, -ESTALE);
	zassert_false(k_work_delayable_is_pending(&fw_receiver_reboot_work));
	reboot_request[1] ^= 1U;
	zassert_equal(fw_receiver_protocol_handle(reboot_request, sizeof(reboot_request) - 1U,
						  reboot_response), -EINVAL);
	zassert_ok(fw_receiver_protocol_handle(reboot_request, sizeof(reboot_request),
					       reboot_response));
	zassert_ok(fw_receiver_protocol_decode(FW_RECEIVER_REBOOT, reboot_response,
					       sizeof(reboot_response), &status, &operation_error));
	zassert_equal(operation_error, 0);
	zassert_true(k_work_delayable_is_pending(&fw_receiver_reboot_work));
	remaining = k_work_delayable_remaining_get(&fw_receiver_reboot_work);
	k_sleep(K_MSEC(50));
	zassert_ok(fw_receiver_reboot(status.boot_id, id));
	zassert_true(k_work_delayable_remaining_get(&fw_receiver_reboot_work) < remaining);
	zassert_equal(k_work_cancel_delayable(&fw_receiver_reboot_work), 0);
	zassert_ok(fw_receiver_reboot(status.boot_id, id));
	k_sleep(K_MSEC(1200));
	zassert_ok(fw_receiver_status_get(&status));
	zassert_equal(status.phase, FW_RECEIVER_PENDING);
	zassert_equal(status.error, -ENOTSUP);
	test_release_automatic_pending();
	zassert_ok(fw_trial_observe(&status.running_version, true));
	test_set_secondary_major(1);
}

ZTEST_SUITE(fw_receiver, NULL, NULL, NULL, NULL, NULL);
