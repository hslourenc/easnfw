cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr)
project(periodic_acquisition_test)

target_include_directories(app PRIVATE ../../include ../../../../shared)
target_sources(app PRIVATE src/main.c ../../src/periodic_acquisition.c)
