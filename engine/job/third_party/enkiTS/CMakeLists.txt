cmake_minimum_required(VERSION 3.15)

project(enkiTS LANGUAGES CXX)

# enkiTS — Doug Binks' task scheduler. zlib license, header + a handful
# of .cpp files. Upstream is a vanilla CMake project so
# FetchContent_MakeAvailable is enough; no native Makefile invocation
# (the LuaJIT precedent next door) needed.
#
# Default fetches the v1.12 commit as a hash-checked source archive (no git
# history lands in _deps). Set IR_ENKITS_GIT_REF to a branch or tag name to
# shallow-clone a mutable reference instead.
# The ref is the only knob: enkiTS' own CMakeLists.txt builds a static
# library called `enkiTS` by default, which we re-export as the IMPORTED
# target `enkits` to keep the engine-side link name consistent with the
# `lua` rename in `engine/script/third_party/luajit/CMakeLists.txt`.
include(FetchContent)
include("${CMAKE_CURRENT_LIST_DIR}/../../../../cmake/ir_dependency_pins.cmake")

set(IR_ENKITS_GIT_REF "" CACHE STRING
    "enkiTS branch or tag to shallow-clone instead of the pinned v1.12 archive")

# Force-disable enkiTS' optional targets so the vendor add_subdirectory
# does not pollute our `all` target with example binaries or its test
# executable. These cache entries must be set BEFORE FetchContent runs
# enkiTS' CMakeLists.txt.
set(ENKITS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ENKITS_BUILD_SHARED   OFF CACHE BOOL "" FORCE)
set(ENKITS_BUILD_C_INTERFACE OFF CACHE BOOL "" FORCE)
set(ENKITS_INSTALL OFF CACHE BOOL "" FORCE)

if(IR_ENKITS_GIT_REF)
    FetchContent_Declare(
        enkiTS_src
        GIT_REPOSITORY ${IR_PIN_ENKITS_REPOSITORY}
        GIT_TAG        ${IR_ENKITS_GIT_REF}
        GIT_SHALLOW    TRUE
    )
else()
    FetchContent_Declare(
        enkiTS_src
        URL      ${IR_PIN_ENKITS_URL}
        URL_HASH ${IR_PIN_ENKITS_URL_HASH}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
endif()

FetchContent_MakeAvailable(enkiTS_src)

# Match the lua/luajit pattern: alias the upstream target name to a
# stable downstream name. enkiTS upstream produces a static lib called
# `enkiTS` (lowercase variants on some forks); we expose it as
# `enkits` so the engine link line stays canonical even if upstream
# renames.
if(TARGET enkiTS)
    add_library(enkits ALIAS enkiTS)
else()
    message(FATAL_ERROR
        "enkiTS FetchContent did not produce an `enkiTS` target. "
        "Upstream may have renamed it; update engine/job/third_party/"
        "enkiTS/CMakeLists.txt to alias the new name.")
endif()
