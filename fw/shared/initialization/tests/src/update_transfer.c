/**
 * @file update_transfer.c
 * @brief Test firmware update-transfer initialization.
 */
#include "update_transfer.h"
#include "mock_update_service.h"
#include "update_attempt.h"
#include "fw_upgrade/receiver_protocol.h"
#include "nvs/nvs_store.h"

#include <errno.h>
#include <string.h>
#include <zephyr/drivers/flash/flash_simulator.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

void test_override_cloud_connectivity(bool enabled, bool online);

/** @brief Force attempt write to fail in the test. */
static int fail_attempt_write(const struct device *dev, off_t offset, uint8_t data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(offset);
	ARG_UNUSED(data);
	return -EIO;
}

/** Fake receiver state used to exercise transfer coordination. */
struct fake_receiver {
	struct fw_receiver_status status;
	uint32_t expected_length;
	uint32_t expected_crc;
	uint32_t crc;
	uint32_t last_offset;
	size_t last_length;
	uint8_t last[FW_RECEIVER_FRAGMENT_SIZE];
	unsigned int writes;
	bool lose_write_reply;
	bool lose_activate_reply;
	bool fail_write;
	bool reject_begin;
};

/** @brief Model receiver operations and optionally lose an accepted write response. */
static int exchange(enum mock_update_target target, const uint8_t *request, size_t length,
		    struct fw_receiver_status *status, int *operation_error, void *context)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;
	struct fake_receiver *receiver = context;
	uint32_t offset;
	size_t count;
	bool lost = false;

	ARG_UNUSED(target);
	*operation_error = 0;
	if (request[0] != FW_RECEIVER_STATUS) {
		zassert_mem_equal(request + 1U, receiver->status.boot_id, FW_RECEIVER_ID_SIZE);
	}
	switch (request[0]) {
	case FW_RECEIVER_STATUS:
		zassert_equal(length, 1);
		break;
	case FW_RECEIVER_BEGIN:
		zassert_equal(length, header + FW_RECEIVER_ID_SIZE + 16U);
		if (receiver->reject_begin) {
			*operation_error = -EBUSY;
			break;
		}
		memcpy(receiver->status.session_id, request + header, FW_RECEIVER_ID_SIZE);
		receiver->expected_length = sys_get_le32(request + header + FW_RECEIVER_ID_SIZE);
		receiver->expected_crc = sys_get_le32(request + header + FW_RECEIVER_ID_SIZE + 4U);
		receiver->status.phase = FW_RECEIVER_READY;
		break;
	case FW_RECEIVER_WRITE:
		zassert_mem_equal(request + 1U + FW_RECEIVER_ID_SIZE,
				  receiver->status.session_id, FW_RECEIVER_ID_SIZE);
		offset = sys_get_le32(request + header);
		count = length - header - 4U;
		if (offset == receiver->status.next_offset) {
			++receiver->writes;
			if (receiver->fail_write) {
				receiver->status.phase = FW_RECEIVER_FAILED;
				receiver->status.error = -EBUSY;
			} else {
				receiver->last_offset = offset;
				receiver->last_length = count;
				memcpy(receiver->last, request + header + 4U, count);
				receiver->crc = crc32_ieee_update(receiver->crc, receiver->last, count);
				receiver->status.next_offset += count;
			}
		} else {
			zassert_equal(offset, receiver->last_offset);
			zassert_equal(count, receiver->last_length);
			zassert_mem_equal(request + header + 4U, receiver->last, count);
		}
		lost = receiver->lose_write_reply;
		receiver->lose_write_reply = false;
		break;
	case FW_RECEIVER_FINISH:
		if (receiver->status.next_offset != receiver->expected_length ||
		    receiver->crc != receiver->expected_crc) {
			*operation_error = -EBADMSG;
		} else {
			receiver->status.phase = FW_RECEIVER_STAGED;
		}
		break;
	case FW_RECEIVER_CANCEL:
		receiver->status.phase = FW_RECEIVER_IDLE;
		receiver->status.error = 0;
		receiver->status.next_offset = 0;
		break;
	case FW_RECEIVER_ACTIVATE:
		if (receiver->status.phase != FW_RECEIVER_STAGED &&
		    receiver->status.phase != FW_RECEIVER_PENDING) {
			*operation_error = -EBUSY;
		} else {
			receiver->status.phase = FW_RECEIVER_PENDING;
		}
		lost = receiver->lose_activate_reply;
		receiver->lose_activate_reply = false;
		break;
	default:
		zassert_unreachable("Unexpected receiver operation");
	}
	*status = receiver->status;
	return lost ? -ETIMEDOUT : 0;
}

