cmake_minimum_required(VERSION 3.20)

# Ratchet on file-scope `using namespace IR...;` and `using IR...::name;`
# declarations in first-party engine headers. A directive at global scope
# leaks a namespace into every includer.
#
# "File scope" is brace depth 0: a directive inside a function, class or
# `namespace X { ... }` body is not counted. Depth is tracked over the header
# with comments, string literals, char literals and preprocessor lines
# removed. Braces that survive that (a brace inside a multi-line macro body)
# can skew the depth for the rest of the file.
#
# Each file's count is compared with cmake/header_using_directive_baseline.cmake.
# The list only shrinks: a file absent from it must have none, a count above
# its entry fails, and a count below its entry (or an entry whose file is gone)
# fails as stale so the entry is lowered in the same change.

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

set(PROJECT_SOURCE_DIR "${PROJECT_ROOT}")
include("${CMAKE_CURRENT_LIST_DIR}/ir_quality_tools.cmake")
set(ratchet_baseline_root "${PROJECT_ROOT}")
if(DEFINED RATCHET_BASELINE_ROOT AND NOT RATCHET_BASELINE_ROOT STREQUAL "")
    set(ratchet_baseline_root "${RATCHET_BASELINE_ROOT}")
endif()
include("${ratchet_baseline_root}/cmake/header_using_directive_baseline.cmake")

irreden_collect_quality_files(using_check_files INCLUDE_RENDER_BACKENDS)

# Removes // and /* */ comments in one forward pass, so a `//` inside a block
# comment (or the reverse) is never read as a second comment.
function(irreden_using_check_strip_comments out_var text)
    set(stripped "")
    set(remainder "${text}")
    while(NOT remainder STREQUAL "")
        string(FIND "${remainder}" "//" line_start)
        string(FIND "${remainder}" "/*" block_start)
        if(line_start EQUAL -1 AND block_start EQUAL -1)
            string(APPEND stripped "${remainder}")
            break()
        endif()
        if(block_start EQUAL -1 OR (NOT line_start EQUAL -1 AND line_start LESS block_start))
            string(SUBSTRING "${remainder}" 0 ${line_start} head)
            string(APPEND stripped "${head}")
            string(SUBSTRING "${remainder}" ${line_start} -1 remainder)
            string(FIND "${remainder}" "\n" newline_index)
            if(newline_index EQUAL -1)
                break()
            endif()
            string(SUBSTRING "${remainder}" ${newline_index} -1 remainder)
        else()
            string(SUBSTRING "${remainder}" 0 ${block_start} head)
            string(APPEND stripped "${head}")
            math(EXPR body_start "${block_start} + 2")
            string(SUBSTRING "${remainder}" ${body_start} -1 remainder)
            string(FIND "${remainder}" "*/" block_end)
            if(block_end EQUAL -1)
                break()
            endif()
            math(EXPR after_block "${block_end} + 2")
            string(SUBSTRING "${remainder}" ${after_block} -1 remainder)
            # Keep a newline so line structure survives a multi-line comment.
            string(APPEND stripped " ")
        endif()
    endwhile()
    set(${out_var} "${stripped}" PARENT_SCOPE)
endfunction()

set(using_scan_count 0)
set(using_total 0)
set(using_counts "")
foreach(header_file IN LISTS using_check_files)
    file(TO_CMAKE_PATH "${header_file}" normalized_header)
    file(RELATIVE_PATH relative_header "${PROJECT_ROOT}" "${normalized_header}")
    if(NOT relative_header MATCHES "^engine/")
        continue()
    endif()
    if(NOT relative_header MATCHES "\\.(h|hpp|inl)$")
        continue()
    endif()
    math(EXPR using_scan_count "${using_scan_count} + 1")

    file(READ "${header_file}" header_text)
    irreden_using_check_strip_comments(header_text "${header_text}")
    # `;`, `[` and `]` would be re-read as list syntax once the text is split
    # into one list element per line.
    string(REPLACE ";" "@IR_SEMI@" header_text "${header_text}")
    string(REPLACE "[" "@IR_LBRACKET@" header_text "${header_text}")
    string(REPLACE "]" "@IR_RBRACKET@" header_text "${header_text}")
    string(REPLACE "\n" ";" header_lines "${header_text}")

    set(depth 0)
    set(file_count 0)
    foreach(line IN LISTS header_lines)
        if(line MATCHES "^[ \t]*#")
            continue()
        endif()
        if(depth EQUAL 0 AND
           (line MATCHES "^[ \t]*using[ \t]+namespace[ \t]+IR[A-Za-z0-9_]*" OR
            line MATCHES "^[ \t]*using[ \t]+IR[A-Za-z0-9_]*::"))
            math(EXPR file_count "${file_count} + 1")
        endif()
        if(NOT line MATCHES "[{}]")
            continue()
        endif()
        string(REGEX REPLACE "\"([^\"\\\\]|\\\\.)*\"" "" line "${line}")
        string(REGEX REPLACE "'([^'\\\\]|\\\\.)*'" "" line "${line}")
        string(REGEX REPLACE "[^{]" "" opens "${line}")
        string(REGEX REPLACE "[^}]" "" closes "${line}")
        string(LENGTH "${opens}" open_count)
        string(LENGTH "${closes}" close_count)
        math(EXPR depth "${depth} + ${open_count} - ${close_count}")
        if(depth LESS 0)
            set(depth 0)
        endif()
    endforeach()

    if(file_count GREATER 0)
        math(EXPR using_total "${using_total} + ${file_count}")
        list(APPEND using_counts "${relative_header}=${file_count}")
    endif()
