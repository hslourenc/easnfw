/**
 * @file upload.c
 * @brief Test firmware upload initialization and requests.
 */
#include "verification/upload.h"
#include "fw_upgrade/fw_upgrade.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/ztest.h>

K_SEM_DEFINE(write_started, 0, 1);
K_SEM_DEFINE(write_continue, 0, 1);
static atomic_t write_count;
static atomic_t upgrade_count;
static atomic_t fail_write;

int real_fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
			  size_t length);
int real_fw_upgrade_request(enum fw_upgrade_owner owner);
int real_fw_upgrade_cancel(enum fw_upgrade_owner owner);

/** @brief Provide the fw upgrade write test fixture. */
int fw_upgrade_write(enum fw_upgrade_owner owner, size_t offset, const uint8_t *data,
		     size_t length)
{
	if (owner == FW_UPGRADE_OWNER_AUTOMATIC) {
		return real_fw_upgrade_write(owner, offset, data, length);
	}
	zassert_equal(owner, FW_UPGRADE_OWNER_VERIFICATION);
	ARG_UNUSED(offset);
	ARG_UNUSED(data);
	ARG_UNUSED(length);
	atomic_inc(&write_count);
	k_sem_give(&write_started);
	k_sem_take(&write_continue, K_FOREVER);
	return atomic_cas(&fail_write, 1, 0) ? -EIO : 0;
}

/** @brief Provide the fw upgrade request test fixture. */
int fw_upgrade_request(enum fw_upgrade_owner owner)
{
	if (owner == FW_UPGRADE_OWNER_AUTOMATIC) {
		return real_fw_upgrade_request(owner);
	}
	zassert_equal(owner, FW_UPGRADE_OWNER_VERIFICATION);
	atomic_inc(&upgrade_count);
	return 0;
}

/** @brief Provide the fw upgrade cancel test fixture. */
int fw_upgrade_cancel(enum fw_upgrade_owner owner)
{
	return real_fw_upgrade_cancel(owner);
}

/** @brief Wait for for phase. */
static void wait_for_phase(enum verification_upload_phase phase,
			   struct verification_upload_status *status)
{
	for (int i = 0; i < 100; ++i) {
		verification_upload_status_get(status);
		if (status->phase == phase) {
			return;
		}
		k_sleep(K_MSEC(2));
	}
	zassert_equal(status->phase, phase);
}

ZTEST(verification_upload, test_retries_and_session_ordering)
{
	const uint8_t empty[VERIFICATION_RESET_TOKEN_SIZE] = {0};
	const uint8_t first[VERIFICATION_RESET_TOKEN_SIZE] = {1};
	const uint8_t second[VERIFICATION_RESET_TOKEN_SIZE] = {2};
	const uint8_t data[] = {1, 2, 3, 4};
	const uint8_t other[] = {4, 3, 2, 1};
	struct verification_upload_status status;

	verification_upload_status_get(&status);
	zassert_equal(status.phase, VERIFICATION_UPLOAD_IDLE);
	zassert_ok(verification_upload_write(empty, first, 0, data, sizeof(data)));
	zassert_ok(k_sem_take(&write_started, K_SECONDS(1)));
	zassert_ok(verification_upload_write(empty, first, 0, data, sizeof(data)));
	zassert_equal(verification_upload_write(empty, second, 0, other, sizeof(other)),
		      -EBUSY);
	k_sem_give(&write_continue);
	wait_for_phase(VERIFICATION_UPLOAD_READY, &status);
	zassert_equal(status.next_offset, sizeof(data));
	zassert_equal(atomic_get(&write_count), 1);
	zassert_ok(verification_upload_write(empty, first, 0, data, sizeof(data)));
	zassert_equal(atomic_get(&write_count), 1);
	zassert_equal(verification_upload_write(empty, first, 0, other, sizeof(other)),
		      -ESTALE);
	zassert_equal(verification_upload_write(empty, first, 8, other, sizeof(other)),
		      -ESTALE);
	zassert_ok(verification_upload_write(empty, first, 4, other, sizeof(other)));
	zassert_ok(k_sem_take(&write_started, K_SECONDS(1)));
	k_sem_give(&write_continue);
	wait_for_phase(VERIFICATION_UPLOAD_READY, &status);
	zassert_equal(status.next_offset, 8);
	zassert_equal(atomic_get(&write_count), 2);
	zassert_ok(verification_upload_upgrade(first));
	wait_for_phase(VERIFICATION_UPLOAD_PENDING, &status);
	zassert_ok(verification_upload_upgrade(first));
	zassert_equal(atomic_get(&upgrade_count), 1);
	zassert_equal(verification_upload_write(empty, second, 0, data, sizeof(data)),
		      -ESTALE);
	zassert_ok(verification_upload_write(first, second, 0, data, sizeof(data)));
	zassert_ok(k_sem_take(&write_started, K_SECONDS(1)));
	verification_upload_status_get(&status);
	zassert_equal(status.last_len, 0);
	k_sem_give(&write_continue);
	wait_for_phase(VERIFICATION_UPLOAD_READY, &status);
	zassert_equal(atomic_get(&write_count), 3);
	zassert_equal(verification_upload_write(empty, first, 0, data, sizeof(data)),
		      -ESTALE);
}

