set(IR_DEFAULT_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_DEFAULT_RUNTIME_DIR})
add_executable(IRCreationDefault
    main_lua.cpp
    lua_bindings.cpp
)
target_link_libraries(IRCreationDefault PUBLIC IrredenEngine)

# Exe-relative runtime layout (data/ shaders/ scripts/ + Windows DLLs).
irreden_bundle_assets(IRCreationDefault SCRIPTS main.lua config.lua commands.lua)
irreden_args_descriptor(IRCreationDefault)

# Run helper target:
# - Launches the creation executable from the build directory
# This lets script edits be picked up without rebuilding C++.
add_custom_target(IRCreationDefaultRun
    COMMAND $<TARGET_FILE:IRCreationDefault>
    DEPENDS IRCreationDefault IRCreationDefaultAssets
    WORKING_DIRECTORY ${IR_DEFAULT_RUNTIME_DIR}
    USES_TERMINAL
)

# The C++-only template. It shares this runtime dir, so IRCreationDefault's
# asset target is the single stager; a second bundle would race it.
add_executable(IRCreationDefaultCpp main.cpp)
target_link_libraries(IRCreationDefaultCpp PUBLIC IrredenEngine)
add_dependencies(IRCreationDefaultCpp IRCreationDefaultAssets)
irreden_stage_runtime_dlls(IRCreationDefaultCpp)
irreden_args_descriptor(IRCreationDefaultCpp)

add_custom_target(IRCreationDefaultCppRun
    COMMAND $<TARGET_FILE:IRCreationDefaultCpp>
    DEPENDS IRCreationDefaultCpp IRCreationDefaultAssets
    WORKING_DIRECTORY ${IR_DEFAULT_RUNTIME_DIR}
    USES_TERMINAL
)
