# Closing report of the prefab-header-compile target: one line per stale
# baseline entry, then the totals.
#
# scripts/tighten_prefab_header_baseline.py parses these lines from the hosted
# job's log, so their wording and its two patterns change together.
#
# A record is read only for a header that is still in the baseline. A reused
# build tree can hold a record whose line has been deleted: that header then
# compiles without the wrapper, and nothing clears it.

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED PREFAB_TU_DIR OR PREFAB_TU_DIR STREQUAL "")
    message(FATAL_ERROR "PREFAB_TU_DIR is required.")
endif()
include("${PREFAB_TU_DIR}/report_inputs.cmake")

set(report "")
set(stale_count 0)
set(confirmed_count 0)
foreach(entry IN LISTS baseline_entries)
    string(MD5 header_id "${entry}")
    if(entry IN_LIST untracked_entries)
        set(reason "not a tracked prefab header")
    elseif(EXISTS "${PREFAB_TU_DIR}/${header_id}.stale")
        set(reason "compiles")
    else()
        math(EXPR confirmed_count "${confirmed_count} + 1")
        continue()
    endif()
    math(EXPR stale_count "${stale_count} + 1")
    string(APPEND report "Stale prefab baseline entry: ${entry} (${reason})\n")
endforeach()
string(APPEND report
    "Prefab header compile checked ${header_count} header(s): ${passing_count} compiled, "
    "${confirmed_count} GNU-baselined, ${stale_count} stale.")

execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${report}")
