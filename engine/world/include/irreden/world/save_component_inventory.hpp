#ifndef SAVE_COMPONENT_INVENTORY_H
#define SAVE_COMPONENT_INVENTORY_H

// The audited per-component save-policy decision table. Every engine
// component gets exactly one IR_SAVE_OPT_IN / IR_SAVE_OPT_OUT line below;
// AllEngineComponents lists all of them so the static_assert at the bottom
// fails the build if any listed type lacks a decision. The executed population
// check in cmake/run_save_inventory_population_check.cmake compares both lists
// against component declarations in engine headers, catching types omitted
// from this table entirely. Heavy include list — pull this header only into
// world-snapshot TUs and the SaveTrait test, never into a widely-included
// header (see save_trait.hpp).

#include <irreden/world/save_trait.hpp>

#include <irreden/audio/components/component_midi_channel.hpp>
#include <irreden/audio/components/component_midi_delay.hpp>
#include <irreden/audio/components/component_midi_device.hpp>
#include <irreden/audio/components/component_midi_lua_handlers.hpp>
#include <irreden/audio/components/component_midi_message.hpp>
#include <irreden/audio/components/component_midi_note.hpp>
#include <irreden/audio/components/component_midi_note_spacing.hpp>
#include <irreden/audio/components/component_midi_sequence.hpp>
#include <irreden/audio/components/component_midi_source_port.hpp>
#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_chunk_membership.hpp>
#include <irreden/common/components/component_controllable_unit.hpp>
#include <irreden/common/components/component_cycle.hpp>
#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_locked.hpp>
#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/components/component_name.hpp>
#include <irreden/common/components/component_persistent.hpp>
#include <irreden/common/components/component_player.hpp>
#include <irreden/common/components/component_position_2d.hpp>
#include <irreden/common/components/component_position_2d_iso.hpp>
#include <irreden/common/components/component_position_int_2d.hpp>
#include <irreden/common/components/component_position_int_3d.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/common/components/component_selected.hpp>
#include <irreden/common/components/component_sim_clock.hpp>
#include <irreden/common/components/component_size_int_2d.hpp>
#include <irreden/common/components/component_size_int_3d.hpp>
#include <irreden/common/components/component_size_triangles.hpp>
#include <irreden/common/components/component_static_settings.hpp>
#include <irreden/common/components/component_static_state.hpp>
#include <irreden/common/components/component_stopwatch.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/common/components/component_timer.hpp>
#include <irreden/common/components/component_undo_history.hpp>
#include <irreden/common/components/component_world_transform.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/demo/components/component_example.hpp>
#include <irreden/input/components/component_cursor_position.hpp>
#include <irreden/input/components/component_entity_event_handlers.hpp>
#include <irreden/input/components/component_glfw_gamepad_state.hpp>
#include <irreden/input/components/component_glfw_joystick.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/input/components/component_key_mouse_button.hpp>
#include <irreden/input/components/component_keyboard_key.hpp>
#include <irreden/input/components/component_keyboard_key_status.hpp>
#include <irreden/input/components/component_mouse_position.hpp>
#include <irreden/input/components/component_mouse_scroll.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/render/components/component_actions_window.hpp>
#include <irreden/render/components/component_active_lod_level.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/components/component_camera_position_2d_iso.hpp>
#include <irreden/render/components/component_camera_zoom_frame_state.hpp>
#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_camera.hpp>
#include <irreden/render/components/component_canvas_draw_images.hpp>
#include <irreden/render/components/component_canvas_draw_layer.hpp>
#include <irreden/render/components/component_canvas_draw_queue.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_canvas_local_rotation.hpp>
#include <irreden/render/components/component_canvas_part.hpp>
#include <irreden/render/components/component_canvas_residency.hpp>
#include <irreden/render/components/component_canvas_residency_settings.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_canvas_target.hpp>
#include <irreden/render/components/component_color_hsva.hpp>
#include <irreden/render/components/component_cull_viewport.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_detached_revoxelize_buffer.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_entity_canvas_teardown_hook.hpp>
#include <irreden/render/components/component_fog_exempt.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_fog_ghost.hpp>
#include <irreden/render/components/component_fog_reveal_settings.hpp>
#include <irreden/render/components/component_fog_revealed.hpp>
#include <irreden/render/components/component_font_library.hpp>
#include <irreden/render/components/component_frame_data_trixel_to_framebuffer.hpp>
#include <irreden/render/components/component_framebuffer_image_queue.hpp>
#include <irreden/render/components/component_geometric_shape.hpp>
#include <irreden/render/components/component_glitch_state.hpp>
#include <irreden/render/components/component_glitch_subject.hpp>
#include <irreden/render/components/component_gizmo_handle.hpp>
#include <irreden/render/components/component_gpu_particle_pool.hpp>
#include <irreden/render/components/component_gui_canvas_display.hpp>
#include <irreden/render/components/component_gui_hover_state.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_help_overlay.hpp>
#include <irreden/render/components/component_layout_leaf.hpp>
#include <irreden/render/components/component_layout_state.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_lod_tier_override.hpp>
#include <irreden/render/components/component_lod_zoom_profile.hpp>
#include <irreden/render/components/component_per_axis_surface_lighting.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_perf_hud.hpp>
#include <irreden/render/components/component_post_effects_state.hpp>
#include <irreden/render/components/component_render_cache.hpp>
#include <irreden/render/components/component_screen_space_marker.hpp>
#include <irreden/render/components/component_screen_text_queue.hpp>
#include <irreden/render/components/component_settings_menu.hpp>
#include <irreden/render/components/component_splitter.hpp>
#include <irreden/render/components/component_sprite.hpp>
#include <irreden/render/components/component_sprite_animation.hpp>
#include <irreden/render/components/component_sprite_sheet.hpp>
#include <irreden/render/components/component_stateless_particle_emitters.hpp>
#include <irreden/render/components/component_text_segment.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/render/components/component_texture_scroll.hpp>
#include <irreden/render/components/component_triangle_canvas_background.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_triangles_only_set.hpp>
#include <irreden/render/components/component_trixel_canvas_origin.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_viewport.hpp>
#include <irreden/render/components/component_viewport_camera.hpp>
#include <irreden/render/components/component_viewport_subject.hpp>
#include <irreden/render/components/component_voxel_selection.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_action.hpp>
#include <irreden/render/components/component_widget_focus_request.hpp>
#include <irreden/render/components/component_widget_hotkey.hpp>
#include <irreden/render/components/component_widget_image.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/components/component_widget_theme.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/systems/system_perf_stats_overlay.hpp>
#include <irreden/script/component_scene_apply_never.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/system/components/component_system_event.hpp>
#include <irreden/system/components/component_system_relation.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_action_animation.hpp>
#include <irreden/update/components/component_angular_velocity.hpp>
#include <irreden/update/components/component_anim_clip_color_track.hpp>
#include <irreden/update/components/component_anim_color_state.hpp>
#include <irreden/update/components/component_anim_motion_color_shift.hpp>
#include <irreden/update/components/component_animation_clip.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_direction.hpp>
#include <irreden/update/components/component_goto_easing_3d.hpp>
#include <irreden/update/components/component_gravity_3d.hpp>
#include <irreden/update/components/component_hitbox_circle.hpp>
#include <irreden/update/components/component_hitbox_rect.hpp>
#include <irreden/update/components/component_lerp_component.hpp>
#include <irreden/update/components/component_lifetime.hpp>
#include <irreden/update/components/component_magnitude.hpp>
#include <irreden/update/components/component_overlap_contact_batch.hpp>
#include <irreden/update/components/component_particle_burst.hpp>
#include <irreden/update/components/component_particle_spawner.hpp>
#include <irreden/update/components/component_periodic_idle.hpp>
#include <irreden/update/components/component_prefab_parts.hpp>
#include <irreden/update/components/component_procedural_animation.hpp>
#include <irreden/update/components/component_reactive_return_3d.hpp>
#include <irreden/update/components/component_rhythmic_launch.hpp>
#include <irreden/update/components/component_rotation_target.hpp>
#include <irreden/update/components/component_spawn_glow.hpp>
#include <irreden/update/components/component_spring_platform.hpp>
#include <irreden/update/components/component_trigger_glow.hpp>
#include <irreden/update/components/component_velocity_2d_iso.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/components/component_velocity_drag.hpp>
#include <irreden/voxel/components/component_bind_points.hpp>
#include <irreden/voxel/components/component_joint.hpp>
#include <irreden/voxel/components/component_joint_hierarchy.hpp>
#include <irreden/voxel/components/component_joint_name.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_skeleton.hpp>
#include <irreden/voxel/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_pool_teardown_hook.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_voxel_squash_stretch.hpp>
#include <irreden/wip/components/component_alarm.hpp>

