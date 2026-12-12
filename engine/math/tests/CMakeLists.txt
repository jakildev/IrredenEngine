include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/ir_dependency_pins.cmake")

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY ${IR_PIN_CATCH2_REPOSITORY}
    GIT_TAG        ${IR_PIN_CATCH2_TAG}
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(Catch2)

add_executable(IrredenMathBench
    bench_iso_projection.cpp
    bench_sdf.cpp
    bench_trixel.cpp
)

target_link_libraries(IrredenMathBench PRIVATE
    IrredenEngineCommon
    Catch2::Catch2WithMain
)

set_target_properties(IrredenMathBench PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)
