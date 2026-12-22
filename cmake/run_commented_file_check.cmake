# Whole-file commented-out source check.
#
# Fails on a tracked first-party C++, GLSL, Metal or CMake file whose non-blank
# lines (more than kCommentedFileMinLines) are ALL whole-line comments: `//`
# for C++, GLSL and Metal, `#` for CMake. Such a file compiles to nothing, yet
# it stays on disk, in include lists and in docs, because nothing flags it.
#
# Ratchet, not allowlist: cmake/commented_file_baseline.txt lists tolerated
# offenders and may only shrink. A new offender fails, and so does a baseline
# entry whose file is gone or is no longer entirely comments (the entry must
# be deleted with the cleanup that made it stale).
#
# Out of scope: block comments (`/* */`, `#[[ ]]`) and inline code beside a
# comment -- either makes a file read as live, which errs toward a quiet pass,
# never a false failure. Commented-out blocks inside live files are not this
# check's business. `third_party/` is vendored.
#
# Runs from cmake/run_header_checks_standalone.cmake, the one entry point CI
# executes. File listing comes from _irreden_list_source_files (git when the
# root is a work tree, a recursive glob otherwise), so build products and
# ignored paths stay out of the scan.

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

set(PROJECT_SOURCE_DIR "${PROJECT_ROOT}")
include("${CMAKE_CURRENT_LIST_DIR}/ir_quality_tools.cmake")

set(commented_file_min_lines 10)
set(ratchet_baseline_root "${PROJECT_ROOT}")
if(DEFINED RATCHET_BASELINE_ROOT AND NOT RATCHET_BASELINE_ROOT STREQUAL "")
    set(ratchet_baseline_root "${RATCHET_BASELINE_ROOT}")
endif()
set(commented_file_baseline_path
    "${ratchet_baseline_root}/cmake/commented_file_baseline.txt")

if(NOT EXISTS "${commented_file_baseline_path}")
    message(FATAL_ERROR
        "Commented-out-file baseline not found: ${commented_file_baseline_path}. "
        "Create it (one repo-relative path per line, `#` comments allowed) "
        "rather than running the check without a ratchet."
    )
endif()

_irreden_list_source_files(commented_candidates "${PROJECT_ROOT}"
    "*.cpp" "*.hpp" "*.h" "*.glsl" "*.metal" "*.cmake" "*CMakeLists.txt")

set(commented_scanned 0)
set(commented_offenders "")
foreach(candidate IN LISTS commented_candidates)
    file(TO_CMAKE_PATH "${candidate}" candidate)
    file(RELATIVE_PATH relative_candidate "${PROJECT_ROOT}" "${candidate}")
    if(relative_candidate MATCHES "(^|/)(build[^/]*|_deps|third_party)/"
       OR relative_candidate MATCHES "(^|/)\\.claude/worktrees/")
        continue()
    endif()
    get_filename_component(candidate_name "${candidate}" NAME)
    if(candidate_name MATCHES "CMakeLists\\.txt$" OR candidate_name MATCHES "\\.cmake$")
        set(comment_marker "#")
    elseif(candidate_name MATCHES "\\.(cpp|hpp|h|glsl|metal)$")
        set(comment_marker "//")
    else()
        continue()
    endif()
    math(EXPR commented_scanned "${commented_scanned} + 1")

    file(READ "${candidate}" candidate_source)
    if(comment_marker STREQUAL "#")
        set(live_line_pattern "(^|\n)[ \t\r]*[^ \t\r\n#]")
        set(comment_line_pattern "(^|\n)[ \t\r]*#")
    else()
        set(live_line_pattern "(^|\n)[ \t\r]*([^ \t\r\n/]|/[^/]|/$)")
        set(comment_line_pattern "(^|\n)[ \t\r]*//")
    endif()
    if(candidate_source MATCHES "${live_line_pattern}")
        continue()
    endif()
    # No live line: every non-blank line starts with the comment marker, so
    # counting marker-led lines counts the non-blank ones.
    string(REGEX MATCHALL "${comment_line_pattern}" comment_lines "${candidate_source}")
    list(LENGTH comment_lines comment_line_count)
    if(comment_line_count GREATER commented_file_min_lines)
        list(APPEND commented_offenders "${relative_candidate}")
    endif()
endforeach()

if(commented_scanned EQUAL 0)
    message(FATAL_ERROR
        "Commented-out-file check collected 0 source file(s) under "
        "${PROJECT_ROOT} -- the listing is mis-scoped. Fix the scope rather "
        "than trusting a clean result with nothing scanned."
    )
endif()

file(STRINGS "${commented_file_baseline_path}" baseline_lines)
set(commented_baseline "")
foreach(baseline_line IN LISTS baseline_lines)
    string(STRIP "${baseline_line}" baseline_line)
    if(baseline_line STREQUAL "" OR baseline_line MATCHES "^#")
        continue()
    endif()
    list(APPEND commented_baseline "${baseline_line}")
endforeach()

set(commented_failures "")
foreach(offender IN LISTS commented_offenders)
    if(NOT offender IN_LIST commented_baseline)
        list(APPEND commented_failures
            "${offender}: every non-blank line is a comment (more than ${commented_file_min_lines}). Delete the file, or restore live code; do not add it to the baseline.")
    endif()
endforeach()
set(commented_stale "")
foreach(entry IN LISTS commented_baseline)
    if(NOT EXISTS "${PROJECT_ROOT}/${entry}")
        list(APPEND commented_stale
            "${entry}: stale baseline entry, the file no longer exists. Remove the line from cmake/commented_file_baseline.txt.")
    elseif(NOT entry IN_LIST commented_offenders)
        list(APPEND commented_stale
            "${entry}: stale baseline entry, the file is no longer entirely comments. Remove the line from cmake/commented_file_baseline.txt.")
    endif()
endforeach()

if(commented_stale)
    list(JOIN commented_stale "\n" commented_stale_joined)
    message(STATUS "Stale commented-file baseline entries; master tightening will remove them:\n${commented_stale_joined}")
endif()

list(LENGTH commented_offenders commented_offender_count)
list(LENGTH commented_baseline commented_baseline_count)
message(STATUS
    "Commented-out-file check scanned ${commented_scanned} source file(s) "
    "(C++, GLSL, Metal, CMake); ${commented_offender_count} fully commented, "
    "${commented_baseline_count} baselined.")

if(commented_failures)
    list(JOIN commented_failures "\n" commented_failures_joined)
    message(FATAL_ERROR
        "Fully commented-out source files are ratcheted: the baseline may "
        "only shrink.\n${commented_failures_joined}"
    )
endif()

if(UPDATE_RATCHET_BASELINES)
    list(SORT commented_offenders)
    string(JOIN "\n" tightened_body ${commented_offenders})
    file(WRITE "${commented_file_baseline_path}"
        "# Fully commented-out source files tolerated by run_commented_file_check.cmake.\n"
        "# One repo-relative path per line. The list may only shrink.\n"
        "${tightened_body}\n")
endif()
