add_library(IrredenEngineWorld STATIC
    src/world.cpp
    src/live_resize_frame_hook.cpp
    src/command_prefab_dispatch.cpp
    src/render_manager_voxel_pool.cpp
    src/run_verdict.cpp
    src/run_verdict_lua.cpp
    src/chunk_residency.cpp
    src/chunk_persistence.cpp
    src/field_chunk_persistence.cpp
    src/world_snapshot.cpp
    src/world_snapshot_relations.cpp
    src/world_default_registry.cpp
    src/hand_off.cpp
    src/tool_spawn.cpp
    src/window_placement.cpp
    ../process_spawn.cpp
)

target_link_libraries(IrredenEngineWorld PUBLIC
    IrredenEngineEntity
    IrredenEngineSystem
    IrredenEngineJob
    IrredenEngineProfile
    IrredenEngineTime
    IrredenEngineAudio
    IrredenEngineInput
    IrredenEngineScripting
    IrredenEngineRendering
    IrredenEngineVideo
    IrredenEngineMath
    IrredenEngineCommand
    IrredenEngineAsset
    IrredenEngineUtility
    IrredenEnginePrefabs
)

target_include_directories(IrredenEngineWorld PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_include_directories(IrredenEngineWorld PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
