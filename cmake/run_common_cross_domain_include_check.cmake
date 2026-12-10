# Ratchet: engine/prefabs/irreden/common/ is the foundation prefab domain and
# must not include another prefab domain's headers
# (engine/prefabs/CLAUDE.md bans cross-domain includes in prefab headers).
#
# Every `#include <irreden/<domain>/...>` naming a non-common prefab domain is
# counted per file and compared against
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

set(common_domain_dir "engine/prefabs/irreden/common")
set(common_domain_baseline "${PROJECT_ROOT}/cmake/common_cross_domain_include_baseline.txt")
set(other_domains "render|voxel|video|audio|input|update|spatial|world|asset")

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
    list(APPEND baseline_paths "${CMAKE_MATCH_1}")
    set("baseline_count_${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
endforeach()
list(LENGTH baseline_paths baseline_entry_count)

set(failures "")
set(offender_paths "")
set(total_includes 0)
foreach(file IN LISTS common_files)
    file(RELATIVE_PATH relative_file "${PROJECT_ROOT}" "${file}")
    file(READ "${file}" file_text)
    string(REGEX MATCHALL
        "(^|\n)[ \t]*#[ \t]*include[ \t]*<irreden/(${other_domains})/[^>\n]*>"
        offending_lines "${file_text}")
    list(LENGTH offending_lines offending_count)
    if(offending_count EQUAL 0)
        continue()
    endif()
    math(EXPR total_includes "${total_includes} + ${offending_count}")
    list(APPEND offender_paths "${relative_file}")

    list(FIND baseline_paths "${relative_file}" baseline_index)
    set(offending_listing "")
    foreach(offending_line IN LISTS offending_lines)
        string(STRIP "${offending_line}" offending_line)
        string(APPEND offending_listing "\n    ${offending_line}")
    endforeach()
    if(baseline_index EQUAL -1)
        string(APPEND failures
            "\n${relative_file}: new cross-domain include(s) (not in the baseline)"
            "${offending_listing}"
            "\n  remedy: common/ must not include another prefab domain; move the "
            "dependency out of common/ or invert it.")
    elseif(offending_count GREATER baseline_count_${relative_file})
        string(APPEND failures
            "\n${relative_file}: ${offending_count} cross-domain include(s), "
            "baseline allows ${baseline_count_${relative_file}}"
            "${offending_listing}"
            "\n  remedy: remove the added include; the baseline never grows.")
    endif()
endforeach()

foreach(path IN LISTS baseline_paths)
    list(FIND offender_paths "${path}" offender_index)
    if(offender_index EQUAL -1)
        string(APPEND failures
            "\n${path}: stale baseline entry (file missing or no cross-domain includes left)"
            "\n  remedy: delete the entry from cmake/common_cross_domain_include_baseline.txt.")
    endif()
endforeach()

message(STATUS
    "Common cross-domain include check scanned ${common_file_count} file(s) under "
    "${common_domain_dir}: ${total_includes} cross-domain include(s) in "
    "${baseline_entry_count} baselined file(s)."
)

if(NOT failures STREQUAL "")
    message(FATAL_ERROR "Common cross-domain include check failed:${failures}")
endif()
