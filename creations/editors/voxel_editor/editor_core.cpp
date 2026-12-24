#include "editor_state.hpp"
#include "editor_core.hpp"
#include "editor_operations.hpp"
#include "commands/commands.hpp"
#include "panels/panels.hpp"
#include "session_checks/session_checks.hpp"
#include "editor_typography.hpp"
#include "editor_widget_geometry.hpp"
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
#include "animation.hpp"

// The ANIM panel's slider geometry, shared with the session builder so a
// scripted drag aims at the live layout.
#include "anim_panel.hpp"
#include "array_panel.hpp"
#include "array_preview.hpp"
#include "parts_panel.hpp"
#include "panel_layout.hpp"
#include "lod_panel.hpp"
#include "lod_preview.hpp"
#include "lod_comparison_panel.hpp"
#include "loft_panel.hpp"
#include "part_size_panel.hpp"

#include "editor_layer_manager.hpp"

// Paint palette colours + the GUI-canvas geometry of the swatch grid, shared
// with the session builder so a scripted swatch click aims at the live layout.
#include "palette.hpp"
#include "palette_panel.hpp"
#include "shapes_panel.hpp"
#include "shape_placement.hpp"
#include "editor_docks.hpp"

// Creation-module host (--module) and the RECIPES / module-panel geometry.
#include "bake_panel.hpp"
#include "editor_lua_host.hpp"
#include "recipes_panel.hpp"

// COMPONENTS panel geometry; the records it edits live on the entity scene.
#include "components_panel.hpp"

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
#include "symmetry.hpp"

// Geometry of the fill tool's drag preview.
#include "fill_ghost.hpp"
#include "navigation_preferences.hpp"
#include "construction_grid.hpp"
#include <irreden/render/systems/system_debug_overlay.hpp>
#include "hierarchy_panel.hpp"
#include "part_edit_history.hpp"
#include "local_part_edit.hpp"
#include "motion_preview.hpp"
#include "motion_preview_panel.hpp"
#include "workarea_framing.hpp"
#include "sculpt_panel.hpp"
#include "primitive_shapes.hpp"

// Authoring sessions — recipes of editor gestures compiled into
// scripted input and replayed against the live UI by the GUI-test harness.
#include "editor_picking.hpp"
#include "entity_scene.hpp"
#include "sessions.hpp"
#include "editor_actions.hpp"
#include "editor_actions_guard.hpp"

// Scene save/load
#include "scene_io.hpp"
#include "document_panel.hpp"
#include "editor_shortcut_hints.hpp"
#include "editor_help_guard.hpp"
// Rig save/load (joint entities ↔ .rig asset)
#include "rig_scene_io.hpp"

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

