# linux_bundle_so.cmake — make a staged Linux executable self-contained.
#
# Bundle mode, invoked by irreden_package_target() (cmake/ir_functions.cmake):
#   cmake -DEXE=<staged exe> -DDEST=<staging dir> -DOBJDUMP=<objdump>
#         -DLICENSE_FILE=<repository LICENSE>
#         [-DPATCHELF=<path>] [-DDPKG_QUERY=<path>] [-DALLOWLIST=<file>]
#         [-DDOC_ROOT=<dir>] [-DCOMMON_LICENSES=<dir>] -P linux_bundle_so.cmake
#
# Report mode, used by scripts/package-verify.py:
#   cmake -DEXE=<built exe> -DOBJDUMP=<objdump> -DREPORT_ONLY=ON
#         -P linux_bundle_so.cmake
#
# Graph mode, used by scripts/tests/test_package_verify.py, applies the
# ownership rule to a recorded dependency graph and needs no ELF file. Each
# line of the graph is "<library> <needed> <needed> ...":
#   cmake -DGRAPH=<file> -P linux_bundle_so.cmake
#
# Ownership. A library absent from linux_system_library_allowlist.txt belongs
# to the bundle. So does a listed library that needs a bundle-owned one, to a
# fixed point: DT_RUNPATH is not inherited, so a host library would look for
# that dependency on the host and never in the bundle. What stays outside is
# therefore closed under "needs".
#
# Every bundle-owned library is copied next to the executable under the name
# its load edges use, and it and the executable get DT_RUNPATH=$ORIGIN. Only
# staged copies are written. The bundle also gets the repository LICENSE and,
# under licenses/, the Debian copyright file of every package that owns a copied
# library, the common license texts those files refer to instead of quoting, and
# manifest.tsv, which maps each library to its package, its notice and the exact
# source package it was built from. Ownership comes from dpkg, so packaging
# needs a Debian-family host.
#
# An unresolved dependency, one name claimed by two different files, a library
# without an owner, a notice or a source version, absent common license texts,
# and a failed copy or rewrite are all fatal: the caller zips only after this
# script succeeds.
#
# Status lines, one per item:
#   -- R <resolved path>          -- U <unresolved name>
#   -- C <name>|<path;path...>    -- B <bundle-owned name>
#   -- P <listed name the bundle owns because of what it needs>
#
# file(GET_RUNTIME_DEPENDENCIES) is script-mode only — do not include() this
# file from a project.

# Script mode starts with no policies set; IN_LIST needs CMP0057.
cmake_minimum_required(VERSION 3.28)

if(NOT ALLOWLIST)
    set(ALLOWLIST "${CMAKE_CURRENT_LIST_DIR}/linux_system_library_allowlist.txt")
endif()
file(STRINGS "${ALLOWLIST}" _allowed REGEX "^[^#]")
if(NOT _allowed)
    message(FATAL_ERROR "linux_bundle_so: no library names in ${ALLOWLIST}")
endif()

# Sets `owned_var` to the bundle-owned subset of `names`, reading the edges from
# _needed_<name> in the caller, and prints the B and P lines.
function(_linux_resolve_ownership names owned_var)
    set(_owned "")
    set(_external "")
    foreach(_name IN LISTS names)
        if(_name IN_LIST _allowed)
            list(APPEND _external "${_name}")
        else()
            list(APPEND _owned "${_name}")
        endif()
    endforeach()

    set(_promoted "")
    set(_changed TRUE)
    while(_changed)
        set(_changed FALSE)
        foreach(_name IN LISTS _external)
            foreach(_needed IN LISTS _needed_${_name})
                if(_needed IN_LIST _owned)
                    list(APPEND _promoted "${_name}")
                    list(APPEND _owned "${_name}")
                    list(REMOVE_ITEM _external "${_name}")
                    set(_changed TRUE)
                    break()
                endif()
            endforeach()
        endforeach()
    endwhile()

    list(SORT _owned)
    list(SORT _promoted)
    foreach(_name IN LISTS _owned)
        message(STATUS "B ${_name}")
    endforeach()
    foreach(_name IN LISTS _promoted)
        message(STATUS "P ${_name}")
    endforeach()
    set(${owned_var} "${_owned}" PARENT_SCOPE)
endfunction()

