# Selects the clang-format a format run will use and refuses it unless its
# version equals the pin in the engine's requirements-dev.txt — the file CI
# installs from, so a local run and the format-check gate agree on output.
#
# Selection, highest first:
#   1. the CLANG_FORMAT_BIN environment variable, when non-empty;
#   2. the clang-format in $HOME/.venvs/irreden-dev, when it exists — the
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

# PyPI ships the pinned tools as wheels for the python.org interpreter on
# Windows and none for the MSYS2 one, whose source build of them fails. `py` is
# the python.org launcher, and --clear replaces an environment the MSYS2
# interpreter made at the same path. Every refusal of a formatter ends with this
# text and no other failure prints it: scripts/fleet/setup-windows.sh reads the
# Windows command as the verdict that the environment may be cleared.
function(_irreden_clang_format_remedy pin_file out_var)
    string(CONCAT _text
        "Install the pinned tools; format runs pick them up from there "
        "(docs/agents/BUILD.md, \"Pinned development tools\"):\n")
    if(CMAKE_HOST_WIN32)
        string(APPEND _text
            "  py -3 -m venv --clear \"$HOME/.venvs/irreden-dev\" && "
            "\"$HOME/.venvs/irreden-dev/Scripts/python.exe\" -m pip install -r \"${pin_file}\"\n"
            "py is the python.org launcher; without it, install Python from "
            "python.org first.")
    else()
        string(APPEND _text
            "  python3 -m venv \"$HOME/.venvs/irreden-dev\" && "
            "\"$HOME/.venvs/irreden-dev/bin/python\" -m pip install -r \"${pin_file}\"")
    endif()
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

# Sets <out_var> to the developer virtual environment's clang-format, or to
# the empty string. A POSIX environment holds bin/clang-format. A Windows one
# holds bin/clang-format.exe (MSYS2 interpreter) or Scripts/clang-format.exe
# (python.org interpreter), and EXISTS does not add the suffix. Only a Windows
# host looks for the last two: a home shared with one can hold them where they
# cannot run.
function(_irreden_clang_format_venv_bin out_var)
    set(${out_var} "" PARENT_SCOPE)
    if("$ENV{HOME}" STREQUAL "")
        return()
    endif()
    set(_home "$ENV{HOME}")
    set(_layouts bin/clang-format)
    # Not file(TO_CMAKE_PATH): it splits its input as a search path, and a
    # POSIX home may contain a colon or a backslash.
    if(CMAKE_HOST_WIN32)
        string(REPLACE "\\" "/" _home "${_home}")
        list(APPEND _layouts bin/clang-format.exe Scripts/clang-format.exe)
    endif()
    foreach(_layout IN LISTS _layouts)
        if(EXISTS "${_home}/.venvs/irreden-dev/${_layout}")
            set(${out_var} "${_home}/.venvs/irreden-dev/${_layout}"
                PARENT_SCOPE)
            return()
        endif()
    endforeach()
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
    if(_bin STREQUAL "")
        _irreden_clang_format_venv_bin(_bin)
        set(_origin "developer virtual environment")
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

    # Before any refusal: the remedy installs from this file, so it is no remedy
    # while the file has no usable pin.
    irreden_clang_format_pinned_version("${pin_file}" _expected)
    _irreden_clang_format_remedy("${pin_file}" _remedy)
    if(_bin STREQUAL "" OR _bin MATCHES "-NOTFOUND$")
        message(FATAL_ERROR "clang-format not found.\n${_remedy}")
    endif()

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
