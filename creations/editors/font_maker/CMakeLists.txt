set(IR_FONT_MAKER_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_FONT_MAKER_RUNTIME_DIR})
add_executable(IRFontMaker main.cpp)
target_link_libraries(IRFontMaker PUBLIC IrredenEngine)
# The editor opens and saves the engine's trixel-font headers and the
# committed Irreden Mono strikes in the source tree, not their staged copies.
target_compile_definitions(IRFontMaker PRIVATE
    FONT_MAKER_SHIPPED_FONT_DIR="${CMAKE_SOURCE_DIR}/engine/render/include/irreden/render"
    FONT_MAKER_SHIPPED_FAMILY="${CMAKE_SOURCE_DIR}/engine/data/fonts/irreden_mono/irreden_mono.irfont"
)

# Exe-relative runtime layout (data/ shaders/ scripts/ + Windows DLLs).
irreden_bundle_assets(IRFontMaker SCRIPTS config.lua)
irreden_args_descriptor(IRFontMaker)

add_custom_target(IRFontMakerRun
    COMMAND $<TARGET_FILE:IRFontMaker>
    DEPENDS IRFontMaker IRFontMakerAssets
    WORKING_DIRECTORY ${IR_FONT_MAKER_RUNTIME_DIR}
    USES_TERMINAL
)
