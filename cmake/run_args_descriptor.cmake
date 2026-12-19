# Writes an executable's IRArgs launch descriptor: runs `${EXE} --describe-args`
# and stores the last non-empty stdout line at ${OUT}, through ${OUT}.tmp and a
# rename so a reader never sees a half-written file. Any failure warns, removes
# ${OUT} and the temp file, and exits 0: a missing descriptor makes the launcher
# fall back to its source scan, while a stale one must not outlive the executable
# it described.
#
#   cmake -DEXE=<executable> -DOUT=<dir>/<target>.irargs.json -P run_args_descriptor.cmake

if(NOT DEFINED EXE OR NOT DEFINED OUT)
    message(FATAL_ERROR "run_args_descriptor.cmake: pass -DEXE=<executable> -DOUT=<descriptor path>")
endif()

set(_tmp "${OUT}.tmp")
get_filename_component(_runtime_dir "${OUT}" DIRECTORY)
set(_runtime_lock "${_runtime_dir}/.irreden-runtime.lock")
file(LOCK "${_runtime_lock}" GUARD PROCESS TIMEOUT 120 RESULT_VARIABLE _lock_result)
if(NOT _lock_result STREQUAL "0")
    file(REMOVE "${OUT}" "${_tmp}")
    message(WARNING
        "IRArgs launch descriptor not written for ${EXE}: "
        "could not lock ${_runtime_lock} (${_lock_result}).")
    return()
endif()

file(REMOVE "${_tmp}")

execute_process(
    COMMAND "${EXE}" --describe-args
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _descriptor
    ERROR_VARIABLE _stderr
    TIMEOUT 60
)

string(REGEX MATCH "[^\r\n]+[ \t\r\n]*$" _descriptor_line "${_descriptor}")
string(STRIP "${_descriptor_line}" _descriptor_line)
if(NOT _result STREQUAL "0" OR _descriptor_line STREQUAL "")
    file(REMOVE "${OUT}")
    message(WARNING
        "IRArgs launch descriptor not written for ${EXE} (exit: ${_result}): "
        "${_stderr}\nThe launcher falls back to scanning the source for its options.")
    return()
endif()

string(JSON _format ERROR_VARIABLE _json_error GET "${_descriptor_line}" format)
if(NOT _json_error STREQUAL "NOTFOUND" OR NOT _format STREQUAL "irargs")
    file(REMOVE "${OUT}")
    message(WARNING
        "IRArgs launch descriptor not written for ${EXE}: "
        "the last non-empty stdout line is not an irargs descriptor.\n"
        "The launcher falls back to scanning the source for its options.")
    return()
endif()

file(WRITE "${_tmp}" "${_descriptor_line}\n")
file(RENAME "${_tmp}" "${OUT}")
