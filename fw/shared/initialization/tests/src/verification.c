#include "initialization/initialization.h"
#include "verification/verification.h"

#include <string.h>
#include <zephyr/ztest.h>

ZTEST(verification, test_peer_snapshot_and_response_validation)
{
	static const uint8_t version[] = "1.2.3-test";
	const struct ifl_fw_info info = {
		.version = version,
		.version_len = sizeof(version) - 1,
		.reset_cause = 0x12345678,
	};
	uint8_t response[IFL_FW_INFO_MAX_SIZE + 10];
	size_t len;

	init_peer_info_reset();
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(len, 2);
	zassert_true(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_ok(init_peer_info_update(&info, 0x0102030405060708ULL));
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_equal(len, 15 + sizeof(version) - 1);
	zassert_true(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_mem_equal(response + 2, ((uint8_t[]){8, 7, 6, 5, 4, 3, 2, 1}), 8);
	zassert_mem_equal(response + 10, ((uint8_t[]){0x78, 0x56, 0x34, 0x12}), 4);
	zassert_mem_equal(response + 15, version, sizeof(version) - 1);
	zassert_false(verification_response_valid(VERIFICATION_PEER_INFO, response, len - 1));
	response[15] = 0xff;
	zassert_false(verification_response_valid(VERIFICATION_PEER_INFO, response, len));
	zassert_equal(verification_handle(VERIFICATION_PEER_INFO, response, 15, &len),
		      IFL_STAT__INTERNAL_ERR);
	zassert_equal(len, 0);
}

ZTEST(verification, test_status_and_invalid_requests)
{
	uint8_t response[9];
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_ERROR_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_ERROR_STATUS, response, len));
	response[1] = 2;
	zassert_false(verification_response_valid(VERIFICATION_ERROR_STATUS, response, len));
	zassert_equal(verification_handle(VERIFICATION_IFL_STATUS, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_IFL_STATUS, response, len));
	response[3] = 2;
	zassert_false(verification_response_valid(VERIFICATION_IFL_STATUS, response, len));
	zassert_equal(verification_handle(VERIFICATION_IFL_STATUS, response, 8, &len),
		      IFL_STAT__INTERNAL_ERR);
	zassert_equal(verification_handle(0xff, response, sizeof(response), &len),
		      IFL_STAT__BAD_PARAM);
	zassert_false(verification_response_valid(0xff, response, 2));
	zassert_false(verification_response_valid(VERIFICATION_IFL_STATUS, NULL, 0));
}

ZTEST(verification, test_reset_requires_current_boot_token)
{
	uint8_t request[1 + VERIFICATION_RESET_TOKEN_SIZE];
	uint8_t response[1 + VERIFICATION_RESET_TOKEN_SIZE];
	size_t len;

	zassert_equal(verification_handle(VERIFICATION_RESET_TOKEN, response,
					  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET_TOKEN, response, len));
	request[0] = VERIFICATION_RESET;
	memcpy(request + 1, response + 1, VERIFICATION_RESET_TOKEN_SIZE);
	zassert_equal(verification_handle_request(request, sizeof(request) - 1, response,
						  sizeof(response), &len), IFL_STAT__BAD_LEN);
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__BAD_PARAM);
	request[1] ^= 1;
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
	zassert_true(verification_response_valid(VERIFICATION_RESET, response, len));
	zassert_equal(verification_handle_request(request, sizeof(request), response,
						  sizeof(response), &len), IFL_STAT__OK);
}

ZTEST_SUITE(verification, NULL, NULL, NULL, NULL, NULL);
