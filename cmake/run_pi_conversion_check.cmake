# Executed ban on hand-written pi and degree/radian conversions in first-party
# C++. IRMath owns both: the kPi family of constants and radians() / degrees().
#
#   cmake -DPROJECT_ROOT=<repo-root> -P cmake/run_pi_conversion_check.cmake
#
# Scope is engine/ and creations/ C++ outside engine/math/. Shader source is not
# scanned. A float literal counts as a spelling of pi, two pi, pi/2 or pi/4 when
# it carries at least five fraction digits of that value, so a coarse tuning
# constant such as 0.7854f stays legal. There is no baseline.

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED PROJECT_ROOT OR PROJECT_ROOT STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT is required.")
endif()
string(REPLACE "\"" "" PROJECT_ROOT "${PROJECT_ROOT}")
get_filename_component(PROJECT_ROOT "${PROJECT_ROOT}" ABSOLUTE)

if(NOT COMMAND _irreden_list_source_files)
    include("${PROJECT_ROOT}/cmake/ir_quality_tools.cmake")
endif()

set(pi_scan_files "")
foreach(pi_root IN ITEMS engine creations)
    if(EXISTS "${PROJECT_ROOT}/${pi_root}")
        _irreden_list_source_files(pi_root_files "${PROJECT_ROOT}/${pi_root}"
            "*.h" "*.hpp" "*.c" "*.cc" "*.cxx" "*.cpp" "*.inl" "*.tpp" "*.mm")
        list(APPEND pi_scan_files ${pi_root_files})
    endif()
endforeach()
list(SORT pi_scan_files)

# Drops comments and string literal contents from one source line, carrying the
# block-comment state across lines.
function(_ir_pi_code_of line in_block_comment out_code out_in_block_comment)
    set(code "")
    set(rest "${line}")
    while(NOT rest STREQUAL "")
        if(in_block_comment)
            string(FIND "${rest}" "*/" block_end)
            if(block_end EQUAL -1)
                break()
            endif()
            math(EXPR after_block_end "${block_end} + 2")
            string(SUBSTRING "${rest}" ${after_block_end} -1 rest)
            set(in_block_comment FALSE)
            continue()
        endif()

        if(NOT rest MATCHES "//|/\\*|\"")
            string(APPEND code "${rest}")
            break()
        endif()
        set(token "${CMAKE_MATCH_0}")
        string(FIND "${rest}" "${token}" token_start)
        string(SUBSTRING "${rest}" 0 ${token_start} prefix)
        string(APPEND code "${prefix}")
        if(token STREQUAL "//")
            break()
        endif()
        string(LENGTH "${token}" token_length)
        math(EXPR after_token "${token_start} + ${token_length}")
        string(SUBSTRING "${rest}" ${after_token} -1 rest)
        if(token STREQUAL "/*")
            set(in_block_comment TRUE)
            continue()
        endif()
        # An unpaired quote (a character literal) drops only itself.
        string(FIND "${rest}" "\"" string_end)
        if(NOT string_end EQUAL -1)
            math(EXPR after_string "${string_end} + 1")
            string(SUBSTRING "${rest}" ${after_string} -1 rest)
        endif()
    endwhile()
    set(${out_code} "${code}" PARENT_SCOPE)
    set(${out_in_block_comment} ${in_block_comment} PARENT_SCOPE)
endfunction()

set(pi_half_turn "180(\\.0*)?[fFlL]?")
set(pi_rule_names to_radians to_degrees numbers_pi local_constant literal)
set(pi_pattern_to_radians
    "(^|[^A-Za-z0-9_])kPi[ \t)]*/[ \t(]*${pi_half_turn}($|[^A-Za-z0-9_.])")
set(pi_pattern_to_degrees
    "(^|[^A-Za-z0-9_.])${pi_half_turn}[ \t)]*/[ \t(]*(IRMath::)?kPi($|[^A-Za-z0-9_])")
set(pi_pattern_numbers_pi
    "(^|[^A-Za-z0-9_])(numbers::pi|pi_v)(_v)?($|[^A-Za-z0-9_])")
