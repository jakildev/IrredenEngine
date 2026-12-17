# Script-mode entry point for the header convention checks.
#
# The `header-checks` and `lint` targets only exist after a full CMake
# *configure*, which pulls the whole FetchContent dependency graph and needs a
# compiler. The checks themselves need neither: irreden_collect_quality_files
# only asks git for a file listing and run_header_convention_checks.cmake only
# reads text. This wrapper is what lets CI run them on their own:
#
#   cmake -DPROJECT_ROOT=<repo-root> -P cmake/run_header_checks_standalone.cmake
#
# Deliberately a thin shim. It delegates every actual rule to
# run_header_convention_checks.cmake,
# run_header_function_static_check.cmake, run_metal_kernel_registry_check.cmake,
# run_metal_scratch_consumer_check.cmake,
# run_save_inventory_population_check.cmake,
# run_glsl_reserved_word_check.cmake, run_test_source_list_check.cmake,
# run_commented_file_check.cmake, and
# run_common_cross_domain_include_check.cmake and
# run_header_using_directive_check.cmake, AND collects the same
# file set the `header-checks` / `lint` targets collect —
# irreden_collect_quality_files with INCLUDE_RENDER_BACKENDS, the sibling call
# site being irreden_add_quality_targets in cmake/ir_quality_tools.cmake — so
# the CI path and the targets cannot drift into checking different things.
#
# The flag is load-bearing, not decoration. Without it this call inherits the
# style tools' reject list and the scan silently loses the 9 first-party headers
# under engine/render/**/{gl_wrap,metal}/. This entry point is the only one
# that runs these checks in CI, so a narrow list here is a hole in the merge
# gate, not a slower version of it.
#
# run_pi_conversion_check.cmake is delegated to as well. It collects its own
# file set, which adds .mm and .tpp.

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

if(NOT EXISTS "${PROJECT_ROOT}/cmake/ir_quality_tools.cmake")
    message(FATAL_ERROR
        "PROJECT_ROOT does not look like the engine repo root: ${PROJECT_ROOT}")
endif()

# irreden_collect_quality_files resolves its search roots against
# PROJECT_SOURCE_DIR, which script mode never sets for us.
set(PROJECT_SOURCE_DIR "${PROJECT_ROOT}")
include("${PROJECT_ROOT}/cmake/ir_quality_tools.cmake")

irreden_collect_quality_files(quality_files INCLUDE_RENDER_BACKENDS)
if(quality_files STREQUAL "")
    message(FATAL_ERROR "No files found under ${PROJECT_ROOT}.")
endif()

# run_header_convention_checks.cmake consumes a file list as an includable
# script, not as a variable — write one to a temp path and hand it over.
set(quality_file_list "${CMAKE_CURRENT_LIST_DIR}/../.header-checks-files.cmake")
if(DEFINED OUTPUT_FILE_LIST AND NOT OUTPUT_FILE_LIST STREQUAL "")
    set(quality_file_list "${OUTPUT_FILE_LIST}")
endif()
_irreden_write_quality_file_list("${quality_file_list}" ${quality_files})

set(QUALITY_FILE_LIST "${quality_file_list}")
include("${PROJECT_ROOT}/cmake/run_header_convention_checks.cmake")
include("${PROJECT_ROOT}/cmake/run_header_function_static_check.cmake")

file(REMOVE "${quality_file_list}")

include("${PROJECT_ROOT}/cmake/run_include_resolution_check.cmake")
include("${PROJECT_ROOT}/cmake/run_pi_conversion_check.cmake")
include("${PROJECT_ROOT}/cmake/run_metal_kernel_registry_check.cmake")
include("${PROJECT_ROOT}/cmake/run_metal_scratch_consumer_check.cmake")
include("${PROJECT_ROOT}/cmake/run_save_inventory_population_check.cmake")
include("${PROJECT_ROOT}/cmake/run_glsl_reserved_word_check.cmake")
include("${PROJECT_ROOT}/cmake/run_test_source_list_check.cmake")
include("${PROJECT_ROOT}/cmake/run_commented_file_check.cmake")
include("${PROJECT_ROOT}/cmake/run_common_cross_domain_include_check.cmake")
include("${PROJECT_ROOT}/cmake/run_header_using_directive_check.cmake")
