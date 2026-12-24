#ifndef EDITOR_PANEL_DEPENDENCIES_H
#define EDITOR_PANEL_DEPENDENCIES_H

#include "../editor_state.hpp"
#include "../editor_core.hpp"
#include "../editor_operations.hpp"
#include "../commands/commands.hpp"
#include "panels.hpp"
#include "../session_checks/session_checks.hpp"
#include "../editor_typography.hpp"
#include "../editor_widget_geometry.hpp"
#include <irreden/ir_platform.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/math/sdf.hpp>

// Components
#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_auto_spin_lua.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/common/array_transforms.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_joint.hpp>
#include <irreden/voxel/components/component_joint_name.hpp>
#include <irreden/voxel/components/component_skeleton.hpp>
#include <irreden/voxel/rig_bridge.hpp>
#include <irreden/voxel/sdf_fill.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/common/rotation_mode.hpp>
#include <irreden/common/undo.hpp>

// Gizmo primitives
#include <irreden/render/gizmo.hpp>

// Picking + ray-hit struct
#include <irreden/render/picking.hpp>

// Widget framework
#include <irreden/render/actions_window.hpp>
#include <irreden/render/widgets.hpp>

// Systems
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>
#include <irreden/voxel/systems/system_rebuild_detached_voxels.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/render/systems/system_lod_update.hpp>
#include <irreden/render/systems/system_gate_voxel_sets_by_lod.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/render/systems/system_gizmo_screen_space_size.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_build_light_occlusion_grid.hpp>
#include <irreden/render/systems/system_compute_voxel_ao.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/systems/system_entity_canvas_to_framebuffer.hpp>
#include <irreden/render/systems/system_propagate_canvas_rotation.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_gizmo_hover.hpp>
#include <irreden/render/systems/system_gizmo_drag.hpp>
#include <irreden/render/systems/system_update_joint_matrices.hpp>
#include <irreden/render/systems/system_update_voxel_positions_gpu.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_lua_dispatch.hpp>
#include <irreden/render/systems/system_widget_render_hints.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_image.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_color_swatch.hpp>
#include <irreden/render/systems/system_widget_apply_slider.hpp>
#include <irreden/render/systems/system_widget_apply_list.hpp>
#include <irreden/render/systems/system_widget_apply_dropdown.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_apply_text_input.hpp>
#include <irreden/render/systems/system_widget_apply_number_field.hpp>
#include <irreden/render/systems/system_widget_render_slider.hpp>
#include <irreden/render/systems/system_widget_render_list.hpp>
#include <irreden/render/systems/system_widget_render_dropdown.hpp>
#include <irreden/render/systems/system_widget_render_text_input.hpp>
#include <irreden/render/systems/system_widget_render_number_field.hpp>
#include <irreden/render/systems/system_widget_render_checkbox.hpp>
#include <irreden/render/systems/system_widget_render_button.hpp>

// Camera prefab namespace (Z-yaw API)
#include <irreden/render/camera.hpp>

// Registry-driven command help overlay
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>

// Frame-based animation state
#include "../animation.hpp"

// The ANIM panel's slider geometry, shared with the session builder so a
// scripted drag aims at the live layout.
#include "../anim_panel.hpp"
#include "../array_panel.hpp"
#include "../array_preview.hpp"
#include "../parts_panel.hpp"
#include "../panel_layout.hpp"
#include "../lod_panel.hpp"
#include "../lod_preview.hpp"
#include "../lod_comparison_panel.hpp"
#include "../loft_panel.hpp"
#include "../part_size_panel.hpp"

#include "../editor_layer_manager.hpp"

// Paint palette colours + the GUI-canvas geometry of the swatch grid, shared
// with the session builder so a scripted swatch click aims at the live layout.
#include "../palette.hpp"
#include "../palette_panel.hpp"
#include "../shapes_panel.hpp"
#include "../shape_placement.hpp"
#include "../editor_docks.hpp"

// Creation-module host (--module) and the RECIPES / module-panel geometry.
#include "../bake_panel.hpp"
#include "../editor_lua_host.hpp"
#include "../recipes_panel.hpp"

// COMPONENTS panel geometry; the records it edits live on the entity scene.
#include "../components_panel.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <list>
#include <memory>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// Symmetry modes
#include "../symmetry.hpp"

// Geometry of the fill tool's drag preview.
#include "../fill_ghost.hpp"
#include "../navigation_preferences.hpp"
#include "../construction_grid.hpp"
#include <irreden/render/systems/system_debug_overlay.hpp>
#include "../hierarchy_panel.hpp"
#include "../part_edit_history.hpp"
#include "../local_part_edit.hpp"
#include "../motion_preview.hpp"
#include "../motion_preview_panel.hpp"
#include "../workarea_framing.hpp"
#include "../sculpt_panel.hpp"
#include "../primitive_shapes.hpp"

// Authoring sessions — recipes of editor gestures compiled into
// scripted input and replayed against the live UI by the GUI-test harness.
#include "../editor_picking.hpp"
#include "../entity_scene.hpp"
#include "../sessions.hpp"
#include "../editor_actions.hpp"
#include "../editor_actions_guard.hpp"

// Scene save/load
#include "../scene_io.hpp"
#include "../document_panel.hpp"
#include "../editor_shortcut_hints.hpp"
#include "../editor_help_guard.hpp"
// Rig save/load (joint entities ↔ .rig asset)
#include "../rig_scene_io.hpp"

// Loft-tool mask rendering (trixel_rect fillRect, trixel_text renderText,
// mask_grid_painter drawMaskGridOntoCanvas + hitTestGridCell,
// layout mouse-in-GUI-trixels helper).
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/mask_grid_painter.hpp>
#include <irreden/render/layout.hpp>

using namespace IRComponents;
using namespace IRMath;

#endif // EDITOR_PANEL_DEPENDENCIES_H