#include <tuple>

// Class A — GPU-handle / ResourceId-owning (process-local; W-10 regenerates post-load)
IR_SAVE_OPT_OUT(IRComponents::C_TrixelCanvasFramebuffer)
IR_SAVE_OPT_OUT(IRComponents::C_TriangleCanvasTextures)
IR_SAVE_OPT_OUT(IRComponents::C_GuiCanvas)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasAOTexture)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasFogOfWar)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasSunShadow)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasLightVolume)
IR_SAVE_OPT_OUT(IRComponents::C_PerAxisTrixelCanvases)
IR_SAVE_OPT_OUT(IRComponents::C_GPUParticlePool)
IR_SAVE_OPT_OUT(IRComponents::C_StatelessParticleEmitters)
IR_SAVE_OPT_OUT(IRComponents::C_DetachedRevoxelizeBuffer)
IR_SAVE_OPT_OUT(IRComponents::C_SpriteSheet)
IR_SAVE_OPT_OUT(IRComponents::C_Sprite)
// Loaded font strikes and atlas pages own session-local GPU resources; setup
// reloads them from their authored paths in each process.
IR_SAVE_OPT_OUT(IRComponents::C_FontLibrary)
IR_SAVE_OPT_OUT(IRComponents::C_ScreenTextQueue)