ZTEST(update_transfer, test_activation_retries_lost_reply_and_protects_pending_image)
{
	struct cloud_update_transfer transfer = {
		.phase = CLOUD_UPDATE_STAGED,
		.manifest = {.id = {44}, .target = MOCK_UPDATE_SENSOR, .length = 4,
			     .version = {.major = 1}},
		.boot_id = {42},
		.session_id = {43},
		.begin_attempted = true,
	};
	struct fake_receiver receiver = {
		.status = {.boot_id = {42}, .session_id = {43},
			   .phase = FW_RECEIVER_STAGED, .next_offset = 4},
		.lose_activate_reply = true,
	};
	struct cloud_update_attempt attempt;
	struct cloud_update_attempt other;
	struct fw_receiver_status after = {
		.boot_id = {42}, .running_confirmed = true, .running_version.major = 1,
	};
	struct fw_trial trial = {
		.result = FW_TRIAL_CONFIRMED, .session_id = {43}, .candidate.major = 1,
	};
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_attempt_write};
	uint8_t saved[76];
	uint8_t corrupt[76];

	attempt = (struct cloud_update_attempt) {
		.state = CLOUD_UPDATE_ATTEMPT_TRANSFERRING,
		.target = MOCK_UPDATE_SENSOR,
		.candidate_id = {44},
		.boot_id = {42},
		.session_id = {43},
		.candidate.major = 1,
	};
	zassert_ok(cloud_update_attempt_start(&attempt));
	zassert_ok(cloud_update_attempt_start(&attempt));
	zassert_equal(cloud_update_attempt_pending(&attempt), -EALREADY);
	other = attempt;
	other.session_id[0]++;
	zassert_equal(cloud_update_attempt_start(&other), -EBUSY);
	transfer.attempt_tracked = true;
	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_equal(cloud_update_transfer_activate(&transfer), -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_equal(transfer.phase, CLOUD_UPDATE_STAGED);
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	zassert_ok(cloud_update_transfer_activate(&transfer));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	zassert_mem_equal(attempt.candidate_id, transfer.manifest.id, FW_RECEIVER_ID_SIZE);
	zassert_mem_equal(attempt.boot_id, transfer.boot_id, FW_RECEIVER_ID_SIZE);
	zassert_mem_equal(attempt.session_id, transfer.session_id, FW_RECEIVER_ID_SIZE);
	zassert_ok(cloud_update_attempt_prepare(&attempt));
	other = attempt;
	other.candidate_id[0]++;
	zassert_equal(cloud_update_attempt_prepare(&other), -EBUSY);
	zassert_equal(cloud_update_attempt_pending(&other), -ESTALE);
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -ETIMEDOUT);
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(transfer.phase, CLOUD_UPDATE_PENDING);
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_PENDING);
	zassert_equal(cloud_update_attempt_cancel(&attempt), -EBUSY);
	zassert_ok(nvs_store_read(NVS_STORE_CLOUD_UPDATE_ATTEMPT, saved, sizeof(saved)));
	memcpy(corrupt, saved, sizeof(corrupt));
	corrupt[8] ^= 1U;
	zassert_ok(nvs_store_write(NVS_STORE_CLOUD_UPDATE_ATTEMPT, corrupt, sizeof(corrupt)));
	zassert_equal(cloud_update_attempt_get(&attempt), -EBADMSG);
	zassert_equal(cloud_update_attempt_prepare(&other), -EBADMSG);
	zassert_ok(nvs_store_write(NVS_STORE_CLOUD_UPDATE_ATTEMPT, saved, sizeof(saved)));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(cloud_update_attempt_resolve(&attempt, &after, &trial), -EAGAIN);
	after.boot_id[0]++;
	trial.result = FW_TRIAL_PENDING;
	zassert_equal(cloud_update_attempt_resolve(&attempt, &after, &trial), -EAGAIN);
	trial.result = FW_TRIAL_CONFIRMED;
	trial.session_id[0]++;
	zassert_equal(cloud_update_attempt_resolve(&attempt, &after, &trial), -ESTALE);
	trial.session_id[0]--;
	after.running_version.major = 0;
	zassert_equal(cloud_update_attempt_resolve(&attempt, &after, &trial), -ESTALE);
	after.running_version.major = 1;
	zassert_ok(cloud_update_attempt_resolve(&attempt, &after, &trial));
	zassert_ok(cloud_update_attempt_resolve(&attempt, &after, &trial));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_CONFIRMED);
	zassert_equal(cloud_update_attempt_prepare(&other), 0);
	trial.session_id[0] = other.session_id[0];
	trial.result = FW_TRIAL_NOT_INSTALLED;
	after.running_version.major = 0;
	zassert_ok(cloud_update_attempt_resolve(&other, &after, &trial));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EBUSY);
}