namespace IRVoxelEditor {

void markDocumentEdited() {
    g_editor.arrayPreviewRefresh_ = true;
    if (g_editor.documentsEnabled_)
        g_editor.document_.markEdited();
}

bool documentInteractionBlocked() {
    return g_editor.documentsEnabled_ &&
           (g_editor.document_.pendingAction() != DocumentAction::NONE ||
            g_editor.overwriteTarget_);
}

bool authoringInteractionBlocked() {
    return IRPrefab::ActionsWindow::isOpen() || g_editor.helpGuard_.blocked() ||
           documentInteractionBlocked() || g_editor.motionPreview_.active() ||
           g_editor.lodPreview_.active();
}

bool canStartEditorCameraGesture() {
    return !authoringInteractionBlocked() &&
           !g_editor.docks_.contains(IRPrefab::Layout::mousePositionInGuiTrixels()) &&
           IRPrefab::Widget::hoveredWidget() == IREntity::kNullEntity;
}

void stopMotionPreview();

bool pushDocumentUndo(IRPrefab::Undo::Record record) {
    const bool pushed = IRPrefab::Undo::push(std::move(record));
    if (pushed)
        markDocumentEdited();
    return pushed;
}

void replayDocumentUndo(bool redo) {
    if (redo ? IRPrefab::Undo::redo() : IRPrefab::Undo::undo())
        markDocumentEdited();
}

void disableJointAuthoringForLocalEdit();
void refreshLocalPartEdit();

// Transform mode. Gizmo handles take clicks only while it is ON. Outside it
// GIZMO_HOVER and GIZMO_DRAG are gated off, the handles draw dimmed, and a click
// on a handle's pixels edits the scene beneath it. The gate covers every handle:
// a part's move and rotate gizmo and the starter rig's joint gizmos, so J-mode
// joint placement and FK posing need it too. Toggled with G; starts OFF.
void setTransformMode(bool on) {
    if (on)
        closeLocalPartEdit();
    using IRSystem::System;
    g_editor.transformMode_ = on;
    IRSystem::getSystemParams<System<IRSystem::GIZMO_HOVER>>(g_editor.gizmoHoverSystem_)->enabled_ =
        on;
    IRSystem::getSystemParams<System<IRSystem::GIZMO_DRAG>>(g_editor.gizmoDragSystem_)->enabled_ =
        on;
    refreshRecipeHandles(g_editor);
}

// LOD panel widgets (lod_panel.hpp). The band sliders edit the selected part;
// the tier slider and FOLLOW ZOOM drive EntityScene::setTierOverride and never
// the camera zoom.

IRRender::LodLevel lodLevelFromSlider(IREntity::EntityId slider) {
    const float value =
        IRMath::clamp(IRPrefab::Widget::sliderValue(slider), kLodTierSliderMin, kLodTierSliderMax);
    return static_cast<IRRender::LodLevel>(IRMath::roundHalfUp(value));
}

void syncLodBandSliders() {
    if (g_editor.lodFineSlider_ == IREntity::kNullEntity) {
        return;
    }
    const int selected = g_editor.entityScene_.selectedIndex();
    const bool hasPart = selected >= 0;
    IRPrefab::Widget::setDisabled(g_editor.lodFineSlider_, !hasPart);
    IRPrefab::Widget::setDisabled(g_editor.lodCoarseSlider_, !hasPart);
    if (!hasPart) {
        return;
    }
    const EditorPart &part = g_editor.entityScene_.parts()[static_cast<std::size_t>(selected)];
    IRPrefab::Widget::setSliderValue(g_editor.lodFineSlider_, static_cast<float>(part.lodMax_));
    IRPrefab::Widget::setSliderValue(g_editor.lodCoarseSlider_, static_cast<float>(part.lodMin_));
}

// nullopt follows the camera-zoom tier. The panel mirrors the state so a
// hotkey and the widgets never disagree.
void setLodTierPin(std::optional<IRRender::LodLevel> tier) {
    g_editor.entityScene_.setTierOverride(tier);
    if (g_editor.lodFollowCheckbox_ == IREntity::kNullEntity) {
        return;
    }
    IRPrefab::Widget::setCheckboxState(g_editor.lodFollowCheckbox_, !tier.has_value());
    if (tier) {
        IRPrefab::Widget::setSliderValue(g_editor.lodTierSlider_, static_cast<float>(*tier));
    }
}

// Steps the pinned tier by @p delta (negative = finer). From follow-zoom the
// step starts at the live zoom tier.
void stepLodTierPin(int delta) {
    const IRRender::LodLevel from =
        g_editor.entityScene_.tierOverride().value_or(IRRender::getActiveLodLevel());
    const int stepped = IRMath::clamp(
        static_cast<int>(from) + delta,
        static_cast<int>(kLodTierSliderMin),
        static_cast<int>(kLodTierSliderMax)
    );
    setLodTierPin(static_cast<IRRender::LodLevel>(stepped));
}

// Whether @p part may enter DETACHED_REVOXELIZE: the resample rotates about
// the set's local origin, so the set's box has to be centred on it.
bool partCanRevoxelize(const EditorPart &part) {
    return part.kind_ == EditorPartKind::VOXEL_SET &&
           voxelSetIsCentered(IREntity::getComponent<C_VoxelSetNew>(part.entity_));
}

// The mode M takes @p part to. A part that cannot re-voxelize cycles GRID,
// DETACHED, GRID.
IRComponents::RotationMode nextRotationMode(const EditorPart &part) {
    switch (part.mode_) {
    case IRComponents::RotationMode::GRID:
        return IRComponents::RotationMode::DETACHED;
    case IRComponents::RotationMode::DETACHED:
        return partCanRevoxelize(part) ? IRComponents::RotationMode::DETACHED_REVOXELIZE
                                       : IRComponents::RotationMode::GRID;
    case IRComponents::RotationMode::DETACHED_REVOXELIZE:
        return IRComponents::RotationMode::GRID;
    }
    return IRComponents::RotationMode::GRID;
}

void syncPartModeDropdown() {
    if (g_editor.partModeDropdown_ == IREntity::kNullEntity) {
        return;
    }
    const EditorPart *part = g_editor.entityScene_.selectedPart();
    IRPrefab::Widget::setDropdownSelectedIndex(
        g_editor.partModeDropdown_,
        part != nullptr ? partModeRow(part->mode_) : 0
    );
}

void stageRotationMode(
    IREntity::EntityId entity, IRComponents::RotationMode mode, bool persistPart = false
) {
    IREntity::getEntityManager().stageStructuralChange([entity, mode, persistPart]() {
        if (IREntity::entityExists(entity)) {
            IRPrefab::RotationMode::setMode(entity, mode);
            if (persistPart) {
                IRMath::ivec2 canvasSize{0};
                if (auto canvas = IREntity::getComponentOptional<C_EntityCanvas>(entity)) {
                    canvasSize = canvas.value()->canvasSize_;
                }
                g_editor.entityScene_.setPartRenderState(entity, mode, canvasSize);
            }
        }
    });
}

void createModePreviewTwin() {
    const EditorPart *part = g_editor.entityScene_.selectedPart();
    if (part == nullptr || part->kind_ != EditorPartKind::VOXEL_SET) {
        return;
    }
    const auto &source = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const IRAsset::DenseVoxelSet dense = IRPrefab::DenseVoxel::fromComponent(source);
    C_LocalTransform transform = IREntity::getComponent<C_LocalTransform>(part->entity_);
    transform.translation_.x += static_cast<float>(source.size_.x * 2);
    const IREntity::EntityId preview = IREntity::createEntity(
        transform,
        IRPrefab::DenseVoxel::toComponent(dense, source.anchor_),
        C_RotationMode{RotationMode::GRID},
        C_EditorReference{}
    );
    IREntity::setParent(preview, g_editor.entityScene_.root());
    g_editor.entityScene_.setPreviewEntity(preview);
    stageRotationMode(preview, nextRotationMode(*part));
}

// A request the part cannot take leaves its mode as it was and re-syncs the
// dropdown to it.
void setSelectedPartRotationMode(IRComponents::RotationMode mode) {
    markDocumentEdited();
    closeLocalPartEdit();
    EditorPart *part = g_editor.entityScene_.selectedPart();
    if (part == nullptr || part->kind_ != EditorPartKind::VOXEL_SET || part->mode_ == mode ||
        (mode == IRComponents::RotationMode::DETACHED_REVOXELIZE && !partCanRevoxelize(*part))) {
        syncPartModeDropdown();
        return;
    }
    const bool refreshPreview = g_editor.entityScene_.previewEntity() != IREntity::kNullEntity;
    g_editor.entityScene_.destroyPreview();
    part->mode_ = mode;
    if (!IRPrefab::RotationMode::ownsEntityCanvas(mode)) {
        part->canvasSize_ = IRMath::ivec2{0};
    }
    stageRotationMode(part->entity_, mode, true);
    syncPartModeDropdown();
    if (refreshPreview) {
        createModePreviewTwin();
    }
}

void cycleSelectedPartRotationMode() {
    const EditorPart *part = g_editor.entityScene_.selectedPart();
    if (part != nullptr) {
        setSelectedPartRotationMode(nextRotationMode(*part));
    }
}

void toggleModePreviewTwin() {
    if (g_editor.entityScene_.previewEntity() != IREntity::kNullEntity) {
        g_editor.entityScene_.destroyPreview();
        return;
    }
    createModePreviewTwin();
}

// PART SIZE panel widgets (part_size_panel.hpp), indexed x / y / z.

// Extent the next Ctrl+P voxel part is created at.
ivec3 nextPartSize() {
    if (g_editor.partSizePanel_ == IREntity::kNullEntity) {
        return g_editor.editableSceneSize_;
    }
    return ivec3(
        g_editor.partDimensions_[0].value(),
        g_editor.partDimensions_[1].value(),
        g_editor.partDimensions_[2].value()
    );
}

// Extent of the editable voxel set; nullopt while nothing editable is selected.
std::optional<ivec3> editableSetSize() {
    if (g_editor.editableVoxelSet_ == IREntity::kNullEntity) {
        return std::nullopt;
    }
    return IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_).size_;
}

