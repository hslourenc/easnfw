cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(update_service_test)

target_include_directories(app PRIVATE ../../src ../../../../shared)
target_sources(app PRIVATE src/main.c ../../src/update_service.c)
