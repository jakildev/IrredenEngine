add_library(IrredenEngineUtility STATIC
    src/ir_utility.cpp
)

target_link_libraries(
    IrredenEngineUtility
    PUBLIC
    IrredenEngineProfile
)

target_include_directories(
    IrredenEngineUtility
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
