/**
 * @file parser_thread.c
 * @brief Test inter-firmware frame parser thread startup.
 */
#include "error_handling/error_handling.h"
#include "ifl/ifl.h"
#include "objects/msgqueues.h"
#include "objects/semaphores.h"
#include "objects/threads.h"

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

K_THREAD_STACK_DEFINE(parser_stack, 2048);
K_SEM_DEFINE(error_reported, 0, 1);
static struct k_thread parser_thread;
enum easnfw_error last_error;
unsigned int nvs_failure_reports;
static struct ifl_rx_msgq_data received;

/** @brief Provide the error handling report test fixture. */
int error_handling_report(enum easnfw_error error)
{
	last_error = error;
	if (error == ERR_NVS_INIT_FAILED) {
		nvs_failure_reports++;
	}
	k_sem_give(&error_reported);
	return 0;
}

ZTEST(ifl_parser_worker, test_startup_gate_and_frame_routing)
{
	static const uint8_t payload[] = {1, 0, 2};
	struct ifl_startup_gate gate;
	struct ifl_chunk_msgq_data chunk = {0};
	struct ifl_frame frame = {
		.type = IFL_FRAME_COMMAND, .command = 2,
		.payload = payload, .payload_len = sizeof(payload),
	};
	size_t first_len, second_len;

	k_sem_reset(&error_reported);
	zassert_ok(ifl_parser_thread_prepare());
	zassert_ok(k_sem_init(&gate.sem, 0, 1));
	atomic_set(&gate.succeeded, 0);
	zassert_not_null(k_thread_create(&parser_thread, parser_stack,
					 K_THREAD_STACK_SIZEOF(parser_stack),
					 ifl_parser_thread_entry, &gate, NULL, NULL,
					 5, 0, K_NO_WAIT));
	k_sem_give(&gate.sem);
	zassert_ok(k_thread_join(&parser_thread, K_SECONDS(1)));

	atomic_set(&gate.succeeded, 1);
	zassert_not_null(k_thread_create(&parser_thread, parser_stack,
					 K_THREAD_STACK_SIZEOF(parser_stack),
					 ifl_parser_thread_entry, &gate, NULL, NULL,
					 5, 0, K_NO_WAIT));
	zassert_ok(ifl_frame_encode(&frame, chunk.data, sizeof(chunk.data), &first_len));
	frame.type = IFL_FRAME_ACK;
	zassert_ok(ifl_frame_encode(&frame, chunk.data + first_len,
				    sizeof(chunk.data) - first_len, &second_len));
	chunk.len = first_len + second_len;
	chunk.time_ms = 1;
	zassert_ok(k_msgq_put(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
	zassert_equal(k_msgq_get(&ifl_command_rx_queue, &received, K_NO_WAIT), -ENOMSG);
	k_sem_give(&gate.sem);
	zassert_ok(k_msgq_get(&ifl_command_rx_queue, &received, K_SECONDS(1)));
	zassert_equal(received.type, IFL_FRAME_COMMAND);
	zassert_equal(received.receive_order, 1);
	zassert_equal(received.payload_len, sizeof(payload));
	zassert_mem_equal(received.payload, payload, sizeof(payload));
	zassert_ok(k_msgq_get(&ifl_command_reply_queue, &received, K_SECONDS(1)));
	zassert_equal(received.type, IFL_FRAME_ACK);
	zassert_equal(received.receive_order, 2);

	for (int i = 0; i < CONFIG_IFL_RX_FRAME_QUEUE_SIZE; ++i) {
		zassert_ok(k_msgq_put(&ifl_command_rx_queue, &received, K_NO_WAIT));
	}
	chunk.len = first_len;
	chunk.time_ms = 2;
	zassert_ok(k_msgq_put(&ifl_rx_chunk_queue, &chunk, K_NO_WAIT));
	zassert_ok(k_sem_take(&error_reported, K_SECONDS(1)));
	zassert_equal(last_error, ERR_IFL_RX_MSGQ_FULL);
	k_thread_abort(&parser_thread);
}

ZTEST_SUITE(ifl_parser_worker, NULL, NULL, NULL, NULL, NULL);
