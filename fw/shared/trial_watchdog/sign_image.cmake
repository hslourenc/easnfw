# Append the contract without discarding application-provided imgtool options.
if(NOT CONFIG_EASNFW_TRIAL_WATCHDOG_APPLICATION OR
   CONFIG_MCUBOOT_GENERATE_UNSIGNED_IMAGE OR
   CONFIG_MCUBOOT_SIGNATURE_KEY_FILE STREQUAL "")
  message(FATAL_ERROR "Trial watchdog contracts require a signed watchdog-enabled application")
endif()

zephyr_get(signing_script VAR SIGNING_SCRIPT SYSBUILD)
if(NOT signing_script STREQUAL "${ZEPHYR_NRF_MODULE_DIR}/cmake/sysbuild/image_signing.cmake")
  message(FATAL_ERROR "Unsupported signing script for trial watchdog contract")
endif()
zephyr_get(contract_component VAR EASNFW_TRIAL_WATCHDOG_COMPONENT SYSBUILD)
if(NOT contract_component STREQUAL "1" AND NOT contract_component STREQUAL "2")
  message(FATAL_ERROR "Invalid trial watchdog component")
endif()
set(contract_hex "010${contract_component}0000")
set(hex_digits "0123456789abcdef")
foreach(shift 0 8 16 24)
  math(EXPR byte "(${CONFIG_EASNFW_TRIAL_WATCHDOG_TIMEOUT_MS} >> ${shift}) & 255")
  math(EXPR high "${byte} >> 4")
  math(EXPR low "${byte} & 15")
  string(SUBSTRING "${hex_digits}" ${high} 1 high_digit)
  string(SUBSTRING "${hex_digits}" ${low} 1 low_digit)
  string(APPEND contract_hex "${high_digit}${low_digit}")
endforeach()

set(CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS
    "${CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS} --custom-tlv 0xa0 0x${contract_hex}" PARENT_SCOPE)