endforeach()

if(using_scan_count EQUAL 0)
    message(FATAL_ERROR
        "Header using-directive check scanned 0 engine header(s) -- the "
        "collection is mis-scoped. Fix the path rather than trusting a clean "
        "result with nothing scanned."
    )
endif()

set(baseline_lookup "")
foreach(entry IN LISTS header_using_directive_baseline)
    if(NOT entry MATCHES "^(.+)=([0-9]+)$")
        message(FATAL_ERROR
            "header_using_directive_baseline entry is not '<path>=<count>': ${entry}")
    endif()
    set(baseline_${CMAKE_MATCH_1}_count "${CMAKE_MATCH_2}")
    list(APPEND baseline_lookup "${CMAKE_MATCH_1}")
endforeach()

set(using_violations "")
set(using_stale "")
set(seen_paths "")
foreach(entry IN LISTS using_counts)
    string(REGEX MATCH "^(.+)=([0-9]+)$" unused "${entry}")
    set(path "${CMAKE_MATCH_1}")
    set(count "${CMAKE_MATCH_2}")
    list(APPEND seen_paths "${path}")
    if(NOT path IN_LIST baseline_lookup)
        list(APPEND using_violations
            "${path}: ${count} file-scope using directive(s), not baselined (a file may not join the baseline)")
        continue()
    endif()
    set(allowed "${baseline_${path}_count}")
    if(count GREATER allowed)
        list(APPEND using_violations
            "${path}: ${count} file-scope using directive(s), baseline allows ${allowed}")
    elseif(count LESS allowed)
        list(APPEND using_stale
            "${path}: stale baseline entry -- now ${count} file-scope using directive(s), lower the entry from ${allowed} to ${count}")
    endif()
endforeach()

foreach(path IN LISTS baseline_lookup)
    if(NOT path IN_LIST seen_paths)
        list(APPEND using_stale
            "${path}: stale baseline entry -- the file has no file-scope using directive(s) or no longer exists; remove the entry")
    endif()
endforeach()

if(using_stale)
    list(JOIN using_stale "\n  " using_stale_joined)
    message(STATUS "Stale using-directive baseline entries; master tightening will lower them:\n  ${using_stale_joined}")
endif()

list(LENGTH baseline_lookup baselined_file_count)
message(STATUS
    "Header using-directive check scanned ${using_scan_count} engine header(s); "
    "${baselined_file_count} baselined file(s), ${using_total} directive(s).")

if(using_violations)
    list(JOIN using_violations "\n  " using_joined)
    message(FATAL_ERROR
        "File-scope `using` of an IR namespace or name leaks it into every "
        "includer; the baseline in cmake/header_using_directive_baseline.cmake "
        "only shrinks.\n  ${using_joined}"
    )
endif()

if(UPDATE_RATCHET_BASELINES)
    list(SORT using_counts)
    set(tightened "set(header_using_directive_baseline\n")
    foreach(entry IN LISTS using_counts)
        string(APPEND tightened "    \"${entry}\"\n")
    endforeach()
    string(APPEND tightened ")\n")
    file(WRITE "${PROJECT_ROOT}/cmake/header_using_directive_baseline.cmake" "${tightened}")
endif()