// Class B — derived / rebuildable
IR_SAVE_OPT_OUT(IRComponents::C_VoxelPool)
// C_VoxelPoolTeardownHook: OPT-OUT — a PreDestroyHookId into THIS process's
// EntityManager hook vector. A loaded world re-arms the hook from its own
// canvas-pool attach sites, so a persisted id would name nothing.
IR_SAVE_OPT_OUT(IRComponents::C_VoxelPoolTeardownHook)
// C_EntityCanvasTeardownHook stores a process-local EntityManager hook id.
IR_SAVE_OPT_OUT(IRComponents::C_EntityCanvasTeardownHook)
IR_SAVE_OPT_OUT(IRComponents::C_SpatialIndex)
IR_SAVE_OPT_OUT(IRComponents::C_RenderCache)
IR_SAVE_OPT_OUT(IRComponents::C_ActiveLodLevel)
// A tier pin is the output of a creation's LOD policy, which re-applies it
// from its own state after a load.
IR_SAVE_OPT_OUT(IRComponents::C_LodTierOverride)
// A composite prefab root's part slots hold live entity ids and a manifest whose
// Lua tables do not serialize; a creation re-spawns the prefab after a load.
IR_SAVE_OPT_OUT(IRComponents::C_PrefabParts)
IR_SAVE_OPT_OUT(IRComponents::C_ChunkVisibleThisFrame)
IR_SAVE_OPT_OUT(IRComponents::C_FrameDataTrixelToFramebuffer)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasLocalRotation)
// Composite-canvas membership and residency policy are recreated by creation
// setup, like the entity canvases they refer to: a canvas is a GPU-backed
// entity no snapshot restores, so a persisted host id or residency record
// would describe a canvas that no longer exists.
IR_SAVE_OPT_OUT(IRComponents::C_CanvasPart)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasResidency)
IR_SAVE_OPT_OUT(IRComponents::C_CanvasResidencySettings)
IR_SAVE_OPT_OUT(IRComponents::C_LayoutState)
IR_SAVE_OPT_OUT(IRComponents::C_LayoutLeaf)
IR_SAVE_OPT_OUT(IRComponents::C_ResolvedFields)
// Fog governance and its thresholds are recreated by creation setup. The hot
// verdict and structural GHOST policy/pose are runtime-only, so a loaded BODY
// returns to HIDE along with its transient C_VoxelSetNew render visibility.
IR_SAVE_OPT_OUT(IRComponents::C_FogRevealed)
IR_SAVE_OPT_OUT(IRComponents::C_FogGhost)
IR_SAVE_OPT_OUT(IRComponents::C_FogRevealSettings)
// A secondary viewport is a GPU canvas plus the camera viewing it, stood up by
// creation setup; the canvas camera is re-derived from it every frame, and a
// subject tag names a viewport id no loaded world carries.
IR_SAVE_OPT_OUT(IRComponents::C_CanvasCamera)
IR_SAVE_OPT_OUT(IRComponents::C_ViewportCamera)
IR_SAVE_OPT_OUT(IRComponents::C_ViewportSubject)
// The continuous-zoom raster phase is re-derived from the camera and the zoom
// every frame, and any starting phase places content at the same total offset,
// so a loaded world begins a fresh history.
IR_SAVE_OPT_OUT(IRComponents::C_CameraZoomFrameState)

// Class C — transient per-frame events / device input
IR_SAVE_OPT_OUT(IRComponents::C_ContactEvent)
IR_SAVE_OPT_OUT(IRComponents::C_OverlapContactBatch)
IR_SAVE_OPT_OUT(IRComponents::C_CursorPosition)
IR_SAVE_OPT_OUT(IRComponents::C_MousePosition)
IR_SAVE_OPT_OUT(IRComponents::C_MouseScroll)
IR_SAVE_OPT_OUT(IRComponents::C_KeyboardKey)
IR_SAVE_OPT_OUT(IRComponents::C_KeyStatus)
IR_SAVE_OPT_OUT(IRComponents::C_KeyPressed)
IR_SAVE_OPT_OUT(IRComponents::C_KeyReleased)
IR_SAVE_OPT_OUT(IRComponents::C_KeyMouseButton)
IR_SAVE_OPT_OUT(IRComponents::C_GLFWGamepadState)
IR_SAVE_OPT_OUT(IRComponents::C_GLFWJoystick)
IR_SAVE_OPT_OUT(IRComponents::C_MidiMessage)
IR_SAVE_OPT_OUT(IRComponents::C_MidiMessageData)
IR_SAVE_OPT_OUT(IRComponents::C_MidiMessageStatus)
// C_MidiNoteSpacing: OPT-OUT — one frame's queued notes and the notes still
// sounding; a snapshot never holds a frame in flight. The policy's numbers
// are the creation's settings, re-applied at load.
IR_SAVE_OPT_OUT(IRComponents::C_MidiNoteSpacing)
IR_SAVE_OPT_OUT(IRComponents::C_MidiIn)
IR_SAVE_OPT_OUT(IRComponents::C_MidiOut)

// Class D — engine/ECS-internal plumbing (archetype walk excludes these entities)
IR_SAVE_OPT_OUT(IRComponents::C_SystemRelation)
IR_SAVE_OPT_OUT(IRComponents::C_IsNotPure)
IR_SAVE_OPT_OUT(IRComponents::C_MarkedForDeletion)
IR_SAVE_OPT_OUT(IRComponents::C_NoGlobalModifiers)
IR_SAVE_OPT_OUT(IRComponents::C_GlobalModifiers)
// Static residents (docs/design/static-residents.md). C_Settled records that
// derived state is current, and a load restores CPU data only, so a static
// entity loads settling and is promoted by the ordinary rule. The settings
// and the transition step's state are the session's.
IR_SAVE_OPT_OUT(IRComponents::C_Settled)
IR_SAVE_OPT_OUT(IRComponents::C_StaticSettings)
IR_SAVE_OPT_OUT(IRComponents::C_StaticState)
IR_SAVE_OPT_OUT(IRComponents::C_LambdaModifiers)
IR_SAVE_OPT_OUT(IRComponents::C_Modifiers)

// C_EntityEventHandlers and C_MidiLuaHandlers hold sol::protected_function refs into the World's
// Lua VM — the same non-serializable shape as C_LambdaModifiers above, and
// session-local by construction: a ref into a closed lua_State has no honest
// on-disk form. Never write a serializer that substitutes defaults for these;
// a load would silently drop every registered handler and report success.
IR_SAVE_OPT_OUT(IRComponents::C_EntityEventHandlers)
IR_SAVE_OPT_OUT(IRComponents::C_MidiLuaHandlers)

// C_UndoHistory owns process-local callbacks, including protected Lua
// functions. A serialized callback cannot retain an executable target.
IR_SAVE_OPT_OUT(IRComponents::C_UndoHistory)

