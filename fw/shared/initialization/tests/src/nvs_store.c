/**
 * @file nvs_store.c
 * @brief Test non-volatile storage initialization.
 */
#include "nvs/nvs_store.h"
#include "error_handling/diagnostic_store.h"

#include <errno.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/ztest.h>

#define TEST_NVS_ENTRY 0xff00

ZTEST(nvs_store, test_write_and_read_entry)
{
	uint32_t expected = 0x12345678;
	uint32_t value = 0;
	uint64_t oversized = 0;

	zassert_ok(nvs_store_init());
	zassert_ok(nvs_store_init());
	zassert_equal(nvs_store_read(TEST_NVS_ENTRY, &value, sizeof(value)), -ENOENT);
	zassert_ok(nvs_store_write(TEST_NVS_ENTRY, &expected, sizeof(expected)));
	zassert_ok(nvs_store_read(TEST_NVS_ENTRY, &value, sizeof(value)));
	zassert_equal(value, expected);
	zassert_equal(nvs_store_read(TEST_NVS_ENTRY, &oversized, sizeof(oversized)),
		      -EBADMSG);
	zassert_ok(nvs_store_write(TEST_NVS_ENTRY, &expected, sizeof(expected)));
}

ZTEST(nvs_store, test_rejects_empty_buffers)
{
	uint32_t value = 0;

	zassert_equal(nvs_store_write(TEST_NVS_ENTRY, NULL, sizeof(value)), -EINVAL);
	zassert_equal(nvs_store_write(TEST_NVS_ENTRY, &value, 0), -EINVAL);
	zassert_equal(nvs_store_read(TEST_NVS_ENTRY, NULL, sizeof(value)), -EINVAL);
	zassert_equal(nvs_store_read(TEST_NVS_ENTRY, &value, 0), -EINVAL);
}

ZTEST(nvs_store, test_diagnostic_snapshot_legacy_upgrade)
{
	uint8_t legacy[28] = {0};
	struct error_diagnostic snapshot;

	zassert_ok(nvs_store_init());
	sys_put_le32(0x45414944U, legacy);
	sys_put_le32(1, legacy + 4);
	sys_put_le32(ERR_NVS_INIT_FAILED, legacy + 8);
	sys_put_le64(123, legacy + 12);
	sys_put_le32(IFL_INIT_STATUS_SUCCESS, legacy + 20);
	sys_put_le32(crc32_ieee(legacy, 24), legacy + 24);
	zassert_ok(nvs_store_write(NVS_STORE_DIAGNOSTIC, legacy, sizeof(legacy)));
	zassert_ok(diagnostic_store_read(&snapshot));
	zassert_equal(snapshot.context.component, DIAGNOSTIC_COMPONENT_UNKNOWN);
	zassert_equal(snapshot.uptime_ms, 123);

	snapshot.context.component = DIAGNOSTIC_COMPONENT_SENSOR;
	snapshot.context.sensor.acquisition_stopped = 1;
	zassert_ok(diagnostic_store_write(&snapshot));
	zassert_ok(diagnostic_store_read(&snapshot));
	zassert_equal(snapshot.context.component, DIAGNOSTIC_COMPONENT_SENSOR);
	zassert_equal(snapshot.context.sensor.acquisition_stopped, 1);
}

ZTEST_SUITE(nvs_store, NULL, NULL, NULL, NULL, NULL);
