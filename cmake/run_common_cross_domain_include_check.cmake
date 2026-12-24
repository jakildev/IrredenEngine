# Ratchet: engine/prefabs/irreden/common/ is the foundation prefab domain and
# must not include another prefab domain's headers
# (engine/prefabs/CLAUDE.md bans cross-domain includes in prefab headers).
#
# An `#include <irreden/<domain>/...>` from a common/ file counts only when
# engine/prefabs/irreden/<domain>/... exists and <domain> is not common. The
# spelling alone decides nothing: <irreden/render/...> also names engine-module
# headers under engine/render/include, and a common/ include of one of those is
# not a prefab-domain edge.
#
# Per-file counts are compared against
# cmake/common_cross_domain_include_baseline.txt:
#   - a file absent from the baseline with any such include fails (new offender)
#   - a baselined file with more includes than its entry fails (raised count)
#   - a baselined entry whose file is gone or no longer offends fails (stale)
# Lowering a baselined count is allowed; edit the entry down in the same change.

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

set(prefab_include_root "${PROJECT_ROOT}/engine/prefabs")
set(common_domain_dir "engine/prefabs/irreden/common")
set(ratchet_baseline_root "${PROJECT_ROOT}")
if(DEFINED RATCHET_BASELINE_ROOT AND NOT RATCHET_BASELINE_ROOT STREQUAL "")
    set(ratchet_baseline_root "${RATCHET_BASELINE_ROOT}")
endif()
set(common_domain_baseline "${ratchet_baseline_root}/cmake/common_cross_domain_include_baseline.txt")

if(NOT EXISTS "${common_domain_baseline}")
    message(FATAL_ERROR
        "Common cross-domain include check: ${common_domain_baseline} not found. "
        "Fix the path rather than trusting a clean result with no baseline parsed."
    )
endif()

file(GLOB_RECURSE common_files
    "${PROJECT_ROOT}/${common_domain_dir}/*.h"
    "${PROJECT_ROOT}/${common_domain_dir}/*.hpp"
    "${PROJECT_ROOT}/${common_domain_dir}/*.inl"
    "${PROJECT_ROOT}/${common_domain_dir}/*.cpp"
)
list(SORT common_files)
list(LENGTH common_files common_file_count)
if(common_file_count EQUAL 0)
    message(FATAL_ERROR
        "Common cross-domain include check scanned 0 files under "
        "${PROJECT_ROOT}/${common_domain_dir} -- the glob is mis-scoped. "
        "Fix it rather than trusting a clean result."
    )
endif()

file(STRINGS "${common_domain_baseline}" baseline_lines)
set(baseline_paths "")
foreach(line IN LISTS baseline_lines)
    if(line MATCHES "^[ \t]*(#.*)?$")
        continue()
    endif()
    if(NOT line MATCHES "^([^ \t]+)[ \t]+([0-9]+)[ \t]*$")
        message(FATAL_ERROR
            "Common cross-domain include check: malformed baseline line '${line}' "
            "(expected '<path> <count>')."
        )
    endif()
    set(baseline_path "${CMAKE_MATCH_1}")
    set(baseline_count "${CMAKE_MATCH_2}")
    list(FIND baseline_paths "${baseline_path}" duplicate_index)
    if(NOT duplicate_index EQUAL -1)
        message(FATAL_ERROR
            "Common cross-domain include check: duplicate baseline entry for "
            "'${baseline_path}'. Keep exactly one '<path> <count>' line per file."
        )
    endif()
    list(APPEND baseline_paths "${baseline_path}")
    set("baseline_count_${baseline_path}" "${baseline_count}")
endforeach()
list(LENGTH baseline_paths baseline_entry_count)

set(failures "")
set(tightened_rows "")
set(offender_paths "")
set(total_includes 0)
set(uncounted_includes 0)
foreach(file IN LISTS common_files)
    file(RELATIVE_PATH relative_file "${PROJECT_ROOT}" "${file}")
    file(STRINGS "${file}" include_lines
        REGEX "^[ \t]*#[ \t]*include[ \t]*<[ \t]*irreden/[^/> \t]+/")
    set(offending_count 0)
    set(offending_listing "")
    foreach(include_line IN LISTS include_lines)
        if(NOT include_line MATCHES "<[ \t]*(irreden/([^/> \t]+)/[^> \t]+)[ \t]*>")
            continue()
        endif()
        set(include_path "${CMAKE_MATCH_1}")
        if(CMAKE_MATCH_2 STREQUAL "common")
            continue()
        endif()
        if(NOT EXISTS "${prefab_include_root}/${include_path}"
                OR IS_DIRECTORY "${prefab_include_root}/${include_path}")
            math(EXPR uncounted_includes "${uncounted_includes} + 1")
            continue()
        endif()
        math(EXPR offending_count "${offending_count} + 1")
        string(STRIP "${include_line}" include_line)
        string(APPEND offending_listing "\n    ${include_line}")
    endforeach()
    if(offending_count EQUAL 0)
        continue()
    endif()
    math(EXPR total_includes "${total_includes} + ${offending_count}")
    list(APPEND offender_paths "${relative_file}")
    list(APPEND tightened_rows "${relative_file} ${offending_count}")

    list(FIND baseline_paths "${relative_file}" baseline_index)
    if(baseline_index EQUAL -1)
        string(APPEND failures
            "\n${relative_file}: new cross-domain prefab include(s) (not in the baseline)"
            "${offending_listing}"
            "\n  remedy: common/ must not include another prefab domain; move the "
            "dependency out of common/ or invert it.")
    elseif(offending_count GREATER baseline_count_${relative_file})
        string(APPEND failures
            "\n${relative_file}: ${offending_count} cross-domain prefab include(s), "
            "baseline allows ${baseline_count_${relative_file}}"
            "${offending_listing}"
            "\n  remedy: remove the added include; the baseline never grows.")
    endif()
endforeach()

foreach(path IN LISTS baseline_paths)
    list(FIND offender_paths "${path}" offender_index)
    if(offender_index EQUAL -1)
        message(STATUS
            "${path}: stale baseline entry; master tightening will remove it")
    endif()
endforeach()

message(STATUS
    "Common cross-domain include check scanned ${common_file_count} file(s) under "
    "${common_domain_dir}: ${total_includes} cross-domain prefab include(s) in "
    "${baseline_entry_count} baselined file(s); ${uncounted_includes} "
    "include(s) outside engine/prefabs not counted."
)

if(NOT failures STREQUAL "")
    message(FATAL_ERROR "Common cross-domain include check failed:${failures}")
endif()

if(UPDATE_RATCHET_BASELINES)
    list(SORT tightened_rows)
    string(JOIN "\n" tightened_body ${tightened_rows})
    file(WRITE "${common_domain_baseline}"
        "# Shrink-only baseline for run_common_cross_domain_include_check.cmake:\n"
        "# <repo-relative path> <count of cross-domain prefab includes>.\n"
        "${tightened_body}\n")
endif()
