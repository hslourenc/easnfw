cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(EASN_FW)

target_include_directories(app PRIVATE
	include
	../../shared
)

target_sources(app PRIVATE
	src/main.c
	../../shared/error_handling/error_handling.c
	../../shared/error_handling/thread_error_handling.c
	../../shared/initialization/initialization.c
	../../shared/fw_upgrade/fw_upgrade.c
	../../shared/ifl/ifl.c
	../../shared/ifl/ifl_uart.c
	../../shared/ifl/ifl_parser.c
	../../shared/ifl/thread_ifl_parser.c
	../../shared/ifl/thread_ifl_command_rx.c
	../../shared/ifl/thread_ifl_command_tx.c
)

target_sources_ifdef(CONFIG_EASNFW_IMG_TYPE_VERIF app PRIVATE
	src/verif/shell.c
	../../shared/verification/verification.c
)