// C_LerpEntity holds a std::function member — same non-serializable shape
// as C_LambdaModifiers above, so it opts out too.
IR_SAVE_OPT_OUT(IRComponents::C_LerpEntity)

// Class E — C_VoxelSetNew: OPT-IN, flagged provisional (custom serializer is P2/W-3+; flip to
// OPT-OUT is one line if the slice can't absorb it)
// The current format includes `anchor_` and the authored LOD band. Versions 1
// and 2 read directly through SaveMigration<C_VoxelSetNew> in
// voxel/voxel_set_serialize.hpp, defaulting fields absent from their layouts.
IR_SAVE_OPT_IN(IRComponents::C_VoxelSetNew, 3)

// Class E — fog subject-class markers: OPT-IN (authored classification; a set
// that reloads without its marker is adopted as the default BODY class)
IR_SAVE_OPT_IN(IRComponents::C_FogField, 1)
IR_SAVE_OPT_IN(IRComponents::C_FogExempt, 1)

// Class E — C_Skeleton: OPT-IN (authored rig topology; joint EntityIds round-trip under the
// snapshot's id-stable contract)
IR_SAVE_OPT_IN(IRComponents::C_Skeleton, 1)

// Class E — C_JointHierarchy: OPT-OUT (deprecated compile shim, superseded by C_Skeleton)
IR_SAVE_OPT_OUT(IRComponents::C_JointHierarchy)

