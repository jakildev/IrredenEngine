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

# Drops comments and string literal contents from one source line. The state is
# the token that closes the construct a line starts inside: "" in code, "*/" in
# a block comment, or a raw string's ")delim\"" terminator.
function(_ir_pi_code_of line state out_code out_state)
    set(code "")
    set(rest "${line}")
    while(NOT rest STREQUAL "")
        if(NOT state STREQUAL "")
            string(FIND "${rest}" "${state}" close_start)
            if(close_start EQUAL -1)
                break()
            endif()
            string(LENGTH "${state}" close_length)
            math(EXPR after_close "${close_start} + ${close_length}")
            string(SUBSTRING "${rest}" ${after_close} -1 rest)
            set(state "")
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
            set(state "*/")
            continue()
        endif()
        if(prefix MATCHES "(^|[^A-Za-z0-9_])(u8|[uUL])?R$"
                AND rest MATCHES "^([^ ()\t]*)\\(")
            set(state ")${CMAKE_MATCH_1}\"")
            string(LENGTH "${CMAKE_MATCH_0}" opener_length)
            string(SUBSTRING "${rest}" ${opener_length} -1 rest)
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
    set(${out_state} "${state}" PARENT_SCOPE)
endfunction()

set(pi_half_turn "180(\\.0*)?[fFlL]?")
set(pi_rule_names to_radians to_degrees numbers_pi m_pi local_constant literal)
set(pi_pattern_to_radians
    "(^|[^A-Za-z0-9_])kPi[ \t)]*/[ \t(]*${pi_half_turn}($|[^A-Za-z0-9_.])")
set(pi_pattern_to_degrees
    "(^|[^A-Za-z0-9_.])${pi_half_turn}[ \t)]*/[ \t(]*(IRMath::)?kPi($|[^A-Za-z0-9_])")
set(pi_pattern_numbers_pi
    "(^|[^A-Za-z0-9_])(numbers::pi|pi_v)(_v)?($|[^A-Za-z0-9_])")
set(pi_pattern_m_pi
    "(^|[^A-Za-z0-9_])M_PI(_2|_4)?($|[^A-Za-z0-9_])")
set(pi_pattern_local_constant
    "(^|[^A-Za-z0-9_])kDegreesPerRadian($|[^A-Za-z0-9_])")
set(pi_pattern_literal
    "(^|[^A-Za-z0-9_.])(3\\.14159|6\\.2831[89]|1\\.57079|1\\.57080|0?\\.78539|0?\\.78540)[0-9]*")
set(pi_remedy_to_radians "hand-written degrees-to-radians, use IRMath::radians()")
set(pi_remedy_to_degrees "hand-written radians-to-degrees, use IRMath::degrees()")
set(pi_remedy_numbers_pi "std::numbers pi, use IRMath::kPi")
set(pi_remedy_m_pi "M_PI macro, use IRMath::kPi / kHalfPi / kQuarterPi")
set(pi_remedy_local_constant "local kDegreesPerRadian, use IRMath::degrees()")
set(pi_remedy_literal
    "pi-family float literal, use IRMath::kPi / kHalfPi / kTwoPi / kQuarterPi")

# A file with none of these substrings cannot match any rule above.
set(pi_prefilter
    "180|pi_v|numbers::pi|M_PI|kDegreesPerRadian|3\\.14159|6\\.2831[89]|1\\.570[78]|\\.785[34]")

set(pi_window_lines 8)
string(ASCII 1 pi_splice)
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
    # the file as a list of lines. A statement terminator survives as "}", and
    # a backslash-newline splice as a trailing pi_splice.
    string(REPLACE "\r" "" pi_text "${pi_text}")
    string(REGEX REPLACE "\\\\[ \t]*\n" "${pi_splice}\n" pi_text "${pi_text}")
    string(REGEX REPLACE "\\\\[^\n]" "__" pi_text "${pi_text}")
    string(REPLACE ";" "}" pi_text "${pi_text}")
    string(REGEX REPLACE "[][\\\\]" " " pi_text "${pi_text}")
    string(REPLACE "\n" ";" pi_lines "${pi_text}")

    # clang-format wraps an expression across lines anywhere, so each line is
    # matched as the tail of the code since the last ";", "{" or "}", capped
    # at pi_window_lines lines. A rule fires on the line that adds a match.
    # A preprocessor directive is its own window, spliced lines included, so
    # it never joins the code on either side of it.
    set(pi_line_number 0)
    set(pi_state "")
    set(pi_window "")
    set(pi_in_directive OFF)
    foreach(pi_line IN LISTS pi_lines)
        math(EXPR pi_line_number "${pi_line_number} + 1")
        set(pi_spliced OFF)
        if(pi_line MATCHES "${pi_splice}$")
            set(pi_spliced ON)
            string(REPLACE "${pi_splice}" "" pi_line "${pi_line}")
        endif()
        _ir_pi_code_of("${pi_line}" "${pi_state}" pi_code pi_state)
        string(STRIP "${pi_code}" pi_code)
        if(NOT pi_in_directive AND pi_code MATCHES "^#")
            set(pi_window "")
            set(pi_in_directive ON)
        endif()
        if(NOT pi_code STREQUAL "")
            list(JOIN pi_window " " pi_before)
            set(pi_joined "${pi_before} ${pi_code}")
            foreach(pi_rule IN LISTS pi_rule_names)
                string(REGEX MATCHALL "${pi_pattern_${pi_rule}}" pi_after_hits "${pi_joined}")
                list(LENGTH pi_after_hits pi_after_count)
                if(pi_after_count EQUAL 0)
                    continue()
                endif()
                string(REGEX MATCHALL "${pi_pattern_${pi_rule}}" pi_before_hits "${pi_before}")
                list(LENGTH pi_before_hits pi_before_count)
                if(pi_after_count GREATER pi_before_count)
                    list(APPEND pi_violations
                        "${pi_relative}:${pi_line_number}: ${pi_remedy_${pi_rule}}")
                endif()
            endforeach()

            if(pi_code MATCHES "[{}]")
                string(REGEX REPLACE "^.*[{}]" "" pi_tail "${pi_code}")
                set(pi_window "${pi_tail}")
            else()
                list(APPEND pi_window "${pi_code}")
                list(LENGTH pi_window pi_window_length)
                if(pi_window_length GREATER pi_window_lines)
                    list(REMOVE_AT pi_window 0)
                endif()
            endif()
        endif()
        if(pi_in_directive AND NOT pi_spliced)
            set(pi_window "")
            set(pi_in_directive OFF)
        endif()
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
