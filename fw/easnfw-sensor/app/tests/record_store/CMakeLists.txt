cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(record_store_test)

target_include_directories(app PRIVATE ../../include ../../../../shared
	../../../../easnfw-cloud/app/src)
target_sources(app PRIVATE src/main.c ../../src/record_store.c ../../src/acquisition.c
	../../src/record_delivery.c ../../src/mock_delivery_client.c ../../src/power_on.c
	../../src/periodic_acquisition.c
	../../../../shared/initialization/power_on_payload.c
	../../../../easnfw-cloud/app/src/mock_delivery.c)
target_link_options(app PUBLIC -Wl,--wrap=fs_write -Wl,--wrap=fs_close)
