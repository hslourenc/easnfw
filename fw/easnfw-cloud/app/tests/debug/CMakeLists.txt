cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(debug_payload_test)

target_include_directories(app PRIVATE ../../src ../../../../shared)
target_sources(app PRIVATE
	src/main.c
	../../src/debug_payload.c
	../../src/mock_payload.c
	../../src/mock_delivery.c
	../../../../shared/error_handling/diagnostic_store.c
	../../../../shared/error_handling/diagnostic_message.c
)
