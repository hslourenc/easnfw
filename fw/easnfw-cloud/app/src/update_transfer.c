/**
 * @file update_transfer.c
 * @brief Transfer and activate a firmware image through the receiver.
 */
#include "update_transfer.h"

#include "mock_update_service.h"
#include "update_attempt.h"
#include "fw_upgrade/receiver_protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/random/random.h>
#include <zephyr/sys/byteorder.h>

/** @brief Latch a terminal transfer error until explicit cancellation. */
static int fail(struct cloud_update_transfer *transfer, int err)
{
	transfer->phase = CLOUD_UPDATE_FAILED;
	transfer->error = err;
	return err;
}

/** @brief Check that a receiver still represents this session and boot. */
static bool matching(const struct cloud_update_transfer *transfer,
		     const struct fw_receiver_status *status)
{
	return memcmp(transfer->boot_id, status->boot_id, FW_RECEIVER_ID_SIZE) == 0 &&
	       memcmp(transfer->session_id, status->session_id, FW_RECEIVER_ID_SIZE) == 0;
}

/** @brief Form the persistent transfer and activation identity. */
static struct cloud_update_attempt attempt_from_transfer(const struct cloud_update_transfer *transfer)
{
	struct cloud_update_attempt attempt = {
		.state = CLOUD_UPDATE_ATTEMPT_PREPARED,
		.target = transfer->manifest.target,
		.previous = transfer->installed,
		.candidate = transfer->manifest.version,
	};

	memcpy(attempt.candidate_id, transfer->manifest.id, sizeof(attempt.candidate_id));
	memcpy(attempt.boot_id, transfer->boot_id, sizeof(attempt.boot_id));
	memcpy(attempt.session_id, transfer->session_id, sizeof(attempt.session_id));
	return attempt;
}

/** @brief Encode and exchange one receiver operation. */
static int request(struct cloud_update_transfer *transfer, cloud_update_exchange_fn exchange,
		   void *context, enum fw_receiver_operation operation,
		   struct fw_receiver_status *status, int *operation_error)
{
	const size_t header = 1U + 2U * FW_RECEIVER_ID_SIZE;
	uint8_t payload[1U + 2U * FW_RECEIVER_ID_SIZE + 4U + FW_RECEIVER_FRAGMENT_SIZE];
	size_t length = 1;

	payload[0] = operation;
	if (operation != FW_RECEIVER_STATUS) {
		memcpy(payload + 1U, transfer->boot_id, FW_RECEIVER_ID_SIZE);
		memcpy(payload + 1U + FW_RECEIVER_ID_SIZE,
		       operation == FW_RECEIVER_BEGIN ? transfer->previous_id : transfer->session_id,
		       FW_RECEIVER_ID_SIZE);
		length = header;
	}
	if (operation == FW_RECEIVER_BEGIN) {
		memcpy(payload + header, transfer->session_id, FW_RECEIVER_ID_SIZE);
		sys_put_le32(transfer->manifest.length, payload + header + FW_RECEIVER_ID_SIZE);
		sys_put_le32(transfer->manifest.crc32, payload + header + FW_RECEIVER_ID_SIZE + 4U);
		payload[header + FW_RECEIVER_ID_SIZE + 8U] = transfer->manifest.version.major;
		payload[header + FW_RECEIVER_ID_SIZE + 9U] = transfer->manifest.version.minor;
		sys_put_le16(transfer->manifest.version.revision,
			     payload + header + FW_RECEIVER_ID_SIZE + 10U);
		sys_put_le32(transfer->manifest.version.build,
			     payload + header + FW_RECEIVER_ID_SIZE + 12U);
		length += FW_RECEIVER_ID_SIZE + 16U;
	} else if (operation == FW_RECEIVER_WRITE) {
		sys_put_le32(transfer->offset, payload + header);
		memcpy(payload + header + 4U, transfer->block, transfer->block_length);
		length += 4U + transfer->block_length;
	}
	return exchange(transfer->manifest.target, payload, length, status, operation_error, context);
}

int cloud_update_transfer_start(struct cloud_update_transfer *transfer,
				enum mock_update_target target,
				const struct mock_update_version *installed)
{
	struct mock_update_manifest manifest;
	uint8_t session_id[FW_RECEIVER_ID_SIZE];
	static const uint8_t empty[FW_RECEIVER_ID_SIZE];
	int err;

	if (transfer == NULL || installed == NULL) {
		return -EINVAL;
	}
	if (transfer->phase != CLOUD_UPDATE_IDLE) {
		return -EBUSY;
	}
	err = cloud_update_source_discover(target, installed, &manifest);
	if (err != 0) {
		return err;
	}
	err = sys_csrand_get(session_id, sizeof(session_id));
	if (err != 0) {
		return err;
	}
	if (memcmp(session_id, empty, sizeof(empty)) == 0) {
		return -EIO;
	}
	memset(transfer, 0, sizeof(*transfer));
	transfer->manifest = manifest;
	transfer->installed = *installed;
	memcpy(transfer->session_id, session_id, sizeof(session_id));
	transfer->phase = CLOUD_UPDATE_QUERY;
	return 0;
}

