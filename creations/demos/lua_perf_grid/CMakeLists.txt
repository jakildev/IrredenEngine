set(IR_LUA_PERF_GRID_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_LUA_PERF_GRID_RUNTIME_DIR})

add_executable(IRLuaPerfGrid main_lua.cpp)
target_link_libraries(IRLuaPerfGrid PUBLIC IrredenEngine)

add_executable(IRLuaPerfGridEval main_lua.cpp)
target_link_libraries(IRLuaPerfGridEval PUBLIC IrredenEngine)

# main.lua hosts the canonical schema + wave-system body. The codegen tool
# parses it at build time and emits lua_perf_grid_codegen.hpp containing
# the C_LuaWaveState struct, Lua bindings, and (under CODEGEN default) a
# typed System<...> specialisation for LuaWaveTick. The primary target leaves
# DEFAULT_MODE unset so the build follows -DIR_LUA_ECS_DEFAULT_MODE (default
# CODEGEN). The second target pins EVAL and writes into a separate generated
# directory so both modes coexist in one build tree.
irreden_lua_codegen(IRLuaPerfGrid
    SOURCES main.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/codegen/lua_perf_grid_codegen.hpp
)
irreden_lua_codegen(IRLuaPerfGridEval
    SOURCES main.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/eval_codegen/lua_perf_grid_codegen.hpp
    DEFAULT_MODE EVAL
)

# Exe-relative runtime layout (data/ shaders/ scripts/ + Windows DLLs).
irreden_bundle_assets(IRLuaPerfGrid
    SCRIPTS main.lua config.lua
    EXTRA_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../perf_grid/configs configs
)
irreden_args_descriptor(IRLuaPerfGrid)
irreden_bundle_assets(IRLuaPerfGridEval
    SCRIPTS main.lua config.lua
    EXTRA_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../perf_grid/configs configs
)
add_dependencies(IRLuaPerfGridEvalAssets IRLuaPerfGridAssets)
irreden_args_descriptor(IRLuaPerfGridEval)

add_custom_target(IRLuaPerfGridRun
    COMMAND $<TARGET_FILE:IRLuaPerfGrid>
    DEPENDS IRLuaPerfGrid IRLuaPerfGridAssets
    WORKING_DIRECTORY ${IR_LUA_PERF_GRID_RUNTIME_DIR}
    USES_TERMINAL
)
