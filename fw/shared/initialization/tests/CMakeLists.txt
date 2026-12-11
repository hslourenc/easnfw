cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(initialization_test)

target_include_directories(app PRIVATE ../..)
target_sources(app PRIVATE
	src/main.c
	src/parser_thread.c
	src/uart.c
	src/command_rx.c
	src/command_tx.c
	src/verification.c
	src/upload.c
	src/ifl_runtime.c
	../initialization.c
	../../ifl/ifl.c
	../../ifl/ifl_uart.c
	../../ifl/ifl_parser.c
	../../ifl/thread_ifl_parser.c
	../../ifl/thread_ifl_command_rx.c
	../../ifl/thread_ifl_command_tx.c
	../../verification/verification.c
	../../verification/upload.c
	../../verification/thread_upload.c
)
