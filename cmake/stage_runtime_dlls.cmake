if(NOT DEFINED OUT_DIR)
    message(FATAL_ERROR "stage_runtime_dlls.cmake: pass -DOUT_DIR=<runtime directory>")
endif()

if(NOT DEFINED DLLS_JOINED OR DLLS_JOINED STREQUAL "")
    return()
endif()

file(LOCK "${OUT_DIR}/.irreden-runtime.lock" GUARD PROCESS TIMEOUT 120 RESULT_VARIABLE _lock_result)
if(NOT _lock_result STREQUAL "0")
    message(FATAL_ERROR
        "stage_runtime_dlls.cmake: could not lock ${OUT_DIR}/.irreden-runtime.lock "
        "(${_lock_result})")
endif()

string(REPLACE "|" ";" _dlls "${DLLS_JOINED}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_dlls} "${OUT_DIR}"
    RESULT_VARIABLE _copy_result
    ERROR_VARIABLE _copy_error
)
if(NOT _copy_result STREQUAL "0")
    message(FATAL_ERROR "stage_runtime_dlls.cmake: ${_copy_error}")
endif()
