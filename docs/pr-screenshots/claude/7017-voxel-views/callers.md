# C_VoxelSetNew callers at 2faab5387

Counts are expressions on code lines outside the component. The plan sweep also matches seven comment lines. Each column names a removed field and its replacement.

| Caller | positions_ → positions() | positionOffsets_ → positionOffsets() | globalPositions_ → globalPositions() | voxels_ → voxels() |
|---|---:|---:|---:|---:|
| `creations/demos/canvas_stress/canvas_stress_spawners.cpp` | 1 | 0 | 0 | 2 |
| `creations/demos/collision_overlap_demo/voxel_recolor.hpp` | 0 | 0 | 0 | 2 |
| `creations/demos/detached_probe/main.cpp` | 1 | 0 | 0 | 3 |
| `creations/demos/fog_demo/scenes/ceiling.cpp` | 0 | 0 | 1 | 0 |
| `creations/demos/fog_demo/scenes/ceiling_shadow.cpp` | 0 | 0 | 1 | 0 |
| `creations/demos/perf_grid/main.cpp` | 0 | 0 | 0 | 2 |
| `creations/demos/shape_debug/lod_zoom_profile_scene.hpp` | 0 | 0 | 0 | 1 |
| `creations/demos/shape_debug/scenes/default_scene.cpp` | 0 | 0 | 0 | 2 |
| `creations/demos/shape_debug/scenes/scene_builders.cpp` | 3 | 0 | 0 | 8 |
| `creations/editors/voxel_editor/construction_grid.hpp` | 0 | 0 | 2 | 0 |
| `creations/editors/voxel_editor/editor_picking.hpp` | 0 | 0 | 4 | 2 |
| `creations/editors/voxel_editor/panels/animation_layers.cpp` | 0 | 0 | 0 | 6 |
| `creations/editors/voxel_editor/panels/rig_joints.cpp` | 1 | 0 | 0 | 3 |
| `creations/editors/voxel_editor/panels/sync_controllers.cpp` | 0 | 0 | 0 | 1 |
| `creations/editors/voxel_editor/session_checks/camera_checks.cpp` | 0 | 0 | 0 | 1 |
| `creations/editors/voxel_editor/session_checks/pick_checks.cpp` | 0 | 0 | 2 | 4 |
| `creations/editors/voxel_editor/spatial_navigation_session.hpp` | 0 | 0 | 2 | 2 |
| `creations/editors/voxel_editor/tools/tool_edit.cpp` | 0 | 0 | 0 | 3 |
| `creations/editors/voxel_editor/tools/tool_modes.cpp` | 0 | 0 | 0 | 2 |
| `creations/editors/voxel_editor/viewport.cpp` | 0 | 0 | 0 | 2 |
| `engine/prefabs/irreden/render/picking.hpp` | 0 | 0 | 2 | 3 |
| `engine/prefabs/irreden/render/viewport.hpp` | 1 | 0 | 0 | 0 |
| `engine/prefabs/irreden/update/systems/system_animation_color.hpp` | 0 | 0 | 0 | 1 |
| `engine/prefabs/irreden/update/systems/system_spring_color.hpp` | 0 | 0 | 0 | 1 |
| `engine/prefabs/irreden/voxel/sdf_fill.hpp` | 0 | 0 | 0 | 1 |
| `engine/prefabs/irreden/voxel/systems/system_voxel_squash_stretch.hpp` | 2 | 3 | 0 | 0 |
| `test/ecs/archetype_move_storage_test.cpp` | 1 | 0 | 1 | 1 |
| `test/ecs/command_randomize_voxels_test.cpp` | 0 | 0 | 0 | 12 |
| `test/ecs/grid_destination_capacity_test.cpp` | 0 | 0 | 0 | 4 |
| `test/ecs/grid_rotation_test.cpp` | 1 | 0 | 0 | 1 |
| `test/ecs/rebuild_detached_voxels_guard_test.cpp` | 1 | 1 | 0 | 0 |
| `test/ecs/sdf_bake_test.cpp` | 1 | 0 | 0 | 2 |
| `test/ecs/skinning_pipeline_consistency_test.cpp` | 0 | 0 | 0 | 1 |
| `test/ecs/static_resident_world_test.cpp` | 0 | 0 | 0 | 1 |
| `test/ecs/voxel_bone_slot_seed_test.cpp` | 0 | 0 | 0 | 1 |
| `test/ecs/voxel_pool_teardown_test.cpp` | 0 | 0 | 0 | 4 |
| `test/ecs/voxel_set_anchor_test.cpp` | 1 | 0 | 0 | 0 |
| `test/ecs/voxel_set_cold_block_test.cpp` | 0 | 0 | 0 | 1 |
| `test/ecs/voxel_set_edit_api_test.cpp` | 1 | 0 | 0 | 5 |
| `test/editors/voxel_editor/voxel_editor_local_part_edit_test.cpp` | 0 | 0 | 0 | 2 |
| `test/render/detached_revoxelize_groups_test.cpp` | 0 | 0 | 0 | 4 |
| `test/render/fog_ghost_policy_test.cpp` | 0 | 0 | 0 | 4 |
| `test/render/fog_reveal_eval_canvas_test.cpp` | 0 | 0 | 0 | 1 |
| `test/render/fog_reveal_eval_test.cpp` | 0 | 0 | 0 | 3 |
| `test/render/viewport_test.cpp` | 0 | 0 | 0 | 3 |
| `test/render/voxel_record_upload_test.cpp` | 0 | 0 | 0 | 2 |
| `test/script/lod_tier_lua_test.cpp` | 0 | 0 | 0 | 1 |
| `test/script/lua_entity_anchor_test.cpp` | 1 | 0 | 0 | 0 |
| `test/script/lua_voxel_seam_test.cpp` | 0 | 0 | 0 | 15 |
| `test/world/voxel_set_serialize_test.cpp` | 1 | 0 | 0 | 1 |