ZTEST(update_transfer, test_cancel_prepared_attempt_retries_storage_failure)
{
	struct mock_update_manifest manifest = {
		.id = {46}, .target = MOCK_UPDATE_SENSOR, .length = 4,
		.version = {.major = 1},
	};
	struct cloud_update_transfer transfer = {
		.phase = CLOUD_UPDATE_STAGED, .boot_id = {42}, .session_id = {43},
		.begin_attempted = true,
	};
	struct fake_receiver receiver = {
		.status = {.boot_id = {42}, .session_id = {43}, .phase = FW_RECEIVER_STAGED},
	};
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_attempt_write};
	struct cloud_update_attempt attempt;

	transfer.manifest = manifest;
	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_update_transfer_activate(&transfer));
	receiver.status.phase = FW_RECEIVER_IDLE;
	memcpy(receiver.status.session_id, transfer.previous_id, FW_RECEIVER_ID_SIZE);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -ESTALE);
	receiver.status.phase = FW_RECEIVER_STAGED;
	memcpy(receiver.status.session_id, transfer.session_id, FW_RECEIVER_ID_SIZE);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EAGAIN);
	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_PREPARED);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	zassert_equal(transfer.phase, CLOUD_UPDATE_IDLE);
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_changed_installed_version_aborts_before_begin)
{
	struct mock_update_manifest manifest = {
		.id = {16}, .target = MOCK_UPDATE_SENSOR, .version = {.major = 2},
		.length = 4,
	};
	const struct mock_update_version installed = {.major = 1};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {
		.status = {.boot_id = {42}, .running_version.major = 2},
	};

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_SENSOR, &installed));
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -ESTALE);
	zassert_equal(transfer.phase, CLOUD_UPDATE_FAILED);
	zassert_false(transfer.begin_attempted);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_stream_retry_disconnect_and_pending)
{
	const uint8_t image[] = {1, 2, 3, 4, 5, 6, 7};
	struct mock_update_manifest manifest = {
		.id = {11}, .target = MOCK_UPDATE_SENSOR, .version = {.major = 1},
		.length = sizeof(image), .crc32 = crc32_ieee(image, sizeof(image)),
	};
	const struct mock_update_version installed = {0};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {.status.boot_id = {42}, .lose_write_reply = true};
	struct mock_update_status backend;
	struct cloud_update_attempt attempt;
	const struct device *flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
	const struct flash_simulator_cb fail_write = {.write_byte = fail_attempt_write};

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_SENSOR, &installed));
	flash_simulator_set_callbacks(flash, &fail_write);
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -EIO);
	flash_simulator_set_callbacks(flash, NULL);
	zassert_equal(receiver.status.phase, FW_RECEIVER_IDLE);
	zassert_equal(transfer.phase, CLOUD_UPDATE_QUERY);
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_TRANSFERRING);
	zassert_mem_equal(attempt.session_id, transfer.session_id, FW_RECEIVER_ID_SIZE);
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -EAGAIN);
	zassert_ok(cloud_mock_update_supply(manifest.id, 0, image, 4));
	test_override_cloud_connectivity(true, false);
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -ENETDOWN);
	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -ETIMEDOUT);
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(receiver.writes, 1);
	zassert_ok(cloud_mock_update_supply(manifest.id, 4, image + 4, 3));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(transfer.phase, CLOUD_UPDATE_STAGED);
	zassert_equal(receiver.writes, 2);
	zassert_ok(cloud_update_source_status(&backend));
	zassert_true(backend.complete);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EAGAIN);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_failed_write_can_be_cancelled)
{
	const uint8_t image[] = {1, 2, 3, 4};
	struct mock_update_manifest manifest = {
		.id = {12}, .target = MOCK_UPDATE_CLOUD, .version = {.major = 1},
		.length = sizeof(image), .crc32 = crc32_ieee(image, sizeof(image)),
	};
	const struct mock_update_version installed = {0};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {.status.boot_id = {43}, .fail_write = true};
	struct mock_update_status backend;

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_CLOUD, &installed));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_mock_update_supply(manifest.id, 0, image, sizeof(image)));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -EBUSY);
	zassert_equal(transfer.phase, CLOUD_UPDATE_FAILED);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EAGAIN);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	zassert_equal(transfer.phase, CLOUD_UPDATE_IDLE);
	zassert_ok(cloud_update_source_status(&backend));
	zassert_false(backend.active);
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_rejected_begin_does_not_cancel_another_session)
{
	struct mock_update_manifest manifest = {
		.id = {13}, .target = MOCK_UPDATE_SENSOR, .version = {.major = 1}, .length = 4,
	};
	const struct mock_update_version installed = {0};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {.status.boot_id = {44}, .reject_begin = true};

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_SENSOR, &installed));
	zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	receiver.status.session_id[0] = 99;
	receiver.status.phase = FW_RECEIVER_READY;
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -EBUSY);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	zassert_equal(receiver.status.phase, FW_RECEIVER_READY);
	zassert_equal(receiver.status.session_id[0], 99);
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_bad_crc_is_not_marked_staged)
{
	const uint8_t image[] = {1, 2, 3, 4};
	struct mock_update_manifest manifest = {
		.id = {14}, .target = MOCK_UPDATE_SENSOR, .version = {.major = 1},
		.length = sizeof(image), .crc32 = 123,
	};
	const struct mock_update_version installed = {0};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {.status.boot_id = {45}};
	struct mock_update_status backend;

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_mock_update_supply(manifest.id, 0, image, sizeof(image)));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_SENSOR, &installed));
	for (int i = 0; i < 6; ++i) {
		zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	}
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -EBADMSG);
	zassert_equal(transfer.phase, CLOUD_UPDATE_FAILED);
	zassert_ok(cloud_update_source_status(&backend));
	zassert_false(backend.complete);
	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -EAGAIN);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_receiver_reset_does_not_claim_success_or_cancel_new_boot)
{
	const uint8_t image[] = {1, 2, 3, 4};
	struct mock_update_manifest manifest = {
		.id = {15}, .target = MOCK_UPDATE_SENSOR, .version = {.major = 1},
		.length = sizeof(image), .crc32 = crc32_ieee(image, sizeof(image)),
	};
	const struct mock_update_version installed = {0};
	struct cloud_update_transfer transfer = {0};
	struct fake_receiver receiver = {.status.boot_id = {46}};
	struct mock_update_status backend;
	struct cloud_update_attempt attempt;

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_mock_update_supply(manifest.id, 0, image, sizeof(image)));
	zassert_ok(cloud_update_transfer_start(&transfer, MOCK_UPDATE_SENSOR, &installed));
	for (int i = 0; i < 4; ++i) {
		zassert_ok(cloud_update_transfer_step(&transfer, exchange, &receiver));
	}
	receiver.status.boot_id[0]++;
	receiver.status.phase = FW_RECEIVER_PENDING;
	receiver.status.session_id[0] = 99;
	zassert_equal(cloud_update_transfer_step(&transfer, exchange, &receiver), -ESTALE);
	zassert_equal(transfer.phase, CLOUD_UPDATE_FAILED);
	zassert_ok(cloud_update_transfer_cancel(&transfer, exchange, &receiver));
	zassert_equal(transfer.phase, CLOUD_UPDATE_IDLE);
	zassert_equal(receiver.status.phase, FW_RECEIVER_PENDING);
	zassert_equal(receiver.status.session_id[0], 99);
	zassert_ok(cloud_update_source_status(&backend));
	zassert_false(backend.active);
	zassert_ok(cloud_update_attempt_get(&attempt));
	zassert_equal(attempt.state, CLOUD_UPDATE_ATTEMPT_NOT_INSTALLED);
	test_override_cloud_connectivity(false, false);
}

ZTEST(update_transfer, test_receiver_reset_keeps_prepared_attempt_unresolved)
{
	struct cloud_update_transfer transfer = {
		.phase = CLOUD_UPDATE_FAILED, .boot_id = {46}, .session_id = {47},
		.begin_attempted = true, .attempt_prepared = true,
	};
	struct fake_receiver receiver = {
		.status = {.boot_id = {47}, .session_id = {99}, .phase = FW_RECEIVER_IDLE},
	};

	zassert_equal(cloud_update_transfer_cancel(&transfer, exchange, &receiver), -ESTALE);
	zassert_equal(transfer.phase, CLOUD_UPDATE_FAILED);
	zassert_equal(receiver.status.session_id[0], 99);
}

ZTEST_SUITE(update_transfer, NULL, NULL, NULL, NULL, NULL);
