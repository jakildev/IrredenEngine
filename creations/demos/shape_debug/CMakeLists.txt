set(IR_SHAPE_DEBUG_RUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${IR_SHAPE_DEBUG_RUNTIME_DIR})
add_executable(IRShapeDebug
    main.cpp
    shape_debug_args.cpp
    shape_debug_capture.cpp
    shape_debug_verification.cpp
    scenes/default_scene.cpp
    scenes/sample_scenes.cpp
    scenes/scene_builders.cpp
    gui_test/continuous_zoom_gui_test.cpp
    gui_test/cull_evict_gui_test.cpp
    gui_test/hover_pick_fixtures.cpp
    gui_test/lod_prefab_scenes.cpp
    gui_test/native_widget_assertions.cpp
    gui_test/overlay_gui_test.cpp
    gui_test/rotation_pick_fixtures.cpp
    gui_test/screen_probe.cpp
    gui_test/settings_menu_assertions.cpp
)
target_link_libraries(IRShapeDebug PUBLIC IrredenEngine)

# Exe-relative runtime layout (data/ shaders/ scripts/ + Windows DLLs) and the
# one-command bundle target IRShapeDebugPackage. See cmake/ir_functions.cmake.
irreden_bundle_assets(IRShapeDebug
    SCRIPTS config.lua
    EXTRA_DIRS
        ${CMAKE_CURRENT_SOURCE_DIR}/configs configs
        ${CMAKE_CURRENT_SOURCE_DIR}/data data/shape_debug
        ${PROJECT_SOURCE_DIR}/test/data/fonts/proggy_clean data/shape_debug/proggy_clean
        ${PROJECT_SOURCE_DIR}/assets/prefabs assets/prefabs
        ${PROJECT_SOURCE_DIR}/creations/editors/voxel_editor/test/fixtures/editor_parts
        assets/prefabs/editor_parts
        ${PROJECT_SOURCE_DIR}/assets/voxel/entities/composite_proof
        assets/voxel/entities/composite_proof
)
irreden_args_descriptor(IRShapeDebug)
irreden_package_target(IRShapeDebug)

# Build + launch from the exe directory (assets land via IRShapeDebugAssets).
add_custom_target(IRShapeDebugRun
    COMMAND $<TARGET_FILE:IRShapeDebug>
    DEPENDS IRShapeDebug IRShapeDebugAssets
    WORKING_DIRECTORY ${IR_SHAPE_DEBUG_RUNTIME_DIR}
    USES_TERMINAL
)