// Class F — plain gameplay data
IR_SAVE_OPT_IN(IRComponents::C_LocalTransform, 1)
IR_SAVE_OPT_IN(IRComponents::C_WorldTransform, 1)
IR_SAVE_OPT_IN(IRComponents::C_Position2D, 1)
IR_SAVE_OPT_IN(IRComponents::C_Position2DIso, 1)
IR_SAVE_OPT_IN(IRComponents::C_PositionInt2D, 1)
IR_SAVE_OPT_IN(IRComponents::C_PositionInt3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_SizeInt2D, 1)
IR_SAVE_OPT_IN(IRComponents::C_SizeInt3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_SizeTriangles, 1)
IR_SAVE_OPT_IN(IRComponents::C_Direction3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_Magnitude, 1)
IR_SAVE_OPT_IN(IRComponents::C_RotationMode, 1)
// C_RotationTarget and C_GotoEasing3D store their easing as the
// IREasingFunctions enum rather than a resolved callable, so both
// are trivially copyable and take the raw-image arm — neither gets an
// explicit SaveSerialize<C>.
IR_SAVE_OPT_IN(IRComponents::C_RotationTarget, 1)
IR_SAVE_OPT_IN(IRComponents::C_AutoSpin, 1)
IR_SAVE_OPT_IN(IRComponents::C_AngularVelocity, 1)
IR_SAVE_OPT_IN(IRComponents::C_ChunkMembership, 1)
IR_SAVE_OPT_IN(IRComponents::C_Velocity3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_Velocity2DIso, 1)
IR_SAVE_OPT_IN(IRComponents::C_VelocityDrag, 1)
IR_SAVE_OPT_IN(IRComponents::C_Acceleration3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_Gravity3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_HasGravity, 1)
IR_SAVE_OPT_IN(IRComponents::C_GotoEasing3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_ReactiveReturn3D, 1)
IR_SAVE_OPT_IN(IRComponents::C_SpringPlatform, 1)
IR_SAVE_OPT_IN(IRComponents::C_WallBounce, 1)
IR_SAVE_OPT_IN(IRComponents::C_WallDeath, 1)
IR_SAVE_OPT_IN(IRComponents::C_ColliderIso3DAABB, 1)
IR_SAVE_OPT_IN(IRComponents::C_CollisionLayer, 1)
IR_SAVE_OPT_IN(IRComponents::C_CollisionResponse, 1)
// Version 1 was the raw {halfExtent_, hovered_} image. Version 2 writes only
// authored configuration; save_serializers_input.hpp owns the direct migration.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_HitBox2D, 2)
// Version 1 was the raw {size_, hovered_} image. Version 2 writes the extent
// and origin offset; version 3 adds the authored input gate.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_HitBox2DGui, 3)
IR_SAVE_OPT_IN(IRComponents::C_HitboxCircle, 1)
IR_SAVE_OPT_IN(IRComponents::C_HitboxRect, 1)
IR_SAVE_OPT_IN(IRComponents::C_ActiveHitbox, 1)
IR_SAVE_OPT_IN(IRComponents::C_Lifetime, 1)
IR_SAVE_OPT_IN(IRComponents::C_Timer, 1)
IR_SAVE_OPT_IN(IRComponents::C_Stopwatch, 1)
IR_SAVE_OPT_IN(IRComponents::C_Cycle, 1)
IR_SAVE_OPT_IN(IRComponents::C_Loop, 1)
IR_SAVE_OPT_IN(IRComponents::C_Alarm, 1)
IR_SAVE_OPT_IN(IRComponents::C_PeriodicIdle, 1)
IR_SAVE_OPT_IN(IRComponents::C_SimClock, 1)
IR_SAVE_OPT_IN(IRComponents::C_AnimationClip, 1)
IR_SAVE_OPT_IN(IRComponents::C_ActionAnimation, 1)
IR_SAVE_OPT_IN(IRComponents::C_AnimClipColorTrack, 1)
IR_SAVE_OPT_IN(IRComponents::C_AnimColorState, 1)
IR_SAVE_OPT_IN(IRComponents::C_AnimMotionColorShift, 1)
IR_SAVE_OPT_IN(IRComponents::C_ProceduralAnimation, 1)
IR_SAVE_OPT_IN(IRComponents::C_VoxelSquashStretch, 1)
IR_SAVE_OPT_IN(IRComponents::C_SpriteAnimation, 1)
IR_SAVE_OPT_IN(IRComponents::C_TextureScrollPosition, 1)
IR_SAVE_OPT_IN(IRComponents::C_TextureScrollVelocity, 1)
IR_SAVE_OPT_IN(IRComponents::C_ParticleBurst, 1)
IR_SAVE_OPT_IN(IRComponents::C_ParticleSpawner, 1)
IR_SAVE_OPT_IN(IRComponents::C_SpawnGlow, 1)
IR_SAVE_OPT_IN(IRComponents::C_TriggerGlow, 1)
IR_SAVE_OPT_IN(IRComponents::C_RhythmicLaunch, 1)
IR_SAVE_OPT_IN(IRComponents::C_ColorHSV, 1)
// C_GeometricShape is a template with no primary definition — only
// RECTANGULAR_PRISM and SPHERE specializations exist. SPHERE represents
// the family (same one-representative-instantiation approach used for
// any templated component with more than one concrete specialization).
IR_SAVE_OPT_IN(IRComponents::C_GeometricShape<IRMath::Shape3D::SPHERE>, 1)
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_ShapeDescriptor, 2)
IR_SAVE_OPT_IN(IRComponents::C_TriangleCanvasBackground, 1)
IR_SAVE_OPT_IN(IRComponents::C_TrianglesOnlySet, 1)
IR_SAVE_OPT_IN(IRComponents::C_LightSource, 1)
IR_SAVE_OPT_IN(IRComponents::C_LightBlocker, 1)
// Version 3 adds the authored spatial-view policy as a second boolean byte.
// Versions 1 (empty marker) and 2 (zoom policy) migrate with spatial view off.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_Camera, 3)
IR_SAVE_OPT_IN(IRComponents::C_CameraPosition2DIso, 1)
IR_SAVE_OPT_IN(IRComponents::C_Viewport, 1)
IR_SAVE_OPT_IN(IRComponents::C_ZoomLevel, 1)
// The authored zoom -> tier mapping; the tier history it drives is derived.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_LodZoomProfile, 1)
IR_SAVE_OPT_IN(IRComponents::C_TrixelCanvasOrigin, 1)
IR_SAVE_OPT_IN(IRComponents::C_TrixelCanvasRenderBehavior, 1)
// Versions 1 and 2 were raw struct images. The render serializer owns their
// direct migrations and the authored-only current layout.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_EntityCanvas, 3)
IR_SAVE_OPT_IN(IRComponents::C_CanvasTarget, 1)
IR_SAVE_OPT_IN(IRComponents::C_DetachedCanvas, 1)
IR_SAVE_OPT_IN(IRComponents::C_Voxel, 1)
IR_SAVE_OPT_IN(IRComponents::C_Joint, 1)
IR_SAVE_OPT_IN(IRComponents::C_JointName, 1)
IR_SAVE_OPT_IN(IRComponents::C_BindPoints, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiSequence, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiNote, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiChannel, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiDevice, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiDelay, 1)
IR_SAVE_OPT_IN(IRComponents::C_MidiSourcePort, 1)
IR_SAVE_OPT_IN(IRComponents::C_TextSegment, 1)
// Version 1 was the raw struct image; version 2 lacked the voxel style and
// version 3 lacked native-font fields. The render serializer owns the migrations.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_TextStyle, 4)
IR_SAVE_OPT_IN(IRComponents::C_GuiPosition, 1)
IR_SAVE_OPT_IN(IRComponents::C_GuiElement, 1)
IR_SAVE_OPT_IN(IRComponents::C_GuiHoverState, 1)
// Runtime pointer/gesture visualization, recreated by its controller.
IR_SAVE_OPT_OUT(IRComponents::C_ScreenSpaceMarker)
// Version 1 was the raw struct image, before the layout-audit cover flag.
// Version 3 adds authored visibility.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_Widget, 3)
// Version 2 of each text-bearing widget appends the glyph-set size; a version 1
// row reads back through its SaveMigration as LARGE.
IR_SAVE_OPT_IN(IRComponents::C_WidgetButton, 2)
IR_SAVE_OPT_IN(IRComponents::C_WidgetCheckbox, 2)
IR_SAVE_OPT_IN(IRComponents::C_WidgetColorSwatch, 1)
// Version 3 appends the authored visible-row cap; versions 1 and 2 read back
// through the render serializer's migrations with the cap at 0 (the default).
IR_SAVE_OPT_IN(IRComponents::C_WidgetDropdown, 3)
IR_SAVE_OPT_IN(IRComponents::C_WidgetImage, 1)
IR_SAVE_OPT_IN(IRComponents::C_WidgetLabel, 2)
IR_SAVE_OPT_IN(IRComponents::C_WidgetList, 2)
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_WidgetNumberField, 2)
IR_SAVE_OPT_IN(IRComponents::C_WidgetPanel, 1)
IR_SAVE_OPT_IN(IRComponents::C_WidgetRadio, 1)
IR_SAVE_OPT_IN(IRComponents::C_WidgetScroll, 1)
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_WidgetSlider, 3)
IR_SAVE_OPT_IN(IRComponents::C_WidgetTextInput, 1)
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_WidgetState, 2)
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_WidgetHotkey, 1)
IR_SAVE_OPT_OUT(IRComponents::C_WidgetHotkeyRegistry)
IR_SAVE_OPT_OUT(IRComponents::C_WidgetInputFrame)

