cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(initialization_test)

target_include_directories(app PRIVATE ../.. ../../../easnfw-cloud/app/src
	../../../easnfw-sensor/app/include
	${ZEPHYR_NRFXLIB_MODULE_DIR}/nrf_modem/include)
target_compile_definitions(app PRIVATE CONFIG_LTE_LC_NETWORK_REGISTRATION_MODULE=1)
target_link_options(app PUBLIC -Wl,--wrap=fs_mount -Wl,--wrap=init_run
	-Wl,--wrap=mass_storage_init -Wl,--wrap=error_handling_report -Wl,--wrap=sensors_init
	-Wl,--wrap=cloud_readiness_start -Wl,--wrap=ifl_cloud_status_get
	-Wl,--wrap=ifl_init_status_get -Wl,--wrap=ifl_transmit_sync
	-Wl,--wrap=cloud_connectivity_get -Wl,--wrap=cloud_backend_delivery_request
	-Wl,--wrap=cloud_connectivity_start -Wl,--wrap=cloud_debug_start)
target_link_options(app PUBLIC -Wl,--wrap=boot_read_bank_header -Wl,--wrap=boot_fetch_active_slot)
set_source_files_properties(../../../easnfw-sensor/app/src/main.c
	PROPERTIES COMPILE_DEFINITIONS "main=sensor_app_main")
set_source_files_properties(../../../easnfw-cloud/app/src/main.c
	PROPERTIES COMPILE_DEFINITIONS "main=cloud_app_main")
set_source_files_properties(../../fw_upgrade/fw_upgrade.c PROPERTIES COMPILE_DEFINITIONS
	"CONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_MOVE=1;fw_upgrade_confirm=real_fw_upgrade_confirm;fw_upgrade_write=real_fw_upgrade_write;fw_upgrade_request=real_fw_upgrade_request;fw_upgrade_cancel=real_fw_upgrade_cancel")
set_source_files_properties(../../../easnfw-sensor/app/src/diagnostic_context.c
	PROPERTIES COMPILE_DEFINITIONS "diagnostic_context_get=sensor_diagnostic_context_get")
set_source_files_properties(../../../easnfw-cloud/app/src/diagnostic_context.c
	PROPERTIES COMPILE_DEFINITIONS "diagnostic_context_get=cloud_diagnostic_context_get")
target_sources(app PRIVATE
	src/main.c
	src/fw_upgrade.c
	src/fw_receiver.c
	src/fw_trial.c
	src/parser_thread.c
	src/uart.c
	src/command_rx.c
	src/command_tx.c
	src/verification.c
	src/upload.c
	src/ifl_runtime.c
	src/reset_history.c
	src/nvs_store.c
	src/nvs_startup.c
	src/reset_store.c
	src/cloud_connectivity.c
	src/mock_delivery.c
	src/mock_delivery_injection.c
	src/mock_update.c
	src/update_transfer.c
	src/mass_storage.c
	src/sensor_startup.c
	src/cloud_readiness.c
	src/cloud_fatal.c
	src/cloud_startup.c
	src/sensors.c
	../../../easnfw-cloud/app/src/connectivity.c
	../../../easnfw-cloud/app/src/mock_delivery.c
	../../../easnfw-cloud/app/src/mock_update.c
	../../../easnfw-cloud/app/src/mock_update_service.c
	../../../easnfw-cloud/app/src/update_transfer.c
	../../../easnfw-cloud/app/src/update_attempt.c
	../../../easnfw-cloud/app/src/mock_delivery_service.c
	../../../easnfw-cloud/app/src/mock_payload.c
	../../../easnfw-cloud/app/src/debug_payload.c
	../../../easnfw-cloud/app/src/power_on.c
	../../../easnfw-cloud/app/src/update_peer.c
	../../../easnfw-cloud/app/src/diagnostic_context.c
	../../../easnfw-cloud/app/src/main.c
	../../../easnfw-sensor/app/src/main.c
	../../fw_upgrade/fw_upgrade.c
	../../fw_upgrade/receiver.c
	../../fw_upgrade/receiver_protocol.c
	../../fw_upgrade/trial.c
	../../../easnfw-sensor/app/src/cloud_readiness.c
	../../../easnfw-sensor/app/src/diagnostic_context.c
	../../../easnfw-sensor/app/src/mass_storage.c
	../../../easnfw-sensor/app/src/sensors.c
	../initialization.c
	../power_on_payload.c
	../../error_handling/reset_history.c
	../../error_handling/reset_store.c
	../../error_handling/diagnostic_store.c
	../../error_handling/diagnostic_message.c
	../../error_handling/diagnostic_query.c
	../../nvs/nvs_store.c
	../../ifl/ifl.c
	../../ifl/ifl_uart.c
	../../ifl/ifl_parser.c
	../../ifl/thread_ifl_parser.c
	../../ifl/thread_ifl_command_rx.c
	../../ifl/thread_ifl_command_tx.c
	../../verification/verification.c
	../../verification/ifl_stress.c
	../../verification/upload.c
	../../verification/thread_upload.c
)