int cloud_update_transfer_step(struct cloud_update_transfer *transfer,
			       cloud_update_exchange_fn exchange, void *context)
{
	struct fw_receiver_status status;
	int operation_error;
	int err;

	if (transfer == NULL || exchange == NULL) {
		return -EINVAL;
	}
	switch (transfer->phase) {
	case CLOUD_UPDATE_QUERY:
		err = request(transfer, exchange, context, FW_RECEIVER_STATUS, &status,
			      &operation_error);
		if (err != 0 || operation_error != 0) {
			return err != 0 ? err : operation_error;
		}
		if (status.phase != FW_RECEIVER_IDLE) {
			return -EBUSY;
		}
		if (status.running_version.major != transfer->installed.major ||
		    status.running_version.minor != transfer->installed.minor ||
		    status.running_version.revision != transfer->installed.revision ||
		    status.running_version.build != transfer->installed.build) {
			return fail(transfer, -ESTALE);
		}
		memcpy(transfer->boot_id, status.boot_id, FW_RECEIVER_ID_SIZE);
		memcpy(transfer->previous_id, status.session_id, FW_RECEIVER_ID_SIZE);
		if (memcmp(transfer->session_id, transfer->previous_id, FW_RECEIVER_ID_SIZE) == 0) {
			return fail(transfer, -EEXIST);
		}
		{
			struct cloud_update_attempt attempt = attempt_from_transfer(transfer);

			attempt.state = CLOUD_UPDATE_ATTEMPT_TRANSFERRING;
			err = cloud_update_attempt_start(&attempt);
			if (err != 0) {
				return err;
			}
			transfer->attempt_tracked = true;
		}
		transfer->phase = CLOUD_UPDATE_BEGIN;
		return 0;
	case CLOUD_UPDATE_BEGIN:
		transfer->begin_attempted = true;
		err = request(transfer, exchange, context, FW_RECEIVER_BEGIN, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0) {
			transfer->begin_attempted = false;
			return fail(transfer, operation_error);
		}
		if (matching(transfer, &status) && status.phase == FW_RECEIVER_FAILED) {
			return fail(transfer, status.error != 0 ? status.error : -EIO);
		}
		if (!matching(transfer, &status) || status.phase != FW_RECEIVER_READY ||
		    status.next_offset != 0) {
			return fail(transfer, -ESTALE);
		}
		transfer->phase = CLOUD_UPDATE_READ;
		return 0;
	case CLOUD_UPDATE_READ:
		if (transfer->offset == transfer->manifest.length) {
			transfer->phase = CLOUD_UPDATE_FINISH;
			return 0;
		}
		err = cloud_update_source_read(transfer->manifest.id, transfer->offset,
					     transfer->block, sizeof(transfer->block),
					     &transfer->block_length);
		if (err != 0) {
			return err == -ESTALE || err == -ENOENT || err == -EINVAL ||
			       err == -ENOSPC ? fail(transfer, err) : err;
		}
		transfer->phase = CLOUD_UPDATE_WRITE;
		return 0;
	case CLOUD_UPDATE_WRITE:
		err = request(transfer, exchange, context, FW_RECEIVER_WRITE, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0) {
			return fail(transfer, matching(transfer, &status) &&
				    status.phase == FW_RECEIVER_FAILED && status.error != 0 ?
				    status.error : operation_error);
		}
		if (!matching(transfer, &status)) {
			return fail(transfer, -ESTALE);
		}
		transfer->phase = CLOUD_UPDATE_WAIT_WRITE;
		return 0;
	case CLOUD_UPDATE_WAIT_WRITE:
	case CLOUD_UPDATE_WAIT_FINISH:
		err = request(transfer, exchange, context, FW_RECEIVER_STATUS, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0 || !matching(transfer, &status)) {
			return fail(transfer, operation_error != 0 ? operation_error : -ESTALE);
		}
		if (status.phase == FW_RECEIVER_BUSY) {
			return -EAGAIN;
		}
		if (status.phase == FW_RECEIVER_FAILED) {
			return fail(transfer, status.error != 0 ? status.error : -EIO);
		}
		if (transfer->phase == CLOUD_UPDATE_WAIT_FINISH) {
			if (status.phase != FW_RECEIVER_STAGED ||
			    status.next_offset != transfer->manifest.length) {
				return fail(transfer, -EPROTO);
			}
			err = cloud_update_source_complete(transfer->manifest.id);
			if (err != 0) {
				return err;
			}
			transfer->phase = CLOUD_UPDATE_STAGED;
			return 0;
		}
		if (status.phase != FW_RECEIVER_READY ||
		    status.next_offset != transfer->offset + transfer->block_length) {
			return fail(transfer, -EPROTO);
		}
		err = cloud_update_source_consume(transfer->manifest.id, transfer->offset,
						transfer->block_length);
		if (err != 0) {
			return err;
		}
		transfer->offset = status.next_offset;
		transfer->phase = CLOUD_UPDATE_READ;
		return 0;
	case CLOUD_UPDATE_FINISH:
		err = request(transfer, exchange, context, FW_RECEIVER_FINISH, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0 || !matching(transfer, &status)) {
			return fail(transfer, operation_error != 0 ? operation_error : -ESTALE);
		}
		transfer->phase = CLOUD_UPDATE_WAIT_FINISH;
		return 0;
	case CLOUD_UPDATE_ACTIVATE:
		err = request(transfer, exchange, context, FW_RECEIVER_ACTIVATE, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0 || !matching(transfer, &status)) {
			return fail(transfer, operation_error != 0 ? operation_error : -ESTALE);
		}
		transfer->phase = CLOUD_UPDATE_WAIT_ACTIVATE;
		return 0;
	case CLOUD_UPDATE_WAIT_ACTIVATE:
		err = request(transfer, exchange, context, FW_RECEIVER_STATUS, &status,
			      &operation_error);
		if (err != 0) {
			return err;
		}
		if (operation_error != 0 || !matching(transfer, &status)) {
			return fail(transfer, operation_error != 0 ? operation_error : -ESTALE);
		}
		if (status.phase == FW_RECEIVER_BUSY) {
			return -EAGAIN;
		}
		if (status.phase == FW_RECEIVER_FAILED) {
			return fail(transfer, status.error != 0 ? status.error : -EIO);
		}
		if (status.phase != FW_RECEIVER_PENDING ||
		    status.next_offset != transfer->manifest.length) {
			return fail(transfer, -EPROTO);
		}
		{
			struct cloud_update_attempt attempt = attempt_from_transfer(transfer);

			err = cloud_update_attempt_pending(&attempt);
			if (err != 0) {
				return err;
			}
		}
		transfer->phase = CLOUD_UPDATE_PENDING;
		return 0;
	case CLOUD_UPDATE_FAILED:
		return transfer->error;
	case CLOUD_UPDATE_IDLE:
	case CLOUD_UPDATE_STAGED:
	case CLOUD_UPDATE_PENDING:
	default:
		return -EINVAL;
	}
}

