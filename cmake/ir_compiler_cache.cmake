set(IRREDEN_COMPILER_CACHE AUTO CACHE STRING "Use ccache for C and C++ compilations (AUTO, ON, OFF)")
set_property(CACHE IRREDEN_COMPILER_CACHE PROPERTY STRINGS AUTO ON OFF)
if(NOT IRREDEN_COMPILER_CACHE MATCHES "^(AUTO|ON|OFF)$")
    message(FATAL_ERROR "IRREDEN_COMPILER_CACHE must be AUTO, ON or OFF")
endif()

# The launcher itself is directory-scoped so a reconfigure can turn it off.
# build_time.py needs the active executable, including after a PATH change.
unset(IRREDEN_CCACHE CACHE)
if(IRREDEN_COMPILER_CACHE STREQUAL "OFF" OR
   (IRREDEN_COMPILER_CACHE STREQUAL "AUTO" AND
    (CMAKE_HOST_WIN32 OR WIN32 OR NOT PROJECT_IS_TOP_LEVEL)))
    return()
endif()
if(DEFINED CMAKE_C_COMPILER_LAUNCHER OR DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
    return()
endif()

find_program(IRREDEN_CCACHE ccache)
if(NOT IRREDEN_CCACHE)
    if(IRREDEN_COMPILER_CACHE STREQUAL "ON")
        message(FATAL_ERROR "IRREDEN_COMPILER_CACHE=ON requires ccache on PATH")
    endif()
    return()
endif()

# Relative input paths share entries across checkouts. Map the compiler's
# working directory too, so debug info never points at the populating tree.
add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
# ccache hands the compiler relative paths. Keep __FILE__ relative to the
# source root, even when make compiles in a target's build subdirectory.
if(CMAKE_GENERATOR MATCHES "Makefiles")
    set(_ir_compile_dir "$<TARGET_PROPERTY:BINARY_DIR>")
else()
    set(_ir_compile_dir "${CMAKE_BINARY_DIR}")
endif()
add_compile_options("-fmacro-prefix-map=$<PATH:RELATIVE_PATH,${CMAKE_SOURCE_DIR},${_ir_compile_dir}>=.")
set(CMAKE_C_COMPILER_LAUNCHER
    "${IRREDEN_CCACHE}" "base_dir=${CMAKE_SOURCE_DIR}" compiler_check=content
    hard_link=false file_clone=false absolute_paths_in_stderr=true max_size=5GiB)
set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_C_COMPILER_LAUNCHER}")
