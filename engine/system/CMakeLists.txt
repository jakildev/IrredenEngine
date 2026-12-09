add_library(IrredenEngineSystem STATIC
    src/system_manager.cpp
    src/ir_system.cpp
)

target_compile_options(
    IrredenEngineSystem
    PUBLIC
    -O3
)

target_include_directories(
    IrredenEngineSystem
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(
    IrredenEngineSystem PUBLIC
    IrredenEngineProfile
    # IrredenEngineInput
    IrredenEngineEntity
    IrredenEngineTime
    IrredenEngineJob
)