if(GRAPH)
    file(STRINGS "${GRAPH}" _lines)
    set(_names "")
    foreach(_line IN LISTS _lines)
        string(REPLACE " " ";" _fields "${_line}")
        list(POP_FRONT _fields _name)
        list(APPEND _names "${_name}")
        set(_needed_${_name} "${_fields}")
    endforeach()
    _linux_resolve_ownership("${_names}" _owned)
    return()
endif()

if(NOT DEFINED EXE OR NOT EXISTS "${EXE}")
    message(FATAL_ERROR "linux_bundle_so: -DEXE must name an executable")
endif()
if(NOT OBJDUMP)
    message(FATAL_ERROR "linux_bundle_so: -DOBJDUMP is required")
endif()
if(NOT REPORT_ONLY)
    if(NOT DEFINED DEST OR NOT IS_DIRECTORY "${DEST}")
        message(FATAL_ERROR "linux_bundle_so: -DDEST must name the staging directory")
    endif()
    if(NOT DEFINED LICENSE_FILE OR NOT EXISTS "${LICENSE_FILE}")
        message(FATAL_ERROR "linux_bundle_so: -DLICENSE_FILE must name the repository license")
    endif()
    if(NOT PATCHELF)
        find_program(PATCHELF patchelf)
    endif()
    if(NOT PATCHELF)
        message(FATAL_ERROR
            "linux_bundle_so: patchelf is not installed; run scripts/bootstrap_linux.sh "
            "or 'apt-get install patchelf'")
    endif()
    if(NOT DPKG_QUERY)
        find_program(DPKG_QUERY dpkg-query)
    endif()
    if(NOT DPKG_QUERY)
        message(FATAL_ERROR
            "linux_bundle_so: dpkg-query is not installed; the license notices of "
            "the bundled libraries come from the Debian package database")
    endif()
    if(NOT DOC_ROOT)
        set(DOC_ROOT "/usr/share/doc")
    endif()
    if(NOT COMMON_LICENSES)
        set(COMMON_LICENSES "/usr/share/common-licenses")
    endif()
    file(GLOB _license_texts "${COMMON_LICENSES}/*")
    if(NOT _license_texts)
        message(FATAL_ERROR "linux_bundle_so: no license texts in ${COMMON_LICENSES}")
    endif()
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "linux+elf")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "objdump")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${EXE}"
    RESOLVED_DEPENDENCIES_VAR _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved
    CONFLICTING_DEPENDENCIES_PREFIX _conflict)

# The resolver compares path spellings, so one file reached through /lib and
# /usr/lib arrives as a conflict. Only different real files are one.
set(_conflicts "")
foreach(_name IN LISTS _conflict_FILENAMES)
    set(_reals "")
    foreach(_path IN LISTS _conflict_${_name})
        file(REAL_PATH "${_path}" _real)
        list(APPEND _reals "${_real}")
    endforeach()
    list(REMOVE_DUPLICATES _reals)
    list(LENGTH _reals _count)
    if(_count EQUAL 1)
        list(GET _conflict_${_name} 0 _path)
        list(APPEND _resolved "${_path}")
    else()
        list(APPEND _conflicts "${_name}")
        message(STATUS "C ${_name}|${_conflict_${_name}}")
    endif()
endforeach()
list(SORT _resolved)
foreach(_path IN LISTS _resolved)
    message(STATUS "R ${_path}")
endforeach()
foreach(_name IN LISTS _unresolved)
    message(STATUS "U ${_name}")
endforeach()
if(_unresolved)
    message(FATAL_ERROR "linux_bundle_so: unresolved dependencies: ${_unresolved}")
endif()
if(_conflicts)
    message(FATAL_ERROR
        "linux_bundle_so: one name resolves to several files: ${_conflicts}")
endif()

# A resolved path ends in the name its load edge used, so the leaf is both the
# graph key and the name to stage.
set(_names "")
foreach(_path IN LISTS _resolved)
    get_filename_component(_name "${_path}" NAME)
    list(APPEND _names "${_name}")
    set(_path_${_name} "${_path}")
    execute_process(
        COMMAND "${OBJDUMP}" -p "${_path}"
        OUTPUT_VARIABLE _headers
        RESULT_VARIABLE _result)
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "linux_bundle_so: ${OBJDUMP} -p failed on ${_path}")
    endif()
    string(REGEX MATCHALL "NEEDED +[^ \n]+" _entries "${_headers}")
    list(TRANSFORM _entries REPLACE "^NEEDED +" "")
    set(_needed_${_name} "${_entries}")
