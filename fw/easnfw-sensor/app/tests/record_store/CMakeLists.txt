cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(record_store_test)

include(${CMAKE_CURRENT_LIST_DIR}/../../acquisition_config.cmake)

target_include_directories(app PRIVATE ../../include ../../../../shared
	../../../../easnfw-cloud/app/src)
target_sources(app PRIVATE src/main.c ../../src/record_store.c ../../src/acquisition.c
	../../src/update_quiesce.c
	../../src/record_delivery.c ../../src/mock_delivery_client.c ../../src/power_on.c
	../../src/backend_unavailable.c
	../../src/periodic_acquisition.c
	../../../../shared/initialization/power_on_payload.c
	../../../../easnfw-cloud/app/src/mock_delivery.c
	../../../../easnfw-cloud/app/src/backend_unavailable.c)
set_source_files_properties(../../src/backend_unavailable.c PROPERTIES
	COMPILE_DEFINITIONS "backend_delivery_client_request=unavailable_delivery_client_request")
target_link_options(app PUBLIC -Wl,--wrap=fs_write -Wl,--wrap=fs_read -Wl,--wrap=fs_close
	-Wl,--wrap=fs_closedir -Wl,--wrap=fs_unlink
	-Wl,--wrap=backend_delivery_client_request)
