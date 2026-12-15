# Executed membership check for the IrredenEngineTest source list.
#
# test/CMakeLists.txt lists every test source by hand in the
# add_executable(IrredenEngineTest ...) block, with no glob. A tracked
# test/**/*.cpp that block does not name never builds: no error, no warning,
# and its tests never run, which reads exactly like a passing suite. This
# check fails, naming each such file.
#
# One direction only: a listed name with no tracked file already fails the
# build. A source listed twice (the fp-contract variants) is compared as a
# set. `#` line comments are stripped from the CMake text first, so a
# commented-out entry reads as absent, not present.
#
# Keeping this as a no-configure pass is deliberate: a configure-time
# FATAL_ERROR would only fire for someone who configures, and it would need an
# edit to test/CMakeLists.txt itself.

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")

if(NOT COMMAND _irreden_list_source_files)
    include("${PROJECT_ROOT}/cmake/ir_quality_tools.cmake")
endif()

set(test_dir "${PROJECT_ROOT}/test")
set(test_cmake "${test_dir}/CMakeLists.txt")

_irreden_list_source_files(test_sources "${PROJECT_ROOT}" "test/*.cpp")
list(LENGTH test_sources test_source_count)
if(test_source_count EQUAL 0)
    message(FATAL_ERROR
        "Test source list check collected 0 test/**/*.cpp file(s) under "
        "${test_dir} -- the file set is mis-scoped. Fix the path rather than "
        "trusting a clean result with nothing compared."
    )
endif()

if(NOT EXISTS "${test_cmake}")
    message(FATAL_ERROR "Test source list check: ${test_cmake} not found.")
endif()
file(READ "${test_cmake}" test_cmake_text)
string(REGEX REPLACE "#[^\n]*" "" test_cmake_text "${test_cmake_text}")

# The block ends at the first ")": test source paths carry no parentheses.
string(REGEX MATCH
    "add_executable\\([ \t\r\n]*IrredenEngineTest[^)]*\\)"
    test_block "${test_cmake_text}")
if(test_block STREQUAL "")
    message(FATAL_ERROR
        "Test source list check: no add_executable(IrredenEngineTest ...) "
        "block in ${test_cmake}. Fix the check rather than trusting a clean "
        "result with no source list parsed."
    )
endif()

string(REGEX MATCHALL "[^ \t\r\n;()]+\\.cpp" listed_sources "${test_block}")
list(REMOVE_DUPLICATES listed_sources)

set(unlisted_sources "")
foreach(source IN LISTS test_sources)
    file(RELATIVE_PATH relative_source "${test_dir}" "${source}")
    list(FIND listed_sources "${relative_source}" listed_index)
    if(listed_index EQUAL -1)
        list(APPEND unlisted_sources "test/${relative_source}")
    endif()
endforeach()

if(unlisted_sources)
    list(JOIN unlisted_sources "\n  " unlisted_text)
    message(FATAL_ERROR
        "Test source list check: tracked test source(s) missing from the "
        "add_executable(IrredenEngineTest ...) list in test/CMakeLists.txt. "
        "An unlisted .cpp never builds and its tests never run:\n"
        "  ${unlisted_text}"
    )
endif()

message(STATUS
    "Test source list check compared ${test_source_count} test source "
    "file(s) against test/CMakeLists.txt: none unlisted.")
