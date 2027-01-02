set(IR_VOXEL_EDITOR_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_VOXEL_EDITOR_RUNTIME_DIR})
add_executable(IRVoxelEditor
    main.cpp
    construction/construction.cpp
    construction/controller_systems.cpp
    viewport.cpp
    editor_core.cpp
    document/document.cpp
    document/previews.cpp
    document/workspaces.cpp
    tools/tool_edit.cpp
    tools/tool_modes.cpp
    tools/tool_systems.cpp
    panels/animation_layers.cpp
    panels/parts_arrays.cpp
    panels/rig_joints.cpp
    panels/sync_controllers.cpp
    commands/action_registry.cpp
    commands/document_commands.cpp
    commands/tool_commands.cpp
    commands/view_commands.cpp
    panels/components_panel.cpp
    panels/recipes_panel.cpp
    session_checks/camera_checks.cpp
    session_checks/help_text_checks.cpp
    session_checks/part_checks.cpp
    session_checks/pick_checks.cpp
    session_checks/session_driver.cpp
    session_checks/session_specs.cpp
    session_checks/standing_checks.cpp
    session_checks/workflow_checks.cpp
)
target_link_libraries(IRVoxelEditor PUBLIC IrredenEngine)

# Exe-relative runtime layout (data/ shaders/ scripts/ + Windows DLLs) plus the
# test/ module fixtures that `--module test/<name>` resolves against.
# See cmake/ir_functions.cmake.
irreden_bundle_assets(IRVoxelEditor
    SCRIPTS config.lua
    EXTRA_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/test test
)
irreden_args_descriptor(IRVoxelEditor)

# Build + launch from the exe directory (assets land via IRVoxelEditorAssets).
add_custom_target(IRVoxelEditorRun
    COMMAND $<TARGET_FILE:IRVoxelEditor>
    DEPENDS IRVoxelEditor IRVoxelEditorAssets
    WORKING_DIRECTORY ${IR_VOXEL_EDITOR_RUNTIME_DIR}
    USES_TERMINAL
)
