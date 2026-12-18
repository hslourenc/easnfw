include_guard(GLOBAL)

# SDK modules can inject sources into app, so filter sources rather than targets.
function(easnfw_enable_gcc_analysis target)
  zephyr_get(EASNFW_GCC_ANALYSIS SYSBUILD LOCAL)
  if(NOT EASNFW_GCC_ANALYSIS)
    return()
  endif()

  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU" OR
     CMAKE_C_COMPILER_VERSION VERSION_LESS 10.0)
    message(FATAL_ERROR "EASNFW static analysis requires analyzer-enabled GCC >= 10")
  endif()

  get_filename_component(project_source_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." REALPATH)
  get_filename_component(build_root "${CMAKE_BINARY_DIR}" REALPATH)
  get_target_property(target_source_dir ${target} SOURCE_DIR)
  get_target_property(sources ${target} SOURCES)
  foreach(source IN LISTS sources)
    if(NOT source MATCHES "\\.c$")
      continue()
    endif()
    get_filename_component(source_path "${source}" REALPATH BASE_DIR "${target_source_dir}")
    string(FIND "${source_path}" "${project_source_root}/" prefix)
    string(FIND "${source_path}" "${build_root}/" build_prefix)
    if(prefix EQUAL 0 AND NOT build_prefix EQUAL 0)
      # GCC 14's analyzer misreads compiler-generated switch lookup tables.
      set_property(SOURCE "${source_path}" TARGET_DIRECTORY ${target}
        APPEND PROPERTY COMPILE_OPTIONS -fanalyzer -fno-tree-switch-conversion)
    endif()
  endforeach()
endfunction()