ZTEST(verification_upload, test_wire_checks_boot_and_fragment)
{
	uint8_t response[VERIFICATION_UPLOAD_STATUS_SIZE];
	uint8_t request[VERIFICATION_UPLOAD_WRITE_HEADER_SIZE + 4] = {0};
	struct verification_upload_status status;
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_UPLOAD_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPLOAD_STATUS, response, len));
	request[0] = VERIFICATION_UPLOAD_WRITE;
	memcpy(request + 1, response + 1, 2 * VERIFICATION_RESET_TOKEN_SIZE);
	request[1 + 2 * VERIFICATION_RESET_TOKEN_SIZE] = 3;
	request[VERIFICATION_UPLOAD_WRITE_HEADER_SIZE] = 7;
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, VERIFICATION_UPLOAD_WRITE_HEADER_SIZE,
						  response, sizeof(response), &len),
		      IFL_STAT__BAD_LEN);
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_UPLOAD_WRITE, response, len));
	zassert_ok(k_sem_take(&write_started, K_SECONDS(1)));
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	k_sem_give(&write_continue);
	wait_for_phase(VERIFICATION_UPLOAD_READY, &status);
	zassert_equal(status.next_offset, 4);
	zassert_equal(status.last_offset, 0);
	zassert_equal(status.last_len, 4);
	zassert_mem_equal(status.last_data, request + VERIFICATION_UPLOAD_WRITE_HEADER_SIZE, 4);
	zassert_equal(verification_handle(VERIFICATION_UPLOAD_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(response[1 + 2 * VERIFICATION_RESET_TOKEN_SIZE + 9], 4);
	zassert_mem_equal(response + 1 + 2 * VERIFICATION_RESET_TOKEN_SIZE + 10,
			  status.last_data, 4);
	response[1 + 2 * VERIFICATION_RESET_TOKEN_SIZE + 9] =
		VERIFICATION_UPLOAD_FRAGMENT_SIZE + 1;
	zassert_false(verification_response_valid(VERIFICATION_UPLOAD_STATUS, response, len));
	request[1 + 3 * VERIFICATION_RESET_TOKEN_SIZE] = 4;
	request[VERIFICATION_UPLOAD_WRITE_HEADER_SIZE] = 8;
	atomic_set(&fail_write, 1);
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_ok(k_sem_take(&write_started, K_SECONDS(1)));
	k_sem_give(&write_continue);
	wait_for_phase(VERIFICATION_UPLOAD_FAILED, &status);
	zassert_equal(status.next_offset, 4);
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
}

ZTEST_SUITE(verification_upload, NULL, NULL, NULL, NULL, NULL);
