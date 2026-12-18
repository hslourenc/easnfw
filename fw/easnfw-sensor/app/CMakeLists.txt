cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(EASN_FW)

include(${CMAKE_CURRENT_LIST_DIR}/acquisition_config.cmake)

target_include_directories(app PRIVATE
	include
	../../shared
)

target_sources(app PRIVATE
	src/main.c
	src/acquisition.c
	src/cloud_readiness.c
	src/diagnostic_context.c
	src/diagnostic_publish.c
	src/mass_storage.c
	src/periodic_acquisition.c
	src/power_on.c
	src/record_store.c
	src/record_delivery.c
	src/sensors.c
	../../shared/error_handling/error_handling.c
	../../shared/error_handling/diagnostic_store.c
	../../shared/error_handling/diagnostic_message.c
	../../shared/error_handling/diagnostic_query.c
	../../shared/error_handling/error_policy.c
	../../shared/error_handling/reset_history.c
	../../shared/error_handling/reset_store.c
	../../shared/error_handling/thread_error_handling.c
	../../shared/nvs/nvs_store.c
	../../shared/initialization/initialization.c
	../../shared/initialization/power_on_payload.c
	../../shared/fw_upgrade/fw_upgrade.c
	../../shared/ifl/ifl.c
	../../shared/ifl/ifl_uart.c
	../../shared/ifl/ifl_parser.c
	../../shared/ifl/thread_ifl_parser.c
	../../shared/ifl/thread_ifl_command_rx.c
	../../shared/ifl/thread_ifl_command_tx.c
)

target_sources_ifdef(CONFIG_EASNFW_AUTOMATIC_UPDATE_RECEIVER app PRIVATE
	src/update_quiesce.c
	../../shared/fw_upgrade/receiver.c
	../../shared/fw_upgrade/receiver_protocol.c
	../../shared/fw_upgrade/thread_receiver.c
	../../shared/fw_upgrade/trial.c
)

target_sources_ifdef(CONFIG_EASNFW_IMG_TYPE_VERIF app PRIVATE
	src/verif/shell.c
	../../shared/verification/verification.c
	../../shared/verification/ifl_stress.c
)

target_sources_ifdef(CONFIG_EASNFW_MOCK_DELIVERY app PRIVATE
	src/mock_delivery_client.c
)

target_sources_ifdef(CONFIG_EASNFW_IMG_TYPE_NATURAL app PRIVATE
	../../shared/resource_monitor/resource_monitor.c
)

target_sources_ifndef(CONFIG_EASNFW_MOCK_DELIVERY app PRIVATE
	src/backend_unavailable.c
)

include(${CMAKE_CURRENT_LIST_DIR}/../../shared/gcc_analysis.cmake)
easnfw_enable_gcc_analysis(app)
