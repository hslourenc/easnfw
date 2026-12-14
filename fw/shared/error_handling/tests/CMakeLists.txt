cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(error_handling_test)

target_include_directories(app PRIVATE ../..)
target_link_options(app PUBLIC -Wl,--wrap=error_policy_reboot -Wl,--wrap=error_handling_notify_peer)
target_sources(app PRIVATE
	src/main.c
	../error_handling.c
	../diagnostic_store.c
	../diagnostic_message.c
	../error_policy.c
	../thread_error_handling.c
)
