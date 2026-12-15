cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(update_activation_test)

target_include_directories(app PRIVATE ../../src ../../../../shared)
target_compile_definitions(app PRIVATE CONFIG_EASNFW_EXPERIMENTAL_UPDATE_ACTIVATION=1)
target_sources(app PRIVATE src/main.c ../../src/update_service.c)
target_link_options(app PUBLIC -Wl,--wrap=sys_reboot)
