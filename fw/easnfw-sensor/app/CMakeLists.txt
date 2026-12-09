cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr)
project(EASN_FW)

target_include_directories(app PRIVATE
	include
	../../shared
)

target_sources(app PRIVATE
	src/main.c
	src/app_info.c
	src/fw_upgrade.c
)

target_sources_ifdef(CONFIG_EASNFW_IMG_TYPE_VERIF app PRIVATE
	src/verif/shell.c
)