// C_WidgetTheme: OPT-OUT — pure defaults every run; no creation mutates it
// at runtime today, so a world snapshot would add nothing. Revisit if a
// theme editor makes this user-authored state.
IR_SAVE_OPT_OUT(IRComponents::C_WidgetTheme)
// C_WidgetFocusRequest: OPT-OUT — transient input state WIDGET_INPUT
// consumes at its next beginTick, never authored world state.
IR_SAVE_OPT_OUT(IRComponents::C_WidgetFocusRequest)
// C_HelpOverlayState: OPT-OUT — a transient debug-overlay toggle, not
// authored state. Restoring a snapshot with the overlay open would paste a
// developer's momentary view onto someone else's session.
IR_SAVE_OPT_OUT(IRComponents::C_HelpOverlayState)
// C_SettingsMenuState: OPT-OUT — same reasoning as the help overlay above. A
// menu left open is a momentary view, not authored state.
IR_SAVE_OPT_OUT(IRComponents::C_SettingsMenuState)
// C_ActionsWindowState: OPT-OUT — same reasoning as the settings menu above.
IR_SAVE_OPT_OUT(IRComponents::C_ActionsWindowState)
// C_WidgetAction: OPT-OUT — an action id means nothing without the creation
// that registers the action, and that creation rebinds its controls whenever it
// builds them.
IR_SAVE_OPT_OUT(IRComponents::C_WidgetAction)
// C_PerfHudState: OPT-OUT — same reasoning as C_HelpOverlayState: the HUD's
// visibility and corner are a momentary view, not authored state.
IR_SAVE_OPT_OUT(IRComponents::C_PerfHudState)
// C_CullViewport: OPT-OUT — the cull freeze, the culling minimap toggle and
// the pinned viewport are debug view state the renderer re-derives every
// frame, not authored world state.
IR_SAVE_OPT_OUT(IRComponents::C_CullViewport)
// C_PerAxisSurfaceLighting: OPT-OUT — a presentation switch the environment
// flag or the creation sets every run, not world state; a snapshot taken with
// it on must not turn it on in a session that left it off.
IR_SAVE_OPT_OUT(IRComponents::C_PerAxisSurfaceLighting)
// C_GlitchState: OPT-OUT — a presentation effect the creation's Lua drives
// every run; a snapshot taken mid-glitch must not glitch a session that never
// turned it on.
IR_SAVE_OPT_OUT(IRComponents::C_GlitchState)
// C_PostEffectsState: OPT-OUT — same reasoning as C_GlitchState: bloom, blur
// and grade settings are a presentation effect the creation drives every run.
IR_SAVE_OPT_OUT(IRComponents::C_PostEffectsState)
// C_CanvasDrawQueue: OPT-OUT — one frame's queued canvas draws, re-issued by
// the creation every frame; a snapshot never holds a frame in flight.
IR_SAVE_OPT_OUT(IRComponents::C_CanvasDrawQueue)
// C_CanvasDrawImages: OPT-OUT — GPU textures decoded from image files; the
// creation reloads them and holds the new handles.
IR_SAVE_OPT_OUT(IRComponents::C_CanvasDrawImages)
// C_CanvasDrawLayer: OPT-OUT — tags a GPU-backed layer canvas the creation
// makes at setup, like the canvas textures it rides on.
IR_SAVE_OPT_OUT(IRComponents::C_CanvasDrawLayer)
// C_FramebufferImageQueue: OPT-OUT — one frame's queued framebuffer image
// draws, re-issued by the creation every frame, like C_CanvasDrawQueue.
IR_SAVE_OPT_OUT(IRComponents::C_FramebufferImageQueue)
// C_GlitchSubject: OPT-OUT — same reasoning: a per-entity presentation mark
// the creation re-establishes every run.
IR_SAVE_OPT_OUT(IRComponents::C_GlitchSubject)
// C_GuiCanvasDisplay: OPT-OUT — applied from the creation's world config
// (`gui_pixelated`) on every run; a snapshot would only shadow that setting.
IR_SAVE_OPT_OUT(IRComponents::C_GuiCanvasDisplay)
// C_SettingsRegistry: OPT-OUT — the entries hold `std::function`s closing over
// creation-owned state, which no snapshot can carry across a process. The
// registry is rebuilt by the creation's init every run; the *values* the
// setters write are owned (and saved, or not) by whatever they mutate.
IR_SAVE_OPT_OUT(IRComponents::C_SettingsRegistry)
IR_SAVE_OPT_IN(IRComponents::C_Splitter, 1)
IR_SAVE_OPT_IN(IRComponents::C_VoxelSelection, 1)
IR_SAVE_OPT_IN(IRComponents::C_VoxelSelectionHighlight, 1)
// Version 2 appends viewClearance_; version 1 reads back through
// SaveMigration<C_GizmoHandle> with a clearance of 0.
IR_SAVE_OPT_IN(IRComponents::C_GizmoHandle, 2)
IR_SAVE_OPT_IN(IRComponents::C_Player, 1)
IR_SAVE_OPT_IN(IRComponents::C_ControllableUnit, 1)
IR_SAVE_OPT_IN(IRComponents::C_Selected, 1)
IR_SAVE_OPT_IN(IRComponents::C_Persistent, 1)
IR_SAVE_OPT_IN(IRComponents::C_Locked, 1)
// The owner's declaration only: the settle stamp is the session's round
// number and is not written.
IR_SAVE_OPT_IN_HAND_WRITTEN(IRComponents::C_Static, 1)
IR_SAVE_OPT_IN(IRComponents::C_Name, 1)
IR_SAVE_OPT_IN(IRComponents::C_Example, 1)
IR_SAVE_OPT_IN(IRComponents::C_HelpText, 1)
IR_SAVE_OPT_IN(IRComponents::C_SpatialQueryable, 1)

