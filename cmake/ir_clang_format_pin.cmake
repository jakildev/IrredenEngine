# Selects the clang-format a format run will use and refuses it unless its
# version equals the pin in the engine's requirements-dev.txt — the file CI
# installs from, so a local run and the format-check gate agree on output.
#
# Selection, highest first:
#   1. the CLANG_FORMAT_BIN environment variable, when non-empty;
#   2. $HOME/.venvs/irreden-dev/bin/clang-format, when it exists — the
#      virtual environment the remedy below installs;
#   3. the path the caller passes (a configured target's cached find_program
#      result, or the standalone wrapper's -DCLANG_FORMAT_BIN / discovery).
# The first two outrank the passed path so a pinned install made after
# configure takes effect without touching a build tree's cache. The first one
# present is the only one considered: a wrong version there fails rather than
# falling through to the next.
#
# Script-mode safe: it only reads a file and runs the binary. Run directly it
# checks the selected binary and exits non-zero on a mismatch:
#
#   cmake [-DCLANG_FORMAT_BIN=<path>] -P cmake/ir_clang_format_pin.cmake

function(_irreden_clang_format_remedy pin_file out_var)
    string(CONCAT _text
        "Install the pinned tools; format runs pick them up from there "
        "(docs/agents/BUILD.md, \"Pinned development tools\"):\n"
        "  python3 -m venv \"$HOME/.venvs/irreden-dev\" && "
        "\"$HOME/.venvs/irreden-dev/bin/python\" -m pip install -r \"${pin_file}\"")
    if(NOT "$ENV{CLANG_FORMAT_BIN}" STREQUAL "")
        string(APPEND _text
            "\nCLANG_FORMAT_BIN is set and outranks that install; unset it.")
    endif()
    set(${out_var} "${_text}" PARENT_SCOPE)
endfunction()

# Sets <out_var> to the exact clang-format version pinned in <pin_file>.
function(irreden_clang_format_pinned_version pin_file out_var)
    if(NOT EXISTS "${pin_file}")
        message(FATAL_ERROR "clang-format pin file not found: ${pin_file}")
    endif()
    file(STRINGS "${pin_file}" _pin_lines
        REGEX "^[ \t]*clang-format[ \t]*==")
    list(LENGTH _pin_lines _pin_count)
    if(NOT _pin_count EQUAL 1)
        message(FATAL_ERROR
            "${pin_file} must pin clang-format exactly once as "
            "'clang-format==<version>' (found ${_pin_count} line(s)).")
    endif()
    if(NOT _pin_lines MATCHES "==[ \t]*([0-9]+(\\.[0-9]+)*)[ \t]*$")
        message(FATAL_ERROR
            "${pin_file} pins clang-format without an exact version: "
            "${_pin_lines}")
    endif()
    set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

# irreden_select_pinned_clang_format(<out_var> <passed_bin> <pin_file>)
#
# Sets <out_var> to the selected binary once its `--version` matches the pin,
# and is FATAL otherwise. Call it before reading or rewriting any source file:
# a refused tool must leave the tree untouched.
function(irreden_select_pinned_clang_format out_var passed_bin pin_file)
    get_filename_component(pin_file "${pin_file}" ABSOLUTE)
    set(_bin "$ENV{CLANG_FORMAT_BIN}")
    set(_origin "CLANG_FORMAT_BIN environment variable")
    if(_bin STREQUAL "" AND NOT "$ENV{HOME}" STREQUAL "")
        set(_venv_bin "$ENV{HOME}/.venvs/irreden-dev/bin/clang-format")
        if(EXISTS "${_venv_bin}")
            set(_bin "${_venv_bin}")
            set(_origin "developer virtual environment")
        endif()
    endif()
    if(_bin STREQUAL "")
        set(_bin "${passed_bin}")
        set(_origin "configured/-D path")
    endif()
    string(REPLACE "\"" "" _bin "${_bin}")

    # One process can reach this twice (the standalone wrapper checks before it
    # writes its file list, then includes the executor, which checks again).
    get_property(_verified GLOBAL PROPERTY IRREDEN_CLANG_FORMAT_VERIFIED)
    if(NOT _bin STREQUAL "" AND _verified STREQUAL "${_bin}|${pin_file}")
        set(${out_var} "${_bin}" PARENT_SCOPE)
        return()
    endif()

    _irreden_clang_format_remedy("${pin_file}" _remedy)
    if(_bin STREQUAL "" OR _bin MATCHES "-NOTFOUND$")
        message(FATAL_ERROR "clang-format not found.\n${_remedy}")
    endif()

    irreden_clang_format_pinned_version("${pin_file}" _expected)
    execute_process(
        COMMAND "${_bin}" --version
        OUTPUT_VARIABLE _banner
        ERROR_VARIABLE _banner_err
        RESULT_VARIABLE _version_rc
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT _version_rc STREQUAL "0")
        message(FATAL_ERROR
            "clang-format at ${_bin} (${_origin}) could not report its "
            "version (${_version_rc}): ${_banner_err}\n${_remedy}")
    endif()
    if(NOT _banner MATCHES "clang-format version ([0-9]+(\\.[0-9]+)*)")
        message(FATAL_ERROR
            "clang-format at ${_bin} (${_origin}) printed no version "
            "number: '${_banner}'\n${_remedy}")
    endif()
    set(_reported "${CMAKE_MATCH_1}")
    if(NOT _reported STREQUAL _expected)
        message(FATAL_ERROR
            "clang-format version mismatch: ${_bin} (${_origin}) reports "
            "${_reported}, but ${pin_file} pins ${_expected}. "
            "Banner: '${_banner}'. Nothing was formatted.\n${_remedy}")
    endif()

    message(STATUS
        "clang-format ${_reported} at ${_bin} (${_origin}) matches the pin "
        "in ${pin_file}.")
    set_property(GLOBAL PROPERTY IRREDEN_CLANG_FORMAT_VERIFIED
        "${_bin}|${pin_file}")
    set(${out_var} "${_bin}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    irreden_select_pinned_clang_format(_selected "${CLANG_FORMAT_BIN}"
        "${CMAKE_CURRENT_LIST_DIR}/../requirements-dev.txt")
endif()
