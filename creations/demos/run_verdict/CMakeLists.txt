set(IR_RUN_VERDICT_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_RUN_VERDICT_RUNTIME_DIR})

add_executable(IRRunVerdict main.cpp)
target_link_libraries(IRRunVerdict PUBLIC IrredenEngine)

irreden_bundle_assets(
    IRRunVerdict
    SCRIPTS
        config.lua
        scripts/frame_hook.lua
        scripts/pass.lua
        scripts/fail.lua
        scripts/fail_at_load.lua
        scripts/unresolved.lua
        scripts/script_error.lua
        scripts/load_error.lua
        scripts/no_loading.lua
)
irreden_args_descriptor(IRRunVerdict)

add_custom_target(IRRunVerdictRun
    COMMAND $<TARGET_FILE:IRRunVerdict>
    DEPENDS IRRunVerdict IRRunVerdictAssets
    WORKING_DIRECTORY ${IR_RUN_VERDICT_RUNTIME_DIR}
    USES_TERMINAL
)
