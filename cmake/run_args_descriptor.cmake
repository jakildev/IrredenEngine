# Writes an executable's IRArgs launch descriptor: runs `${EXE} --describe-args`
# and stores its stdout at ${OUT}, through ${OUT}.tmp and a rename so a reader
# never sees a half-written file. Any failure warns, removes ${OUT} and the
# temp file, and exits 0: a missing descriptor makes the launcher fall back to
# its source scan, while a stale one must not outlive the executable it
# described.
#
#   cmake -DEXE=<executable> -DOUT=<dir>/<target>.irargs.json -P run_args_descriptor.cmake

if(NOT DEFINED EXE OR NOT DEFINED OUT)
    message(FATAL_ERROR "run_args_descriptor.cmake: pass -DEXE=<executable> -DOUT=<descriptor path>")
endif()

set(_tmp "${OUT}.tmp")
file(REMOVE "${_tmp}")

execute_process(
    COMMAND "${EXE}" --describe-args
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _descriptor
    ERROR_VARIABLE _stderr
    TIMEOUT 60
)

string(STRIP "${_descriptor}" _stripped)
if(NOT _result STREQUAL "0" OR _stripped STREQUAL "")
    file(REMOVE "${OUT}")
    message(WARNING
        "IRArgs launch descriptor not written for ${EXE} (exit: ${_result}): "
        "${_stderr}\nThe launcher falls back to scanning the source for its options.")
    return()
endif()

file(WRITE "${_tmp}" "${_descriptor}")
file(RENAME "${_tmp}" "${OUT}")
