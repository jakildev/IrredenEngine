include(GoogleTest)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/ir_dependency_pins.cmake")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

add_executable(IrredenEngineTest
  asset/binary_io_test.cpp
  asset/creation_manifest_test.cpp
  asset/json_reader_test.cpp
  asset/json_sidecar_test.cpp
  asset/key_value_store_test.cpp
  asset/name_table_test.cpp
  asset/rig_format_test.cpp
  asset/sprite_sheet_test.cpp
  asset/voxel_animation_frames_test.cpp
  asset/voxel_set_dense_test.cpp
  asset/voxel_set_hybrid_test.cpp
  asset/voxel_set_rle_test.cpp
  asset/voxel_set_shapes_test.cpp
  audio/audio_capture_test.cpp
  audio/audio_monitor_ring_test.cpp
  audio/audio_playback_test.cpp
  audio/synthetic_audio_capture_test.cpp
  audio/midi_clock_test.cpp
  audio/midi_note_spacing_test.cpp
  audio/midi_in_tick_test.cpp
  audio/midi_delay_process_test.cpp
  audio/midi_hand_off_test.cpp
  audio/midi_message_ring_test.cpp
  audio/midi_multiport_test.cpp
  audio/midi_sequence_out_test.cpp
  audio/music_theory_test.cpp
  catalog/catalog_assets_test.cpp
  catalog/catalog_inventory_test.cpp
  catalog/catalog_scan_test.cpp
  catalog/launch_descriptor_test.cpp
  command/action_registry_test.cpp
  command/default_binding_manifest_test.cpp
  command/keymap_store_test.cpp
  command/keyboard_dispatch_test.cpp
  command/undo_commands_test.cpp
  # Replaces the global operator new/delete for the whole binary.
  common/allocation_counter.cpp
  common/array_transforms_test.cpp
  common/command_registry_test.cpp
  common/creation_identity_test.cpp
  common/ir_args_test.cpp
  common/ir_platform_test.cpp
  common/scoped_temp_dir_test.cpp
  common/stdlib_hardening_test.cpp
  ecs/archetype_move_storage_test.cpp
  ecs/chunk_bounds_eviction_test.cpp
  ecs/chunked_field_test.cpp
  ecs/collider_grid_test.cpp
  ecs/collision_swept_test.cpp
  ecs/command_randomize_voxels_test.cpp
  ecs/entity_event_handlers_test.cpp
  ecs/entity_manager_test.cpp
  ecs/execute_query_test.cpp
  ecs/field_clearance_test.cpp
  ecs/field_placement_test.cpp
  ecs/field_regions_test.cpp
  ecs/grid_destination_capacity_test.cpp
  ecs/grid_rotation_test.cpp
  ecs/grid_span_coverage_test.cpp
  ecs/hitbox_2d_gui_test.cpp
  ecs/hover_detect_reset_test.cpp
  ecs/joint_matrix_upload_test.cpp
  ecs/modifier_decay_gate_test.cpp
  ecs/modifier_quat_runtime_test.cpp
  ecs/modifier_resolve_global_test.cpp
  ecs/modifier_runtime_test.cpp
  ecs/modifier_types_test.cpp
  ecs/modifier_vec3_runtime_test.cpp
  ecs/nav_flow_field_test.cpp
  ecs/pick_priority_test.cpp
  ecs/propagate_transform_test.cpp
  ecs/rebuild_detached_voxels_guard_test.cpp
  ecs/rotation_mode_set_test.cpp
  ecs/rotation_target_test.cpp
  ecs/sort_archetype_relational_test.cpp
  ecs/static_entity_layer_test.cpp
  ecs/static_resident_test.cpp
  ecs/static_resident_world_test.cpp
  ecs/store_tie_signal_test.cpp
  ecs/voxel_set_children_render_placement_test.cpp
  ecs/parallel_spawn_test.cpp
  ecs/deferred_order_test.cpp
  ecs/skeleton_components_test.cpp
  ecs/skeleton_skinning_test.cpp
  ecs/skinning_pipeline_consistency_test.cpp
  ecs/spatial_grid_test.cpp
  ecs/system_exclude_test.cpp
  ecs/undo_history_test.cpp
  ecs/voxel_bone_slot_seed_test.cpp
  ecs/voxel_pool_teardown_test.cpp
  ecs/voxel_position_queue_test.cpp
  ecs/voxel_set_anchor_test.cpp
  ecs/voxel_set_cold_block_test.cpp
  ecs/voxel_set_edit_api_test.cpp
  ecs/sdf_bake_test.cpp
  ecs/voxel_set_target_canvas_test.cpp
  ecs/voxel_update_cull_gate_test.cpp
  math/physics_test.cpp
  math/edt_test.cpp
  math/rng_pcg32_test.cpp
  math/ir_math_test.cpp
  math/ir_math_wrap_test.cpp
  math/ir_math_viewport_helpers_test.cpp
  math/sun_frustum_test.cpp
  math/camera_subpixel_test.cpp
  math/ir_math_color_layout_test.cpp
  math/ir_math_coord_helpers_test.cpp
  math/ir_math_easing_color_sort_test.cpp
  math/ir_math_random_misc_test.cpp
  math/ir_math_trixel_index_test.cpp
  math/ir_math_yaw_deformation_test.cpp
  math/sdf_test.cpp
  profile/process_memory_test.cpp
  profile/profile_report_test.cpp
  render/camera_mouse_rotate_reset_test.cpp
  render/camera_pan_pivot_test.cpp
  render/camera_yaw_test.cpp
  render/camera_zoom_policy_test.cpp
  render/subdivision_mode_test.cpp
  render/canvas_part_test.cpp
  render/canvas_reset_test.cpp
  render/canvas_residency_test.cpp
  render/canvas_rotation_test.cpp
  render/cull_viewport_singleton_test.cpp
  render/default_pivot_latch_test.cpp
  render/composite_depth_row_test.cpp
  render/debug_overlay_world_to_screen_test.cpp
  render/depth_tested_owner_test.cpp
  render/detached_revoxelize_groups_test.cpp
  render/detached_world_depth_test.cpp
  render/entity_canvas_teardown_test.cpp
  render/entity_canvas_hitbox_test.cpp
  render/entity_id_carrier_test.cpp
  render/fog_carrier_policy_test.cpp
  render/font_data_test.cpp
  render/outline_font_test.cpp
  render/font_fallback_test.cpp
  render/native_text_test.cpp
  render/fog_cross_section_test.cpp
  render/fog_ghost_policy_test.cpp
  render/fog_line_of_sight_test.cpp
  render/fog_mode_switch_test.cpp
  render/fog_reveal_eval_test.cpp
  render/fog_reveal_window_test.cpp
  render/fog_reveal_eval_canvas_test.cpp
  render/fog_reveal_eval_shape_test.cpp
  render/fog_seams_test.cpp
  render/fog_subject_adopt_test.cpp
  render/fog_surface_composition_test.cpp
  render/occlusion_lag_source_test.cpp
  render/per_axis_canvas_lifecycle_test.cpp
  render/per_axis_canvas_size_test.cpp
  render/per_axis_cast_subcell_test.cpp
  render/per_axis_store_frame_test.cpp
  render/per_axis_surface_lighting_test.cpp
  render/render_umbrella_strict_test.cpp
  render/frame_data_sun_layout_test.cpp
  render/gl_api_loader_test.cpp
  render/glitch_math_test.cpp
  render/trixel_glitch_math_test.cpp
  render/pipeline_suite_test.cpp
  render/post_effects_test.cpp
  render/gizmo_drag_reset_test.cpp
  render/gizmo_ring_orientation_test.cpp
  render/gizmo_view_clearance_test.cpp
  render/gui_canvas_routing_test.cpp
  render/text_scale_test.cpp
  render/gpu_compute_dispatch_test.cpp
  render/glyph_dispatch_test.cpp
  render/overflow_sort_bound_test.cpp
  render/position_upload_test.cpp
  render/sun_source_face_probe_test.cpp
  render/voxel_record_upload_gpu_test.cpp
  render/gpu_readback_ring_test.cpp
  render/frame_start_pacing_test.cpp
  render/gpu_submission_fences_test.cpp
  render/input_latency_test.cpp
  render/offscreen_frame_pacer_test.cpp
  render/gpu_encoder_intervals_test.cpp
  render/hover_help_test.cpp
  render/gpu_timestamp_poll_test.cpp
  render/gpu_stage_registry_test.cpp
  render/glyph_atlas_test.cpp
  render/light_volume_boundary_seed_test.cpp
  render/light_volume_dispatch_test.cpp
  render/metal_buffer_patch_test.cpp
  render/metal_clear_upload_test.cpp
  render/metal_device_errors_test.cpp
  render/metal_frame_overlap_test.cpp
  render/metal_pipeline_key_test.cpp
  render/metal_render_pass_test.cpp
  render/metal_sticky_untrack_test.cpp
  render/named_resource_probe_test.cpp
  render/help_overlay_layout_test.cpp
  render/rendering_resource_manager_test.cpp
  render/shader_include_test.cpp
  render/per_canvas_light_scope_test.cpp
  render/perf_hud_test.cpp
  render/perf_stats_overlay_reset_test.cpp
  render/picking_grid_ray_test.cpp
  render/picking_face_normal_test.cpp
  render/prefab_system_probe_test.cpp
  render/shape_sample_probe_test.cpp
  render/run_witness_test.cpp
  render/settings_menu_layout_test.cpp
  render/trixel_font_test.cpp
  render/utf8_test.cpp
  render/settings_menu_reset_test.cpp
  render/shape_tile_bounds_test.cpp
  render/sun_direction_test.cpp
  render/sun_lighting_test.cpp
  render/sun_shadow_feeder_ring_test.cpp
  render/sun_shadow_probe_test.cpp
  render/sun_record_pool_layout_test.cpp
  render/sun_record_pool_publication_test.cpp
  render/viewport_test.cpp
  render/lod_zoom_profile_test.cpp
  render/canvas_draw_image_test.cpp
  render/framebuffer_image_test.cpp
  render/comparison_image_test.cpp
  render/depth_tested_primitives_test.cpp
  render/camera_gesture_test.cpp
  render/voxel_pool_config_test.cpp
  render/voxel_pool_capacity_test.cpp
  render/voxel_record_upload_test.cpp
  render/voxel_font_test.cpp
  render/voxel_text_test.cpp
  render/text_metrics_test.cpp
  render/sprite_animation_test.cpp
  render/sprite_components_test.cpp
  render/sprite_render_test.cpp
  render/widget_list_scroll_test.cpp
  render/widget_slider_snap_fp_contract_off_test.cpp
  render/widget_slider_snap_fp_contract_on_test.cpp
  render/widget_slider_gesture_test.cpp
  render/widget_dropdown_window_test.cpp
  render/widget_dropdown_typeahead_test.cpp
  render/widget_theme_singleton_test.cpp
  render/widget_system_suite_test.cpp
  render/widget_hit_region_test.cpp
  render/widget_image_test.cpp
  render/widget_tab_focus_test.cpp
  render/widget_actions_test.cpp
  render/widget_keyboard_test.cpp
  render/widget_typed_keys_test.cpp
  render/widget_visibility_test.cpp
  render/widget_panel_drag_test.cpp
  render/gui_layout_audit_test.cpp
  editors/font_maker/font_maker_bdf_test.cpp
  editors/font_maker/font_maker_source_test.cpp
  editors/voxel_editor/lua_editor_session_bindings_test.cpp
  editors/voxel_editor/voxel_editor_array_preview_test.cpp
  editors/voxel_editor/voxel_editor_composite_save_transaction_test.cpp
  editors/voxel_editor/voxel_editor_document_lifecycle_test.cpp
  editors/voxel_editor/voxel_editor_fill_ghost_test.cpp
  editors/voxel_editor/voxel_editor_local_part_edit_test.cpp
  editors/voxel_editor/voxel_editor_lod_preview_test.cpp
  editors/voxel_editor/voxel_editor_motion_preview_test.cpp
  editors/voxel_editor/voxel_editor_navigation_preferences_test.cpp
  editors/voxel_editor/voxel_editor_palette_test.cpp
  editors/voxel_editor/voxel_editor_part_edit_history_test.cpp
  editors/voxel_editor/voxel_editor_recipe_reapply_test.cpp
  editors/voxel_editor/voxel_editor_scene_io_test.cpp
  editors/voxel_editor/voxel_editor_sculpt_grid_test.cpp
  editors/voxel_editor/voxel_editor_widget_hide_reasons_test.cpp
  editors/voxel_editor/voxel_editor_workarea_framing_test.cpp
  script/lua_audio_midi_clock_test.cpp
  script/lua_audio_midi_bindings_test.cpp
  script/lua_audio_midi_observer_test.cpp
  script/lua_uncompiled_component_bindings_test.cpp
  script/lua_audio_monitor_test.cpp
  script/lua_audio_transport_test.cpp
  script/lua_collision_bindings_test.cpp
  script/lua_column_field_test.cpp
  script/lua_collision_response_test.cpp
  script/lua_catalog_test.cpp
  script/lua_command_test.cpp
  script/lua_creation_host_test.cpp
  script/lua_cursor_position_test.cpp
  script/lua_input_bindings_test.cpp
  script/lua_input_enums_test.cpp
  script/lua_intrinsic_parity_test.cpp
  script/lua_nav_bindings_test.cpp
  script/lua_hitbox_2d_test.cpp
  script/lua_component_codegen_test.cpp
  # A second includer proves generated-header definitions are safe across
  # translation units.
  script/lua_component_codegen_second_tu.cpp
  script/lua_debug_overlay_bindings_test.cpp
  script/lua_component_register_test.cpp
  script/lua_deferred_entity_test.cpp
  script/lua_entity_anchor_test.cpp
  script/lua_entity_events_test.cpp
  script/lua_widget_hit_region_test.cpp
  script/lua_hover_help_test.cpp
  script/lua_widget_values_test.cpp
  script/lua_layout_bindings_test.cpp
  script/lua_widget_image_test.cpp
  script/lua_widget_layout_test.cpp
  script/lua_voxel_seam_test.cpp
  script/lua_text_font_test.cpp
  script/lua_text_style_voxel_test.cpp
  script/lua_undo_test.cpp
  script/lua_hierarchy_test.cpp
  script/lua_enum_register_test.cpp
  script/lua_persistence_test.cpp
  script/lua_print_sink_test.cpp
  script/lua_run_verdict_test.cpp
  script/lua_world_snapshot_test.cpp
  script/lua_pipeline_register_test.cpp
  script/lua_scene_machine_test.cpp
  script/lua_render_bindings_test.cpp
  script/lod_tier_lua_test.cpp
  script/lod_zoom_profile_lua_test.cpp
  script/lua_fog_revealed_test.cpp
  script/lua_fog_bindings_test.cpp
  script/lua_engine_hand_off_test.cpp
  script/lua_spawn_tool_test.cpp
  script/lua_file_bindings_test.cpp
  script/lua_file_dialog_bindings_test.cpp
  script/lua_file_drop_test.cpp
  script/path_grants_test.cpp
  script/lua_script_get_table_test.cpp
  script/lua_viewport_bindings_test.cpp
  script/lua_canvas_draw_bindings_test.cpp
  script/lua_canvas_draw_image_test.cpp
  script/lua_framebuffer_image_test.cpp
  script/lua_midi_note_spacing_test.cpp
  script/lua_widget_color_swatch_test.cpp
  script/lua_script_utils_test.cpp
  script/lua_sol_checks_test.cpp
  script/lua_sol_checks_utils_first_test.cpp
  script/lua_settings_test.cpp
  script/lua_standard_bindings_test.cpp
  script/lua_local_transform_lua_test.cpp
  script/lua_world_transform_lua_test.cpp
  script/lua_rotation_target_lua_test.cpp
  script/lua_spin_test.cpp
  script/lua_static_test.cpp
  script/lua_system_codegen_test.cpp
  script/prefab_api_test.cpp
  script/prefab_parts_test.cpp
  script/lua_system_coexistence_test.cpp
  script/lua_entity_batch_create_test.cpp
  script/lua_system_register_test.cpp
  script/lua_anim_color_state_lua_test.cpp
  script/lua_usertype_registration_test.cpp
  system/pipeline_groups_test.cpp
  system/register_system_test.cpp
  system/static_policy_test.cpp
  system/system_access_test.cpp
  system/system_cadence_test.cpp
  system/system_concurrency_test.cpp
  time/sim_clock_test.cpp
  time/cycle_test.cpp
  time/timer_test.cpp
  time/stopwatch_test.cpp
  time/lua_sim_test.cpp
  time/time_manager_hand_off_test.cpp
  input/file_drop_test.cpp
  input/gamepad_input_test.cpp
  input/entity_hover_detect_test.cpp
  input/unmapped_button_test.cpp
  input/key_mouse_button_info_test.cpp
  input/offscreen_cursor_test.cpp
  job/ir_job_test.cpp
  job/worker_block_queue_test.cpp
  utility/contained_path_test.cpp
  utility/file_utils_test.cpp
  utility/ir_utility_test.cpp
  update/collider_index_test.cpp
  update/collision_cadence_class_test.cpp
  update/collision_contact_trace_test.cpp
  update/collision_playground_test.cpp
  update/collision_scale_scene_test.cpp
  update/collision_body_response_test.cpp
  update/collision_response_test.cpp
  update/collision_scan_counters_test.cpp
  update/gravity_test.cpp
  update/periodic_idle_test.cpp
  update/velocity_drag_test.cpp
  update/rhythmic_launch_rest_test.cpp
  update/periodic_idle_reverse_loop_test.cpp
  video/auto_screenshot_helpers_test.cpp
  video/auto_record_pacing_test.cpp
  video/audio_capture_rate_test.cpp
  video/capture_output_resolution_test.cpp
  video/recording_state_test.cpp
  video/video_recorder_queue_test.cpp
  video/capture_source_test.cpp
  video/auto_capture_registration_test.cpp
  window/window_framebuffer_scale_test.cpp
  window/window_mode_test.cpp
  window/close_guard_test.cpp
  window/file_dialog_test.cpp
  world/cadence_class_assignment_test.cpp
  world/chunk_coord_test.cpp
  world/auto_profile_window_test.cpp
  world/chunk_membership_migration_test.cpp
  world/chunk_persistence_test.cpp
  world/hand_off_test.cpp
  world/live_resize_frame_hook_test.cpp
  world/tool_spawn_test.cpp
  world/field_chunk_persistence_test.cpp
  world/fog_explored_decay_test.cpp
  world/fog_world_field_test.cpp
  world/chunk_residency_manager_test.cpp
  world/save_trait_test.cpp
  world/world_snapshot_test.cpp
  world/world_snapshot_relations_test.cpp
  world/persist_round_trip_test.cpp
  world/run_verdict_test.cpp
  world/component_migration_test.cpp
  world/voxel_set_serialize_test.cpp
  world/world_config_missing_table_test.cpp
  world/world_config_metal_overlap_test.cpp
  world/world_config_audio_monitor_test.cpp
  world/world_config_gui_pixelated_test.cpp
  world/window_placement_test.cpp
  world/world_config_window_mode_test.cpp
  world/world_config_subdivision_test.cpp
  world/save_serializers_test.cpp
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  set_source_files_properties(
    render/widget_slider_snap_fp_contract_off_test.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off"
  )
  set_source_files_properties(
    render/widget_slider_snap_fp_contract_on_test.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=on"
  )
endif()

FetchContent_Declare(
    googletest
    GIT_REPOSITORY ${IR_PIN_GOOGLETEST_REPOSITORY}
    GIT_TAG        ${IR_PIN_GOOGLETEST_TAG}
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
target_link_libraries(IrredenEngineTest PUBLIC
    IrredenEngine
    IrredenEngineLuaHost
    ir_lua_system_dsl
    gtest_main
)

# The headless-GPU tests (fixtures in common/headless_gpu.hpp) compile real
# engine shaders by absolute path so they resolve regardless of cwd (the engine
# itself chdir's to the exe dir at boot; the tests never do). Refresh the mirror
# from scratch so removed source twins cannot survive an incremental build.
#
# IR_TEST_GPU_SHADER_DIR points at the test-local shader tree
# (test/render/shaders/) holding the tiny purpose-built kernels the headless-GPU
# tests dispatch: `metal/*.metal` repro kernels for the Metal tests,
# and `*.glsl` probe kernels for GL-only harnesses such as
# render/fog_cross_section_test.cpp. A Metal-only kernel needs no `.glsl` twin —
# the Metal pipeline resolves the `metal/` subdir + `.metal` sibling from a
# `.glsl`-shaped path, exactly like the engine shader dir. A GL probe reaches
# the engine shaders it includes by relative path from this directory.
set(IR_TEST_RENDER_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/render_shaders")
add_custom_target(IrredenEngineTestShaders
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${IR_TEST_RENDER_SHADER_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/engine/render/src/shaders"
        "${IR_TEST_RENDER_SHADER_DIR}"
    VERBATIM
)
irreden_stage_generated_metal(IrredenEngineTestShaders "${IR_TEST_RENDER_SHADER_DIR}")
add_dependencies(IrredenEngineTest IrredenEngineTestShaders)

target_compile_definitions(IrredenEngineTest PRIVATE
    IR_TEST_RENDER_SHADER_DIR="${IR_TEST_RENDER_SHADER_DIR}"
    IR_TEST_ENGINE_DIR="${CMAKE_SOURCE_DIR}/engine"
    IR_TEST_GPU_SHADER_DIR="${CMAKE_SOURCE_DIR}/test/render/shaders"
    IR_TEST_FONT_DATA_DIR="${CMAKE_SOURCE_DIR}/engine/data/fonts/irreden_mono"
    IR_TEST_OUTLINE_FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/proggy_clean"
    IR_TEST_MALFORMED_BDF_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/malformed"
    IR_LUA_VOXEL_ASSET_PATH="${CMAKE_SOURCE_DIR}/assets/voxel/entities/rock.vxs"
    IR_FLOWER_PREFAB_PATH="${CMAKE_SOURCE_DIR}/assets/prefabs/flower.prefab.lua"
    IR_FLOWER_ASSET_ROOT="${CMAKE_SOURCE_DIR}"
    IR_CREATION_MANIFEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/asset/fixtures/creation_manifest"
    IR_CATALOG_FIXTURE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/catalog/fixtures"
)

# Build lua_component_codegen_fixtures.hpp from the sibling .lua
# schema and add the include path. The hand-test demo for the codegen
# tool — exercises the full pipeline (Lua schema → C++ struct + Lua
# binding + EntityManager registration) and runs as part of the
# standard test suite.
irreden_lua_codegen(IrredenEngineTest
    SOURCES script/lua_component_codegen_fixtures.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/codegen/lua_component_codegen_fixtures.hpp
    DEFAULT_MODE CODEGEN
)

# Schema-error regression: feed the codegen binary a fixture with an
# int32 overflow default in the explicit form (subprocess invocation in
# lua_component_codegen_test.cpp). Path constants are passed via compile
# definitions so the test resolves both at runtime regardless of cwd, and
# the fixture file is added to the dependency graph so an edit triggers
# a test rebuild.
target_compile_definitions(IrredenEngineTest PRIVATE
    IR_LUA_CODEGEN_BINARY="$<TARGET_FILE:ir_lua_codegen>"
    IR_LUA_CODEGEN_OVERFLOW_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/script/lua_component_codegen_overflow_fixture.lua"
    IR_LUA_CODEGEN_ENUM_ERROR_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/script/lua_enum_codegen_error_fixture.lua"
    # Pass the component fixture as a path the test can hand
    # to a direct subprocess run — that is how the header/companion-.cpp
    # emission split is asserted on the tool's own output rather than inferred
    # from the build having linked.
    IR_LUA_CODEGEN_COMPONENT_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/script/lua_component_codegen_fixtures.lua"
)
add_dependencies(IrredenEngineTest ir_lua_codegen)

# LuaCreationHostGpuTest creates the engine's lit stages, which load
# `shaders/...` relative to the working directory, so it runs from the hosted
# fixture's staged layout.
add_subdirectory(script/lua_creation_host_fixture)
target_compile_definitions(IrredenEngineTest PRIVATE
    IR_LUA_HOST_FIXTURE_DIR="$<TARGET_FILE_DIR:IRLuaCreationHostFixture>"
)
add_dependencies(IrredenEngineTest IRLuaCreationHostFixtureAssets)

# Build lua_system_codegen_fixtures.hpp from the sibling .lua fixture.
# The codegen tool processes IRSystem.registerSystem({...}) calls, slices
# the tick function source, parses the DSL subset, and emits typed C++
# tick bodies + a registry helper. The explicit DEFAULT_MODE CODEGEN here
# pins these fixtures to CODEGEN regardless of the IR_LUA_ECS_DEFAULT_MODE
# cache var — these tests verify the typed-emission path and would
# silently skip if the global flag flipped them to EVAL.
irreden_lua_codegen(IrredenEngineTest
    SOURCES script/lua_system_codegen_fixtures.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/codegen/lua_system_codegen_fixtures.hpp
    DEFAULT_MODE CODEGEN
)

# The test also loads this fixture at runtime under EVAL, to compare modes.
target_compile_definitions(IrredenEngineTest PRIVATE
    IR_LUA_SYSTEM_CODEGEN_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/script/lua_system_codegen_fixtures.lua"
)

# LodTierLua's CODEGEN fixture: a system reading the active LOD tier through
# the `IRRender.getActiveLodTier()` intrinsic. Pinned to CODEGEN like the
# fixture above so the case exercises the lowered C++ read, never EVAL.
irreden_lua_codegen(IrredenEngineTest
    SOURCES script/lod_tier_codegen_fixtures.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/codegen/lod_tier_codegen_fixtures.hpp
    DEFAULT_MODE CODEGEN
)

# Coexistence fixture — one .lua file declaring one CODEGEN system
# (no mode field, follows DEFAULT_MODE) and one EVAL system (explicit
# mode='eval'). Exercises the helper's DEFAULT_MODE param path AND the
# runtime mode-dispatch in IRSystem.registerSystem. The test also loads
# the fixture .lua at runtime, so the path is threaded into the test
# binary as a compile definition so the test source can pass it to
# `LuaScript::scriptFile`.
irreden_lua_codegen(IrredenEngineTest
    SOURCES script/lua_system_coexistence_fixtures.lua
    OUTPUT_HPP ${CMAKE_CURRENT_BINARY_DIR}/codegen/lua_system_coexistence_fixtures.hpp
    DEFAULT_MODE CODEGEN
)
target_compile_definitions(IrredenEngineTest PRIVATE
    IR_LUA_COEXIST_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/script/lua_system_coexistence_fixtures.lua"
)

target_include_directories(IrredenEngineTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${googletest_SOURCE_DIR}/googletest/include
    ${googletest_SOURCE_DIR}/googlemock/include
)

# editors/font_maker/font_maker_source_test.cpp drives the font maker's header source
# model on copies of the shipped font headers, then compiles the saved copies;
# editors/font_maker/font_maker_bdf_test.cpp drives its BDF source model on copies of the
# committed strikes (IR_TEST_FONT_DATA_DIR).
target_include_directories(IrredenEngineTest PRIVATE ${CMAKE_SOURCE_DIR}/creations/editors)
# update/collision_scale_scene_test.cpp builds the collider scaling scene's cells;
# update/collision_playground_test.cpp runs the playground's simulation stages.
target_include_directories(IrredenEngineTest PRIVATE ${CMAKE_SOURCE_DIR}/creations/demos)
target_compile_definitions(IrredenEngineTest PRIVATE
    IR_TEST_FONT_HEADER_DIR="${CMAKE_SOURCE_DIR}/engine/render/include/irreden/render"
    IR_TEST_CXX_COMPILER="${CMAKE_CXX_COMPILER}"
)

# A MinGW Debug image can exceed the Windows loader limit before test discovery.
# Keep symbols beside the executable so GDB can still find them.
if(MINGW AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_custom_command(TARGET IrredenEngineTest POST_BUILD
        COMMAND "${CMAKE_OBJCOPY}" --only-keep-debug
                "$<TARGET_FILE:IrredenEngineTest>" "$<TARGET_FILE:IrredenEngineTest>.debug"
        COMMAND "${CMAKE_OBJCOPY}" --strip-debug
                "--add-gnu-debuglink=$<TARGET_FILE:IrredenEngineTest>.debug"
                "$<TARGET_FILE:IrredenEngineTest>"
        VERBATIM
    )
endif()

# Ensure runtime DLL dependencies are available for test discovery/execution.
irreden_stage_runtime_dlls(IrredenEngineTest)

# Discovery runs the freshly linked binary once to list its tests. A cold
# first load of the executable and its runtime DLLs can
# take longer than the 5 s default on the native-Windows host, and a
# timeout there deletes the binary that just linked.
gtest_discover_tests(
    IrredenEngineTest
    TEST_LIST IrredenEngineTest_targets
    DISCOVERY_TIMEOUT 120
)