set(pi_pattern_local_constant
    "(^|[^A-Za-z0-9_])kDegreesPerRadian($|[^A-Za-z0-9_])")
set(pi_pattern_literal
    "(^|[^A-Za-z0-9_.])(3\\.14159|6\\.2831[89]|1\\.57079|1\\.57080|0?\\.78539|0?\\.78540)[0-9]*")
set(pi_remedy_to_radians "hand-written degrees-to-radians, use IRMath::radians()")
set(pi_remedy_to_degrees "hand-written radians-to-degrees, use IRMath::degrees()")
set(pi_remedy_numbers_pi "std::numbers pi, use IRMath::kPi")
set(pi_remedy_local_constant "local kDegreesPerRadian, use IRMath::degrees()")
set(pi_remedy_literal
    "pi-family float literal, use IRMath::kPi / kHalfPi / kTwoPi / kQuarterPi")

# A file with none of these substrings cannot match any rule above.
set(pi_prefilter
    "180|pi_v|numbers::pi|kDegreesPerRadian|3\\.14159|6\\.2831[89]|1\\.570[78]|\\.785[34]")

set(pi_scanned_count 0)
set(pi_violations "")
foreach(pi_file IN LISTS pi_scan_files)
    file(RELATIVE_PATH pi_relative "${PROJECT_ROOT}" "${pi_file}")
    if(pi_relative MATCHES "^engine/math/|(^|/)(build|_deps|third_party)/")
        continue()
    endif()
    math(EXPR pi_scanned_count "${pi_scanned_count} + 1")

    file(READ "${pi_file}" pi_text)
    if(NOT pi_text MATCHES "${pi_prefilter}")
        continue()
    endif()

    # Neutralise the characters CMake list splitting would interpret, then walk
    # the file as a list of lines.
    string(REPLACE "\r" "" pi_text "${pi_text}")
    string(REGEX REPLACE "\\\\[^\n]" "__" pi_text "${pi_text}")
    string(REGEX REPLACE "[][;\\\\]" " " pi_text "${pi_text}")
    string(REPLACE "\n" ";" pi_lines "${pi_text}")

    set(pi_line_number 0)
    set(pi_in_block_comment FALSE)
    set(pi_previous_code "")
    foreach(pi_line IN LISTS pi_lines)
        math(EXPR pi_line_number "${pi_line_number} + 1")
        _ir_pi_code_of("${pi_line}" ${pi_in_block_comment} pi_code pi_in_block_comment)
        string(STRIP "${pi_code}" pi_code)

        # clang-format may wrap a division at its operator, on either side.
        set(pi_joined "")
        if(pi_previous_code MATCHES "/$" OR pi_code MATCHES "^/")
            set(pi_joined "${pi_previous_code} ${pi_code}")
        endif()

        foreach(pi_rule IN LISTS pi_rule_names)
            set(pi_hit FALSE)
            if(pi_code MATCHES "${pi_pattern_${pi_rule}}")
                set(pi_hit TRUE)
            elseif(NOT pi_joined STREQUAL ""
                    AND pi_joined MATCHES "${pi_pattern_${pi_rule}}"
                    AND NOT pi_previous_code MATCHES "${pi_pattern_${pi_rule}}")
                set(pi_hit TRUE)
            endif()
            if(pi_hit)
                list(APPEND pi_violations
                    "${pi_relative}:${pi_line_number}: ${pi_remedy_${pi_rule}}")
            endif()
        endforeach()
        set(pi_previous_code "${pi_code}")
    endforeach()
endforeach()

if(pi_scanned_count EQUAL 0)
    message(FATAL_ERROR
        "Pi-conversion check scanned 0 files under ${PROJECT_ROOT}. Fix the "
        "scope rather than trusting a clean result with nothing scanned.")
endif()
message(STATUS
    "Pi-conversion check scanned ${pi_scanned_count} first-party C++ file(s) "
    "outside engine/math/.")

if(pi_violations)
    list(JOIN pi_violations "\n  " pi_violation_text)
    message(FATAL_ERROR "Hand-written pi conversions:\n  ${pi_violation_text}")
endif()
