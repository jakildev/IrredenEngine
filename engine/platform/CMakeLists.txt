# Header-only, below every other engine module: ir_platform.hpp includes no
# engine header. The one home of the graphics-backend definition — every
# target that links this one (directly or through IrredenEngineMath) compiles
# with the same IR_GRAPHICS_* macro that ir_platform.hpp reads.
add_library(IrredenEnginePlatform INTERFACE)

IrredenEngine_setGraphicsBackendCompileDefinitions(IrredenEnginePlatform)

target_include_directories(
    IrredenEnginePlatform
    INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