endforeach()
_linux_resolve_ownership("${_names}" _owned)
if(REPORT_ONLY)
    return()
endif()

# dpkg records a merged-/usr library under either spelling of its directory.
function(_linux_owning_package real output_var)
    string(REGEX REPLACE "^/usr/" "/" _without_usr "${real}")
    foreach(_candidate IN ITEMS "${real}" "${_without_usr}")
        execute_process(
            COMMAND "${DPKG_QUERY}" -S "${_candidate}"
            OUTPUT_VARIABLE _answer
            ERROR_QUIET
            RESULT_VARIABLE _result)
        if(_result EQUAL 0 AND _answer MATCHES "(^|\n)([a-z0-9][a-z0-9+.-]+)(:[a-z0-9]+)?[:,] ")
            set(${output_var} "${CMAKE_MATCH_2}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "linux_bundle_so: no Debian package owns ${real}")
endfunction()

# Sets `output_var` to "<source package>\t<source version>" of a binary package.
function(_linux_source_package package output_var)
    execute_process(
        COMMAND "${DPKG_QUERY}" -W "-f=\${source:Package}\t\${source:Version}\n" "${package}"
        OUTPUT_VARIABLE _answer
        RESULT_VARIABLE _result)
    if(NOT _result EQUAL 0 OR NOT _answer MATCHES "^([^\t\n]+\t[^\t\n]+)\n")
        message(FATAL_ERROR "linux_bundle_so: dpkg records no source version of ${package}")
    endif()
    set(${output_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
endfunction()

function(_linux_set_origin_runpath elf)
    execute_process(
        COMMAND "${PATCHELF}" --set-rpath "$ORIGIN" "${elf}"
        RESULT_VARIABLE _result
        ERROR_VARIABLE _error)
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "linux_bundle_so: patchelf failed on ${elf}: ${_error}")
    endif()
endfunction()

configure_file("${LICENSE_FILE}" "${DEST}/LICENSE" COPYONLY)
# Several texts are symlinks to a numbered version; the bundle gets real files.
file(MAKE_DIRECTORY "${DEST}/licenses/common-licenses")
foreach(_text IN LISTS _license_texts)
    get_filename_component(_name "${_text}" NAME)
    file(REAL_PATH "${_text}" _real)
    file(COPY_FILE "${_real}" "${DEST}/licenses/common-licenses/${_name}")
endforeach()

set(_manifest "library\tpath\tpackage\tnotice\tsource package\tsource version\n")
set(_packages "")
foreach(_name IN LISTS _owned)
    file(REAL_PATH "${_path_${_name}}" _real)
    if(EXISTS "${DEST}/${_name}")
        message(FATAL_ERROR "linux_bundle_so: ${DEST}/${_name} is already staged")
    endif()
    file(COPY_FILE "${_real}" "${DEST}/${_name}")
    _linux_set_origin_runpath("${DEST}/${_name}")

    _linux_owning_package("${_real}" _package)
    set(_notice "licenses/${_package}/copyright")
    if(NOT _package IN_LIST _packages)
        set(_source_notice "${DOC_ROOT}/${_package}/copyright")
        if(NOT EXISTS "${_source_notice}")
            message(FATAL_ERROR
                "linux_bundle_so: ${_package} owns ${_name} but has no ${_source_notice}")
        endif()
        file(MAKE_DIRECTORY "${DEST}/licenses/${_package}")
        file(COPY_FILE "${_source_notice}" "${DEST}/${_notice}")
        _linux_source_package("${_package}" _source_${_package})
        list(APPEND _packages "${_package}")
    endif()
    string(APPEND _manifest
        "${_name}\t${_real}\t${_package}\t${_notice}\t${_source_${_package}}\n")
endforeach()
file(WRITE "${DEST}/licenses/manifest.tsv" "${_manifest}")
_linux_set_origin_runpath("${EXE}")

list(LENGTH _owned _bundled)
list(LENGTH _packages _notices)
message(STATUS
    "linux_bundle_so: bundled ${_bundled} libraries and ${_notices} notices next to ${EXE}")