int cloud_update_transfer_activate(struct cloud_update_transfer *transfer)
{
	struct cloud_update_attempt attempt;
	int err;

	if (transfer == NULL) {
		return -EINVAL;
	}
	if (transfer->phase != CLOUD_UPDATE_STAGED) {
		return -EBUSY;
	}
	attempt = attempt_from_transfer(transfer);
	err = cloud_update_attempt_prepare(&attempt);
	if (err != 0) {
		return err;
	}
	transfer->attempt_prepared = true;
	transfer->phase = CLOUD_UPDATE_ACTIVATE;
	return 0;
}

int cloud_update_transfer_cancel(struct cloud_update_transfer *transfer,
				 cloud_update_exchange_fn exchange, void *context)
{
	struct fw_receiver_status status;
	int operation_error;
	int err;

	if (transfer == NULL || exchange == NULL || transfer->phase == CLOUD_UPDATE_IDLE) {
		return -EINVAL;
	}
	if (transfer->begin_attempted) {
		err = request(transfer, exchange, context, FW_RECEIVER_STATUS, &status,
			      &operation_error);
		if (err != 0 || operation_error != 0) {
			return err != 0 ? err : operation_error;
		}
		if (memcmp(transfer->boot_id, status.boot_id, FW_RECEIVER_ID_SIZE) != 0) {
			if (transfer->attempt_prepared) {
				return -ESTALE;
			}
			/* The old session is gone; do not touch the new receiver boot. */
			goto cancel_attempt;
		}
		if (status.phase == FW_RECEIVER_IDLE) {
			if (memcmp(status.session_id, transfer->session_id, FW_RECEIVER_ID_SIZE) != 0 &&
			    (transfer->attempt_prepared ||
			     memcmp(status.session_id, transfer->previous_id, FW_RECEIVER_ID_SIZE) != 0)) {
				return -ESTALE;
			}
		} else {
			if (!matching(transfer, &status)) {
				return -ESTALE;
			}
			if (status.phase == FW_RECEIVER_PENDING) {
				return -EBUSY;
			}
			if (status.phase == FW_RECEIVER_BUSY) {
				return -EAGAIN;
			}
			err = request(transfer, exchange, context, FW_RECEIVER_CANCEL, &status,
				      &operation_error);
			if (err != 0 || operation_error != 0) {
				return err != 0 ? err : operation_error;
			}
			return -EAGAIN;
		}
	}
cancel_attempt:
	if (transfer->attempt_tracked || transfer->attempt_prepared) {
		struct cloud_update_attempt attempt = attempt_from_transfer(transfer);

		err = cloud_update_attempt_cancel(&attempt);
		if (err != 0) {
			return err;
		}
	}
	err = cloud_update_source_clear(transfer->manifest.id);
	if (err == 0) {
		memset(transfer, 0, sizeof(*transfer));
	}
	return err;
}