// C_EntityHoverDetectTag and C_PerfStatsOverlayTag are defined inline in
// their owning system files (system_entity_hover_detect.hpp /
// system_perf_stats_overlay.hpp) inside namespace IRSystem, not
// IRComponents, despite the C_ naming convention.
IR_SAVE_OPT_IN(IRSystem::C_EntityHoverDetectTag, 1)
IR_SAVE_OPT_IN(IRSystem::C_PerfStatsOverlayTag, 1)

// Class D (cont.) — C_SystemEvent<TICK> represents the C_SystemEvent<…>
// family (BEGIN_TICK/TICK/END_TICK/RELATION_TICK); the archetype walk
// excludes system-registration entities entirely (Class D), so the other
// three specializations are never queried by the walker and do not need
// their own tuple entries.
IR_SAVE_OPT_OUT(IRComponents::C_SceneApplyNever)
IR_SAVE_OPT_OUT(IRComponents::C_SystemEvent<IRSystem::TICK>)

namespace IRWorld {

using AllEngineComponents = std::tuple<
    IRComponents::C_TrixelCanvasFramebuffer,
    IRComponents::C_TriangleCanvasTextures,
    IRComponents::C_GuiCanvas,
    IRComponents::C_CanvasAOTexture,
    IRComponents::C_CanvasFogOfWar,
    IRComponents::C_CanvasSunShadow,
    IRComponents::C_CanvasLightVolume,
    IRComponents::C_PerAxisTrixelCanvases,
    IRComponents::C_GPUParticlePool,
    IRComponents::C_StatelessParticleEmitters,
    IRComponents::C_DetachedRevoxelizeBuffer,
    IRComponents::C_SpriteSheet,
    IRComponents::C_Sprite,
    IRComponents::C_FontLibrary,
    IRComponents::C_ScreenTextQueue,
    IRComponents::C_VoxelPool,
    IRComponents::C_VoxelPoolTeardownHook,
    IRComponents::C_EntityCanvasTeardownHook,
    IRComponents::C_SpatialIndex,
    IRComponents::C_RenderCache,
    IRComponents::C_ActiveLodLevel,
    IRComponents::C_LodTierOverride,
    IRComponents::C_PrefabParts,
    IRComponents::C_ChunkVisibleThisFrame,
    IRComponents::C_FrameDataTrixelToFramebuffer,
    IRComponents::C_CanvasLocalRotation,
    IRComponents::C_CanvasPart,
    IRComponents::C_CanvasResidency,
    IRComponents::C_CanvasResidencySettings,
    IRComponents::C_LayoutState,
    IRComponents::C_LayoutLeaf,
    IRComponents::C_ResolvedFields,
    IRComponents::C_FogRevealed,
    IRComponents::C_FogGhost,
    IRComponents::C_FogRevealSettings,
    IRComponents::C_CanvasCamera,
    IRComponents::C_ViewportCamera,
    IRComponents::C_ViewportSubject,
    IRComponents::C_CameraZoomFrameState,
    IRComponents::C_ContactEvent,
    IRComponents::C_OverlapContactBatch,
    IRComponents::C_CursorPosition,
    IRComponents::C_MousePosition,
    IRComponents::C_MouseScroll,
    IRComponents::C_KeyboardKey,
    IRComponents::C_KeyStatus,
    IRComponents::C_KeyPressed,
    IRComponents::C_KeyReleased,
    IRComponents::C_KeyMouseButton,
    IRComponents::C_GLFWGamepadState,
    IRComponents::C_GLFWJoystick,
    IRComponents::C_MidiMessage,
    IRComponents::C_MidiMessageData,
    IRComponents::C_MidiMessageStatus,
    IRComponents::C_MidiNoteSpacing,
    IRComponents::C_MidiIn,
    IRComponents::C_MidiOut,
    IRComponents::C_SystemRelation,
    IRComponents::C_IsNotPure,
    IRComponents::C_MarkedForDeletion,
    IRComponents::C_NoGlobalModifiers,
    IRComponents::C_GlobalModifiers,
    IRComponents::C_LambdaModifiers,
    IRComponents::C_Modifiers,
    IRComponents::C_EntityEventHandlers,
    IRComponents::C_MidiLuaHandlers,
    IRComponents::C_UndoHistory,
    IRComponents::C_VoxelSetNew,
    IRComponents::C_FogField,
    IRComponents::C_FogExempt,
    IRComponents::C_Skeleton,
    IRComponents::C_JointHierarchy,
    IRComponents::C_LocalTransform,
    IRComponents::C_WorldTransform,
    IRComponents::C_Position2D,
    IRComponents::C_Position2DIso,
    IRComponents::C_PositionInt2D,
    IRComponents::C_PositionInt3D,
    IRComponents::C_SizeInt2D,
    IRComponents::C_SizeInt3D,
    IRComponents::C_SizeTriangles,
    IRComponents::C_Direction3D,
    IRComponents::C_Magnitude,
    IRComponents::C_RotationMode,
    IRComponents::C_RotationTarget,
    IRComponents::C_AutoSpin,
    IRComponents::C_AngularVelocity,
    IRComponents::C_ChunkMembership,
    IRComponents::C_Velocity3D,
    IRComponents::C_Velocity2DIso,
    IRComponents::C_VelocityDrag,
    IRComponents::C_Acceleration3D,
    IRComponents::C_Gravity3D,
    IRComponents::C_HasGravity,
    IRComponents::C_GotoEasing3D,
    IRComponents::C_ReactiveReturn3D,
    IRComponents::C_SpringPlatform,
    IRComponents::C_WallBounce,
    IRComponents::C_WallDeath,
    IRComponents::C_ColliderIso3DAABB,
    IRComponents::C_CollisionLayer,
    IRComponents::C_CollisionResponse,
    IRComponents::C_HitBox2D,
    IRComponents::C_HitBox2DGui,
    IRComponents::C_HitboxCircle,
    IRComponents::C_HitboxRect,
    IRComponents::C_ActiveHitbox,
    IRComponents::C_Lifetime,
    IRComponents::C_Timer,
    IRComponents::C_Stopwatch,
    IRComponents::C_Cycle,
    IRComponents::C_Loop,
    IRComponents::C_Alarm,
    IRComponents::C_PeriodicIdle,
    IRComponents::C_SimClock,
    IRComponents::C_AnimationClip,
    IRComponents::C_ActionAnimation,
    IRComponents::C_AnimClipColorTrack,
    IRComponents::C_AnimColorState,
    IRComponents::C_AnimMotionColorShift,
    IRComponents::C_ProceduralAnimation,
    IRComponents::C_LerpEntity,
    IRComponents::C_VoxelSquashStretch,
    IRComponents::C_SpriteAnimation,
    IRComponents::C_TextureScrollPosition,
    IRComponents::C_TextureScrollVelocity,
    IRComponents::C_ParticleBurst,
    IRComponents::C_ParticleSpawner,
    IRComponents::C_SpawnGlow,
    IRComponents::C_TriggerGlow,
    IRComponents::C_RhythmicLaunch,
    IRComponents::C_ColorHSV,
    IRComponents::C_GeometricShape<IRMath::Shape3D::SPHERE>,
    IRComponents::C_ShapeDescriptor,
    IRComponents::C_TriangleCanvasBackground,
    IRComponents::C_TrianglesOnlySet,
    IRComponents::C_LightSource,
    IRComponents::C_LightBlocker,
    IRComponents::C_Camera,
    IRComponents::C_CameraPosition2DIso,
    IRComponents::C_Viewport,
    IRComponents::C_ZoomLevel,
    IRComponents::C_LodZoomProfile,
    IRComponents::C_TrixelCanvasOrigin,
    IRComponents::C_TrixelCanvasRenderBehavior,
    IRComponents::C_EntityCanvas,
    IRComponents::C_CanvasTarget,
    IRComponents::C_DetachedCanvas,
    IRComponents::C_Voxel,
    IRComponents::C_Joint,
    IRComponents::C_JointName,
    IRComponents::C_BindPoints,
    IRComponents::C_MidiSequence,
    IRComponents::C_MidiNote,
    IRComponents::C_MidiChannel,
    IRComponents::C_MidiDevice,
    IRComponents::C_MidiDelay,
    IRComponents::C_MidiSourcePort,
    IRComponents::C_TextSegment,
    IRComponents::C_TextStyle,
    IRComponents::C_GuiPosition,
    IRComponents::C_GuiElement,
    IRComponents::C_GuiHoverState,
    IRComponents::C_ScreenSpaceMarker,
    IRComponents::C_Widget,
    IRComponents::C_WidgetButton,
    IRComponents::C_WidgetCheckbox,
    IRComponents::C_WidgetColorSwatch,
    IRComponents::C_WidgetDropdown,
    IRComponents::C_WidgetImage,
    IRComponents::C_WidgetLabel,
    IRComponents::C_WidgetList,
    IRComponents::C_WidgetNumberField,
    IRComponents::C_WidgetPanel,
    IRComponents::C_WidgetRadio,
    IRComponents::C_WidgetScroll,
    IRComponents::C_WidgetSlider,
    IRComponents::C_WidgetTextInput,
    IRComponents::C_WidgetState,
    IRComponents::C_WidgetHotkey,
    IRComponents::C_WidgetHotkeyRegistry,
    IRComponents::C_WidgetInputFrame,
    IRComponents::C_WidgetTheme,
    IRComponents::C_WidgetFocusRequest,
    IRComponents::C_HelpOverlayState,
    IRComponents::C_SettingsMenuState,
    IRComponents::C_ActionsWindowState,
    IRComponents::C_WidgetAction,
    IRComponents::C_PerfHudState,
    IRComponents::C_CullViewport,
    IRComponents::C_PerAxisSurfaceLighting,
    IRComponents::C_GlitchState,
    IRComponents::C_PostEffectsState,
    IRComponents::C_CanvasDrawQueue,
    IRComponents::C_CanvasDrawImages,
    IRComponents::C_CanvasDrawLayer,
    IRComponents::C_FramebufferImageQueue,
    IRComponents::C_GlitchSubject,
    IRComponents::C_GuiCanvasDisplay,
    IRComponents::C_SettingsRegistry,
    IRComponents::C_Splitter,
    IRComponents::C_VoxelSelection,
    IRComponents::C_VoxelSelectionHighlight,
    IRComponents::C_GizmoHandle,
    IRComponents::C_Player,
    IRComponents::C_ControllableUnit,
    IRComponents::C_Selected,
    IRComponents::C_Persistent,
    IRComponents::C_Locked,
    IRComponents::C_Static,
    IRComponents::C_Settled,
    IRComponents::C_StaticSettings,
    IRComponents::C_StaticState,
    IRComponents::C_Name,
    IRComponents::C_Example,
    IRComponents::C_HelpText,
    IRComponents::C_SpatialQueryable,
    IRSystem::C_EntityHoverDetectTag,
    IRSystem::C_PerfStatsOverlayTag,
    IRComponents::C_SceneApplyNever,
    IRComponents::C_SystemEvent<IRSystem::TICK>>;

static_assert(
    detail::allExplicit<AllEngineComponents>(),
    "Every engine component must have an explicit IR_SAVE_OPT_IN/OPT_OUT decision."
);

} // namespace IRWorld

#endif /* SAVE_COMPONENT_INVENTORY_H */
