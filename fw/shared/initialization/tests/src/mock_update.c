/**
 * @file mock_update.c
 * @brief Test simulated update initialization.
 */
#include "mock_update.h"
#include "mock_update_service.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

void test_override_cloud_connectivity(bool enabled, bool online);

ZTEST(mock_update, test_bounded_stream_retries_and_disconnect)
{
	struct mock_update backend = {0};
	struct mock_update_manifest manifest = {
		.id = {1},
		.target = MOCK_UPDATE_SENSOR,
		.version = {.major = 1},
		.length = 7,
		.crc32 = 123,
	};
	struct mock_update_manifest discovered;
	const struct mock_update_version installed = {0};
	const uint8_t wrong[FW_RECEIVER_ID_SIZE] = {2};
	const uint8_t first[] = {1, 2, 3, 4};
	const uint8_t last[] = {5, 6, 7};
	uint8_t output[FW_RECEIVER_FRAGMENT_SIZE];
	size_t length;

	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
	zassert_ok(mock_update_offer(&backend, &manifest));
	zassert_ok(mock_update_offer(&backend, &manifest));
	manifest.version.build++;
	zassert_equal(mock_update_offer(&backend, &manifest), -EBUSY);
	manifest.version.build--;
	manifest.crc32++;
	zassert_equal(mock_update_offer(&backend, &manifest), -EBUSY);
	manifest.crc32--;
	zassert_equal(mock_update_discover(&backend, false, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENETDOWN);
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_CLOUD, &installed,
					    &discovered), -ENOENT);
	zassert_ok(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					&discovered));
	zassert_equal(discovered.length, manifest.length);
	zassert_equal(mock_update_read(&backend, true, manifest.id, 0, output,
				       sizeof(output), &length), -EAGAIN);
	zassert_equal(mock_update_supply(&backend, wrong, 0, first, sizeof(first)), -ESTALE);
	zassert_ok(mock_update_supply(&backend, manifest.id, 0, first, sizeof(first)));
	zassert_ok(mock_update_supply(&backend, manifest.id, 0, first, sizeof(first)));
	zassert_equal(mock_update_supply(&backend, manifest.id, 4, last, sizeof(last)), -EBUSY);
	zassert_equal(mock_update_read(&backend, false, manifest.id, 0, output,
				       sizeof(output), &length), -ENETDOWN);
	zassert_equal(mock_update_read(&backend, true, manifest.id, 0, output, 3, &length),
		      -ENOSPC);
	zassert_ok(mock_update_read(&backend, true, manifest.id, 0, output,
				    sizeof(output), &length));
	zassert_equal(length, sizeof(first));
	zassert_mem_equal(output, first, length);
	zassert_equal(mock_update_complete(&backend, manifest.id), -EAGAIN);
	zassert_ok(mock_update_consume(&backend, manifest.id, 0, sizeof(first)));
	zassert_ok(mock_update_consume(&backend, manifest.id, 0, sizeof(first)));
	zassert_ok(mock_update_supply(&backend, manifest.id, 0, first, sizeof(first)));
	zassert_ok(mock_update_supply(&backend, manifest.id, 4, last, sizeof(last)));
	zassert_ok(mock_update_read(&backend, true, manifest.id, 4, output,
				    sizeof(output), &length));
	zassert_mem_equal(output, last, length);
	zassert_ok(mock_update_consume(&backend, manifest.id, 4, sizeof(last)));
	zassert_ok(mock_update_complete(&backend, manifest.id));
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
	zassert_equal(mock_update_clear(&backend, wrong), -ESTALE);
	zassert_ok(mock_update_clear(&backend, manifest.id));
	zassert_ok(mock_update_clear(&backend, manifest.id));
	zassert_equal(mock_update_offer(&backend, &manifest), -ESTALE);
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
}

ZTEST(mock_update, test_discovery_only_offers_newer_numeric_versions)
{
	struct mock_update backend = {0};
	struct mock_update_manifest manifest = {
		.id = {4}, .target = MOCK_UPDATE_SENSOR,
		.version = {.major = 2, .minor = 3, .revision = 4, .build = 5},
		.length = 4,
	};
	struct mock_update_manifest discovered;
	struct mock_update_version installed = manifest.version;

	zassert_ok(mock_update_offer(&backend, &manifest));
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
	installed.build++;
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
	installed = (struct mock_update_version) {.major = 3};
	zassert_equal(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					    &discovered), -ENOENT);
	installed = (struct mock_update_version) {.major = 2, .minor = 3, .revision = 4,
						 .build = 4};
	zassert_ok(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					&discovered));
	installed = (struct mock_update_version) {.major = 2, .minor = 3, .revision = 3,
						 .build = UINT32_MAX};
	zassert_ok(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					&discovered));
	installed = (struct mock_update_version) {.major = 2, .minor = 2,
						 .revision = UINT16_MAX, .build = UINT32_MAX};
	zassert_ok(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					&discovered));
	installed = (struct mock_update_version) {.major = 1, .minor = UINT8_MAX,
						 .revision = UINT16_MAX, .build = UINT32_MAX};
	zassert_ok(mock_update_discover(&backend, true, MOCK_UPDATE_SENSOR, &installed,
					&discovered));
}

ZTEST(mock_update, test_service_synchronizes_stream_and_checks_connectivity)
{
	const struct mock_update_manifest manifest = {
		.id = {3}, .target = MOCK_UPDATE_CLOUD, .version = {.major = 1},
		.length = 4, .crc32 = 23,
	};
	const struct mock_update_version installed = {0};
	const uint8_t block[] = {1, 2, 3, 4};
	struct mock_update_manifest discovered;
	struct mock_update_status status;
	uint8_t output[sizeof(block)];
	size_t length;

	test_override_cloud_connectivity(true, false);
	zassert_ok(cloud_mock_update_offer(&manifest));
	zassert_ok(cloud_mock_update_supply(manifest.id, 0, block, sizeof(block)));
	zassert_ok(cloud_update_source_status(&status));
	zassert_true(status.active);
	zassert_equal(status.offset, 0);
	zassert_equal(status.block_length, sizeof(block));
	zassert_equal(cloud_update_source_discover(MOCK_UPDATE_CLOUD, &installed, &discovered),
		      -ENETDOWN);
	zassert_equal(cloud_update_source_discover(MOCK_UPDATE_CLOUD, NULL, &discovered), -EINVAL);
	zassert_equal(cloud_update_source_read(manifest.id, 0, output, sizeof(output), &length),
		      -ENETDOWN);

	test_override_cloud_connectivity(true, true);
	zassert_ok(cloud_update_source_discover(MOCK_UPDATE_CLOUD, &installed, &discovered));
	zassert_mem_equal(discovered.id, manifest.id, sizeof(manifest.id));
	zassert_ok(cloud_update_source_read(manifest.id, 0, output, sizeof(output), &length));
	zassert_equal(length, sizeof(block));
	zassert_mem_equal(output, block, length);
	zassert_ok(cloud_update_source_consume(manifest.id, 0, length));
	zassert_ok(cloud_update_source_complete(manifest.id));
	zassert_ok(cloud_update_source_status(&status));
	zassert_true(status.complete);
	zassert_equal(status.offset, sizeof(block));
	zassert_ok(cloud_update_source_clear(manifest.id));
	test_override_cloud_connectivity(false, false);
}

ZTEST_SUITE(mock_update, NULL, NULL, NULL, NULL, NULL);