void syncPartSizeReadout() {
    if (g_editor.partSizeReadout_ == IREntity::kNullEntity) {
        return;
    }
    std::string text = "Selected: none";
    if (const std::optional<ivec3> size = editableSetSize()) {
        text = "Selected: " + std::to_string(size->x) + "x" + std::to_string(size->y) + "x" +
               std::to_string(size->z);
    }
    IRPrefab::Widget::setLabelText(g_editor.partSizeReadout_, std::move(text));
}

// Mirror planes are seated on the editable set's own extent, so the reflection
// applyEdit runs stays within [0, size). With nothing editable selected the
// planes stay put until a voxel set is selected again.
void seatEditorMirrorAxis(int axis) {
    if (const std::optional<ivec3> size = editableSetSize()) {
        seatMirrorAxis(g_editor.symmetry_, axis, *size);
    }
}

void reseatEditorMirrorAxes() {
    if (const std::optional<ivec3> size = editableSetSize()) {
        seatEnabledMirrorAxes(g_editor.symmetry_, *size);
    }
}

void clearUndoHistory() {
    cancelPartEdits();
    cancelSculptStroke();
    IRPrefab::Undo::clear();
    g_editor.pendingStroke_.clear();
    g_editor.pendingStroke_.reserve(kUndoStrokeReserve);
    g_editor.frameUndoContexts_.clear();
    const int contextCount = g_editor.entitySceneMode_ ? 1 : g_editor.anim_.frameCount();
    for (int i = 0; i < contextCount; ++i) {
        g_editor.frameUndoContexts_.push_back(IRPrefab::Undo::createContext());
    }
    if (!g_editor.frameUndoContexts_.empty()) {
        IRPrefab::Undo::selectContext(
            g_editor.frameUndoContexts_[g_editor.entitySceneMode_ ? 0 : g_editor.anim_.activeFrame_]
        );
    }
}

void syncAnimationControls() {
    if (g_editor.animationPanel_ == IREntity::kNullEntity)
        return;
    IREntity::getComponent<C_WidgetPanel>(g_editor.animationPanel_).title_ =
        g_editor.entitySceneMode_ ? "STATIC PARTS" : "ANIM";
    for (const auto widget :
         {g_editor.scrubberSlider_,
          g_editor.fpsSlider_,
          g_editor.addFrameButton_,
          g_editor.duplicateFrameButton_}) {
        IRPrefab::Widget::setDisabled(widget, g_editor.entitySceneMode_);
    }
}

} // namespace IRVoxelEditor
