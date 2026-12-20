#include "editor_state.hpp"
#include "editor_operations.hpp"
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
#include <irreden/render/widget_actions.hpp>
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
#include "recipe_reapply.hpp"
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

// Per-bone display colors for the bone selector panel.
// Index 0 = identity / unrigged (neutral gray). Indices 1..7 cycle through
// distinct hues so painted bone assignments read clearly against each other.
constexpr int kBoneSwatchCount = 8;
constexpr Color kBoneColors[kBoneSwatchCount] = {
    Color{180, 180, 180, 255}, // identity/unrigged
    Color{220, 80, 80, 255},
    Color{80, 200, 80, 255},
    Color{80, 120, 220, 255},
    Color{220, 200, 60, 255},
    Color{220, 120, 60, 255},
    Color{200, 80, 220, 255},
    Color{60, 200, 220, 255},
};

// Reserve capacity for the per-stroke edits vector at stroke-begin so
// the per-voxel write hot path doesn't allocate. The brush is
// single-voxel; the reserve is a high-water-mark sized for a drag-paint
// stroke.
constexpr std::size_t kUndoStrokeReserve = 1024;

EditorState g_editor;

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

constexpr float kRotationSensitivity = 0.004f;

void refreshRecipeHandles();
void cancelSculptStroke();
void finishSculptStroke();
void closeLocalPartEdit();
void disableJointAuthoringForLocalEdit();
void refreshLocalPartEdit();
void finishPartEdits();
bool cancelPartEdits();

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
    refreshRecipeHandles();
}

struct RotateParams {
    IRPrefab::CursorPivot::OrbitAnchor anchor_;
    IRPrefab::CursorPivot::FocusOptions focusOptions_;
    bool dragging_ = false;
    IRPrefab::Camera::GestureOwnership buttonNavigation_;
    bool scrollOrbit_ = false;
    IRTime::TimePoint lastScroll_{};
    float startMouseX_ = 0.0f;
    float startYaw_ = 0.0f;
    vec2 startMouse_{0};
    IRMath::OrbitAngles startOrbit_{};
    IRInput::KeyMouseButtons dragButton_ = IRInput::kMouseButtonRight;
    std::array<bool, 2> pointerStream_{};
    std::array<bool, 2> pointerOwned_{};
};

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

void enterEntitySceneMode() {
    g_editor.entitySceneMode_ = true;
    g_editor.anim_.playing_ = false;
    g_editor.anim_.elapsed_ = 0.0f;
    syncAnimationControls();
}

bool canEditAnimationFrames() {
    if (!g_editor.entitySceneMode_)
        return true;
    IR_LOG_INFO("Frame animation is available for single voxel assets; entity parts are static.");
    return false;
}

void selectEditorPart(int index, bool createGizmos) {
    finishPartEdits();
    cancelSculptStroke();
    closeLocalPartEdit();
    const IREntity::EntityId selected = g_editor.entityScene_.select(index, createGizmos);
    if (g_editor.entityScene_.previewSourceEntity() != IREntity::kNullEntity &&
        selected != g_editor.entityScene_.previewSourceEntity()) {
        g_editor.entityScene_.destroyPreview();
    }
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ == selected) {
            if (IREntity::getComponentOptional<C_EditorReference>(part.entity_)) {
                IREntity::removeComponent<C_EditorReference>(part.entity_);
            }
        } else if (!IREntity::getComponentOptional<C_EditorReference>(part.entity_)) {
            IREntity::setComponent(part.entity_, C_EditorReference{});
        }
    }
    const bool voxelPart = selected != IREntity::kNullEntity &&
                           IREntity::getComponentOptional<C_VoxelSetNew>(selected).has_value();
    g_editor.editableVoxelSet_ = voxelPart ? selected : IREntity::kNullEntity;
    g_editor.sceneVoxelSetEntity_ = voxelPart ? selected : IREntity::kNullEntity;
    if (g_editor.partsList_ != IREntity::kNullEntity) {
        auto &list = IREntity::getComponent<C_WidgetList>(g_editor.partsList_);
        list.items_.clear();
        for (const EditorPart &part : g_editor.entityScene_.parts()) {
            list.items_.push_back(part.id_);
        }
        IRPrefab::Widget::setListSelectedIndex(
            g_editor.partsList_,
            g_editor.entityScene_.selectedIndex()
        );
    }
    if (g_editor.partRemoveButton_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setDisabled(
            g_editor.partRemoveButton_,
            selected == IREntity::kNullEntity
        );
    }
    syncLodBandSliders();
    syncPartModeDropdown();
    reseatEditorMirrorAxes();
    syncPartSizeReadout();
    refreshRecipeHandles();
}

void closeLocalPartEdit() {
    if (!g_editor.localEdit_.active())
        return;
    finishSculptStroke();
    const auto source = g_editor.localEdit_.source(g_editor.entityScene_);
    g_editor.localEdit_.close();
    g_editor.localEditView_.restore();
    g_editor.workspace_ = g_editor.workspaceBeforeLocalEdit_;
    g_editor.editableVoxelSet_ = source;
    g_editor.sceneVoxelSetEntity_ = source;
    g_editor.documentStatus_ = "Returned to assembly; local edits kept.";
    reseatEditorMirrorAxes();
    refreshRecipeHandles();
}

void refreshLocalPartEdit() {
    if (g_editor.localEdit_.active() && !g_editor.localEdit_.refresh(g_editor.entityScene_)) {
        closeLocalPartEdit();
        g_editor.documentStatus_ = "Local edit closed: source part changed or was removed.";
    }
}

bool localToolUnsupported(const char *tool) {
    if (!g_editor.localEdit_.active())
        return false;
    g_editor.documentStatus_ =
        std::string(tool) + " is unavailable in local canvas; use DONE EDIT first.";
    return true;
}

void toggleLocalPartEdit() {
    if (g_editor.localEdit_.active()) {
        closeLocalPartEdit();
        return;
    }
    const auto *part = g_editor.entityScene_.selectedPart();
    if (!part || part->kind_ != EditorPartKind::VOXEL_SET) {
        g_editor.documentStatus_ = "Select a voxel part to edit its local canvas.";
        return;
    }
    finishSculptStroke();
    finishPartEdits();
    setTransformMode(false);
    const std::string partId = part->id_;
    const auto size = IREntity::getComponent<C_VoxelSetNew>(part->entity_).size_;
    const vec3 origin = localEditStageOrigin(g_editor.entityScene_, size);
    g_editor.localEditView_.capture();
    if (!g_editor.localEdit_.begin(g_editor.entityScene_, partId, origin)) {
        g_editor.documentStatus_ = "Cannot open local canvas for this part.";
        return;
    }
    g_editor.workspaceBeforeLocalEdit_ = g_editor.workspace_;
    g_editor.workspace_ = Workspace::SCULPT;
    g_editor.editableVoxelSet_ = g_editor.localEdit_.proxy();
    g_editor.sceneVoxelSetEntity_ = g_editor.localEdit_.source(g_editor.entityScene_);
    g_editor.sculpt_.tool_ = SculptTool::BRUSH;
    g_editor.sculpt_.showGrid_ = true;
    g_editor.eraseMode_ = false;
    g_editor.classPaintMode_ = false;
    g_editor.bonePaint_.active_ = false;
    g_editor.loftTool_.active_ = false;
    disableJointAuthoringForLocalEdit();
    g_editor.localEditView_.focus(origin + vec3(size - ivec3(1)) * 0.5f);
    g_editor.documentStatus_ = "LOCAL CANVAS: " + partId + " | DONE EDIT returns to assembly.";
    reseatEditorMirrorAxes();
}

void selectRelativeEditorPart(int offset) {
    if (!g_editor.entitySceneMode_ || g_editor.entityScene_.parts().empty()) {
        return;
    }
    const int count = static_cast<int>(g_editor.entityScene_.parts().size());
    selectEditorPart((g_editor.entityScene_.selectedIndex() + offset + count) % count);
}

bool hasRigForCompositeConversion();
void commitPartCreation(std::vector<IREntity::EntityId> created);

bool ensureEntitySceneForPartCreation() {
    if (g_editor.entitySceneMode_)
        return true;
    if (g_editor.anim_.frameCount() > 1) {
        g_editor.documentStatus_ = "NEW PART refused: animated assets need a single frame first.";
        return false;
    }
    const auto &layers = g_editor.layerManager_.layers();
    if (layers.size() != 1 || layers[0].id_ != 0 || layers[0].name_ != "default" ||
        !layers[0].visible_ || g_editor.layerManager_.activeLayerId() != 0 ||
        layers[0].colorTag_.red_ != 180 || layers[0].colorTag_.green_ != 180 ||
        layers[0].colorTag_.blue_ != 200 || layers[0].colorTag_.alpha_ != 255) {
        g_editor.documentStatus_ = "NEW PART refused: composite layer metadata is not supported.";
        return false;
    }
    if (hasRigForCompositeConversion()) {
        g_editor.documentStatus_ =
            "NEW PART refused: rigged assets cannot convert to composites yet.";
        return false;
    }
    if (g_editor.editableVoxelSet_ != IREntity::kNullEntity &&
        g_editor.entityScene_.adoptVoxelPart(g_editor.editableVoxelSet_) == IREntity::kNullEntity) {
        g_editor.documentStatus_ =
            "NEW PART refused: the current voxel asset could not be adopted.";
        return false;
    }
    cancelSculptStroke();
    enterEntitySceneMode();
    clearUndoHistory();
    if (!g_editor.entityScene_.active())
        g_editor.entityScene_.begin();
    g_editor.documentStatus_ = "Existing voxel asset preserved as the first part.";
    return true;
}

bool checkEditorPartCapacity(ivec3 size) {
    const auto count = static_cast<std::size_t>(size.x) * size.y * size.z;
    bool capacity = false;
    IRPrefab::VoxelPool::withPoolByEntity(
        IRPrefab::VoxelPool::activeCanvasEntity(),
        [&](const C_VoxelPool &pool) {
            capacity = count <= std::numeric_limits<unsigned>::max() &&
                       pool.canAllocateVoxels(static_cast<unsigned>(count));
        }
    );
    if (!capacity)
        g_editor.documentStatus_ = "Not enough voxel storage. Choose smaller dimensions.";
    return capacity;
}

void addEditorVoxelPart() {
    const ivec3 size = nextPartSize();
    if (!checkEditorPartCapacity(size) || !ensureEntitySceneForPartCreation())
        return;
    cancelSculptStroke();
    const IREntity::EntityId part =
        g_editor.entityScene_.addVoxelPart(size, derivePartPivot(size), EntityAnchor::CENTER);
    auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
    set.deactivateAll();
    commitPartCreation({part});
}

bool spawnEditorShape(
    PrimitiveShape shape, ivec3 size, std::optional<vec3> placement = std::nullopt
) {
    if (authoringInteractionBlocked())
        return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (size[axis] < 1 || size[axis] > 64) {
            g_editor.documentStatus_ = "Dimensions must be whole voxels from 1 to 64.";
            return false;
        }
    }
    if (!checkEditorPartCapacity(size) || !ensureEntitySceneForPartCreation())
        return false;
    finishSculptStroke();
    closeLocalPartEdit();
    const Color color = g_editor.palette_.color(g_editor.activeSwatchIdx_);
    const auto part = g_editor.entityScene_.addVoxelPart(
        size,
        placement.value_or(
            derivePartPivot(size) - vec3(0, 0, g_editor.shapesPanel_.placementHeight())
        ),
        EntityAnchor::CENTER,
        color
    );
    auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
    auto records = set.mutableAuthoredRecords();
    IRMath::iterateAABB(ivec3(0), size - ivec3(1), [&](int x, int y, int z) {
        const ivec3 cell(x, y, z);
        if (!primitiveShapeCell(shape, cell, size))
            records[IRMath::index3DtoIndex1D(cell, size)].deactivate();
    });
    set.resyncAfterAuthoredEdits();
    commitPartCreation({part});
    g_editor.sculpt_.feedback_ = "Shape created";
    g_editor.documentStatus_ = "Shape created as an editable voxel part.";
    if (!placement)
        g_editor.initialFocusDelay_ = 2;
    return true;
}

void clearEntitySceneForLoad() {
    cancelSculptStroke();
    closeLocalPartEdit();
    clearUndoHistory();
    g_editor.entityScene_.clear();
    refreshRecipeHandles();
    g_editor.editableVoxelSet_ = IREntity::kNullEntity;
    g_editor.sceneVoxelSetEntity_ = IREntity::kNullEntity;
    if (g_editor.partsList_ != IREntity::kNullEntity) {
        auto &list = IREntity::getComponent<C_WidgetList>(g_editor.partsList_);
        list.items_.clear();
        list.selectedIndex_ = -1;
    }
    syncLodBandSliders();
    syncPartModeDropdown();
    syncPartSizeReadout();
}

// Fill-mode status label updated each frame with the
// active fill mode (BOX / LINE / FACE), the erase-mode prefix, and active
// symmetry axes.

// Current text of the fill-mode status label (the erase probe reads it
// to verify the erase-mode toggle). Empty when the label isn't built yet.
std::string fillModeLabelText() {
    if (g_editor.fillModeLabel_ == IREntity::kNullEntity)
        return {};
    return IREntity::getComponent<C_WidgetLabel>(g_editor.fillModeLabel_).text_;
}

// Parametric shape bake panel widget entity IDs.

IRPrefab::Prefab::PrefabShapeDescription selectedShapeDescription() {
    const int selected = g_editor.bakeShapeList_ != IREntity::kNullEntity
                             ? IRPrefab::Widget::listSelectedIndex(g_editor.bakeShapeList_)
                             : kBakeDefaultShapeRow;
    const int index = selected >= 0 && selected < static_cast<int>(std::size(kBakeShapeTypes))
                          ? selected
                          : kBakeDefaultShapeRow;
    const float p1 = g_editor.bakeParam1Slider_ != IREntity::kNullEntity
                         ? IRPrefab::Widget::sliderValue(g_editor.bakeParam1Slider_)
                         : 5.0f;
    const float p2 = g_editor.bakeParam2Slider_ != IREntity::kNullEntity
                         ? IRPrefab::Widget::sliderValue(g_editor.bakeParam2Slider_)
                         : 3.0f;
    return {
        kBakeShapeTypes[index],
        bakeShapeParams(kBakeShapeTypes[index], p1, p2),
        g_editor.palette_.color(g_editor.activeSwatchIdx_),
        IRMath::SDF::SHAPE_FLAG_VISIBLE
    };
}

void addEditorShapePart() {
    if (!ensureEntitySceneForPartCreation())
        return;
    cancelSculptStroke();
    const auto part = g_editor.entityScene_.addShapePart(
        selectedShapeDescription(),
        IRComponents::C_LocalTransform{g_editor.editableSceneOrigin_}
    );
    commitPartCreation({part});
}

std::optional<RemovedEditorPart> snapshotEditorPartById(const std::string &partId) {
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.id_ == partId) {
            return g_editor.entityScene_.snapshotPart(part.entity_);
        }
    }
    return std::nullopt;
}

void removeSelectedPart() {
    finishPartEdits();
    cancelSculptStroke();
    closeLocalPartEdit();
    if (!g_editor.entitySceneMode_ || g_editor.entityScene_.selectedPart() == nullptr) {
        return;
    }
    std::optional<RemovedEditorPart> removed = g_editor.entityScene_.removeSelectedPart();
    if (!removed) {
        return;
    }
    auto state = std::make_shared<RemovedEditorPart>(std::move(*removed));
    IRVoxelEditor::pushDocumentUndo({
        "REMOVE PART",
        [state]() {
            const EntitySceneRestoreResult restored =
                g_editor.entityScene_.restorePart(g_editor.moduleHost_.script(), *state);
            if (!restored.ok()) {
                IR_LOG_ERROR("Part restore failed: {}", restored.error_);
                return;
            }
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        },
        [state]() {
            std::optional<RemovedEditorPart> live = snapshotEditorPartById(state->part_.id_);
            if (!live) {
                return;
            }
            const IREntity::EntityId entity = live->part_.entity_;
            *state = std::move(*live);
            g_editor.entityScene_.removeParts({entity});
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        },
        {},
    });
    selectEditorPart(g_editor.entityScene_.selectedIndex());
}

void commitPartCreation(std::vector<IREntity::EntityId> created) {
    if (created.empty()) {
        return;
    }
    auto states = std::make_shared<std::vector<RemovedEditorPart>>();
    states->reserve(created.size());
    for (IREntity::EntityId entity : created) {
        if (auto snapshot = g_editor.entityScene_.snapshotPart(entity)) {
            states->push_back(std::move(*snapshot));
        }
    }
    IRVoxelEditor::pushDocumentUndo({
        "CREATE PARTS",
        [states]() {
            std::vector<IREntity::EntityId> entities;
            entities.reserve(states->size());
            for (RemovedEditorPart &state : *states) {
                std::optional<RemovedEditorPart> live = snapshotEditorPartById(state.part_.id_);
                if (!live) {
                    continue;
                }
                entities.push_back(live->part_.entity_);
                state = std::move(*live);
            }
            g_editor.entityScene_.removeParts(entities);
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        },
        [states]() {
            for (RemovedEditorPart &state : *states) {
                const EntitySceneRestoreResult restored =
                    g_editor.entityScene_.restorePart(g_editor.moduleHost_.script(), state);
                if (!restored.ok()) {
                    IR_LOG_ERROR("Part restore failed: {}", restored.error_);
                    continue;
                }
            }
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        },
        {},
    });
    selectEditorPart(g_editor.entityScene_.selectedIndex());
}

void commitPartClones(EntitySceneCloneResult result) {
    if (!result.error_.empty()) {
        IR_LOG_ERROR("Part array failed: {}", result.error_);
        return;
    }
    commitPartCreation(std::move(result.entities_));
}

void applyRadialArray(int count, float radius, float perCopyYaw) {
    if (!g_editor.entitySceneMode_ ||
        g_editor.entityScene_.selectedEntity() == IREntity::kNullEntity) {
        return;
    }
    constexpr vec3 kAxis(0.0f, 0.0f, 1.0f);
    commitPartClones(g_editor.entityScene_.cloneSelected(
        g_editor.moduleHost_.script(),
        IRPrefab::Arrays::radial(count, kAxis, radius, perCopyYaw),
        kAxis,
        count
    ));
}

void applyLinearArray(int count, vec3 step) {
    if (!g_editor.entitySceneMode_ ||
        g_editor.entityScene_.selectedEntity() == IREntity::kNullEntity) {
        return;
    }
    commitPartClones(g_editor.entityScene_.cloneSelected(
        g_editor.moduleHost_.script(),
        IRPrefab::Arrays::linear(count, step),
        vec3(0.0f, 0.0f, 1.0f),
        0
    ));
}

void toggleRotationalSymmetry() {
    if (g_editor.symmetry_.rotationalOrder_ > 0) {
        g_editor.symmetry_.rotationalOrder_ = 0;
        return;
    }
    const IREntity::EntityId selected = g_editor.entityScene_.selectedEntity();
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ == selected && part.rotationalOrder_ > 1) {
            g_editor.symmetry_.rotationalOrder_ = part.rotationalOrder_;
            g_editor.symmetry_.rotationalAxis_ = part.groupAxis_;
            return;
        }
    }
}

// Hover help (#: editor F-series). The EditorHelpRender system draws the help
// text of whatever panel/control the cursor is over into the Quick help panel,
// sized to the longest help text. g_editor.helpEntries_ maps a widget to its
// one-line help and is populated in initEntities once the widgets exist; the
// smallest hovered hitbox wins so a control reads more specifically than the
// panel under it.
constexpr ivec2 kHelpPanelPos{484, 112};
constexpr int kHelpPanelWidth = 506;
constexpr int kHelpTextInsetX = 8;
constexpr int kHelpTextSizePx = 16;
// Shown when nothing with help is hovered, one per workspace.
constexpr std::array kWorkspaceGuides{
    IRPlatform::kIsMacOS ? "Swipe: orbit / pinch: zoom. Option+drag: pivot; +Shift: roll. "
                           "Space+drag: pan. Cmd+0: reset. Backtick: keys."
                         : "Right drag to orbit. Scroll to zoom. Space + drag to pan.\n"
                           "Home resets the view. Hold Alt for shortcuts. F1 opens help.",
    "Select a part to set its parent or LOD range.\nPreview array copies before applying them.",
    "Choose a shape or recipe and adjust its settings.\nApply it to the selected part.",
    "Scrub frames or pose joints.\nUse Preview to play motion without editing.",
    "All tools are visible.\nChoose a workspace above to focus on one task."
};
constexpr const char *kShortcutBadgeHelp =
    IRPlatform::kIsMacOS ? "Release Option to use a key. Unlabeled controls have no shortcut yet."
                         : "Release Alt, then press the key shown above a control.";

constexpr std::array kWorkspaceLabels{"Sculpt", "Assemble", "Generate", "Animate", "All tools"};
// The selected workspace's tab reads ">" + its label.
constexpr std::string_view kSelectedWorkspaceMark = ">";
constexpr ivec2 kWorkspaceTabsPos{4, 31};
constexpr ivec2 kResetViewButtonPos{964, 58};
constexpr int kToolbarGap = 4;
constexpr const char *kResetViewLabel = "Reset view";
constexpr const char *kResetLayoutLabel = "Reset layout";

IRPrefab::Text::TextSpec helpTextSpec() {
    IRPrefab::Text::TextSpec spec;
    spec.font_ = IRPrefab::Widget::defaultTheme().font_;
    spec.sizePx_ = kHelpTextSizePx;
    spec.wrapWidth_ = kHelpPanelWidth - 2 * kHelpTextInsetX;
    return spec;
}

// Lines the longest help text wraps to under `text`.
int helpTextLines(const IRPrefab::Text::TextSpec &text) {
    int lines = IRPrefab::Text::measure(kShortcutBadgeHelp, text).lineCount_;
    for (const char *guide : kWorkspaceGuides)
        lines = IRMath::max(lines, IRPrefab::Text::measure(guide, text).lineCount_);
    for (const auto &entry : g_editor.helpEntries_)
        lines = IRMath::max(lines, IRPrefab::Text::measure(entry.text_, text).lineCount_);
    return lines;
}

// The help panel holds its title bar over `lines` lines of `text`.
ivec2 helpPanelSize(int titleBar, int lines, const IRPrefab::Text::TextSpec &text) {
    return {
        kHelpPanelWidth,
        titleBar + IRPrefab::Text::blockHeight(lines, text) +
            2 * IRPrefab::Widget::defaultTheme().padding_
    };
}

// A toolbar button holding one line of `label` in `text`: the theme padding
// above and below it, twice that either side.
ivec2 toolbarButtonSize(std::string_view label, const IRPrefab::Text::TextSpec &text) {
    const int padding = IRPrefab::Widget::defaultTheme().padding_;
    return ivec2(IRPrefab::Text::measure(label, text).size_.x, IRPrefab::Text::lineHeight(text)) +
           ivec2(4 * padding, 2 * padding);
}

void setWidgetRect(IREntity::EntityId id, ivec2 pos, ivec2 size) {
    IREntity::getComponent<C_GuiPosition>(id).pos_ = pos;
    IREntity::getComponent<C_Widget>(id).size_ = size;
    if (auto hitbox = IREntity::getComponentOptional<C_HitBox2DGui>(id))
        (*hitbox)->size_ = size;
}

// Sizes the workspace tabs and the view/layout reset buttons to their labels in
// the toolbar face as `themeText`'s route draws it, flowing each row from its
// origin. A tab is sized for its selected form so selection never overflows it.
void fitToolbar(const IRPrefab::WidgetText::ThemeText &themeText) {
    const auto text = IRPrefab::Widget::detail::widgetTextSpec(
        themeText,
        IRRender::TextSize::SMALL,
        g_editor.toolbarFont_
    );
    const ivec2 cell(IRPrefab::Text::advance(text), IRPrefab::Text::lineHeight(text));
    if (cell == g_editor.toolbarCell_)
        return;
    g_editor.toolbarCell_ = cell;
    ivec2 pos = kWorkspaceTabsPos;
    for (std::size_t i = 0; i < g_editor.workspaceButtons_.size(); ++i) {
        const ivec2 size =
            toolbarButtonSize(std::string(kSelectedWorkspaceMark) + kWorkspaceLabels[i], text);
        setWidgetRect(g_editor.workspaceButtons_[i], pos, size);
        pos.x += size.x + kToolbarGap;
    }
    pos = kResetViewButtonPos;
    for (const auto &[button, label] :
         {std::pair{g_editor.resetViewButton_, kResetViewLabel},
          std::pair{g_editor.resetLayoutButton_, kResetLayoutLabel}}) {
        const ivec2 size = toolbarButtonSize(label, text);
        setWidgetRect(button, pos, size);
        pos.x += size.x + kToolbarGap;
    }
}

void logLayerState() {
    for (const auto &r : g_editor.layerManager_.layers()) {
        IR_LOG_INFO(
            "  layer {} '{}' visible={} {}",
            r.id_,
            r.name_,
            r.visible_,
            r.id_ == g_editor.layerManager_.activeLayerId() ? "<active>" : ""
        );
    }
}

// Iterate the scene voxel set and activate or deactivate every voxel
// whose layer_id_ matches `layerId`. Called when a layer's visibility
// is toggled so the GPU sees the correct alpha immediately.
void applyLayerVisibility(std::uint8_t layerId, bool visible) {
    if (g_editor.sceneVoxelSetEntity_ == IREntity::kNullEntity)
        return;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sceneVoxelSetEntity_);
    set.editVoxels([&](int, C_Voxel &v, vec3) {
        if (v.layer_id_ != layerId)
            return;
        if (visible)
            v.activate();
        else
            v.deactivate();
    });
}

// Apply a single placement / erasure edit to one cell, appending the prior
// state to the in-flight stroke buffer. `flat` is the linear pool index so the
// per-voxel mutation reuses the precomputed offset. `boneId` is 0 (identity) for
// normal color-paint; the active bone index in bone-paint mode. Writes
// the authored local records — callers always finish a batch of these
// (single edit, line, AABB, face-fill, or SDF bake) with one `commitStroke()`,
// which resyncs derived state once for the whole batch. Not called directly:
// applyEdit fans an edit out across the enabled mirror planes into this.
void applyEditRaw(
    IREntity::EntityId voxelSetEntity,
    C_VoxelSetNew &set,
    ivec3 localIdx,
    std::size_t flat,
    bool place,
    Color placeColor,
    std::uint8_t boneId,
    bool paintOnly = false
) {
    if (paintOnly && set.mutableAuthoredRecords()[flat].color_.alpha_ == 0)
        return;
    UndoEdit edit{voxelSetEntity, localIdx, set.mutableAuthoredRecords()[flat], {}};
    if (paintOnly) {
        set.mutableAuthoredRecords()[flat].color_ = placeColor;
    } else if (place) {
        set.mutableAuthoredRecords()[flat].color_ = placeColor;
        set.mutableAuthoredRecords()[flat].bone_id_ = boneId;
        set.mutableAuthoredRecords()[flat].layer_id_ = g_editor.layerManager_.activeLayerId();
        // Keep hidden when placed onto a currently-hidden layer.
        if (g_editor.layerManager_.isVisible(set.mutableAuthoredRecords()[flat].layer_id_))
            set.mutableAuthoredRecords()[flat].activate();
        else
            set.mutableAuthoredRecords()[flat].deactivate();
    } else {
        set.mutableAuthoredRecords()[flat].deactivate();
        set.mutableAuthoredRecords()[flat].layer_id_ = 0;
    }
    edit.after_ = set.mutableAuthoredRecords()[flat];
    g_editor.localEdit_.mirrorCell(g_editor.entityScene_, voxelSetEntity, flat, edit.after_);
    g_editor.pendingStroke_.push_back(std::move(edit));
}

// Scratch buffer for the mirror expansion, retained across edits so a symmetric
// stroke doesn't reallocate per voxel (applyMirrors clears it on entry).

// Apply a placement / erasure at `localIdx`, mirrored across every enabled
// symmetry plane. Every mirror copy lands in the one pending stroke, so a
// single Ctrl+Z restores the whole symmetric edit and the derived-state resync
// still runs once per stroke in commitStroke. With symmetry off this is a thin
// pass-through to applyEditRaw. `flat` is localIdx's precomputed pool index.
void applyEdit(
    IREntity::EntityId voxelSetEntity,
    C_VoxelSetNew &set,
    ivec3 localIdx,
    std::size_t flat,
    bool place,
    Color placeColor,
    std::uint8_t boneId = 0,
    bool paintOnly = false
) {
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, voxelSetEntity);
    if (canonical != voxelSetEntity) {
        if (canonical != IREntity::kNullEntity)
            applyEdit(
                canonical,
                IREntity::getComponent<C_VoxelSetNew>(canonical),
                localIdx,
                flat,
                place,
                placeColor,
                boneId,
                paintOnly
            );
        return;
    }
    if (g_editor.symmetry_.enableX_ || g_editor.symmetry_.enableY_ || g_editor.symmetry_.enableZ_) {
        applyMirrors(localIdx, g_editor.symmetry_, g_editor.mirrorScratch_);
    } else {
        g_editor.mirrorScratch_.clear();
        g_editor.mirrorScratch_.push_back(localIdx);
    }

    const EditorPart *sourcePart = nullptr;
    g_editor.rotationGroupScratch_.clear();
    g_editor.rotationSetScratch_.clear();
    if (g_editor.symmetry_.rotationalOrder_ > 1) {
        for (const EditorPart &part : g_editor.entityScene_.parts()) {
            if (part.entity_ == voxelSetEntity) {
                sourcePart = &part;
                break;
            }
        }
        if (sourcePart != nullptr && sourcePart->groupId_ != 0) {
            for (const EditorPart &part : g_editor.entityScene_.parts()) {
                if (part.groupId_ == sourcePart->groupId_ &&
                    part.parentId_ == sourcePart->parentId_ &&
                    part.kind_ == EditorPartKind::VOXEL_SET) {
                    g_editor.rotationGroupScratch_.push_back(&part);
                    g_editor.rotationSetScratch_.push_back(
                        &IREntity::getComponent<C_VoxelSetNew>(part.entity_)
                    );
                }
            }
        }
    }

    if (g_editor.rotationGroupScratch_.size() !=
        static_cast<std::size_t>(g_editor.symmetry_.rotationalOrder_)) {
        g_editor.rotationGroupScratch_.clear();
        g_editor.rotationSetScratch_.clear();
    }
    std::size_t sourceGroupIndex = 0;
    for (std::size_t i = 0; i < g_editor.rotationGroupScratch_.size(); ++i) {
        if (g_editor.rotationGroupScratch_[i]->entity_ == voxelSetEntity) {
            sourceGroupIndex = i;
            break;
        }
    }

    for (const ivec3 &mirroredCell : g_editor.mirrorScratch_) {
        if (g_editor.rotationGroupScratch_.empty()) {
            if (mirroredCell.x < 0 || mirroredCell.x >= set.size_.x || mirroredCell.y < 0 ||
                mirroredCell.y >= set.size_.y || mirroredCell.z < 0 ||
                mirroredCell.z >= set.size_.z) {
                continue;
            }
            const std::size_t mirroredFlat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(mirroredCell, set.size_));
            if (mirroredFlat < set.mutableAuthoredRecords().size()) {
                applyEditRaw(
                    voxelSetEntity,
                    set,
                    mirroredCell,
                    mirroredFlat,
                    place,
                    placeColor,
                    boneId,
                    paintOnly
                );
            }
            continue;
        }

        for (std::size_t i = 0; i < g_editor.rotationGroupScratch_.size(); ++i) {
            C_VoxelSetNew &targetSet = *g_editor.rotationSetScratch_[i];
            const int steps = static_cast<int>(i) - static_cast<int>(sourceGroupIndex);
            const ivec3 targetCell = rotateCell(
                mirroredCell,
                targetSet.size_,
                g_editor.symmetry_.rotationalAxis_,
                steps,
                g_editor.symmetry_.rotationalOrder_
            );
            if (targetCell.x < 0 || targetCell.x >= targetSet.size_.x || targetCell.y < 0 ||
                targetCell.y >= targetSet.size_.y || targetCell.z < 0 ||
                targetCell.z >= targetSet.size_.z) {
                continue;
            }
            const std::size_t targetFlat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(targetCell, targetSet.size_));
            if (targetFlat < targetSet.mutableAuthoredRecords().size()) {
                applyEditRaw(
                    g_editor.rotationGroupScratch_[i]->entity_,
                    targetSet,
                    targetCell,
                    targetFlat,
                    place,
                    placeColor,
                    boneId,
                    paintOnly
                );
            }
        }
    }
}

// How a binding change reaches the RECIPES sliders. IF_SHOWN writes them only
// while they already describe the bound recipe; REPOINT first points the list
// and the sliders at it.
enum class RecipeSliderSync { NONE, IF_SHOWN, REPOINT };

struct RecipeBindingChange {
    std::string partId_;
    std::optional<PartRecipeBinding> before_;
    std::optional<PartRecipeBinding> after_;
    RecipeSliderSync sliderSync_ = RecipeSliderSync::NONE;
};

void setPartBinding(
    const std::string &partId,
    const std::optional<PartRecipeBinding> &binding,
    RecipeSliderSync sync
);

void commitStroke(
    bool derivedStateAlreadySynced = false,
    std::optional<RecipeBindingChange> bindingChange = std::nullopt
) {
    if (g_editor.pendingStroke_.empty() && !bindingChange) {
        return;
    }
    std::vector<std::pair<IREntity::EntityId, std::string>> editedSets;
    for (const UndoEdit &edit : g_editor.pendingStroke_) {
        const auto existing =
            std::find_if(editedSets.begin(), editedSets.end(), [&](const auto &set) {
                return set.first == edit.voxelSet_;
            });
        if (existing != editedSets.end()) {
            continue;
        }
        std::string partId;
        for (const EditorPart &part : g_editor.entityScene_.parts()) {
            if (part.entity_ == edit.voxelSet_) {
                partId = part.id_;
                break;
            }
        }
        editedSets.emplace_back(edit.voxelSet_, std::move(partId));
    }
    auto edits = std::make_shared<std::vector<UndoEdit>>(std::move(g_editor.pendingStroke_));
    auto applyEdits = [edits, editedSets, bindingChange](bool redo) {
        std::unordered_map<IREntity::EntityId, IREntity::EntityId> liveEntities;
        liveEntities.reserve(editedSets.size());
        for (const auto &[originalEntity, partId] : editedSets) {
            IREntity::EntityId liveEntity = originalEntity;
            if (!partId.empty()) {
                liveEntity = IREntity::kNullEntity;
                for (const EditorPart &part : g_editor.entityScene_.parts()) {
                    if (part.id_ == partId) {
                        liveEntity = part.entity_;
                        break;
                    }
                }
            }
            liveEntities.emplace(originalEntity, liveEntity);
        }
        std::vector<IREntity::EntityId> touchedSets;
        auto apply = [&](const UndoEdit &edit) {
            const IREntity::EntityId entity = liveEntities.at(edit.voxelSet_);
            if (entity == IREntity::kNullEntity || !IREntity::entityExists(entity)) {
                return;
            }
            auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
            const std::size_t flat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(edit.localIdx_, set.size_));
            if (flat < set.mutableAuthoredRecords().size()) {
                set.mutableAuthoredRecords()[flat] = redo ? edit.after_ : edit.before_;
            }
            if (std::find(touchedSets.begin(), touchedSets.end(), entity) == touchedSets.end()) {
                touchedSets.push_back(entity);
            }
        };
        if (redo) {
            for (const UndoEdit &edit : *edits) {
                apply(edit);
            }
        } else {
            for (auto it = edits->rbegin(); it != edits->rend(); ++it) {
                apply(*it);
            }
        }
        for (IREntity::EntityId entity : touchedSets) {
            IREntity::getComponent<C_VoxelSetNew>(entity).resyncAfterAuthoredEdits();
        }
        refreshLocalPartEdit();
        if (bindingChange) {
            setPartBinding(
                bindingChange->partId_,
                redo ? bindingChange->after_ : bindingChange->before_,
                bindingChange->sliderSync_
            );
        }
    };
    IRVoxelEditor::pushDocumentUndo({
        "VOXEL STROKE",
        [applyEdits]() { applyEdits(false); },
        [applyEdits]() { applyEdits(true); },
        {},
    });
    g_editor.pendingStroke_.clear();
    g_editor.pendingStroke_.reserve(kUndoStrokeReserve);
    if (!derivedStateAlreadySynced) {
        for (const auto &editedSet : editedSets) {
            IREntity::getComponent<C_VoxelSetNew>(editedSet.first).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit();
}

// World cell of `set`'s cell (0,0,0). A set's translation is its anchor, not
// its minimum corner, so every world-to-cell conversion goes through here.
ivec3 voxelSetCellOrigin(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform) {
    return IRMath::roundVec3HalfUp(worldTransform.translation_ + voxelSetLocalOrigin(set));
}

int verticalVoxelDragDelta(vec3 worldStart, vec2 pointerDelta) {
    const vec2 step = IRRender::worldPos3DToWindowPointsExact(worldStart + vec3(0, 0, 1)) -
                      IRRender::worldPos3DToWindowPointsExact(worldStart);
    const float lengthSquared = IRMath::dot(step, step);
    if (lengthSquared < 0.25f)
        return IRMath::roundHalfUp(
            pointerDelta.y / IRMath::max(1.0f, IRRender::getCameraZoom().y * 2.0f)
        );
    return IRMath::roundHalfUp(IRMath::dot(pointerDelta, step) / lengthSquared);
}

ConstructionPlane editorStampPlane() {
    return {
        vec3(IRMath::roundVec3HalfUp(g_editor.editableSceneOrigin_)),
        g_editor.editableSceneSize_
    };
}

std::optional<ConstructionPlane> editorConstructionPlane() {
    if (g_editor.shapesPanel_.visible() && !g_editor.eraseMode_)
        return editorStampPlane();
    return constructionPlane(g_editor.editableVoxelSet_);
}

void resetEditorView() {
    if (authoringInteractionBlocked())
        return;
    const auto center = editorPlaneCenter();
    IRPrefab::Camera::setYawPitch(0.0f, 0.0f);
    IRPrefab::CursorPivot::setFocusPreservingView(center);
    if (g_editor.homeZoom_ > 0.0f)
        IRRender::setCameraZoom(g_editor.homeZoom_);
    const auto area = visibleEditorWorkarea();
    const vec2 target = area ? area->center() : vec2(IRPrefab::Layout::guiCanvasSize()) * 0.5f;
    moveEditorViewBy(
        vec2(IRRender::guiTrixelToScreenPx(target)) -
        vec2(IRRender::worldPos3DToMouseScreenPxExact(center))
    );
}

std::optional<vec3> resolveOrbitFocus(IREntity::EntityId) {
    if (const auto hit = pickEditable())
        return hit->worldHitPos_;
    if (g_editor.shapesPanel_.visible() && !g_editor.eraseMode_)
        return IRPrefab::CursorPivot::resolveFloorWorld(editorStampPlane().center().z);
    const auto entity = g_editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity)
        return std::nullopt;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!set || !world)
        return std::nullopt;
    const float floorHeight =
        static_cast<float>(
            voxelSetCellOrigin(*set.value(), *world.value()).z + set.value()->size_.z
        ) -
        0.5f;
    return IRPrefab::CursorPivot::resolveFloorWorld(floorHeight);
}

// World point of set-local point @p local under the part's whole world
// transform: the point REBUILD_GRID_VOXELS carries cell @p local to, scaled
// and turned about the translation. At identity it is the cell origin plus
// @p local.
vec3 voxelSetLocalToWorld(
    const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 local
) {
    const vec3 fromPivot =
        vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_ + local;
    return worldTransform.translation_ +
           IRMath::rotateVectorByQuat(worldTransform.scale_ * fromPivot, worldTransform.rotation_);
}

// Inverse of voxelSetLocalToWorld; none for a set scaled to zero on an axis.
std::optional<vec3>
voxelSetWorldToLocal(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 world) {
    const vec3 scale = worldTransform.scale_;
    if (scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f)
        return std::nullopt;
    const vec3 fromPivot = IRMath::rotateVectorByQuat(
                               world - worldTransform.translation_,
                               IRMath::quatInverse(worldTransform.rotation_)
                           ) /
                           scale;
    return fromPivot -
           (vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_);
}

// Computes the local index inside `set` for a world voxel position.
// Returns true and writes `outLocal`/`outFlat` if the target lies in
// the set's bounds; false otherwise.
bool worldVoxelToLocal(
    const C_VoxelSetNew &set,
    const C_WorldTransform &worldTransform,
    ivec3 worldVoxel,
    ivec3 &outLocal,
    std::size_t &outFlat
) {
    if (set.numVoxels_ <= 0 || set.voxels_.empty()) {
        return false;
    }
    outLocal = worldVoxel - voxelSetCellOrigin(set, worldTransform);
    if (outLocal.x < 0 || outLocal.x >= set.size_.x || outLocal.y < 0 ||
        outLocal.y >= set.size_.y || outLocal.z < 0 || outLocal.z >= set.size_.z) {
        return false;
    }
    outFlat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(outLocal, set.size_));
    return outFlat < set.voxels_.size();
}

// Which cell a left-click gesture edits, given the face it picked.
//
// Erase acts on the hit voxel itself. Place normally lands in FRONT of the hit
// face (`voxelPos_ + faceNormal_`); with I held the normal inverts, so the
// voxel lands on the FAR side of the picked face instead. That inversion is the
// only gesture that reaches a cell *below* standing geometry: the picker exposes
// a voxel's -x, -y and -z faces only, so every un-inverted placement grows
// toward smaller x, y or z, and +z is unreachable at any camera yaw
// (docs/design/editor-authoring-friction.md §2g F-2g-1).
//
// `invert` is ignored in erase mode — the hit cell has no far side.
ivec3 editTargetCell(const IRPrefab::Picking::RayHit &hit, bool erase, bool invert) {
    if (erase)
        return hit.voxelPos_;
    return invert ? hit.voxelPos_ - hit.faceNormal_ : hit.voxelPos_ + hit.faceNormal_;
}

// Fill all voxels in the AABB [worldA, worldB] (inclusive) inside `set`.
void applyFillAABB(
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId = 0
) {
    const ivec3 lo{
        IRMath::min(worldA.x, worldB.x),
        IRMath::min(worldA.y, worldB.y),
        IRMath::min(worldA.z, worldB.z)
    };
    const ivec3 hi{
        IRMath::max(worldA.x, worldB.x),
        IRMath::max(worldA.y, worldB.y),
        IRMath::max(worldA.z, worldB.z)
    };
    IRMath::iterateAABB(lo, hi, [&](int x, int y, int z) {
        ivec3 local{};
        std::size_t flat = 0;
        if (worldVoxelToLocal(set, gpos, {x, y, z}, local, flat))
            applyEdit(entity, set, local, flat, place, color, boneId);
    });
}

// Fill voxels along the dominant axis between worldA and worldB.
void applyFillLine(
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId = 0
) {
    const ivec3 delta = worldB - worldA;
    const int dx = IRMath::abs(delta.x);
    const int dy = IRMath::abs(delta.y);
    const int dz = IRMath::abs(delta.z);
    int axis = 0;
    int steps = dx;
    if (dy > steps) {
        axis = 1;
        steps = dy;
    }
    if (dz > steps) {
        axis = 2;
        steps = dz;
    }
    const int dirX = delta.x > 0 ? 1 : -1;
    const int dirY = delta.y > 0 ? 1 : -1;
    const int dirZ = delta.z > 0 ? 1 : -1;
    for (int i = 0; i <= steps; ++i) {
        ivec3 pos = worldA;
        if (axis == 0)
            pos.x += dirX * i;
        else if (axis == 1)
            pos.y += dirY * i;
        else
            pos.z += dirZ * i;
        ivec3 local{};
        std::size_t flat = 0;
        if (worldVoxelToLocal(set, gpos, pos, local, flat))
            applyEdit(entity, set, local, flat, place, color, boneId);
    }
}

// Flood-fill all cells in the axis-plane of `faceNormal` starting from `worldHit`.
// 4-connected BFS restricted to the plane (fixedAxis = the normal's non-zero axis).
void applyFillFace(
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldHit,
    ivec3 faceNormal,
    bool place,
    Color color,
    std::uint8_t boneId = 0
) {
    int fixedAxis = -1;
    if (faceNormal.x != 0)
        fixedAxis = 0;
    else if (faceNormal.y != 0)
        fixedAxis = 1;
    else if (faceNormal.z != 0)
        fixedAxis = 2;
    if (fixedAxis < 0)
        return;

    const ivec3 startLocal = worldHit - voxelSetCellOrigin(set, gpos);
    if (startLocal.x < 0 || startLocal.x >= set.size_.x || startLocal.y < 0 ||
        startLocal.y >= set.size_.y || startLocal.z < 0 || startLocal.z >= set.size_.z)
        return;

    const int totalCells = set.size_.x * set.size_.y * set.size_.z;
    std::vector<bool> visited(static_cast<std::size_t>(totalCells), false);

    // 4-connected neighbor offsets in the plane perpendicular to fixedAxis
    auto [dim0, dim1] = IRMath::perpendicularAxes(fixedAxis);
    ivec3 step0{0, 0, 0};
    ivec3 step1{0, 0, 0};
    step0[dim0] = 1;
    step1[dim1] = 1;
    const ivec3 neighborSteps[4] = {step0, -step0, step1, -step1};

    const int startFlat = IRMath::index3DtoIndex1D(startLocal, set.size_);
    if (startFlat < 0 || static_cast<std::size_t>(startFlat) >= set.voxels_.size())
        return;
    visited[static_cast<std::size_t>(startFlat)] = true;

    std::queue<ivec3> q;
    q.push(startLocal);
    while (!q.empty()) {
        const ivec3 cur = q.front();
        q.pop();
        const int flat = IRMath::index3DtoIndex1D(cur, set.size_);
        if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels_.size())
            continue;
        applyEdit(entity, set, cur, static_cast<std::size_t>(flat), place, color, boneId);
        for (const auto &step : neighborSteps) {
            const ivec3 nb = cur + step;
            if (nb.x < 0 || nb.x >= set.size_.x || nb.y < 0 || nb.y >= set.size_.y || nb.z < 0 ||
                nb.z >= set.size_.z)
                continue;
            const int nbFlat = IRMath::index3DtoIndex1D(nb, set.size_);
            if (nbFlat < 0 || static_cast<std::size_t>(nbFlat) >= visited.size())
                continue;
            if (visited[static_cast<std::size_t>(nbFlat)])
                continue;
            visited[static_cast<std::size_t>(nbFlat)] = true;
            q.push(nb);
        }
    }
}

// Shows the fill preview on the cells a release would fill or carve: the box
// between the two drag cells, or in line mode the run along the drag's
// dominant axis.
void updateGhostShape(ivec3 worldA, ivec3 worldB, bool lineMode) {
    g_editor.fillTool_.ghostVisible_ = true;

    ivec3 end = worldB;
    if (lineMode) {
        const ivec3 delta = worldB - worldA;
        const int dx = IRMath::abs(delta.x);
        const int dy = IRMath::abs(delta.y);
        const int dz = IRMath::abs(delta.z);
        end = worldA;
        if (dx >= dy && dx >= dz)
            end.x = worldB.x;
        else if (dy >= dz)
            end.y = worldB.y;
        else
            end.z = worldB.z;
    }
    const FillGhostBox box = fillGhostBox(IRMath::min(worldA, end), IRMath::max(worldA, end));
    g_editor.fillTool_.ghostBox_ = box;
}

void hideSculptGhost() {
    g_editor.fillTool_.ghostVisible_ = false;
}

void refreshPendingSculptSets() {
    std::vector<IREntity::EntityId> touched;
    for (const UndoEdit &edit : g_editor.pendingStroke_) {
        if (std::find(touched.begin(), touched.end(), edit.voxelSet_) == touched.end()) {
            touched.push_back(edit.voxelSet_);
            IREntity::getComponent<C_VoxelSetNew>(edit.voxelSet_).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit();
}

void cancelSculptStroke() {
    if (!g_editor.sculpt_.dragging_)
        return;
    for (auto edit = g_editor.pendingStroke_.rbegin(); edit != g_editor.pendingStroke_.rend();
         ++edit) {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(edit->voxelSet_);
        const auto flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(edit->localIdx_, set.size_));
        set.mutableAuthoredRecords()[flat] = edit->before_;
    }
    refreshPendingSculptSets();
    g_editor.pendingStroke_.clear();
    g_editor.sculpt_.dragging_ = false;
    hideSculptGhost();
}

void finishSculptStroke() {
    if (!g_editor.sculpt_.dragging_)
        return;
    g_editor.sculpt_.dragging_ = false;
    commitStroke(true);
    hideSculptGhost();
}

// Camera controls run in RENDER, after sculpt INPUT. Claim the chord from raw
// input before either consumer runs, and retain it through the left release.
bool updateCameraGestureOwnership() {
    const auto active = [](IRInput::KeyMouseButtons button) {
        return IRInput::checkKeyMouseButton(button, IRInput::PRESSED) ||
               IRInput::checkKeyMouseButton(button, IRInput::HELD) ||
               IRInput::checkKeyMouseButton(button, IRInput::RELEASED);
    };
    const bool customCameraInput = g_editor.sculpt_.viewportScrolled_ ||
                                   active(IRInput::kMouseButtonRight) ||
                                   active(IRInput::kKeyButtonQ) || active(IRInput::kKeyButtonE);
    IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(g_editor.gizmoDragSystem_)
        ->queueCameraInput(customCameraInput);
    g_editor.sculpt_.cameraInputBlocked_ = g_editor.sculpt_.cameraGesture_.poll(customCameraInput);
    if (g_editor.sculpt_.cameraInputBlocked_) {
        // Live brush cells remain one completed stroke. Deferred tools have
        // authored nothing yet, so orbit cancels their pending release commit.
        finishSculptStroke();
        g_editor.fillTool_.dragging_ = false;
        hideSculptGhost();
    }
    return g_editor.sculpt_.cameraInputBlocked_;
}

bool farSidePlacementHeld() {
    return IRInput::checkKeyMouseButton(IRInput::kKeyButtonI, IRInput::HELD);
}

struct SculptTarget {
    ivec3 local_{};
    ivec3 world_{};
    int axis_ = 2;
    float planeOffset_ = 0.0f;
    bool floor_ = false;
};

std::optional<SculptTarget> sculptTarget(bool erase, bool paint, bool inverted) {
    const auto entity = g_editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity || !isEditable(entity))
        return std::nullopt;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
    const auto &world = IREntity::getComponent<C_WorldTransform>(entity);
    if (const auto hit = pickEditable(); hit && hit->entity_ == entity) {
        const ivec3 target = editTargetCell(*hit, erase || paint, inverted);
        ivec3 local;
        std::size_t flat = 0;
        if (!worldVoxelToLocal(set, world, target, local, flat))
            return std::nullopt;
        const int axis = hit->faceNormal_.x != 0 ? 0 : (hit->faceNormal_.y != 0 ? 1 : 2);
        const float planeOffset = static_cast<float>(hit->voxelPos_[axis] - target[axis]) +
                                  0.5f * static_cast<float>(hit->faceNormal_[axis]);
        return SculptTarget{local, target, axis, planeOffset};
    }
    if (!erase && !paint) {
        if (const auto local = pickEditablePlane(entity, 2, set.size_.z - 1, 0.5f))
            return SculptTarget{*local, voxelSetCellOrigin(set, world) + *local, 2, 0.5f, true};
    }
    return std::nullopt;
}

// A floating or upright outline can have empty space behind the click. Walk the
// intersected slices front to back, stopping at the first enclosed region.
void fillOutlinedPlane(Color color) {
    const auto entity = g_editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity || !isEditable(entity)) {
        g_editor.sculpt_.feedback_ = "Select an editable voxel part";
        return;
    }
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, entity);
    if (canonical == IREntity::kNullEntity)
        return;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(canonical);
    const auto &displaySet = IREntity::getComponent<C_VoxelSetNew>(entity);
    const auto origin =
        vec3(voxelSetCellOrigin(displaySet, IREntity::getComponent<C_WorldTransform>(entity)));
    const auto ray = IRRender::mouseWorldPos3DAtIsoDepthExact(0.0f);
    const auto direction = IRRender::mouseWorldPos3DAtIsoDepthExact(3.0f) - ray;
    const auto hit = pickEditable();
    const float maxDepth =
        hit ? IRMath::dot(hit->worldHitPos_ - ray, direction) / IRMath::dot(direction, direction)
            : std::numeric_limits<float>::infinity();
    struct Candidate {
        ivec3 cell_;
        int axis_;
        float depth_;
    };
    std::vector<Candidate> candidates;
    for (int axis = 0; axis < 3; ++axis) {
        if (IRMath::abs(direction[axis]) < 1e-6f)
            continue;
        for (int slice = 0; slice < set.size_[axis]; ++slice) {
            // The ground slice uses the same support plane as the drawing brush.
            const float offset = axis == 2 && slice == set.size_.z - 1 ? 0.5f : 0.0f;
            const float depth = (origin[axis] + slice + offset - ray[axis]) / direction[axis];
            if (depth > maxDepth)
                continue;
            if (const auto cell =
                    pickSculptPlane(ray - origin, direction, set.size_, axis, slice, offset))
                candidates.push_back({*cell, axis, depth});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return a.depth_ < b.depth_;
    });
    const auto records = set.authoredRecords();
    bool touchesHiddenLayer = false;
    const auto occupied = [&](ivec3 cell) {
        const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
        if (!g_editor.layerManager_.isVisible(voxel.layer_id_)) {
            touchesHiddenLayer = true;
            return true;
        }
        return voxel.color_.alpha_ != 0;
    };
    for (const auto &candidate : candidates) {
        touchesHiddenLayer = false;
        const auto cells =
            enclosedPlaneCells(candidate.cell_, set.size_, candidate.axis_, occupied);
        if (cells.empty() || touchesHiddenLayer)
            continue;
        g_editor.anim_.playing_ = false;
        for (const auto cell : cells) {
            const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
            // An outline bounds the whole operation, including when symmetry is enabled.
            applyEditRaw(canonical, set, cell, flat, true, color, 0);
        }
        commitStroke();
        g_editor.sculpt_.feedback_ = "Filled " + std::to_string(cells.size()) + " cells";
        return;
    }
    g_editor.sculpt_.feedback_ = "Click inside a closed outline";
}

void applySculptCell(ivec3 local) {
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
    if (!cellInBounds(local, set.size_))
        return;
    const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(local, set.size_));
    if (g_editor.sculpt_.visited_[flat])
        return;
    g_editor.sculpt_.visited_[flat] = true;
    const bool occupied = set.voxels_[flat].color_.alpha_ != 0;
    if ((g_editor.sculpt_.erase_ || g_editor.sculpt_.paint_) ? !occupied : occupied)
        return;
    applyEdit(
        g_editor.sculpt_.target_,
        set,
        local,
        flat,
        !g_editor.sculpt_.erase_,
        g_editor.sculpt_.color_,
        g_editor.sculpt_.bone_,
        g_editor.sculpt_.paint_
    );
}

void drawAuthoringPrimitives() {
    if (g_editor.bonePaint_.active_ || g_editor.classPaintMode_ || g_editor.loftTool_.active_ ||
        authoringInteractionBlocked() || g_editor.sculpt_.cameraInputBlocked_ ||
        g_editor.profileFrames_ > 0)
        hideSculptGhost();
    auto &lines = g_editor.authoringLines_;
    auto &triangles = g_editor.authoringTriangles_;
    lines.clear();
    triangles.clear();
    if (!g_editor.lodPreview_.active() && g_editor.sculpt_.showGrid_) {
        if (const auto plane = editorConstructionPlane())
            appendConstructionGridLines(plane->origin_, plane->size_, lines);
    }
    // Camera controls run after INPUT; refresh an idle hover against the view
    // that this render pass presents, without applying another edit.
    if (g_editor.fillTool_.ghostVisible_ && !g_editor.fillTool_.dragging_ &&
        !g_editor.sculpt_.dragging_) {
        const auto target = sculptTarget(
            g_editor.eraseMode_,
            g_editor.sculpt_.tool_ == SculptTool::PAINT,
            farSidePlacementHeld()
        );
        if (target)
            updateGhostShape(target->world_, target->world_, false);
        else
            hideSculptGhost();
    }
    if (g_editor.sessionId_ == Session::Id::SCREEN_ALIGNMENT && g_editor.alignmentShot_ >= 0) {
        const auto phase = screenAlignmentPhase(g_editor.alignmentShot_);
        if (phase == ScreenAlignmentPhase::COMMIT || phase == ScreenAlignmentPhase::FLOOR_COMMIT)
            hideSculptGhost();
        if (phase == ScreenAlignmentPhase::OCCLUDED_GHOST ||
            phase == ScreenAlignmentPhase::GHOST_ONLY) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
            const auto &world =
                IREntity::getComponent<C_WorldTransform>(g_editor.editableVoxelSet_);
            g_editor.fillTool_.ghostVisible_ = true;
            g_editor.fillTool_.ghostBox_ = fillGhostBox(
                screenAlignmentSourceCell(g_editor),
                screenAlignmentSourceCell(g_editor)
            );
            g_editor.fillTool_.ghostBox_.center_ +=
                vec3(voxelSetCellOrigin(set, world)) + vec3(0, 0, 1.0f);
        }
    }
    if (g_editor.fillTool_.ghostVisible_) {
        const Color color = g_editor.palette_.color(g_editor.activeSwatchIdx_);
        const vec4 fill = vec4(color.red_, color.green_, color.blue_, 255) / 255.0f;
        IRPrefab::appendVisibleBox(
            g_editor.fillTool_.ghostBox_.center_,
            vec3(g_editor.fillTool_.ghostBox_.params_) * 0.5f,
            vec4(vec3(fill), 0.35f),
            vec4(0.9f, 0.95f, 1.0f, 0.8f),
            IRPrefab::Camera::getViewRotation(),
            triangles,
            lines
        );
    }
    if (g_editor.shapesPanel_.visible() && !authoringInteractionBlocked() &&
        !g_editor.sculpt_.cameraInputBlocked_) {
        const bool erase = g_editor.shapesPanel_.eraseMode();
        const auto entity = g_editor.editableVoxelSet_;
        const auto plane = erase ? constructionPlane(entity) : std::nullopt;
        const auto origin = plane ? plane->origin_ : vec3(0);
        const auto ray = IRRender::unprojectView(vec2(0), 3.0f);
        g_editor.shapePlacement_.append(
            ray,
            erase ? Color{255, 45, 25, 255} : g_editor.palette_.color(g_editor.activeSwatchIdx_),
            triangles,
            lines,
            origin,
            erase
        );
        if (erase && plane && isEditable(entity)) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
            const auto records = set.authoredRecords();
            g_editor.shapePlacement_.appendAffectedCells(
                ray,
                origin,
                set.size_,
                [&](ivec3 cell) {
                    const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
                    return voxel.color_.alpha_ != 0 &&
                           g_editor.layerManager_.isVisible(voxel.layer_id_);
                },
                triangles,
                lines
            );
        }
    }
    if (g_editor.arrayPreviewEnabled_ && !authoringInteractionBlocked() &&
        (g_editor.workspace_ == Workspace::ASSEMBLE || g_editor.workspace_ == Workspace::ALL))
        g_editor.arrayPreview_.append(IRRender::unprojectView(vec2(0), 3.0f), triangles, lines);
    g_editor.authoringPrimitives_.draw(lines, triangles);
}

void updateSculptBrush(bool blocked, Color color, std::uint8_t bone, bool inverted) {
    const bool pressed = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool held = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
    const bool released =
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (g_editor.sculpt_.dragging_ && released) {
        finishSculptStroke();
        return;
    }
    if (blocked) {
        hideSculptGhost();
        return;
    }
    if (g_editor.sculpt_.dragging_) {
        if (!held)
            return;
        const auto local = pickEditablePlane(
            g_editor.sculpt_.target_,
            g_editor.sculpt_.planeAxis_,
            g_editor.sculpt_.planeSlice_,
            g_editor.sculpt_.planeOffset_
        );
        if (!local) {
            hideSculptGhost();
            return;
        }
        forEachStrokeCell(g_editor.sculpt_.lastCell_, *local, applySculptCell);
        g_editor.sculpt_.lastCell_ = *local;
        refreshPendingSculptSets();
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(g_editor.sculpt_.target_);
        const auto cell = voxelSetCellOrigin(set, world) + *local;
        updateGhostShape(cell, cell, false);
        return;
    }
    const auto target =
        sculptTarget(g_editor.eraseMode_, g_editor.sculpt_.tool_ == SculptTool::PAINT, inverted);
    if (!target) {
        hideSculptGhost();
        return;
    }
    updateGhostShape(target->world_, target->world_, false);
    if (!pressed)
        return;
    g_editor.anim_.playing_ = false;
    g_editor.sculpt_.dragging_ = true;
    g_editor.sculpt_.erase_ = g_editor.eraseMode_;
    g_editor.sculpt_.paint_ = g_editor.sculpt_.tool_ == SculptTool::PAINT;
    g_editor.sculpt_.target_ = g_editor.editableVoxelSet_;
    g_editor.sculpt_.planeAxis_ = target->axis_;
    g_editor.sculpt_.planeSlice_ = target->local_[target->axis_];
    g_editor.sculpt_.planeOffset_ = target->planeOffset_;
    g_editor.sculpt_.lastCell_ = target->local_;
    g_editor.sculpt_.color_ = color;
    g_editor.sculpt_.bone_ = bone;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
    g_editor.sculpt_.visited_.assign(set.voxels_.size(), false);
    applySculptCell(target->local_);
    refreshPendingSculptSets();
}

std::size_t eraseEditorShape(const ShapePlacementProposal &proposal) {
    const auto entity = g_editor.editableVoxelSet_;
    if (authoringInteractionBlocked() || entity == IREntity::kNullEntity || !isEditable(entity))
        return 0;
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, entity);
    if (canonical == IREntity::kNullEntity)
        return 0;
    finishSculptStroke();
    auto &set = IREntity::getComponent<C_VoxelSetNew>(canonical);
    const auto low = IRMath::max(proposal.lower_, ivec3(0));
    const auto high =
        IRMath::min(proposal.lower_ + proposal.size_ - ivec3(1), set.size_ - ivec3(1));
    std::size_t changed = 0;
    IRMath::iterateAABB(low, high, [&](int x, int y, int z) {
        const ivec3 cell(x, y, z);
        const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
        const auto &voxel = set.authoredRecords()[flat];
        if (voxel.color_.alpha_ == 0 || !g_editor.layerManager_.isVisible(voxel.layer_id_) ||
            !primitiveShapeCell(proposal.shape_, cell - proposal.lower_, proposal.size_))
            return;
        // The cutter bounds this edit: mirrors and rotational groups must not
        // erase outside its preview or into another selected-part sibling.
        applyEditRaw(canonical, set, cell, flat, false, Color{}, 0);
        ++changed;
    });
    if (changed != 0) {
        g_editor.anim_.playing_ = false;
        commitStroke();
    }
    g_editor.documentStatus_ = "Shape erased " + std::to_string(changed) + " occupied cells.";
    return changed;
}

void updateShapePlacement(bool blocked) {
    auto &draft = g_editor.shapePlacement_;
    auto &panel = g_editor.shapesPanel_;
    hideSculptGhost();
    const bool press = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool release = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (blocked) {
        draft.cancel();
        return;
    }
    const auto request = panel.selection();
    const bool erase = panel.eraseMode();
    const auto entity = g_editor.editableVoxelSet_;
    if (erase && (entity == IREntity::kNullEntity || !isEditable(entity))) {
        draft.cancel();
        panel.showStatus("Select a part / use Local Edit");
        return;
    }
    if (g_editor.shapeEraseTarget_ != entity) {
        draft.cancel();
        g_editor.shapeEraseTarget_ = entity;
    }
    const auto editPlane = erase ? constructionPlane(entity) : std::nullopt;
    if (erase && !editPlane) {
        draft.cancel();
        return;
    }
    const auto plane = editPlane.value_or(editorStampPlane());
    const auto ray = IRRender::mouseWorldPos3DAtIsoDepthExact(0);
    const auto direction = IRRender::mouseWorldPos3DAtIsoDepthExact(3) - ray;
    std::optional<ivec3> bottom;
    float footprintPlaneOffset = .5f;
    if (erase) {
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
        if (draft.phase() == ShapePlacementPhase::FOOTPRINT) {
            bottom = pickSculptPlane(
                ray - plane.origin_,
                direction,
                plane.size_,
                2,
                draft.anchor().z,
                g_editor.shapeEraseFootprintPlaneOffset_
            );
        } else {
            const auto visibleHit = pickEditable();
            if (visibleHit && visibleHit->entity_ != entity &&
                draft.phase() == ShapePlacementPhase::HOVER) {
                draft.cancel();
                return;
            }
            const auto records = set.authoredRecords();
            const auto hit = IRPrefab::Picking::castGridRay(
                ray - plane.origin_,
                direction,
                set.size_,
                [&](ivec3 cell) {
                    const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
                    return voxel.color_.alpha_ != 0 &&
                           g_editor.layerManager_.isVisible(voxel.layer_id_);
                }
            );
            if (hit) {
                bottom = hit->cell_ - ivec3(0, 0, panel.placementHeight());
                // Keep the interaction plane at the clicked surface, even when
                // Above Floor shifts the cutter away from that surface. Moving
                // it to the cell center would change XY under a stationary ray.
                footprintPlaneOffset = (ray - plane.origin_ + direction * hit->rayT_).z - bottom->z;
                if (!panel.dragMode())
                    *bottom += ivec3(0, 0, (request.size_.z - 1) / 2);
            } else {
                bottom = pickSculptPlane(
                    ray - plane.origin_,
                    direction,
                    plane.size_,
                    2,
                    plane.size_.z - 1 - panel.placementHeight(),
                    .5f
                );
            }
        }
    } else {
        const auto elevatedOrigin = plane.origin_ - vec3(0, 0, panel.placementHeight());
        const auto local = pickSculptPlane(
            ray - elevatedOrigin,
            direction,
            plane.size_,
            2,
            plane.size_.z - 1,
            .5f
        );
        if (local)
            bottom = ivec3(elevatedOrigin) + *local;
    }
    const auto commit = [&]() {
        const auto proposal = *draft.proposal();
        if (erase) {
            const auto count = eraseEditorShape(proposal);
            panel.showStatus("Erased " + std::to_string(count) + " cells / click again");
        } else {
            const auto pivot =
                vec3(proposal.lower_) - anchorOffset(EntityAnchor::CENTER, proposal.size_);
            finishPartEdits();
            const bool placed = spawnEditorShape(proposal.shape_, proposal.size_, pivot);
            panel.showStatus(placed ? "Placed / click again" : "Cannot place: see status");
        }
        draft.cancel();
    };
    if (!panel.dragMode()) {
        if (!bottom) {
            draft.cancel();
            return;
        }
        draft.hover(request.shape_, request.size_, *bottom);
        if (press)
            commit();
        return;
    }
    const vec2 pointer = IRInput::getMousePosition();
    if (draft.phase() == ShapePlacementPhase::HEIGHT) {
        const auto base = vec3(draft.proposal()->lower_) + (erase ? plane.origin_ : vec3(0));
        const int previousHeight = draft.proposal()->size_.z;
        draft.sizeHeight(verticalVoxelDragDelta(base, pointer - draft.releasePointer()), erase);
        if (draft.proposal()->size_.z != previousHeight)
            panel.showStatus(
                "Height " + std::to_string(draft.proposal()->size_.z) +
                (erase ? " / click to erase" : " / click to place")
            );
        if (press)
            commit();
        return;
    }
    if (!bottom) {
        draft.cancel();
        return;
    }
    if (draft.phase() == ShapePlacementPhase::HOVER) {
        draft.hover(request.shape_, ivec3(1), *bottom);
        if (!press)
            return;
        if (erase)
            g_editor.shapeEraseFootprintPlaneOffset_ = footprintPlaneOffset;
        draft.beginFootprint(request.shape_, *bottom);
    }
    const auto previousSize = draft.proposal()->size_;
    draft.sizeFootprint(*bottom);
    const auto size = draft.proposal()->size_;
    if (size != previousSize)
        panel.showStatus("Base " + std::to_string(size.x) + " x " + std::to_string(size.y));
    if (release) {
        draft.finishFootprint(pointer);
        panel.showStatus(erase ? "Move up/down / click to erase" : "Move up / click to set height");
    }
}

void activateSculptButton(std::size_t i) {
    finishSculptStroke();
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.sculpt_.feedback_.clear();
    g_editor.shapePlacement_.cancel();
    if (const auto tool = kSculptButtons[i].tool_) {
        g_editor.shapesPanel_.setVisible(false);
        g_editor.sculpt_.tool_ = *tool;
        g_editor.eraseMode_ = i == 1;
        g_editor.classPaintMode_ = false;
        g_editor.bonePaint_.active_ = false;
        g_editor.sculpt_.showGrid_ = true;
        g_editor.loftTool_.active_ = false;
    } else if (i == 5) {
        addEditorVoxelPart();
    } else if (i == 6) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(false);
    } else if (i == 7) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(true);
    } else if (i == 8) {
        g_editor.sculpt_.showGrid_ = !g_editor.sculpt_.showGrid_;
    } else if (i == 11) {
        if (!g_editor.shapesPanel_.visible() && g_editor.localEdit_.active())
            g_editor.eraseMode_ = true;
        g_editor.shapesPanel_.setEraseMode(g_editor.eraseMode_);
        g_editor.shapesPanel_.setVisible(!g_editor.shapesPanel_.visible());
        g_editor.classPaintMode_ = false;
        g_editor.bonePaint_.active_ = false;
        g_editor.loftTool_.active_ = false;
    }
}

void updateSculptToolbar() {
    for (std::size_t i = 0; i < g_editor.sculpt_.buttons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(g_editor.sculpt_.buttons_[i]))
            IRCommand::invokeAction(kSculptToolbarActions[i].id_);
    }
    auto &panel = g_editor.shapesPanel_;
    panel.setEraseMode(g_editor.eraseMode_);
    const bool previousDrag = panel.dragMode();
    const auto request = panel.update();
    if (panel.eraseMode() != g_editor.eraseMode_ || panel.dragMode() != previousDrag) {
        g_editor.shapePlacement_.cancel();
        g_editor.eraseMode_ = panel.eraseMode();
    }
    if (panel.visible() && !panel.eraseMode() && g_editor.localEdit_.active()) {
        closeLocalPartEdit();
        g_editor.workspace_ = Workspace::SCULPT;
        g_editor.shapePlacement_.cancel();
    }
    if (request) {
        finishSculptStroke();
        if (panel.eraseMode()) {
            const auto entity = g_editor.editableVoxelSet_;
            if (entity != IREntity::kNullEntity && isEditable(entity)) {
                const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
                auto lower = (set.size_ - request->size_) / 2;
                lower.z = set.size_.z - request->size_.z - panel.placementHeight();
                const auto count = eraseEditorShape({request->shape_, request->size_, lower});
                panel.showStatus("Erased " + std::to_string(count) + " cells / Undo available");
            } else
                panel.showStatus("Select a part / use Local Edit");
        } else {
            finishPartEdits();
            const bool spawned = spawnEditorShape(request->shape_, request->size_);
            panel.showStatus(
                spawned ? "Part created / Undo available" : "Not created: see status above"
            );
        }
        g_editor.shapePlacement_.cancel();
    }
    int active = -1;
    if (!g_editor.bonePaint_.active_ && !g_editor.classPaintMode_ && !g_editor.loftTool_.active_) {
        for (std::size_t i = 0; i < g_editor.sculpt_.buttons_.size(); ++i) {
            if (kSculptButtons[i].tool_ == g_editor.sculpt_.tool_ &&
                (g_editor.sculpt_.tool_ != SculptTool::BRUSH || (i == 1) == g_editor.eraseMode_)) {
                active = static_cast<int>(i);
                break;
            }
        }
    }
    if (g_editor.shapesPanel_.visible())
        active = 11;
    if (active != g_editor.sculpt_.highlightedButton_) {
        if (g_editor.sculpt_.highlightedButton_ >= 0)
            IRPrefab::Widget::setButtonLabel(
                g_editor.sculpt_.buttons_[g_editor.sculpt_.highlightedButton_],
                kSculptButtons[g_editor.sculpt_.highlightedButton_].label_
            );
        if (active >= 0)
            IRPrefab::Widget::setButtonLabel(
                g_editor.sculpt_.buttons_[active],
                "[" + std::string(kSculptButtons[active].label_) + "]"
            );
        g_editor.sculpt_.highlightedButton_ = active;
    }
}

void updateHierarchyPanel() {
    if (auto edit = g_editor.hierarchy_.update(g_editor.entityScene_)) {
        const auto replay = [edit = *edit](bool redo) {
            const auto result = applyReparentEdit(g_editor.entityScene_, edit, redo);
            if (!result.ok_) {
                g_editor.hierarchy_.showError(result.error_);
                IR_LOG_ERROR("Cannot restore parent: {}", result.error_);
            }
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        };
        IRVoxelEditor::pushDocumentUndo(
            {"REPARENT PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
        );
        selectEditorPart(g_editor.entityScene_.selectedIndex());
    }
}

void finishPartEdits() {
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        const auto after = snapshotPartTransform(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.transformGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartTransform(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                refreshRecipeHandles();
            };
            IRVoxelEditor::pushDocumentUndo(
                {"TRANSFORM PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        const auto after = snapshotPartLodBand(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.lodGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartLodBand(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                syncLodBandSliders();
            };
            IRVoxelEditor::pushDocumentUndo(
                {"PART LOD BAND", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
}

bool cancelPartEdits() {
    bool cancelled = false;
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        applyPartTransform(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.transformGesture_.cancel();
        auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
            g_editor.gizmoDragSystem_
        );
        drag->dragHandle_ = IREntity::kNullEntity;
        refreshRecipeHandles();
        cancelled = true;
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        applyPartLodBand(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.lodGesture_.cancel();
        syncLodBandSliders();
        cancelled = true;
    }
    g_editor.suppressPartGesture_ = g_editor.suppressPartGesture_ || cancelled;
    g_editor.arrayPreviewRefresh_ = g_editor.arrayPreviewRefresh_ || cancelled;
    return cancelled;
}

void updatePartTransformHistory() {
    const auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
        g_editor.gizmoDragSystem_
    );
    if (drag->dragHandle_ == IREntity::kNullEntity) {
        if (g_editor.transformGesture_.active())
            finishPartEdits();
        return;
    }
    g_editor.arrayPreviewRefresh_ = true;
    if (g_editor.transformGesture_.active())
        return;
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ != drag->dragAnchor_)
            continue;
        auto before = IREntity::getComponent<C_LocalTransform>(part.entity_);
        before.translation_ = drag->dragStartAnchorPos_;
        before.rotation_ = drag->dragStartAnchorRot_;
        g_editor.transformGesture_.begin(part.id_, before);
        break;
    }
}

// Loft mask cell colors. Painted onto the GUI canvas by
// IRRender::drawMaskGridOntoCanvas in the EditorLoftRender system.
constexpr Color kLoftCellOn{180, 220, 180, 230};
constexpr Color kLoftCellOff{35, 38, 48, 220};

// Place voxels in the editable set wherever both loft masks agree (CSG
// intersection). Works entirely in local voxel indices: mask[x + z*sizeX]
// is true when the front (XZ) profile includes column x at height z, and
// mask[y + z*sizeY] when the side (YZ) profile includes column y at z.
// The masks are indexed at the scene size's stride, so a set of any other
// extent is refused: read at that set's stride, a painted cell would land in a
// different column. Returns whether the stamp ran.
bool applyLoft(Color color) {
    if (g_editor.editableVoxelSet_ == IREntity::kNullEntity)
        return false;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
    if (set.size_ != g_editor.editableSceneSize_) {
        IR_LOG_WARN(
            "Loft works on a {}x{}x{} set; the selected part is {}x{}x{}. Nothing stamped.",
            g_editor.editableSceneSize_.x,
            g_editor.editableSceneSize_.y,
            g_editor.editableSceneSize_.z,
            set.size_.x,
            set.size_.y,
            set.size_.z
        );
        return false;
    }
    const int sx = set.size_.x;
    const int sy = set.size_.y;
    const int sz = set.size_.z;
    if (static_cast<int>(g_editor.loftTool_.maskXZ_.size()) < sx * sz)
        return false;
    if (static_cast<int>(g_editor.loftTool_.maskYZ_.size()) < sy * sz)
        return false;
    IRMath::apply3DMaskIntersection(
        g_editor.loftTool_.maskXZ_,
        {sx, sz},
        g_editor.loftTool_.maskYZ_,
        sy,
        [&](int x, int y, int z) {
            const int flat = IRMath::index3DtoIndex1D({x, y, z}, set.size_);
            if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels_.size())
                return;
            applyEdit(
                g_editor.editableVoxelSet_,
                set,
                {x, y, z},
                static_cast<std::size_t>(flat),
                true,
                color
            );
        }
    );
    commitStroke();
    return true;
}

// Copy the editable target's live voxels into frames_[idx].voxels_.
// No-op when the editable target is not yet initialized (initCommands
// runs before initEntities, so command callbacks may fire before the
// editable set exists — guard rather than crash).
void snapshotLiveToFrame(int idx) {
    finishSculptStroke();
    if (g_editor.entitySceneMode_ || g_editor.editableVoxelSet_ == IREntity::kNullEntity)
        return;
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
    g_editor.anim_.frames_[idx].voxels_.assign(vs.voxels_.begin(), vs.voxels_.end());
}

// Copy frames_[idx].voxels_ into the editable target's live voxels.
// A size mismatch — fresh-blank frame inserted by addBlankFrame whose
// voxels_ has never been populated — fills the live voxels with
// transparent cells instead.
void loadFrameToLive(int idx) {
    if (g_editor.entitySceneMode_ || g_editor.editableVoxelSet_ == IREntity::kNullEntity)
        return;
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
    auto &nf = g_editor.anim_.frames_[idx];
    if (nf.voxels_.size() == vs.voxels_.size()) {
        std::copy(nf.voxels_.begin(), nf.voxels_.end(), vs.voxels_.begin());
    } else {
        C_Voxel blank{Color{0, 0, 0, 0}};
        std::fill(vs.voxels_.begin(), vs.voxels_.end(), blank);
    }
    // Both branches write the raw `voxels_` span, so the set's derived state has
    // to be rebuilt for the arriving frame — the same contract every edit path
    // here already honours through commitStroke and history replay
    // (engine/prefabs/irreden/voxel/CLAUDE.md).
    //
    // The load-bearing half is the pool's active mask. It mirrors
    // `color_.alpha_ != 0`, it is what `c_voxel_visibility_compact` reads
    // *instead of* alpha, and it lives in the pool rather than in the
    // voxel records — so copying records updates alpha and leaves the mask
    // describing the frame that just left. A step then renders a blend of the
    // two poses: cells the departing frame had inactive stay culled however live
    // the arriving frame says they are. Every alpha-reading check still passes,
    // which is why the bird session asserts the mask directly: a wingless
    // frame 1 passes every alpha check and fails only the mask check.
    vs.resyncAfterRawEdits();
}

void addAnimationFrame() {
    if (!canEditAnimationFrames())
        return;
    markDocumentEdited();
    snapshotLiveToFrame(g_editor.anim_.activeFrame_);
    g_editor.anim_.addBlankFrame();
    auto &contexts = g_editor.frameUndoContexts_;
    contexts.insert(
        contexts.begin() + g_editor.anim_.activeFrame_,
        IRPrefab::Undo::createContext()
    );
    IRPrefab::Undo::selectContext(contexts[g_editor.anim_.activeFrame_]);
    loadFrameToLive(g_editor.anim_.activeFrame_);
    IR_LOG_INFO(
        "Added blank frame {} / {}",
        g_editor.anim_.activeFrame_ + 1,
        g_editor.anim_.frameCount()
    );
}

void duplicateAnimationFrame() {
    if (!canEditAnimationFrames())
        return;
    markDocumentEdited();
    snapshotLiveToFrame(g_editor.anim_.activeFrame_);
    g_editor.anim_.duplicateCurrentFrame();
    auto &contexts = g_editor.frameUndoContexts_;
    contexts.insert(
        contexts.begin() + g_editor.anim_.activeFrame_,
        IRPrefab::Undo::createContext()
    );
    IRPrefab::Undo::selectContext(contexts[g_editor.anim_.activeFrame_]);
    IR_LOG_INFO(
        "Duplicated frame {} / {}",
        g_editor.anim_.activeFrame_ + 1,
        g_editor.anim_.frameCount()
    );
}

// Snapshot the live voxels into the active frame, then load frame
// `frameIndex` into the live target. Out-of-range and same-frame are
// no-ops. Selects the frame's history context so undo reaches only into the
// active frame.
void switchToFrame(int frameIndex) {
    if (!canEditAnimationFrames())
        return;
    if (frameIndex < 0 || frameIndex >= g_editor.anim_.frameCount())
        return;
    if (frameIndex == g_editor.anim_.activeFrame_)
        return;

    snapshotLiveToFrame(g_editor.anim_.activeFrame_);
    g_editor.anim_.activeFrame_ = frameIndex;
    loadFrameToLive(frameIndex);
    if (frameIndex < static_cast<int>(g_editor.frameUndoContexts_.size())) {
        IRPrefab::Undo::selectContext(g_editor.frameUndoContexts_[frameIndex]);
    }

    // Mirror the new frame index onto the scrubber widget (keyboard nav).
    if (g_editor.scrubberSlider_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setSliderValue(g_editor.scrubberSlider_, static_cast<float>(frameIndex));
    }

    IR_LOG_INFO(
        "Frame: {} / {}  [{}  {:.0f} FPS]",
        g_editor.anim_.activeFrame_ + 1,
        g_editor.anim_.frameCount(),
        g_editor.anim_.playing_ ? "PLAYING" : "PAUSED",
        g_editor.anim_.fps_
    );
}

// --- Skeletal joint authoring + FK posing -------------
//
// One rig per editor session: a rig-root entity carrying C_Skeleton, with
// joint entities parented under it via CHILD_OF. Each joint carries C_Joint
// and the engine's C_LocalTransform; an orange JOINT_MARKER sphere
// (IRPrefab::Gizmo::createJointMarker), a translate gizmo for placement, and
// a rotate gizmo for FK posing — all anchored to the joint itself. The index
// of a joint in C_Skeleton.joints_ IS its bone_id; bindPose_ is kept parallel.
// The "active" joint is the parent for the next add (B); R starts a fresh
// chain off the rig root.
//
// Placement vs posing: a TRANSLATE_ARROW drag on a joint is
// authoring — bindPose_ recaptures at gesture end so the bind tracks the
// authored rest. A ROTATE_RING drag is FK posing — GIZMO_DRAG writes the
// joint's C_LocalTransform.rotation_, PROPAGATE_TRANSFORM composes the
// chain, and UPDATE_JOINT_MATRICES skins the rig's voxels live; the bind is
// deliberately NOT recaptured, so the deformation stays visible. T captures
// the current pose as the new bind explicitly (skin matrices → identity).

// Local offset of each newly-added joint from its parent (refined by drag).
// Clears the 8-unit translate arrows (shaft 6 + head 2) so one joint's +X
// handle doesn't pierce the next joint in a default-spawned chain.
constexpr vec3 kJointSpawnLocalOffset{10.0f, 0.0f, 0.0f};
// Where a freshly-created rig root sits — clear of the editable scene
// (x,y ∈ [-8,8]) AND the perimeter gizmo-reference row (y = ±12) so the
// starter chain's handles don't overlap the showcase gizmos' hover targets,
// while staying inside the lit band around the scene (further out the
// sun-shadow / light volume coverage ends and markers read near-black).
constexpr vec3 kJointRigOrigin{-12.0f, 16.0f, -4.0f};

void disableJointAuthoringForLocalEdit() {
    g_editor.jointTool_.active_ = false;
}

bool hasRigForCompositeConversion() {
    return !g_editor.jointTool_.parentIdx_.empty();
}

// Ensures the session's rig-root entity (the C_Skeleton owner) exists,
// creating it at kJointRigOrigin on first use. Joints parent under it.
IREntity::EntityId ensureRigRoot() {
    if (g_editor.jointTool_.rigRoot_ == IREntity::kNullEntity) {
        g_editor.jointTool_.rigRoot_ =
            IREntity::createEntity(C_LocalTransform{kJointRigOrigin}, C_Skeleton{});
    }
    return g_editor.jointTool_.rigRoot_;
}

// Recomputes C_Skeleton.bindPose_ from each joint's live C_LocalTransform,
// folding the parent chain with the same sqtCompose convention
// SYSTEM_PROPAGATE_TRANSFORM uses — so a joint left at rest has
// C_WorldTransform == bindPose_[i] and IRPrefab::Skeleton::skinMatrix returns
// identity at the bind pose. joints_ is in creation order, so a parent's bind
// slot is always resolved before its children's.
void recomputeJointBindPose() {
    markDocumentEdited();
    if (g_editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return;
    auto &skeleton = IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_);
    IR_ASSERT(
        g_editor.jointTool_.parentIdx_.size() == skeleton.joints_.size(),
        "parentIdx_ / joints_ size mismatch"
    );
    const std::size_t count = skeleton.joints_.size();
    skeleton.bindPose_.assign(count, IRMath::SQT{});
    for (std::size_t i = 0; i < count; ++i) {
        const auto &local = IREntity::getComponent<C_LocalTransform>(skeleton.joints_[i]);
        const IRMath::SQT localSqt{local.scale_, local.rotation_, local.translation_};
        const int parent = g_editor.jointTool_.parentIdx_[i];
        skeleton.bindPose_[i] =
            (parent < 0) ? localSqt : IRMath::sqtCompose(skeleton.bindPose_[parent], localSqt);
    }
}

// True when `entity` is one of the session rig's joints (the drag anchor of
// a per-joint gizmo handle). O(joints) scan — called once per drag release.
bool isRigJoint(IREntity::EntityId entity) {
    if (entity == IREntity::kNullEntity || g_editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return false;
    const auto &joints = IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_).joints_;
    return std::find(joints.begin(), joints.end(), entity) != joints.end();
}

// "Set current pose as bind": capture every joint's live local
// transform chain into bindPose_. The posed shape becomes the new rest —
// skin matrices return to identity and the rig's voxels relax in place.
void setCurrentPoseAsBind() {
    if (g_editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return;
    recomputeJointBindPose();
    IR_LOG_INFO("Bind pose captured from the current pose (skin matrices -> identity).");
}

// Spawns one joint parented to the active joint (or the rig root when none /
// after R), appends it to C_Skeleton.joints_ (its index is the bone_id),
// refreshes the parallel bind pose, and makes it the new active joint. The
// joint renders as an orange sphere and carries a translate gizmo anchored to
// itself for placement.
IREntity::EntityId addJointAuthored() {
    const IREntity::EntityId rigRoot = ensureRigRoot();
    const int parentIdx = g_editor.jointTool_.activeJointIdx_;
    const IREntity::EntityId parentEntity =
        (parentIdx < 0) ? rigRoot : IREntity::getComponent<C_Skeleton>(rigRoot).joints_[parentIdx];

    // Structural changes — spawn the joint and its marker/gizmo children
    // first, then re-fetch C_Skeleton so the stored reference can't dangle if
    // any createEntity reshuffled the rig root's archetype storage.
    const IREntity::EntityId joint =
        IREntity::createEntity(C_LocalTransform{kJointSpawnLocalOffset}, C_Joint{});
    IREntity::setParent(joint, parentEntity);
    // Orange JOINT_MARKER sphere (hover-highlight + xray silhouette + the
    // screen-space size pass), per-joint translate arrows for placement, and
    // per-joint rotate rings for FK posing — every drag mutates the
    // joint's own C_LocalTransform (translation vs rotation by handle kind).
    IRPrefab::Gizmo::createJointMarker(joint);
    IRPrefab::Gizmo::createTranslateGizmoForAnchor(joint);
    IRPrefab::Gizmo::createRotateGizmoForAnchor(joint);

    auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
    skeleton.joints_.push_back(joint);
    g_editor.jointTool_.parentIdx_.push_back(parentIdx);
    markDocumentEdited();
    g_editor.jointTool_.activeJointIdx_ = static_cast<int>(skeleton.joints_.size()) - 1;
    recomputeJointBindPose();

    IR_LOG_INFO(
        "Joint added: bone {} (parent bone {})",
        g_editor.jointTool_.activeJointIdx_,
        parentIdx
    );
    return joint;
}

// Starts a fresh bone chain: the next B-add parents to the rig root rather
// than chaining off the last-added joint.
void resetJointChain() {
    g_editor.jointTool_.activeJointIdx_ = -1;
    IR_LOG_INFO("Joint chain reset — next joint parents to the rig root.");
}

// Author a short starter chain so the feature is visible on launch and in
// auto-screenshots, mirroring the perimeter gizmo references in initEntities.
//
// This also rigs the chain with a skinned voxel bar (the FK verification
// vehicle): a 31×3×3 bar on the rig root, painted one bone per third by
// nearest joint. UPDATE_JOINT_MATRICES allocates the skeleton's slot block on
// its first tick and auto-seeds the per-voxel bone→slot indices, so
// dragging a rotate ring on a mid-chain joint visibly bends the bar live.
void seedDemoSkeleton() {
    const IREntity::EntityId rigRoot = ensureRigRoot();
    g_editor.jointTool_.activeJointIdx_ = -1;
    addJointAuthored();
    addJointAuthored();
    addJointAuthored();

    // Center the chain in the bar's 3×3 cross-section: the bar's local
    // coords span y,z ∈ [0..2], so lift the first joint to (10,1,1) and the
    // chained joints (+10 x each) follow on the y=1,z=1 line through the
    // bar. Re-capture the bind so the lifted chain is the rest pose.
    {
        auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
        auto &firstLocal = IREntity::getComponent<C_LocalTransform>(skeleton.joints_[0]);
        firstLocal.translation_ = vec3(10.0f, 1.0f, 1.0f);
        recomputeJointBindPose();
    }

    // The skinned bar: local x ∈ [0..30] spans the joints at x = 10/20/30.
    // Painted per-segment colors make each bone's span legible while posing.
    IREntity::setComponent(rigRoot, C_VoxelSetNew{ivec3(31, 3, 3), Color{210, 160, 110, 255}});
    IREntity::setComponent(rigRoot, C_EditorReference{});
    auto &voxelSet = IREntity::getComponent<C_VoxelSetNew>(rigRoot);
    const auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
    constexpr Color kBoneSegmentColors[] = {
        Color{220, 130, 110, 255},
        Color{130, 200, 120, 255},
        Color{120, 150, 220, 255},
    };
    for (std::size_t i = 0; i < voxelSet.voxels_.size(); ++i) {
        // Nearest joint along the chain axis owns the voxel.
        const float x = voxelSet.positions_[i].pos_.x;
        std::uint8_t bone = 0;
        float best = IRMath::abs(x - skeleton.bindPose_[0].translation_.x);
        for (std::uint8_t j = 1; j < skeleton.joints_.size(); ++j) {
            const float d = IRMath::abs(x - skeleton.bindPose_[j].translation_.x);
            if (d < best) {
                best = d;
                bone = j;
            }
        }
        voxelSet.voxels_[i].bone_id_ = bone;
        voxelSet.voxels_[i].color_ = kBoneSegmentColors[bone];
    }
    voxelSet.markPoolRecordsChanged();
}

void destroyWidgetPager(
    IREntity::EntityId &previous, IREntity::EntityId &next, IREntity::EntityId &label
) {
    for (IREntity::EntityId *pager : {&previous, &next, &label}) {
        if (*pager != IREntity::kNullEntity)
            IREntity::destroyEntity(*pager);
        *pager = IREntity::kNullEntity;
    }
}

void destroyRecipePager() {
    destroyWidgetPager(
        g_editor.recipePagePrevBtn_,
        g_editor.recipePageNextBtn_,
        g_editor.recipePageLabel_
    );
}

// The step a RECIPES slider nudges and Ctrl-snaps by for @p param: the
// declared lattice, one unit for an INT, else the slider default of a
// hundredth of the range.
float recipeParamSliderStep(const RecipeParam &param) {
    if (param.step_)
        return *param.step_;
    if (param.type_ == RecipeParamType::INT)
        return 1.0f;
    return (param.max_ - param.min_) / 100.0f;
}

void bindRecipeSliders() {
    const std::vector<ModuleRecipe> &recipes = g_editor.moduleHost_.recipes();
    const bool valid =
        g_editor.slidersRecipe_ >= 0 && g_editor.slidersRecipe_ < static_cast<int>(recipes.size());
    const int first = g_editor.recipeParamPage_ * kRecipeParamRowsPerPage;
    for (int i = 0; i < kRecipeParamRowsPerPage; ++i) {
        auto &slider = IREntity::getComponent<C_WidgetSlider>(g_editor.recipeSliders_[i]);
        const bool used =
            valid &&
            first + i <
                static_cast<int>(
                    recipes[static_cast<std::size_t>(g_editor.slidersRecipe_)].params_.size()
                );
        if (used) {
            const RecipeParam &param = recipes[static_cast<std::size_t>(g_editor.slidersRecipe_)]
                                           .params_[static_cast<std::size_t>(first + i)];
            slider.label_ = param.name_;
            slider.minValue_ = param.min_;
            slider.maxValue_ = param.max_;
            slider.step_ = recipeParamSliderStep(param);
            IRPrefab::Widget::setSliderValue(
                slider,
                g_editor.recipeParamValues_[static_cast<std::size_t>(first + i)]
            );
        } else {
            slider.label_.clear();
            slider.minValue_ = 0.0f;
            slider.maxValue_ = 1.0f;
            slider.currentValue_ = 0.0f;
        }
        IRPrefab::Widget::setDisabled(g_editor.recipeSliders_[i], !used);
    }
}

// Copies the visible rows into the full value vector, snapping a stepped
// FLOAT row's slider onto its lattice first so the readout, the vector and
// APPLY hold the same value whatever moved the thumb.
void syncVisibleRecipeSliderValues() {
    if (g_editor.slidersRecipe_ < 0 ||
        g_editor.slidersRecipe_ >= static_cast<int>(g_editor.moduleHost_.recipes().size()))
        return;
    const std::vector<RecipeParam> &params =
        g_editor.moduleHost_.recipes()[static_cast<std::size_t>(g_editor.slidersRecipe_)].params_;
    const int first = g_editor.recipeParamPage_ * kRecipeParamRowsPerPage;
    for (int i = 0; i < kRecipeParamRowsPerPage &&
                    first + i < static_cast<int>(g_editor.recipeParamValues_.size());
         ++i) {
        const std::size_t index = static_cast<std::size_t>(first + i);
        auto &slider = IREntity::getComponent<C_WidgetSlider>(g_editor.recipeSliders_[i]);
        slider.currentValue_ = recipeParamLatticeValue(params[index], slider.currentValue_);
        g_editor.recipeParamValues_[index] = slider.currentValue_;
    }
}

// Points the parameter sliders at recipe @p recipeIndex and seeds its complete
// value vector from the recipe defaults. -1 disables all rows.
void configureRecipeSliders(int recipeIndex) {
    destroyRecipePager();
    g_editor.slidersRecipe_ = recipeIndex;
    g_editor.recipeParamPage_ = 0;
    g_editor.recipeParamValues_.clear();
    const std::vector<ModuleRecipe> &recipes = g_editor.moduleHost_.recipes();
    if (recipeIndex >= 0 && recipeIndex < static_cast<int>(recipes.size())) {
        const ModuleRecipe &recipe = recipes[static_cast<std::size_t>(recipeIndex)];
        for (const RecipeParam &param : recipe.params_)
            g_editor.recipeParamValues_.push_back(param.default_);
        const int pageCount = recipeParamPageCount(static_cast<int>(recipe.params_.size()));
        if (pageCount > 1) {
            g_editor.recipePagePrevBtn_ =
                IRPrefab::Widget::makeButton(kRecipePagePrevPos, kRecipePageButtonSize, "<");
            g_editor.recipePageNextBtn_ =
                IRPrefab::Widget::makeButton(kRecipePageNextPos, kRecipePageButtonSize, ">");
            g_editor.recipePageLabel_ =
                IRPrefab::Widget::makeLabel(kRecipePageLabelPos, "1/" + std::to_string(pageCount));
            IRPrefab::Widget::setDisabled(g_editor.recipePagePrevBtn_, true);
        }
    }
    g_editor.docks_.attach("recipes", g_editor.recipePagePrevBtn_);
    g_editor.docks_.attach("recipes", g_editor.recipePageNextBtn_);
    g_editor.docks_.attach("recipes", g_editor.recipePageLabel_);
    bindRecipeSliders();
}

// The registered recipe @p binding names, with its index, or null.
const ModuleRecipe *bindingRecipe(const PartRecipeBinding &binding, std::size_t &index) {
    const auto &recipes = g_editor.moduleHost_.recipes();
    const auto found = std::find_if(recipes.begin(), recipes.end(), [&](const auto &recipe) {
        return recipe.name_ == binding.recipe_;
    });
    if (found == recipes.end())
        return nullptr;
    index = static_cast<std::size_t>(found - recipes.begin());
    return &*found;
}

const ModuleRecipe *boundRecipe(const EditorPart &part, std::size_t &index) {
    return part.recipeBinding_ ? bindingRecipe(*part.recipeBinding_, index) : nullptr;
}

void syncRecipeSliders(const PartRecipeBinding &binding, RecipeSliderSync sync) {
    if (sync == RecipeSliderSync::NONE || g_editor.recipesPanel_ == IREntity::kNullEntity)
        return;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipeDefinition = bindingRecipe(binding, recipeIndex);
    if (recipeDefinition == nullptr)
        return;
    const int recipe = static_cast<int>(recipeIndex);
    if (sync == RecipeSliderSync::IF_SHOWN && g_editor.slidersRecipe_ != recipe)
        return;
    // updateRecipesPanel resets the sliders whenever the list selection and
    // g_editor.slidersRecipe_ differ, so both move together.
    IRPrefab::Widget::setListSelectedIndex(g_editor.recipeList_, recipe);
    if (g_editor.slidersRecipe_ != recipe)
        configureRecipeSliders(recipe);
    g_editor.recipeParamValues_.clear();
    g_editor.recipeParamValues_.reserve(recipeDefinition->params_.size());
    for (std::size_t i = 0; i < recipeDefinition->params_.size(); ++i) {
        g_editor.recipeParamValues_.push_back(
            i < binding.values_.size() ? binding.values_[i] : recipeDefinition->params_[i].default_
        );
    }
    bindRecipeSliders();
}

// Sets the binding of the part whose id is @p partId, if it still exists, and
// re-places the handles. The sliders follow only for the selected part.
void setPartBinding(
    const std::string &partId,
    const std::optional<PartRecipeBinding> &binding,
    RecipeSliderSync sync
) {
    EditorPart *part = g_editor.entityScene_.findPart(partId);
    if (part == nullptr)
        return;
    part->recipeBinding_ = binding;
    if (binding && part == g_editor.entityScene_.selectedPart())
        syncRecipeSliders(*binding, sync);
    refreshRecipeHandles();
}

// Recipe @p recipeIndex's in-bounds cells in @p set at @p values under
// @p mask, or false with the failure logged.
bool evaluateRecipeCells(
    std::size_t recipeIndex,
    const std::vector<float> &values,
    const std::vector<RecipeClassMaskEntry> &mask,
    const C_VoxelSetNew &set,
    std::vector<RecipeCell> &cells
) {
    std::string error;
    if (!g_editor.moduleHost_.evaluate(recipeIndex, values, set.size_, mask, cells, error)) {
        IR_LOG_ERROR("Recipe evaluation failed: {}", error);
        return false;
    }
    std::erase_if(cells, [&set](const RecipeCell &cell) {
        const ivec3 local = cell.local_;
        return local.x < 0 || local.x >= set.size_.x || local.y < 0 || local.y >= set.size_.y ||
               local.z < 0 || local.z >= set.size_.z;
    });
    return true;
}

// Replaces the cells @p binding's recipe makes at its values with the ones it
// makes at @p newValues, in the pending stroke: a cell only the old values
// made is cleared, and every new cell is written with the colour rule of the
// APPLY that bound it. Resyncs the set, so a held drag shows each frame's shape.
bool reapplyRecipe(
    IREntity::EntityId voxelSetEntity,
    std::size_t recipeIndex,
    const PartRecipeBinding &binding,
    const std::vector<float> &newValues
) {
    auto &set = IREntity::getComponent<C_VoxelSetNew>(voxelSetEntity);
    std::vector<RecipeCell> oldCells;
    std::vector<RecipeCell> newCells;
    if (!evaluateRecipeCells(recipeIndex, binding.values_, binding.mask_, set, oldCells) ||
        !evaluateRecipeCells(recipeIndex, newValues, binding.mask_, set, newCells))
        return false;
    const auto edits = planRecipeReapply(
        oldCells,
        newCells,
        set.authoredRecords(),
        set.size_,
        binding.fallbackColor_,
        binding.fallbackColor_
    );
    if (!edits)
        return false;
    for (const RecipeReapplyEdit &edit : *edits)
        applyEditRaw(voxelSetEntity, set, edit.local_, edit.flat_, edit.place_, edit.color_, 0);
    set.resyncAfterAuthoredEdits();
    return true;
}

// Recipe handles: drawn for the selected part's binding while transform mode
// is on. A handle is a gizmo handle GIZMO_DRAG never drags (null anchor);
// GIZMO_HOVER flags it from the entity-id readback and updateRecipeHandleDrag
// runs the gesture.
constexpr Color kRecipeHandleColor{235, 90, 200, 255};

void setPartGizmoClearance(IREntity::EntityId part, float clearance) {
    IREntity::forEachComponent<C_GizmoHandle>([&](IREntity::EntityId, C_GizmoHandle &handle) {
        if (handle.anchorEntity_ == part)
            handle.viewClearance_ = clearance;
    });
}

const EditorPart *recipeHandlePart() {
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ == g_editor.recipeHandles_.part_)
            return &part;
    }
    return nullptr;
}

// Ends the drag in progress, committing what it changed as one undo record.
void endRecipeHandleDrag() {
    RecipeHandleState &state = g_editor.recipeHandles_;
    if (state.dragHandle_ < 0)
        return;
    const int handle = state.dragHandle_;
    state.dragHandle_ = -1;
    const EditorPart *part = g_editor.entityScene_.findPart(state.dragPartId_);
    if (part == nullptr || !part->recipeBinding_) {
        g_editor.pendingStroke_.clear();
        return;
    }
    const PartRecipeBinding after = *part->recipeBinding_;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = bindingRecipe(after, recipeIndex);
    if (recipe == nullptr || recipeIndex != state.recipe_) {
        g_editor.pendingStroke_.clear();
        return;
    }
    const RecipeHandle &declared = recipe->handles_[static_cast<std::size_t>(handle)];
    IR_LOG_INFO(
        "recipe_handle_released handle={} raw=({:.3f},{:.3f},{:.3f})",
        declared.name_,
        state.dragRawPoint_.x,
        state.dragRawPoint_.y,
        state.dragRawPoint_.z
    );
    if (after.values_ == state.pressValues_ && g_editor.pendingStroke_.empty())
        return;
    PartRecipeBinding before = after;
    before.values_ = state.pressValues_;
    commitStroke(
        true,
        RecipeBindingChange{state.dragPartId_, std::move(before), after, RecipeSliderSync::IF_SHOWN}
    );
}

void destroyRecipeHandles() {
    endRecipeHandleDrag();
    for (IREntity::EntityId entity : g_editor.recipeHandles_.entities_) {
        if (entity != IREntity::kNullEntity)
            IREntity::destroyEntity(entity);
    }
    if (const EditorPart *part = recipeHandlePart())
        setPartGizmoClearance(part->entity_, g_editor.entityScene_.partViewClearance(*part));
    g_editor.recipeHandles_.entities_.clear();
    g_editor.recipeHandles_.points_.clear();
    g_editor.recipeHandles_.part_ = IREntity::kNullEntity;
}

IREntity::EntityId spawnRecipeHandle(int index) {
    const IREntity::EntityId handle = IRPrefab::Gizmo::createJointMarker();
    auto &gizmo = IREntity::getComponent<C_GizmoHandle>(handle);
    gizmo.baseColor_ = kRecipeHandleColor;
    IREntity::getComponent<C_ShapeDescriptor>(handle).color_ = kRecipeHandleColor;
    // placeRecipeHandles writes the clearance every frame; the modifier
    // carries its displacement.
    IREntity::setComponent(handle, C_Modifiers{});
    IREntity::setComponent(handle, C_EditorRecipeHandle{index});
    return handle;
}

// True when @p part's set holds its authored cells, so a re-apply can rewrite
// them in place. A GRID part re-voxelizes its span under any turn or scale;
// the DETACHED modes turn the part's canvas instead.
bool partCellsEditableInPlace(const EditorPart &part) {
    return part.mode_ != RotationMode::GRID ||
           IRPrefab::GridRotation::isIdentityTransform(
               IREntity::getComponent<C_WorldTransform>(part.entity_)
           );
}

// The recipe whose handles the selected part shows, with its index, or null:
// in transform mode, on a recipe-bound voxel part whose cells a drag can
// rewrite in place.
const ModuleRecipe *shownHandleRecipe(const EditorPart *&part, std::size_t &recipeIndex) {
    part = g_editor.entitySceneMode_ ? g_editor.entityScene_.selectedPart() : nullptr;
    if (!g_editor.transformMode_ || part == nullptr || part->kind_ != EditorPartKind::VOXEL_SET ||
        !partCellsEditableInPlace(*part))
        return nullptr;
    const ModuleRecipe *recipe = boundRecipe(*part, recipeIndex);
    return recipe != nullptr && !recipe->handles_.empty() ? recipe : nullptr;
}

void refreshRecipeHandles() {
    const EditorPart *part = nullptr;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *bound = shownHandleRecipe(part, recipeIndex);
    if (bound == nullptr) {
        destroyRecipeHandles();
        return;
    }
    const PartRecipeBinding &binding = *part->recipeBinding_;
    const ModuleRecipe &recipe = *bound;
    if (g_editor.recipeHandles_.part_ != part->entity_ ||
        g_editor.recipeHandles_.recipe_ != recipeIndex) {
        destroyRecipeHandles();
        g_editor.recipeHandles_.part_ = part->entity_;
        g_editor.recipeHandles_.recipe_ = recipeIndex;
        g_editor.recipeHandles_.entities_.assign(recipe.handles_.size(), IREntity::kNullEntity);
        g_editor.recipeHandles_.points_.assign(recipe.handles_.size(), vec3(0.0f));
    }
    const ivec3 size = IREntity::getComponent<C_VoxelSetNew>(part->entity_).size_;
    for (std::size_t i = 0; i < recipe.handles_.size(); ++i) {
        IREntity::EntityId &entity = g_editor.recipeHandles_.entities_[i];
        std::string error;
        if (!g_editor.moduleHost_.evaluateHandleAt(
                recipeIndex,
                i,
                binding.values_,
                size,
                g_editor.recipeHandles_.points_[i],
                error
            )) {
            IR_LOG_ERROR("Recipe handle not placed: {}", error);
            if (entity != IREntity::kNullEntity)
                IREntity::destroyEntity(entity);
            entity = IREntity::kNullEntity;
            continue;
        }
        if (entity == IREntity::kNullEntity)
            entity = spawnRecipeHandle(static_cast<int>(i));
    }
}

// Seats each handle on its point and sets the view clearances that order the
// drawing: every handle in front of all of its part's content, and the part's
// own gizmo in front of every handle on any pixel they share.
//
// With C the part's clearance and d a handle's distance from the part's
// pivot, a handle cleared by d + C has no point behind the pivot's depth + C.
// GIZMO_SCREEN_SPACE_SIZE rounds a clearance plus the handle's radius r up to
// whole view-diagonal steps s, so no point of the handle is nearer than
// 2d + C + 2r + s; a gizmo cleared by more than that is in front of it.
void placeRecipeHandles() {
    const EditorPart *part = recipeHandlePart();
    if (part == nullptr)
        return;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const auto &world = IREntity::getComponent<C_WorldTransform>(part->entity_);
    const float partClearance = g_editor.entityScene_.partViewClearance(*part);
    const float zoom = IRMath::max(IRRender::getCameraZoom().x, 1e-3f);
    const float step = IRMath::sqrt(3.0f);
    float gizmoClearance = partClearance;
    for (std::size_t i = 0; i < g_editor.recipeHandles_.entities_.size(); ++i) {
        const IREntity::EntityId entity = g_editor.recipeHandles_.entities_[i];
        if (entity == IREntity::kNullEntity)
            continue;
        const vec3 point = voxelSetLocalToWorld(set, world, g_editor.recipeHandles_.points_[i]);
        const float reach = IRMath::length(point - world.translation_);
        IREntity::getComponent<C_LocalTransform>(entity).translation_ = point;
        auto &handle = IREntity::getComponent<C_GizmoHandle>(entity);
        handle.viewClearance_ = reach + partClearance;
        const float radius = handle.referenceParams_.x / zoom;
        gizmoClearance =
            IRMath::max(gizmoClearance, 2.0f * reach + partClearance + 2.0f * radius + step + 1.0f);
    }
    setPartGizmoClearance(part->entity_, gizmoClearance);
}

void beginRecipeHandleDrag(int handle) {
    const EditorPart *part = recipeHandlePart();
    if (part == nullptr || !part->recipeBinding_)
        return;
    RecipeHandleState &state = g_editor.recipeHandles_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const vec3 point = voxelSetLocalToWorld(
        set,
        IREntity::getComponent<C_WorldTransform>(part->entity_),
        state.points_[static_cast<std::size_t>(handle)]
    );
    const vec3 canvasPoint = IRMath::rotateCardinalZ(
        point,
        IRMath::rasterYawCardinalIndex(IRPrefab::Camera::getRasterYaw())
    );
    state.dragHandle_ = handle;
    state.dragPartId_ = part->id_;
    state.pressValues_ = part->recipeBinding_->values_;
    state.dragPlaneDepth_ = canvasPoint.x + canvasPoint.y + canvasPoint.z;
}

// One drag frame: the cursor's point on the press plane, taken into the
// part's set frame and snapped to the cell lattice, goes to the handle's
// `drag` with the values the drag started from; a change of the clamped
// result re-applies the recipe and moves the sliders.
void applyRecipeHandleDrag() {
    RecipeHandleState &state = g_editor.recipeHandles_;
    EditorPart *part = g_editor.entityScene_.findPart(state.dragPartId_);
    if (part == nullptr || !part->recipeBinding_)
        return;
    std::size_t recipeIndex = 0;
    if (boundRecipe(*part, recipeIndex) == nullptr || recipeIndex != state.recipe_)
        return;
    PartRecipeBinding binding = *part->recipeBinding_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const std::optional<vec3> local = voxelSetWorldToLocal(
        set,
        IREntity::getComponent<C_WorldTransform>(part->entity_),
        IRRender::mouseWorldPos3DAtIsoDepthExact(state.dragPlaneDepth_)
    );
    if (!local)
        return;
    state.dragRawPoint_ = *local;
    std::vector<float> values;
    std::string error;
    if (!g_editor.moduleHost_.evaluateHandleDrag(
            recipeIndex,
            static_cast<std::size_t>(state.dragHandle_),
            state.pressValues_,
            set.size_,
            IRMath::roundVec3HalfUp(state.dragRawPoint_),
            values,
            error
        )) {
        IR_LOG_ERROR("Recipe handle drag ignored: {}", error);
        return;
    }
    if (values == binding.values_ || !reapplyRecipe(part->entity_, recipeIndex, binding, values))
        return;
    binding.values_ = std::move(values);
    setPartBinding(state.dragPartId_, binding, RecipeSliderSync::REPOINT);
}

// Runs every frame after GIZMO_HOVER: a press on a hovered recipe handle in
// transform mode starts a drag, which lasts while the button is held.
void updateRecipeHandleDrag() {
    if (g_editor.sculpt_.cameraInputBlocked_) {
        endRecipeHandleDrag();
        placeRecipeHandles();
        return;
    }
    RecipeHandleState &state = g_editor.recipeHandles_;
    // A turn, a scale or a mode switch can start or stop the selected part's
    // handles with no selection or binding change to refresh them.
    const EditorPart *shownPart = nullptr;
    std::size_t shownRecipe = 0;
    if ((shownHandleRecipe(shownPart, shownRecipe) != nullptr) !=
        (state.part_ != IREntity::kNullEntity))
        refreshRecipeHandles();
    const bool pressed = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool down =
        pressed || IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
    if (state.dragHandle_ >= 0 && !down)
        endRecipeHandleDrag();
    if (state.dragHandle_ < 0 && pressed && g_editor.transformMode_) {
        for (std::size_t i = 0; i < state.entities_.size(); ++i) {
            const IREntity::EntityId entity = state.entities_[i];
            if (entity != IREntity::kNullEntity &&
                IREntity::getComponent<C_GizmoHandle>(entity).hover_) {
                beginRecipeHandleDrag(static_cast<int>(i));
                break;
            }
        }
    }
    if (state.dragHandle_ >= 0)
        applyRecipeHandleDrag();
    placeRecipeHandles();
}

// Evaluates recipe @p recipeIndex at the slider values and writes its cells
// into the editable set as one stroke, so one Ctrl+Z removes them all. Cells
// outside the set are skipped and counted. On an entity-scene part the APPLY
// also binds the part to the recipe at those values, and the undo record
// restores the binding it replaced.
void applyRecipe(int recipeIndex) {
    if (g_editor.sceneVoxelSetEntity_ == IREntity::kNullEntity)
        return;
    const ModuleRecipe &recipe =
        g_editor.moduleHost_.recipes()[static_cast<std::size_t>(recipeIndex)];
    syncVisibleRecipeSliderValues();
    std::vector<float> values = g_editor.recipeParamValues_;
    for (std::size_t i = 0; i < recipe.params_.size(); ++i) {
        if (recipe.params_[i].type_ == RecipeParamType::INT)
            values[i] = static_cast<float>(IRMath::roundHalfUp(values[i]));
        else
            values[i] = recipeParamLatticeValue(recipe.params_[i], values[i]);
    }
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sceneVoxelSetEntity_);
    EditorPart *part = g_editor.entitySceneMode_ ? g_editor.entityScene_.selectedPart() : nullptr;
    const std::optional<PartRecipeBinding> beforeBinding =
        part != nullptr ? part->recipeBinding_ : std::nullopt;
    std::optional<PartRecipeBinding> afterBinding;
    if (part != nullptr && part->entity_ == g_editor.sceneVoxelSetEntity_) {
        PartRecipeBinding binding;
        binding.recipe_ = recipe.name_;
        binding.values_ = values;
        binding.fallbackColor_ = g_editor.palette_.color(g_editor.activeSwatchIdx_);
        if (beforeBinding && beforeBinding->recipe_ == recipe.name_)
            binding.mask_ = beforeBinding->mask_;
        afterBinding = std::move(binding);
    }
    std::vector<RecipeCell> cells;
    std::string error;
    if (!g_editor.moduleHost_.evaluate(
            static_cast<std::size_t>(recipeIndex),
            values,
            set.size_,
            afterBinding ? afterBinding->mask_ : std::vector<RecipeClassMaskEntry>{},
            cells,
            error
        )) {
        IR_LOG_ERROR("Recipe apply failed: {}", error);
        return;
    }
    const Color fallbackColor = g_editor.palette_.color(g_editor.activeSwatchIdx_);
    int written = 0;
    int skipped = 0;
    if (beforeBinding && afterBinding && beforeBinding->recipe_ == recipe.name_) {
        std::vector<RecipeCell> oldCells;
        if (!evaluateRecipeCells(
                static_cast<std::size_t>(recipeIndex),
                beforeBinding->values_,
                beforeBinding->mask_,
                set,
                oldCells
            ))
            return;
        const auto edits = planRecipeReapply(
            oldCells,
            cells,
            set.authoredRecords(),
            set.size_,
            beforeBinding->fallbackColor_,
            fallbackColor
        );
        if (!edits)
            return;
        for (const RecipeReapplyEdit &edit : *edits) {
            applyEditRaw(
                g_editor.sceneVoxelSetEntity_,
                set,
                edit.local_,
                edit.flat_,
                edit.place_,
                edit.color_,
                0
            );
            ++written;
        }
    } else {
        for (const RecipeCell &cell : cells) {
            const ivec3 local = cell.local_;
            if (local.x < 0 || local.x >= set.size_.x || local.y < 0 || local.y >= set.size_.y ||
                local.z < 0 || local.z >= set.size_.z) {
                ++skipped;
                continue;
            }
            const std::size_t flat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(local, set.size_));
            applyEditRaw(
                g_editor.sceneVoxelSetEntity_,
                set,
                local,
                flat,
                true,
                cell.color_.value_or(fallbackColor),
                0
            );
            ++written;
        }
    }
    if (part != nullptr && afterBinding) {
        const std::string partId = part->id_;
        commitStroke(false, RecipeBindingChange{partId, beforeBinding, afterBinding});
        setPartBinding(partId, afterBinding, RecipeSliderSync::NONE);
    } else {
        commitStroke();
    }
    std::string valueText;
    for (std::size_t i = 0; i < values.size(); ++i)
        valueText +=
            (i == 0 ? "" : ",") + recipe.params_[i].name_ + "=" + std::to_string(values[i]);
    IR_LOG_INFO(
        "recipe_applied name={} values={} cells={} skipped={}",
        recipe.name_,
        valueText,
        written,
        skipped
    );
}

bool classPaintAppliesTo(IREntity::EntityId entity) {
    if (!g_editor.classPaintMode_ || !g_editor.entitySceneMode_ || g_editor.activeSwatchIdx_ < 0)
        return false;
    const EditorPart *part = g_editor.entityScene_.selectedPart();
    if (part == nullptr || part->entity_ != entity || !part->recipeBinding_)
        return false;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = boundRecipe(*part, recipeIndex);
    return recipe != nullptr &&
           g_editor.activeSwatchIdx_ < static_cast<int>(recipe->classes_.size());
}

void paintSelectedRecipeClass(ivec3 local) {
    EditorPart *part = g_editor.entityScene_.selectedPart();
    if (part == nullptr || !part->recipeBinding_)
        return;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = boundRecipe(*part, recipeIndex);
    if (recipe == nullptr || g_editor.activeSwatchIdx_ < 0 ||
        g_editor.activeSwatchIdx_ >= static_cast<int>(recipe->classes_.size()))
        return;

    const PartRecipeBinding before = *part->recipeBinding_;
    PartRecipeBinding after = before;
    const std::string &className =
        recipe->classes_[static_cast<std::size_t>(g_editor.activeSwatchIdx_)];
    auto entry = std::find_if(after.mask_.begin(), after.mask_.end(), [&](const auto &candidate) {
        return candidate.local_ == local;
    });
    if (entry == after.mask_.end())
        after.mask_.push_back({local, className});
    else
        entry->className_ = className;

    auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    std::vector<RecipeCell> oldCells;
    std::vector<RecipeCell> newCells;
    std::string error;
    if (!g_editor.moduleHost_
             .evaluate(recipeIndex, before.values_, set.size_, before.mask_, oldCells, error) ||
        !g_editor.moduleHost_
             .evaluate(recipeIndex, after.values_, set.size_, after.mask_, newCells, error)) {
        IR_LOG_ERROR("Class paint failed: {}", error);
        return;
    }
    auto cellAt = [](const std::vector<RecipeCell> &cells, ivec3 position) {
        return std::find_if(cells.begin(), cells.end(), [&](const auto &cell) {
            return cell.local_ == position;
        });
    };
    for (const RecipeCell &oldCell : oldCells) {
        if (cellAt(newCells, oldCell.local_) != newCells.end())
            continue;
        if (oldCell.local_.x < 0 || oldCell.local_.x >= set.size_.x || oldCell.local_.y < 0 ||
            oldCell.local_.y >= set.size_.y || oldCell.local_.z < 0 ||
            oldCell.local_.z >= set.size_.z)
            continue;
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(oldCell.local_, set.size_));
        applyEditRaw(part->entity_, set, oldCell.local_, flat, false, after.fallbackColor_, 0);
    }
    for (const RecipeCell &newCell : newCells) {
        const auto oldCell = cellAt(oldCells, newCell.local_);
        if (oldCell != oldCells.end() &&
            oldCell->color_.has_value() == newCell.color_.has_value()) {
            if (!oldCell->color_ ||
                oldCell->color_->toPackedRGBA() == newCell.color_->toPackedRGBA())
                continue;
        }
        if (newCell.local_.x < 0 || newCell.local_.x >= set.size_.x || newCell.local_.y < 0 ||
            newCell.local_.y >= set.size_.y || newCell.local_.z < 0 ||
            newCell.local_.z >= set.size_.z)
            continue;
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(newCell.local_, set.size_));
        applyEditRaw(
            part->entity_,
            set,
            newCell.local_,
            flat,
            true,
            newCell.color_.value_or(after.fallbackColor_),
            0
        );
    }
    part->recipeBinding_ = after;
    commitStroke(false, RecipeBindingChange{part->id_, before, after});
}

void updateRecipesPanel() {
    if (g_editor.recipesPanel_ == IREntity::kNullEntity)
        return;
    const int selected = IRPrefab::Widget::listSelectedIndex(g_editor.recipeList_);
    if (selected != g_editor.slidersRecipe_)
        configureRecipeSliders(selected);
    syncVisibleRecipeSliderValues();
    if (g_editor.recipePageNextBtn_ != IREntity::kNullEntity) {
        const int pageCount =
            recipeParamPageCount(static_cast<int>(g_editor.recipeParamValues_.size()));
        const int page = IRMath::clamp(
            g_editor.recipeParamPage_ +
                (IRPrefab::Widget::wasClicked(g_editor.recipePageNextBtn_) ? 1 : 0) -
                (IRPrefab::Widget::wasClicked(g_editor.recipePagePrevBtn_) ? 1 : 0),
            0,
            pageCount - 1
        );
        if (page != g_editor.recipeParamPage_) {
            g_editor.recipeParamPage_ = page;
            bindRecipeSliders();
            IRPrefab::Widget::setLabelText(
                g_editor.recipePageLabel_,
                std::to_string(page + 1) + "/" + std::to_string(pageCount)
            );
            IRPrefab::Widget::setDisabled(g_editor.recipePagePrevBtn_, page == 0);
            IRPrefab::Widget::setDisabled(g_editor.recipePageNextBtn_, page == pageCount - 1);
        }
    }
    if (selected >= 0 && IRPrefab::Widget::wasClicked(g_editor.recipeApplyBtn_))
        applyRecipe(selected);
}

// True while the cursor is over the module UI. A rectangle test rather than
// widget hover: a docked panel holds widgets the module built, and a click on
// any of them must not fall through to the scene.
bool cursorOverModuleUi() {
    const vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (widgetContainsCursor(g_editor.componentsPanel_, cursor) ||
        widgetContainsCursor(g_editor.recipesPanel_, cursor))
        return true;
    for (const DockedModulePanel &docked : g_editor.dockedModulePanels_) {
        if (widgetContainsCursor(docked.panel_, cursor))
            return true;
    }
    return false;
}

bool cursorOverPartSizePanel() {
    return widgetContainsCursor(
        g_editor.partSizePanel_,
        IRPrefab::Layout::mousePositionInGuiTrixels()
    );
}

void panEditorView(vec2 windowDelta) {
    const auto delta =
        IRRender::windowPointsToFramebufferPx(windowDelta) / IRRender::getTriangleStepSizeScreen();
    IRRender::setCameraPosition2DIso(IRRender::getCameraPosition2DIso() + delta);
}

void zoomEditorAt(vec2 windowPoint, float octaves) {
    const auto anchor = IRRender::windowPointsToWorldPos3DAtViewDepth(windowPoint, 0.0f);
    const float zoom = IRMath::pow(
        2.0f,
        IRMath::clamp(
            IRMath::log2(IRRender::getCameraZoom().x) + octaves,
            IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
            IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
        )
    );
    IRRender::setCameraZoom(zoom);
    panEditorView(windowPoint - IRRender::worldPos3DToWindowPointsExact(anchor));
}

void updateSpatialViewportScroll(RotateParams &state) {
    using Phase = IRInput::PointerGesturePhase;
    const auto now = IRTime::Clock::now();
    if (state.scrollOrbit_ && !state.pointerStream_[0] &&
        now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const bool buttonNavigating = state.dragging_ || state.buttonNavigation_.poll();
    for (const auto &event : IRInput::pointerGestures()) {
        const bool magnify = event.kind_ == IRInput::PointerGestureKind::MAGNIFY;
        const std::size_t stream = magnify ? 1 : 0;
        const bool ended = IRWindow::hasGesturePhase(event.phase_, Phase::ENDED) ||
                           IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED);
        const bool began = IRWindow::hasGesturePhase(event.phase_, Phase::BEGAN);
        const bool phased = event.phase_ != Phase::NONE;
        const auto canStart = [&]() {
            const auto point = IRRender::windowPointsToGuiTrixel(vec2(event.windowPoint_));
            if (authoringInteractionBlocked() || g_editor.docks_.contains(point))
                return false;
            bool hit = false;
            IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id,
                                                     const C_Widget &widget) {
                if (!hit && widget.visible_)
                    hit = widgetContainsCursor(id, point);
            });
            return !hit;
        };
        if (began || (phased && !state.pointerStream_[stream] && !ended)) {
            state.pointerStream_[stream] = true;
            state.pointerOwned_[stream] = canStart() && !buttonNavigating;
        }
        const bool owned = state.pointerStream_[stream] ? state.pointerOwned_[stream] : canStart();
        const bool blocked = !owned || buttonNavigating || authoringInteractionBlocked();
        if (blocked) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
        if (ended) {
            state.pointerStream_[stream] = false;
            state.pointerOwned_[stream] = false;
            if (!magnify) {
                state.anchor_.end();
                state.scrollOrbit_ = false;
            }
        }
        // Momentum belongs to the OS scroll animation, not to a held camera gesture.
        if (blocked || event.momentumPhase_ != Phase::NONE ||
            IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED))
            continue;
        g_editor.sculpt_.viewportScrolled_ = true;
        const auto &preferences = g_editor.navigation_;
        if (event.kind_ == IRInput::PointerGestureKind::MAGNIFY) {
            zoomEditorAt(
                vec2(event.windowPoint_),
                static_cast<float>(event.magnification_) * preferences.pinchZoomRate_
            );
            continue;
        }
        const bool trackpad = preferences.scrollMode_ == NavigationScrollMode::TRACKPAD ||
                              (preferences.scrollMode_ == NavigationScrollMode::AUTO &&
                               event.source_ == IRInput::PointerGestureSource::PRECISE_SCROLL);
        const auto delta = vec2(event.scroll_);
        if (delta == vec2(0))
            continue;
        if (!trackpad) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            zoomEditorAt(vec2(event.windowPoint_), delta.y * g_editor.scrollZoomRate_);
            continue;
        }
        if ((event.modifiers_ & IRInput::kModifierShift) != 0) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            panEditorView(delta * (10.0f * preferences.panSensitivity_));
            continue;
        }
        if (!state.scrollOrbit_) {
            const auto center = editorPlaneCenter();
            state.anchor_.beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
            state.scrollOrbit_ = true;
        }
        auto orbit = IRPrefab::Camera::getOrbitAngles();
        IRPrefab::Camera::setOrbitAngles(
            orbit.azimuth_ + delta.x * preferences.orbitSensitivity_,
            orbit.elevation_ + delta.y * preferences.orbitSensitivity_,
            orbit.roll_
        );
        state.anchor_.indicatorWindowPoint_ =
            IRRender::worldPos3DToWindowPointsExact(state.anchor_.focusWorld_);
        state.anchor_.updateIndicator();
        state.lastScroll_ = now;
        if (ended) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
    }
}

void updateViewportScroll(RotateParams &state) {
    g_editor.sculpt_.viewportScrolled_ = false;
    if (IRRender::isSpatialViewEnabled()) {
        updateSpatialViewportScroll(state);
        return;
    }
    const bool buttonNavigating = state.buttonNavigation_.poll();
    const vec2 delta = IRInput::scrollOffset();
    if (delta == vec2(0) && !state.scrollOrbit_)
        return;
    const auto now = IRTime::Clock::now();
    const auto mouse = IRPrefab::Layout::mousePositionInGuiTrixels();
    const bool blocked =
        documentInteractionBlocked() || g_editor.docks_.contains(mouse) ||
        g_editor.lodPreview_.active() || state.dragging_ ||
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED) ||
        buttonNavigating || IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        (g_editor.documentsEnabled_ && g_editor.documentPanel_.containsCursor(mouse)) ||
        g_editor.hierarchy_.containsCursor(mouse) || cursorOverPartSizePanel() ||
        cursorOverModuleUi() || widgetContainsCursor(g_editor.helpPanel_, mouse);
    // GLFW scroll offsets have no gesture-end phase. Retain a single pivot
    // across samples and retire its marker when the stream goes quiet.
    if (blocked || now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        if (state.scrollOrbit_)
            state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    if (blocked || delta == vec2(0))
        return;
    state.lastScroll_ = now;
    g_editor.sculpt_.viewportScrolled_ = true;
    if (IRMath::abs(delta.x) > IRMath::abs(delta.y)) {
        if (!state.scrollOrbit_ || !IRRender::hasRotationPivotFocus() ||
            IRRender::getRotationPivotFocus() != state.anchor_.focusWorld_) {
            const vec3 center = editorPlaneCenter();
            state.anchor_
                .beginAt(center, vec2(IRRender::worldPos3DToMouseScreenPxExact(center)), true);
            state.scrollOrbit_ = true;
        }
        constexpr float kRadiansPerScrollUnit = 0.04f;
        IRPrefab::Camera::rotateYaw(delta.x * kRadiansPerScrollUnit);
        state.anchor_.indicatorWindowPoint_ =
            vec2(IRRender::worldPos3DToMouseScreenPxExact(state.anchor_.focusWorld_));
        state.anchor_.updateIndicator();
        return;
    }
    if (state.scrollOrbit_) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const float logZoom =
        IRMath::log2(IRRender::getCameraZoom().x) + delta.y * g_editor.scrollZoomRate_;
    IRRender::setCameraZoom(
        IRMath::pow(
            2.0f,
            IRMath::clamp(
                logZoom,
                IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
                IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
            )
        )
    );
}

bool cursorOverEditorUi() {
    const IRMath::vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (g_editor.shapesPanel_.containsCursor(cursor) || g_editor.docks_.contains(cursor) ||
        IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        g_editor.hierarchy_.containsCursor(cursor) ||
        guiPointInRect(cursor, kSculptToolbarPos, kSculptToolbarSize) ||
        IRPrefab::Widget::isHovered(g_editor.palettePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.layerPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.partsPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.lodPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayTypeList_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayCountSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayDistanceSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayStepYSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayStepZSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayYawSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayApplyButton_) ||
        IRPrefab::Widget::isHovered(g_editor.bakePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.bonePaint_.bonePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.skeletonPanel_) ||
        (g_editor.documentsEnabled_ && g_editor.documentPanel_.containsCursor(cursor)) ||
        cursorOverPartSizePanel() || cursorOverModuleUi()) {
        return true;
    }
    for (IREntity::EntityId swatch : g_editor.paletteSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    for (IREntity::EntityId swatch : g_editor.bonePaint_.boneSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    return false;
}

// What ATTACH targets: the root while ROOT is checked, else the selected part.
// Nullopt outside entity-scene mode or with no part selected.
std::optional<int> componentTarget() {
    if (!g_editor.entitySceneMode_ || !g_editor.entityScene_.active())
        return std::nullopt;
    if (IRPrefab::Widget::checkboxState(g_editor.componentRootToggle_))
        return kEntitySceneRootTarget;
    const int selected = g_editor.entityScene_.selectedIndex();
    return selected >= 0 ? std::optional<int>{selected} : std::nullopt;
}

void destroyComponentFieldRows() {
    for (const ComponentFieldRow &row : g_editor.componentFieldRows_) {
        if (row.label_ != IREntity::kNullEntity)
            IREntity::destroyEntity(row.label_);
        if (row.input_ != IREntity::kNullEntity)
            IREntity::destroyEntity(row.input_);
    }
    g_editor.componentFieldRows_.clear();
    destroyWidgetPager(
        g_editor.componentPagePrevBtn_,
        g_editor.componentPageNextBtn_,
        g_editor.componentPageLabel_
    );
}

// Builds page g_editor.componentFieldPage_ of @p record's fields.
void buildComponentFieldRows(const ComponentRecord &record) {
    if (record.source_ == ComponentSource::ENGINE) {
        ComponentFieldRow note;
        note.label_ = IRPrefab::Widget::makeLabel(
            ivec2(kComponentFieldLabelX, componentFieldRowY(0)),
            "NO FIELD REFLECTION"
        );
        g_editor.componentFieldRows_.push_back(note);
        ComponentFieldRow overrides;
        overrides.input_ = IRPrefab::Widget::makeTextInput(
            ivec2(kComponentFieldLabelX, componentFieldRowY(1)),
            kComponentOverridesInputSize,
            record.overrides_
        );
        g_editor.docks_.attach("components", overrides.label_);
        g_editor.docks_.attach("components", overrides.input_);
        g_editor.componentFieldRows_.push_back(overrides);
        return;
    }
    const int fieldCount = static_cast<int>(record.fields_.size());
    const int pageCount = componentFieldPageCount(fieldCount);
    const int first = g_editor.componentFieldPage_ * kComponentFieldRowsPerPage;
    const int last = IRMath::min(first + kComponentFieldRowsPerPage, fieldCount);
    for (int i = first; i < last; ++i) {
        const ComponentField &field = record.fields_[static_cast<std::size_t>(i)];
        const int rowY = componentFieldRowY(i - first);
        const ivec2 inputPos(kComponentFieldInputX, rowY);
        ComponentFieldRow row;
        row.field_ = i;
        row.label_ = IRPrefab::Widget::makeLabel(ivec2(kComponentFieldLabelX, rowY), field.name_);
        switch (field.type_) {
        case IRScript::LuaFieldType::BOOL:
            row.checkbox_ = true;
            row.input_ = IRPrefab::Widget::makeCheckbox(
                inputPos,
                ivec2(kComponentFieldInputSize.y),
                "",
                std::holds_alternative<bool>(field.value_) && std::get<bool>(field.value_)
            );
            break;
        case IRScript::LuaFieldType::FUNCTION:
        case IRScript::LuaFieldType::TABLE:
            g_editor.componentFieldRows_.push_back(row);
            row = ComponentFieldRow{};
            row.label_ = IRPrefab::Widget::makeLabel(
                inputPos,
                std::string("(") + IRScript::toString(field.type_) + ")"
            );
            break;
        default:
            row.input_ = IRPrefab::Widget::makeTextInput(
                inputPos,
                kComponentFieldInputSize,
                formatFieldValue(field.value_)
            );
            break;
        }
        g_editor.componentFieldRows_.push_back(row);
    }
    if (pageCount > 1) {
        g_editor.componentPagePrevBtn_ =
            IRPrefab::Widget::makeButton(kComponentPagePrevPos, kComponentButtonSize, "PREV");
        g_editor.componentPageNextBtn_ =
            IRPrefab::Widget::makeButton(kComponentPageNextPos, kComponentButtonSize, "NEXT");
        g_editor.componentPageLabel_ = IRPrefab::Widget::makeLabel(
            kComponentPageLabelPos,
            std::to_string(g_editor.componentFieldPage_ + 1) + "/" + std::to_string(pageCount)
        );
        IRPrefab::Widget::setDisabled(
            g_editor.componentPagePrevBtn_,
            g_editor.componentFieldPage_ == 0
        );
        IRPrefab::Widget::setDisabled(
            g_editor.componentPageNextBtn_,
            g_editor.componentFieldPage_ == pageCount - 1
        );
    }
}

// Applies what the author typed into @p row. Text the field's type cannot
// hold, or an apply the factory rejects, leaves the record as it was; the
// next sync puts its value back in the input.
void commitComponentFieldText(
    const ComponentFieldRow &row, ComponentRecord &record, IREntity::EntityId entity
) {
    const std::string text = IRPrefab::Widget::textInputValue(row.input_);
    if (text.empty())
        return;
    IRScript::LuaScript &script = g_editor.moduleHost_.script();
    std::optional<std::string> error;
    if (row.field_ < 0) {
        error = applyComponentLiteral(script, entity, record, text);
    } else {
        ComponentRecord edited = record;
        ComponentField &field = edited.fields_[static_cast<std::size_t>(row.field_)];
        const std::optional<ComponentFieldValue> parsed = parseFieldText(field.type_, text);
        if (!parsed) {
            error = "'" + text + "' is not a " + IRScript::toString(field.type_);
        } else {
            field.value_ = *parsed;
            error = applyComponentRecord(script, entity, edited);
            if (!error)
                record = std::move(edited);
        }
    }
    if (error) {
        IR_LOG_WARN("Component field not set: {}", *error);
        return;
    }
    markDocumentEdited();
    IR_LOG_INFO("component_field_set name={} value={}", record.name_, componentLiteral(record));
}

// Keeps each field widget showing its record value, except a text input
// being typed into: focusing one clears it for the new value, and losing
// focus (Enter, or a click elsewhere) commits it.
void syncComponentFieldRows(ComponentRecord &record, IREntity::EntityId entity) {
    for (ComponentFieldRow &row : g_editor.componentFieldRows_) {
        if (row.input_ == IREntity::kNullEntity)
            continue;
        if (row.checkbox_) {
            if (IRPrefab::Widget::wasClicked(row.input_)) {
                ComponentRecord edited = record;
                edited.fields_[static_cast<std::size_t>(row.field_)].value_ =
                    IRPrefab::Widget::checkboxState(row.input_);
                if (auto error =
                        applyComponentRecord(g_editor.moduleHost_.script(), entity, edited))
                    IR_LOG_WARN("Component field not set: {}", *error);
                else {
                    record = std::move(edited);
                    markDocumentEdited();
                }
            }
            const ComponentFieldValue &value =
                record.fields_[static_cast<std::size_t>(row.field_)].value_;
            IRPrefab::Widget::setCheckboxState(
                row.input_,
                std::holds_alternative<bool>(value) && std::get<bool>(value)
            );
            continue;
        }
        const bool focused = IREntity::getComponent<C_WidgetState>(row.input_).focused_;
        if (focused && !row.wasFocused_)
            IRPrefab::Widget::setTextInputValue(row.input_, "");
        else if (!focused && row.wasFocused_)
            commitComponentFieldText(row, record, entity);
        row.wasFocused_ = focused;
        if (focused)
            continue;
        const std::string shown =
            row.field_ < 0
                ? record.overrides_
                : formatFieldValue(record.fields_[static_cast<std::size_t>(row.field_)].value_);
        if (IRPrefab::Widget::textInputValue(row.input_) != shown)
            IRPrefab::Widget::setTextInputValue(row.input_, shown);
    }
}

void updateComponentsPanel() {
    if (g_editor.componentsPanel_ == IREntity::kNullEntity)
        return;
    const int row = IRPrefab::Widget::listSelectedIndex(g_editor.componentList_);
    const std::string *name = row >= 0 && row < static_cast<int>(g_editor.componentNames_.size())
                                  ? &g_editor.componentNames_[static_cast<std::size_t>(row)]
                                  : nullptr;
    const std::optional<int> target = componentTarget();
    const IREntity::EntityId entity =
        target ? g_editor.entityScene_.targetEntity(*target) : IREntity::kNullEntity;
    std::vector<ComponentRecord> *records =
        target ? g_editor.entityScene_.targetComponents(*target) : nullptr;
    auto findRecord = [&]() -> ComponentRecord * {
        if (records == nullptr || name == nullptr)
            return nullptr;
        for (ComponentRecord &record : *records) {
            if (record.name_ == *name)
                return &record;
        }
        return nullptr;
    };
    ComponentRecord *record = findRecord();
    IRScript::LuaScript &script = g_editor.moduleHost_.script();

    if (IRPrefab::Widget::wasClicked(g_editor.componentAttachBtn_) && name != nullptr &&
        records != nullptr && record == nullptr) {
        ComponentRecord attached = makeComponentRecord(script, *name);
        if (auto error = applyComponentRecord(script, entity, attached)) {
            IR_LOG_WARN("Component not attached: {}", *error);
        } else {
            IR_LOG_INFO("component_attached name={} target={}", *name, *target);
            markDocumentEdited();
            records->push_back(std::move(attached));
            record = &records->back();
        }
    }
    if (IRPrefab::Widget::wasClicked(g_editor.componentDetachBtn_) && record != nullptr) {
        markDocumentEdited();
        detachComponentRecord(script, entity, *record);
        IR_LOG_INFO("component_detached name={} target={}", record->name_, *target);
        records->erase(records->begin() + (record - records->data()));
        record = nullptr;
    }

    std::string status = "PICK A COMPONENT";
    if (!target) {
        status = "NO TARGET (CTRL+P)";
    } else if (name != nullptr) {
        status = (*target == kEntitySceneRootTarget
                      ? std::string("ROOT")
                      : g_editor.entityScene_.parts()[static_cast<std::size_t>(*target)].id_) +
                 (record != nullptr ? " ATTACHED" : " NOT ATTACHED");
    }
    if (status.size() > 24)
        status = status.substr(0, 21) + "...";
    IRPrefab::Widget::setLabelText(g_editor.componentStatusLabel_, std::move(status));

    const std::string key =
        record != nullptr ? record->name_ + "@" + std::to_string(entity) : std::string{};
    if (key != g_editor.componentFieldRowsKey_) {
        destroyComponentFieldRows();
        g_editor.componentFieldPage_ = 0;
        if (record != nullptr)
            buildComponentFieldRows(*record);
        g_editor.componentFieldRowsKey_ = key;
    }
    for (const auto &row : g_editor.componentFieldRows_) {
        g_editor.docks_.attach("components", row.label_);
        g_editor.docks_.attach("components", row.input_);
    }
    if (record == nullptr)
        return;
    // Synced before a page turn: pressing the pager took the focus from a
    // text input, and its typed text commits here while its row still exists.
    syncComponentFieldRows(*record, entity);
    if (g_editor.componentPageNextBtn_ == IREntity::kNullEntity)
        return;
    const int lastPage = componentFieldPageCount(static_cast<int>(record->fields_.size())) - 1;
    const int turned = IRMath::clamp(
        g_editor.componentFieldPage_ +
            (IRPrefab::Widget::wasClicked(g_editor.componentPageNextBtn_) ? 1 : 0) -
            (IRPrefab::Widget::wasClicked(g_editor.componentPagePrevBtn_) ? 1 : 0),
        0,
        lastPage
    );
    if (turned != g_editor.componentFieldPage_) {
        destroyComponentFieldRows();
        g_editor.componentFieldPage_ = turned;
        buildComponentFieldRows(*record);
    }
}


std::vector<std::string> componentPaletteNames(const ModuleSessionView &view) {
    std::vector<std::string> names;
    for (const ComponentRecord &component : view.components_)
        names.push_back(component.name_);
    return names;
}

// Builds the COMPONENTS panel when there is anything to attach.
void initComponentsUi() {
    const ModuleSessionView view = g_editor.moduleHost_.sessionView();
    g_editor.componentNames_ = componentPaletteNames(view);
    if (g_editor.componentNames_.empty())
        return;
    const std::size_t moduleCount = g_editor.moduleHost_.script().luaTypedComponents().size();
    std::vector<std::string> rows;
    for (std::size_t i = 0; i < g_editor.componentNames_.size(); ++i)
        rows.push_back(
            i < moduleCount ? g_editor.componentNames_[i] : "C++ " + g_editor.componentNames_[i]
        );

    const auto dockBefore = g_editor.docks_.before();
    g_editor.componentsPanel_ = makeEditorPanel(
        kComponentsPanelPos,
        kComponentsPanelSize,
        "COMPONENTS",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        g_editor.componentsPanel_,
        IRComponents::C_HitBox2DGui{kComponentsPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(g_editor.componentsPanel_).zOrder_ = -1;
    g_editor.componentList_ = IRPrefab::Widget::makeList(
        kComponentListPos,
        kComponentListSize,
        std::move(rows),
        0,
        kComponentListItemHeight
    );
    g_editor.componentRootToggle_ = IRPrefab::Widget::makeCheckbox(
        kComponentRootTogglePos,
        kComponentRootToggleSize,
        "ROOT",
        false
    );
    g_editor.componentAttachBtn_ =
        IRPrefab::Widget::makeButton(kComponentAttachPos, kComponentButtonSize, "ATTACH");
    g_editor.componentDetachBtn_ =
        IRPrefab::Widget::makeButton(kComponentDetachPos, kComponentButtonSize, "DETACH");
    g_editor.componentStatusLabel_ =
        IRPrefab::Widget::makeLabel(kComponentStatusPos, "", {}, IRRender::TextSize::SMALL);
    g_editor.helpEntries_.push_back(
        {g_editor.componentsPanel_,
         "COMPONENTS: attach to the selected part, or the root with ROOT."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.componentList_,
         "COMPONENT: module components first, then C++ ones with a factory."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.componentAttachBtn_, "ATTACH: add the component; its fields appear below."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.componentDetachBtn_, "DETACH: remove the component."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.componentRootToggle_,
         "ROOT: target the entity root instead of the selected part."}
    );
    g_editor.docks_.collect("components", g_editor.componentsPanel_, DockSide::RIGHT, dockBefore);
}

// Builds the RECIPES panel and docks one panel per IREditor.registerPanel
// below it. A no-op without --module; false when a panel's build function
// raises, which fails the launch the same way a module load error does.
bool initModuleUi() {
    if (!g_editor.moduleHost_.loaded())
        return true;
    auto dockBefore = g_editor.docks_.before();
    g_editor.recipesPanel_ =
        makeEditorPanel(kRecipesPanelPos, kRecipesPanelSize, "RECIPES", g_editor.panelTitleFont_);
    IREntity::setComponent(g_editor.recipesPanel_, IRComponents::C_HitBox2DGui{kRecipesPanelSize});
    IREntity::getComponent<IRComponents::C_Widget>(g_editor.recipesPanel_).zOrder_ = -1;
    std::vector<std::string> names;
    const int labelWidth = kRecipeListSize.x - IRPrefab::Widget::defaultTheme().padding_ * 4;
    const auto labelText = widgetTextNow(IRRender::TextSize::SMALL);
    for (const ModuleRecipe &recipe : g_editor.moduleHost_.recipes()) {
        names.push_back(clipToWidth(recipe.name_, labelWidth, labelText));
    }
    const int initialRecipe = names.empty() ? -1 : 0;
    g_editor.recipeList_ = IRPrefab::Widget::makeList(
        kRecipeListPos,
        kRecipeListSize,
        std::move(names),
        initialRecipe,
        kRecipeListItemHeight,
        IRRender::TextSize::SMALL
    );
    for (int i = 0; i < kRecipeParamRowsPerPage; ++i) {
        const SliderGeometry geom = recipeParamSliderGeometry(i);
        g_editor.recipeSliders_[i] = IRPrefab::Widget::makeSlider(
            geom.pos_,
            geom.size_,
            "",
            0.0f,
            1.0f,
            0.0f,
            IRRender::TextSize::SMALL
        );
    }
    g_editor.recipeApplyBtn_ =
        IRPrefab::Widget::makeButton(kRecipeApplyPos, kRecipeApplySize, "APPLY");
    configureRecipeSliders(initialRecipe);
    g_editor.helpEntries_.push_back(
        {g_editor.recipesPanel_, "RECIPES: pick a module recipe, set its params, APPLY."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.recipeList_, "RECIPE: choose the module recipe to apply."}
    );
    g_editor.helpEntries_.push_back(
        {g_editor.recipeApplyBtn_, "APPLY: write the recipe's cells into the set (Ctrl+Z undoes)."}
    );

    g_editor.docks_.collect("recipes", g_editor.recipesPanel_, DockSide::LEFT, dockBefore);
    const std::vector<std::string> &panelNames = g_editor.moduleHost_.panelNames();
    for (std::size_t i = 0; i < panelNames.size(); ++i) {
        dockBefore = g_editor.docks_.before();
        const ivec2 pos = modulePanelPos(static_cast<int>(i));
        const IREntity::EntityId panel =
            makeEditorPanel(pos, kModulePanelSize, panelNames[i], g_editor.panelTitleFont_);
        IREntity::setComponent(panel, IRComponents::C_HitBox2DGui{kModulePanelSize});
        IREntity::getComponent<IRComponents::C_Widget>(panel).zOrder_ = -1;
        g_editor.dockedModulePanels_.push_back(DockedModulePanel{panel, pos});
        std::string error;
        if (!g_editor.moduleHost_.buildPanel(i, pos, kModulePanelSize, error)) {
            IR_LOG_ERROR("Module panel build failed: {}", error);
            return false;
        }
        g_editor.docks_.collect("module:" + panelNames[i], panel, DockSide::LEFT, dockBefore);
    }
    return true;
}

DocumentLocation legacyDocumentLocation() {
    return {std::string(kSceneSaveDir), std::string(kSceneBaseName)};
}

void settleDocumentEdits() {
    endRecipeHandleDrag();
    finishSculptStroke();
    finishPartEdits();
    for (const auto &row : g_editor.componentFieldRows_) {
        if (row.input_ != IREntity::kNullEntity && !row.checkbox_)
            IREntity::getComponent<C_WidgetState>(row.input_).focused_ = false;
    }
    updateComponentsPanel();
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.anim_.playing_ = false;
}

void clearDocumentRig() {
    if (g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
        IREntity::entityExists(g_editor.jointTool_.rigRoot_))
        IREntity::destroyTree(g_editor.jointTool_.rigRoot_);
    g_editor.jointTool_ = {};
}

void installDocumentRig(const std::optional<IRAsset::Rig> &rig) {
    clearDocumentRig();
    if (!rig)
        return;
    const auto root = ensureRigRoot();
    std::vector<IREntity::EntityId> joints;
    for (std::size_t index = 0; index < rig->joints_.size(); ++index) {
        const auto &joint = rig->joints_[index];
        const auto entity = IREntity::createEntity(
            C_LocalTransform{vec3(joint.translation_), joint.rotation_},
            C_Joint{},
            C_JointName{joint.name_}
        );
        const bool atRoot =
            joint.parentIndex_ == index || joint.parentIndex_ >= rig->joints_.size();
        IREntity::setParent(entity, atRoot ? root : joints[joint.parentIndex_]);
        IRPrefab::Gizmo::createJointMarker(entity);
        IRPrefab::Gizmo::createTranslateGizmoForAnchor(entity);
        joints.push_back(entity);
        g_editor.jointTool_.parentIdx_.push_back(
            atRoot ? -1 : static_cast<int>(joint.parentIndex_)
        );
    }
    auto &skeleton = IREntity::getComponent<C_Skeleton>(root);
    skeleton.joints_ = std::move(joints);
    skeleton.bindPose_ = IRPrefab::Rig::bindPose(*rig);
}

std::string compositeDocumentError() {
    if (g_editor.anim_.frameCount() != 1 || hasRigForCompositeConversion())
        return "Composite documents cannot save animation frames or rigs yet.";
    const auto &layers = g_editor.layerManager_.layers();
    if (layers.size() != 1 || layers[0].id_ != 0 || layers[0].name_ != "default" ||
        !layers[0].visible_ || g_editor.layerManager_.activeLayerId() != 0 ||
        layers[0].colorTag_.red_ != 180 || layers[0].colorTag_.green_ != 180 ||
        layers[0].colorTag_.blue_ != 200 || layers[0].colorTag_.alpha_ != 255)
        return "Composite documents cannot save layer metadata yet.";
    return {};
}

bool saveDocumentAt(const DocumentLocation &location) {
    settleDocumentEdits();
    if (!location.valid()) {
        g_editor.document_.failed("Enter a directory and a single filename for this document.");
        return false;
    }
    std::string error;
    const auto opposite =
        std::filesystem::path(location.directory_) /
        (g_editor.entitySceneMode_ ? IRAsset::voxelFrameFileName(location.baseName_, 0)
                                   : location.baseName_ + ".prefab.lua");
    std::error_code pathError;
    if (std::filesystem::exists(opposite, pathError) || pathError) {
        g_editor.document_.failed(
            "Target already belongs to another document kind; use a different name."
        );
        return false;
    }
    if (g_editor.entitySceneMode_) {
        error = compositeDocumentError();
        if (error.empty()) {
            const auto saved = g_editor.entityScene_.save(
                location.directory_,
                location.baseName_,
                g_editor.moduleHost_.recipes()
            );
            if (!saved.ok_)
                error = saved.error_;
        }
    } else {
        snapshotLiveToFrame(g_editor.anim_.activeFrame_);
        std::vector<std::vector<C_Voxel>> snapshots;
        for (const auto &frame : g_editor.anim_.frames_)
            snapshots.push_back(frame.voxels_);
        std::optional<IRAsset::Rig> rig;
        if (g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
            rig = skeletonToRig(g_editor.jointTool_.rigRoot_, g_editor.jointTool_.parentIdx_);
            const auto &joints =
                IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_).joints_;
            for (std::size_t index = 0; index < rig->joints_.size(); ++index) {
                const auto name = IREntity::getComponentOptional<C_JointName>(joints[index]);
                if (name)
                    rig->joints_[index].name_ = (*name)->name_;
            }
        }
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        const auto saved = saveEditorScene(
            location.directory_,
            location.baseName_,
            snapshots,
            set.size_,
            g_editor.layerManager_,
            g_editor.anim_,
            g_editor.symmetry_,
            rig ? &*rig : nullptr
        );
        if (!saved.ok_)
            error = saved.errorMsg_;
    }
    if (!error.empty()) {
        g_editor.document_.failed(error);
        g_editor.documentStatus_ = "SAVE FAILED: " + error;
        return false;
    }
    g_editor.document_.saved(location);
    g_editor.documentPanel_.setTarget(location);
    g_editor.documentStatus_ = "SAVED " + location.baseName_;
    return true;
}

// The replacement set allocates while the current document remains alive.
// A failed allocation or decode leaves the current selection and history intact.
bool replaceWithSingleDocument(
    LoadResult loaded, const DocumentLocation &location, bool newlyCreated
) {
    const auto &snapshot = loaded.frameSnapshots_[static_cast<std::size_t>(loaded.activeFrame_)];
    const auto origin = deriveSceneOrigin(loaded.gridSize_);
    const auto replacement = IREntity::createEntity(
        C_LocalTransform{origin},
        C_VoxelSetNew{
            ivec3(0),
            loaded.gridSize_,
            std::span<const C_Voxel>(snapshot),
            EntityAnchor::CORNER
        }
    );
    if (IREntity::getComponent<C_VoxelSetNew>(replacement).recordCount() != snapshot.size()) {
        IREntity::destroyEntity(replacement);
        g_editor.document_.failed(
            "Not enough voxel storage to open this document; current document kept."
        );
        return false;
    }
    closeLocalPartEdit();
    destroyRecipeHandles();
    const auto oldSingle =
        g_editor.entitySceneMode_ ? IREntity::kNullEntity : g_editor.editableVoxelSet_;
    g_editor.entityScene_.clear();
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    g_editor.entitySceneMode_ = false;
    g_editor.editableVoxelSet_ = replacement;
    g_editor.sceneVoxelSetEntity_ = replacement;
    g_editor.editableSceneSize_ = loaded.gridSize_;
    g_editor.editableSceneOrigin_ = origin;
    g_editor.anim_ = {};
    g_editor.anim_.frames_.clear();
    for (auto &frame : loaded.frameSnapshots_)
        g_editor.anim_.frames_.push_back(VoxelFrame{std::move(frame)});
    g_editor.anim_.fps_ = loaded.fps_;
    g_editor.anim_.loopMode_ = loaded.loopMode_;
    g_editor.anim_.activeFrame_ = loaded.activeFrame_;
    g_editor.symmetry_ = loaded.symmetry_;
    g_editor.layerManager_.resetAndLoad(loaded.layers_, loaded.activeLayerId_, loaded.nextLayerId_);
    installDocumentRig(loaded.rig_);
    g_editor.loftTool_.maskXZ_.assign(
        static_cast<std::size_t>(g_editor.editableSceneSize_.x) * g_editor.editableSceneSize_.z,
        false
    );
    g_editor.loftTool_.maskYZ_.assign(
        static_cast<std::size_t>(g_editor.editableSceneSize_.y) * g_editor.editableSceneSize_.z,
        false
    );
    if (g_editor.partsList_ != IREntity::kNullEntity)
        IRPrefab::Widget::setListItems(g_editor.partsList_, {});
    clearUndoHistory();
    syncAnimationControls();
    syncPartSizeReadout();
    if (g_editor.fpsSlider_ != IREntity::kNullEntity) {
        auto &slider = IREntity::getComponent<C_WidgetSlider>(g_editor.fpsSlider_);
        slider.minValue_ = IRMath::min(slider.minValue_, g_editor.anim_.fps_);
        slider.maxValue_ = IRMath::max(slider.maxValue_, g_editor.anim_.fps_);
        slider.currentValue_ = g_editor.anim_.fps_;
    }
    for (const auto &layer : g_editor.layerManager_.layers()) {
        if (!layer.visible_)
            applyLayerVisibility(layer.id_, false);
    }
    if (newlyCreated) {
        g_editor.document_.created();
        g_editor.initialFocusDelay_ = 2;
    } else
        g_editor.document_.opened(location);
    g_editor.documentStatus_ =
        newlyCreated ? "NEW UNTITLED DOCUMENT" : "OPENED " + location.baseName_;
    return true;
}

bool openDocumentAt(const DocumentLocation &location) {
    if (!location.valid()) {
        g_editor.document_.failed("Enter a valid document directory and name.");
        return false;
    }
    std::error_code error;
    const auto directory = std::filesystem::path(location.directory_);
    const bool composite =
        std::filesystem::exists(directory / (location.baseName_ + ".prefab.lua"), error);
    if (error) {
        g_editor.document_.failed(error.message());
        return false;
    }
    const bool single = std::filesystem::exists(
        directory / IRAsset::voxelFrameFileName(location.baseName_, 0),
        error
    );
    if (error || composite == single) {
        g_editor.document_.failed(
            composite ? "Ambiguous name: both voxel and composite documents exist."
                      : "No document found at this directory and name."
        );
        return false;
    }
    if (!composite) {
        auto loaded = loadEditorScene(location.directory_, location.baseName_);
        if (!loaded.ok_) {
            g_editor.document_.failed(loaded.errorMsg_);
            return false;
        }
        return replaceWithSingleDocument(std::move(loaded), location, false);
    }
    closeLocalPartEdit();
    const auto oldSingle =
        g_editor.entitySceneMode_ ? IREntity::kNullEntity : g_editor.editableVoxelSet_;
    const auto loaded = g_editor.entityScene_.load(
        g_editor.moduleHost_.script(),
        location.directory_,
        location.baseName_,
        g_editor.moduleHost_.recipes()
    );
    if (!loaded.ok_) {
        g_editor.document_.failed(loaded.error_);
        return false;
    }
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    clearDocumentRig();
    g_editor.layerManager_ = {};
    g_editor.anim_ = {};
    g_editor.symmetry_ = {};
    enterEntitySceneMode();
    clearUndoHistory();
    selectEditorPart(g_editor.entityScene_.selectedIndex());
    g_editor.document_.opened(location);
    g_editor.documentStatus_ = "OPENED " + location.baseName_;
    return true;
}

void performPendingDocumentAction() {
    auto &document = g_editor.document_;
    if (!document.pendingReady())
        return;
    const auto action = document.pendingAction();
    const auto target = document.pendingLocation();
    bool success = true;
    if (action == DocumentAction::CLOSE) {
        g_editor.documentCloseApproved_ = true;
        IRWindow::closeWindow();
        return;
    }
    if (action == DocumentAction::NEW_DOCUMENT) {
        LoadResult blank;
        blank.gridSize_ = nextPartSize();
        blank.layers_ = EditorLayerManager{}.layers();
        const std::size_t count =
            static_cast<std::size_t>(blank.gridSize_.x) * blank.gridSize_.y * blank.gridSize_.z;
        blank.frameSnapshots_.push_back(std::vector<C_Voxel>(count, C_Voxel{Color{0, 0, 0, 0}}));
        success = replaceWithSingleDocument(std::move(blank), {}, true);
    } else if (action == DocumentAction::OPEN || action == DocumentAction::RELOAD) {
        success = openDocumentAt(target);
        if (success)
            g_editor.documentPanel_.setTarget(target);
    }
    if (!success) {
        const auto error = document.error();
        document.cancelPending();
        document.failed(error);
    }
}

void requestDocumentAction(DocumentAction action, DocumentLocation target = {}) {
    stopMotionPreview();
    settleDocumentEdits();
    closeLocalPartEdit();
    setTransformMode(false);
    g_editor.loftTool_.active_ = false;
    g_editor.jointTool_.active_ = false;
    g_editor.document_.request(action, std::move(target));
    performPendingDocumentAction();
}

void beginDocumentSave(bool saveAs) {
    settleDocumentEdits();
    const auto target = saveAs || !g_editor.document_.location().valid()
                            ? g_editor.documentPanel_.target()
                            : g_editor.document_.location();
    if (!target.valid()) {
        g_editor.document_.failed("Enter a directory and document name before saving.");
        return;
    }
    const auto path =
        std::filesystem::path(target.directory_) /
        (g_editor.entitySceneMode_ ? target.baseName_ + ".prefab.lua"
                                   : IRAsset::voxelFrameFileName(target.baseName_, 0));
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) {
        g_editor.document_.failed(error.message());
        return;
    }
    if (exists && (saveAs || target != g_editor.document_.location())) {
        g_editor.overwriteTarget_ = target;
        setTransformMode(false);
        g_editor.loftTool_.active_ = false;
        return;
    }
    if (saveDocumentAt(target))
        performPendingDocumentAction();
}

void restoreDocumentModalWidgets() {
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::DOCUMENT_MODAL);
}

void updateDocumentModalWidgets() {
    const bool blocked = documentInteractionBlocked();
    const auto &documentWidgets = g_editor.documentPanel_.widgets();
    if (!blocked) {
        restoreDocumentModalWidgets();
        return;
    }
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::DOCUMENT_MODAL, true);
        if (auto state = IREntity::getComponentOptional<C_WidgetState>(id))
            **state = {};
    });
    IRCommand::getCommandManager().setKeyboardCaptured(true);
}

void updateDocuments() {
    if (g_editor.helpGuard_.blocked())
        return;
    g_editor.documentEscapeHandled_ = false;
    if (!g_editor.documentsEnabled_)
        return;
    const auto action = g_editor.documentPanel_.poll();
    const bool escape = documentInteractionBlocked() &&
                        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED);
    if (action != DocumentPanelAction::NONE || escape)
        restoreDocumentModalWidgets();
    g_editor.documentEscapeHandled_ = escape;
    if (action == DocumentPanelAction::CANCEL || escape) {
        g_editor.overwriteTarget_.reset();
        g_editor.document_.cancelPending();
    } else if (action == DocumentPanelAction::CONFIRM_OVERWRITE && g_editor.overwriteTarget_) {
        const auto target = *g_editor.overwriteTarget_;
        g_editor.overwriteTarget_.reset();
        if (saveDocumentAt(target))
            performPendingDocumentAction();
    } else if (action == DocumentPanelAction::DISCARD) {
        g_editor.document_.discardPendingChanges();
        performPendingDocumentAction();
    } else if (action == DocumentPanelAction::SAVE_CHANGES || action == DocumentPanelAction::SAVE) {
        beginDocumentSave(false);
    } else if (action == DocumentPanelAction::SAVE_AS) {
        beginDocumentSave(true);
    } else if (action == DocumentPanelAction::OPEN) {
        requestDocumentAction(DocumentAction::OPEN, g_editor.documentPanel_.target());
    } else if (action == DocumentPanelAction::NEW_DOCUMENT) {
        requestDocumentAction(DocumentAction::NEW_DOCUMENT);
    }
    g_editor.documentPanel_.update(g_editor.document_, g_editor.overwriteTarget_.has_value());
    updateDocumentModalWidgets();
}

constexpr unsigned workspaceMask(Workspace workspace) {
    return 1u << static_cast<unsigned>(workspace);
}

unsigned workspaceMembership(ivec2 pos) {
    const auto inside = [pos](ivec2 origin, ivec2 size) {
        return guiPointInRect(vec2(pos), origin, size);
    };
    constexpr unsigned sculpt = workspaceMask(Workspace::SCULPT);
    constexpr unsigned assemble = workspaceMask(Workspace::ASSEMBLE);
    constexpr unsigned generate = workspaceMask(Workspace::GENERATE);
    constexpr unsigned animate = workspaceMask(Workspace::ANIMATE);
    if (inside(kPalettePanelPos, kPalettePanelSize))
        return sculpt | generate;
    if (inside(ivec2(4, 558), ivec2(120, 96)) || inside(kPartSizePanelPos, kPartSizePanelSize))
        return sculpt;
    if (inside(kPartsPanelPos, kPartsPanelSize))
        return sculpt | assemble | generate;
    if (inside(kHierarchyPanelPos, kHierarchyPanelSize) || inside(kLodPanelPos, kLodPanelSize) ||
        inside(kArrayPanelPos, kArrayPanelSize) ||
        inside(kComponentsPanelPos, kComponentsPanelSize))
        return assemble;
    if (inside(kBakePanelPos, kBakePanelSize))
        return generate;
    if (inside(kAnimPanelPos, kAnimPanelSize) || inside(kBonePanelPos, kBonePanelSize) ||
        inside(kSkeletonPanelPos, kSkeletonPanelSize))
        return animate;
    if (inside(kRecipesPanelPos, kRecipesPanelSize))
        return generate;
    for (const auto &panel : g_editor.dockedModulePanels_) {
        if (inside(panel.pos_, kModulePanelSize))
            return generate;
    }
    return 0;
}

void appendEditorFocusBounds(IREntity::EntityId entity, std::vector<vec3> &points) {
    if (entity == IREntity::kNullEntity)
        return;
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!world)
        return;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto shape = IREntity::getComponentOptional<C_ShapeDescriptor>(entity);
    if (!set && !shape)
        return;
    const float radius =
        shape ? IRMath::SDF::boundingRadius((*shape)->shapeType_, (*shape)->params_) : 0.0f;
    for (unsigned corner = 0; corner < 8; ++corner) {
        const vec3 side((corner & 1u) != 0u, (corner & 2u) != 0u, (corner & 4u) != 0u);
        if (set) {
            const vec3 local = side * vec3((*set)->size_) - vec3(0.5f);
            points.push_back(voxelSetLocalToWorld(**set, **world, local));
        } else {
            const vec3 local = (side * 2.0f - vec3(1.0f)) * radius;
            points.push_back(
                (*world)->translation_ +
                IRMath::rotateVectorByQuat((*world)->scale_ * local, (*world)->rotation_)
            );
        }
    }
}

std::vector<vec3> editorFocusPoints() {
    std::vector<vec3> points;
    if (g_editor.motionPreview_.active()) {
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(g_editor.motionPreview_.part(part.id_), points);
    } else if (g_editor.localEdit_.active())
        appendEditorFocusBounds(g_editor.localEdit_.proxy(), points);
    else if (
        const auto *part = g_editor.entityScene_.selectedPart(); g_editor.entitySceneMode_ && part
    )
        appendEditorFocusBounds(part->entity_, points);
    else if (g_editor.entitySceneMode_) {
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(part.entity_, points);
    } else
        appendEditorFocusBounds(g_editor.editableVoxelSet_, points);
    return points;
}

vec3 editorPlaneCenter() {
    if (!g_editor.motionPreview_.active()) {
        if (const auto plane = editorConstructionPlane())
            return plane->center();
    }
    // A shape, detached part or staged preview has no editable grid. Orbit
    // about the base of the volume that Focus frames in that workspace.
    const auto points = editorFocusPoints();
    if (!points.empty()) {
        vec3 low = points.front(), high = low;
        for (const auto point : points) {
            low = IRMath::min(low, point);
            high = IRMath::max(high, point);
        }
        return {(low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, high.z};
    }
    return editorStampPlane().center();
}

void focusEditorWorkarea() {
    finishSculptStroke();
    finishPartEdits();
    g_editor.documentStatus_ = focusEditorPoints(editorFocusPoints())
                                   ? "FOCUSED IN THE CLEAR WORK AREA"
                                   : "FOCUS: SELECT CONTENT AND MAKE ROOM IN THE VIEWPORT";
}

void stopMotionPreview() {
    if (!g_editor.motionPreview_.active())
        return;
    g_editor.motionPreview_.stop();
    g_editor.motionPlaying_ = false;
    g_editor.motionElapsed_ = 0.0f;
    g_editor.motionFocusDelay_ = 0;
    g_editor.motionPanel_.setVisible(false);
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::MOTION_PREVIEW);
    g_editor.motionView_.restore();
    IRPrefab::Widget::setButtonLabel(g_editor.motionButton_, "Preview");
    g_editor.documentStatus_ = "Motion preview closed; authored poses unchanged.";
}

void toggleMotionPreview() {
    if (g_editor.motionPreview_.active()) {
        stopMotionPreview();
        return;
    }
    settleDocumentEdits();
    closeLocalPartEdit();
    setTransformMode(false);
    g_editor.loftTool_.active_ = false;
    g_editor.jointTool_.active_ = false;
    g_editor.bonePaint_.active_ = false;
    g_editor.motionView_.capture();
    ivec3 stageSize(16);
    if (const auto *part = g_editor.entityScene_.selectedPart()) {
        if (const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(part->entity_))
            stageSize = (*set)->size_;
    }
    const vec3 offset = localEditStageOrigin(g_editor.entityScene_, stageSize);
    const auto result = g_editor.motionPreview_.begin(g_editor.entityScene_, offset);
    if (!result.ok_) {
        g_editor.documentStatus_ = result.error_;
        return;
    }
    const auto &documents = g_editor.documentPanel_.widgets();
    const auto &preview = g_editor.motionPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (id == g_editor.motionButton_ || id == g_editor.focusButton_ ||
            std::find(documents.begin(), documents.end(), id) != documents.end() ||
            std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::MOTION_PREVIEW);
    });
    g_editor.motionView_.focus(offset);
    g_editor.motionPanel_.setVisible(true);
    g_editor.motionPanel_.update(0, false);
    // Clone world transforms become available after the next transform pipeline.
    g_editor.motionFocusDelay_ = 2;
    IRPrefab::Widget::setButtonLabel(g_editor.motionButton_, "Done preview");
    g_editor.documentStatus_ = "AUTO SPIN PREVIEW: seek, play, reset; save keeps authored poses.";
}

void updateMotionPreview() {
    if (documentInteractionBlocked())
        return;
    if (IRPrefab::Widget::wasClicked(g_editor.motionButton_))
        toggleMotionPreview();
    if (!g_editor.motionPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            g_editor.motionButton_,
            !g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()
        );
        return;
    }
    if (IRPrefab::Widget::wasClicked(g_editor.focusButton_))
        focusEditorWorkarea();
    if (g_editor.motionFocusDelay_ > 0 && --g_editor.motionFocusDelay_ == 0) {
        std::vector<vec3> points;
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(g_editor.motionPreview_.part(part.id_), points);
        if (!focusEditorPoints(points))
            g_editor.motionFocusDelay_ = 1;
    }
    const auto action = g_editor.motionPanel_.poll();
    if (action == MotionPreviewAction::DONE ||
        (!g_editor.documentEscapeHandled_ &&
         IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED))) {
        IRCommand::getCommandManager().setKeyboardCaptured(true);
        stopMotionPreview();
        return;
    }
    if (IRInput::checkKeyMouseButton(IRInput::kKeyButtonS, IRInput::PRESSED) &&
        IRInput::checkKeyMouseModifiers(IRInput::kModifierControl))
        beginDocumentSave(IRInput::checkKeyMouseModifiers(IRInput::kModifierShift));
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    if (action == MotionPreviewAction::PLAY_PAUSE) {
        g_editor.motionPlaying_ = !g_editor.motionPlaying_;
        g_editor.motionElapsed_ = 0.0f;
        if (g_editor.motionPlaying_ && g_editor.motionPreview_.tick() == kMotionPreviewLastTick)
            g_editor.motionPreview_.seek(0);
    } else if (action == MotionPreviewAction::STEP) {
        g_editor.motionPlaying_ = false;
        g_editor.motionPreview_.seek(
            IRMath::min(g_editor.motionPreview_.tick() + 1, kMotionPreviewLastTick)
        );
    } else if (action == MotionPreviewAction::RESET) {
        g_editor.motionPlaying_ = false;
        g_editor.motionElapsed_ = 0.0f;
        g_editor.motionPreview_.seek(0);
    } else if (g_editor.motionPanel_.requestedTick() != g_editor.motionPreview_.tick()) {
        g_editor.motionPlaying_ = false;
        g_editor.motionElapsed_ = 0.0f;
        g_editor.motionPreview_.seek(g_editor.motionPanel_.requestedTick());
    }
    if (g_editor.motionPlaying_ && !g_editor.motionPanel_.scrubbing()) {
        g_editor.motionElapsed_ += static_cast<float>(IRTime::deltaTime(IRTime::Events::UPDATE)) *
                                   kMotionPreviewTicksPerSecond;
        const int elapsedTicks = static_cast<int>(g_editor.motionElapsed_);
        g_editor.motionElapsed_ -= static_cast<float>(elapsedTicks);
        g_editor.motionPreview_.seek(
            IRMath::min(g_editor.motionPreview_.tick() + elapsedTicks, kMotionPreviewLastTick)
        );
        if (g_editor.motionPreview_.tick() == kMotionPreviewLastTick)
            g_editor.motionPlaying_ = false;
    }
    g_editor.motionPanel_.update(g_editor.motionPreview_.tick(), g_editor.motionPlaying_);
}

void closeLodComparison() {
    if (!g_editor.lodPreview_.active())
        return;
    g_editor.lodPreviewPanel_.setVisible(false);
    g_editor.lodPreview_.stop();
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::LOD_COMPARISON);
    g_editor.lodView_.restore();
    g_editor.documentStatus_ = "LOD comparison closed; authored parts unchanged.";
}

void prepareLodCapture() {
    const auto request = g_editor.lodCapture_.request();
    if (!request)
        return;
    g_editor.lodPreview_.setTier(request->tier_);
    IRRender::setCameraZoom(request->zoom_);
    g_editor.lodCaptureSettle_ = 3;
}

void openLodComparison() {
    if (!g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()) {
        g_editor.documentStatus_ = "Create a part before comparing its LODs.";
        return;
    }
    settleDocumentEdits();
    closeLocalPartEdit();
    stopMotionPreview();
    setTransformMode(false);
    hideSculptGhost();
    g_editor.lodView_.capture();
    const auto offset = localEditStageOrigin(g_editor.entityScene_, ivec3(16));
    const auto result = g_editor.lodPreview_.begin(g_editor.entityScene_, offset);
    if (!result.ok_) {
        g_editor.documentStatus_ = result.error_;
        return;
    }
    std::vector<vec3> points;
    for (const auto &part : g_editor.entityScene_.parts())
        appendEditorFocusBounds(part.entity_, points);
    vec3 low = points.empty() ? vec3(0) : points.front();
    vec3 high = low;
    for (const auto point : points) {
        low = IRMath::min(low, point);
        high = IRMath::max(high, point);
    }
    g_editor.lodStageCenter_ = (low + high) * 0.5f + offset;
    g_editor.lodView_.focus(g_editor.lodStageCenter_);
    IRRender::setCameraVisualYaw(IRMath::degrees(g_editor.lodView_.yaw_));
    const auto &preview = g_editor.lodPreviewPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::LOD_COMPARISON);
    });
    const auto viewport = IRRender::getViewport();
    const int width = IRMath::min(1024, viewport.x / 16 * 16);
    const int height = IRMath::min(768, viewport.y / 16 * 16);
    IRRender::setCameraZoom(16.0f);
    g_editor.lodStageView_.capture();
    bool clipped = false;
    for (const auto point : points) {
        const vec2 pixel = IRRender::windowPointsToFramebufferPx(
            vec2(IRRender::worldPos3DToMouseScreenPxExact(point + offset))
        );
        const vec2 delta = IRMath::abs(pixel - vec2(viewport) * 0.5f);
        clipped = clipped || delta.x >= width * 0.5f || delta.y >= height * 0.5f;
    }
    g_editor.lodCapture_.begin({width, height}, clipped);
    prepareLodCapture();
}

void holdLodComparisonView() {
    if (!g_editor.lodPreview_.active())
        return;
    if (const auto request = g_editor.lodCapture_.request()) {
        g_editor.lodStageView_.restore();
        IRRender::setCameraZoom(request->zoom_);
    } else {
        g_editor.lodView_.restore();
    }
}

void captureLodComparison() {
    if (!g_editor.lodPreview_.active() || !g_editor.lodCapture_.request())
        return;
    if (g_editor.lodCaptureSettle_-- > 0)
        return;
    const auto request = *g_editor.lodCapture_.request();
    const auto origin = (IRRender::getViewport() - request.size_) / 2;
    auto image = IRRender::captureComparisonImage(origin, request.size_);
    if (!image || !g_editor.lodCapture_.accept(std::move(*image))) {
        closeLodComparison();
        g_editor.documentStatus_ = "Could not capture LOD comparison.";
        return;
    }
    if (g_editor.lodCapture_.complete()) {
        const vec2 pixelScale = IRRender::windowPointsToFramebufferPx(
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(128))) -
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(0)))
                                ) /
                                128.0f;
        const int scale = IRMath::roundHalfUp(pixelScale.x);
        if (scale < 1 || IRMath::abs(pixelScale.x - scale) > 0.001f ||
            IRMath::abs(pixelScale.y - scale) > 0.001f ||
            !g_editor.lodPreviewPanel_.setImages(g_editor.lodCapture_, scale)) {
            closeLodComparison();
            g_editor.documentStatus_ =
                "LOD native-size comparison requires uniform integer UI scale.";
            return;
        }
        g_editor.lodPreviewPanel_.setVisible(true);
        g_editor.lodView_.restore();
    } else
        prepareLodCapture();
}

void updateLodComparison() {
    if (documentInteractionBlocked() || g_editor.motionPreview_.active())
        return;
    if (IRPrefab::Widget::wasClicked(g_editor.lodCompareButton_))
        openLodComparison();
    if (!g_editor.lodPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            g_editor.lodCompareButton_,
            !g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()
        );
        return;
    }
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    g_editor.lodPreviewPanel_.updateSelection();
    const auto action = g_editor.lodPreviewPanel_.poll();
    if (action == LodComparisonAction::DONE ||
        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED)) {
        closeLodComparison();
    } else if (action == LodComparisonAction::REFRESH) {
        closeLodComparison();
        openLodComparison();
    } else if (action == LodComparisonAction::DERIVE) {
        const auto *source = g_editor.entityScene_.selectedPart();
        const auto derived =
            source ? deriveLodPart(
                         g_editor.entityScene_,
                         source->id_,
                         static_cast<IRRender::LodLevel>(g_editor.lodPreviewPanel_.selectedTier())
                     )
                   : std::nullopt;
        closeLodComparison();
        if (!derived)
            return;
        const auto restored =
            restoreDerivedLodPart(g_editor.entityScene_, g_editor.moduleHost_.script(), *derived);
        if (!restored.ok()) {
            g_editor.documentStatus_ = restored.error_;
            return;
        }
        commitPartCreation({restored.entity_});
        g_editor.documentStatus_ =
            derived->overlapsSourceBand_
                ? "LOD copy created. Source also uses this tier: narrow its band before editing."
                : "LOD copy created at the same size and origin. Edit this tier independently.";
    }
}

void selectWorkspace(std::size_t i) {
    if (static_cast<Workspace>(i) != Workspace::SCULPT)
        closeLocalPartEdit();
    finishSculptStroke();
    finishPartEdits();
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.shapesPanel_.setVisible(false);
    g_editor.workspace_ = static_cast<Workspace>(i);
    g_editor.loftTool_.active_ = false;
    if (g_editor.workspace_ != Workspace::ANIMATE && g_editor.workspace_ != Workspace::ALL) {
        g_editor.bonePaint_.active_ = false;
        g_editor.jointTool_.active_ = false;
        g_editor.anim_.playing_ = false;
    }
}

void updateWorkspaces() {
    if (g_editor.helpGuard_.blocked())
        return;
    if (authoringInteractionBlocked())
        return;
    g_editor.docks_.restoreClipped();
    g_editor.shapesPanel_.setVisible(g_editor.shapesPanel_.visible());
    if (g_editor.localEditButton_ != IREntity::kNullEntity) {
        if (IRPrefab::Widget::wasClicked(g_editor.localEditButton_))
            IRCommand::invokeAction(kLocalEditAction.id_);
        const auto *part = g_editor.entityScene_.selectedPart();
        IRPrefab::Widget::setDisabled(
            g_editor.localEditButton_,
            !g_editor.localEdit_.active() && (!part || part->kind_ != EditorPartKind::VOXEL_SET)
        );
        IRPrefab::Widget::setButtonLabel(
            g_editor.localEditButton_,
            g_editor.localEdit_.active() ? "Done edit" : "Local edit"
        );
    }
    if (g_editor.documentStatusLabel_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setLabelText(
            g_editor.documentStatusLabel_,
            clipToWidth(g_editor.documentStatus_, 450, widgetTextNow(IRRender::TextSize::SMALL))
        );
    }
    for (std::size_t i = 0; i < g_editor.workspaceButtons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(g_editor.workspaceButtons_[i]))
            IRCommand::invokeAction(kWorkspaceActions[i].id_);
        const bool selected = static_cast<std::size_t>(g_editor.workspace_) == i;
        IRPrefab::Widget::setButtonLabel(
            g_editor.workspaceButtons_[i],
            selected ? std::string(kSelectedWorkspaceMark) + kWorkspaceLabels[i]
                     : kWorkspaceLabels[i]
        );
    }
    IREntity::forEachComponent<C_Widget>([](IREntity::EntityId id, C_Widget &widget) {
        const auto &shapeWidgets = g_editor.shapesPanel_.widgets();
        if (std::find(shapeWidgets.begin(), shapeWidgets.end(), id) != shapeWidgets.end())
            return;
        const auto &previewWidgets = g_editor.motionPanel_.widgets();
        if (std::find(previewWidgets.begin(), previewWidgets.end(), id) != previewWidgets.end())
            return;
        const auto &lodWidgets = g_editor.lodPreviewPanel_.widgets();
        if (std::find(lodWidgets.begin(), lodWidgets.end(), id) != lodWidgets.end())
            return;
        const auto &documentWidgets = g_editor.documentPanel_.widgets();
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        auto found = g_editor.workspaceMembers_.find(id);
        if (found == g_editor.workspaceMembers_.end()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (!position)
                return;
            const unsigned mask =
                workspaceMembership(g_editor.docks_.homePosition(id, (*position)->pos_));
            if (mask == 0)
                return;
            found = g_editor.workspaceMembers_.emplace(id, WorkspaceMember{mask}).first;
        }
        auto &member = found->second;
        bool allowed = g_editor.workspace_ == Workspace::ALL ||
                       (member.mask_ & workspaceMask(g_editor.workspace_)) != 0;
        if (g_editor.localEdit_.active()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (position) {
                const auto home = g_editor.docks_.homePosition(id, (*position)->pos_);
                if (home.x >= 4 && home.x < 124 && home.y >= 558 && home.y < 654)
                    allowed = false;
            }
        }
        if (!allowed) {
            g_editor.widgetHideReasons_.add(id, widget, HideReason::WORKSPACE);
        } else if (g_editor.widgetHideReasons_.contains(id, HideReason::WORKSPACE))
            g_editor.widgetHideReasons_.remove(id, HideReason::WORKSPACE);
    });
    if (g_editor.docks_.update(
            !g_editor.sculpt_.cameraInputBlocked_ && !authoringInteractionBlocked()
        )) {
        finishSculptStroke();
        g_editor.fillTool_.dragging_ = false;
        g_editor.shapePlacement_.cancel();
        hideSculptGhost();
    }
    if (!g_editor.docks_.status().empty())
        g_editor.documentStatus_ = g_editor.docks_.status();
    if (g_editor.focusButton_ != IREntity::kNullEntity &&
        IRPrefab::Widget::wasClicked(g_editor.focusButton_))
        IRCommand::invokeAction(kFocusAction.id_);
    if (IRPrefab::Widget::wasClicked(g_editor.resetViewButton_))
        resetEditorView();
    if (IRPrefab::Widget::wasClicked(g_editor.resetLayoutButton_))
        g_editor.docks_.reset();
    if (g_editor.initialFocusDelay_ > 0 && --g_editor.initialFocusDelay_ == 0) {
        if (g_editor.entitySceneMode_) {
            focusEditorWorkarea();
        } else {
            const auto plane = editorStampPlane();
            const vec3 first = plane.origin_ + vec3(-0.5f, -0.5f, plane.size_.z - 0.5f);
            const vec3 x(plane.size_.x, 0, 0), y(0, plane.size_.y, 0);
            focusEditorPoints(std::array{first, first + x, first + y, first + x + y});
        }
    }
}

// Times each editor-registered action ran, by id: what a session's
// `ActionCheckKind::RUNS` reads to prove a chord or a click fired exactly once.

void registerEditorAction(
    const EditorActionRow &row, std::function<void()> body, int shortcut = 0
) {
    IRCommand::ActionSpec spec;
    spec.id_ = row.id_;
    spec.label_ = row.label_;
    spec.section_ = row.section_;
    if (shortcut)
        spec.defaultChords_ = {
            {static_cast<IRInput::KeyMouseButtons>(IRInput::kKeyButton0 + shortcut),
             IRInput::kModifierNone}
        };
    spec.available_ = [id = std::string(row.id_)]() {
        return !documentInteractionBlocked() && !g_editor.helpGuard_.blocked() &&
               !g_editor.motionPreview_.active() && !g_editor.lodPreview_.active() &&
               !g_editor.sculpt_.cameraInputBlocked_ &&
               (g_editor.actionsGuard_.invoking() || IRPrefab::ActionsWindow::isOpen() ||
                IRPrefab::Widget::actionWidget(id) != IREntity::kNullEntity);
    };
    spec.invoke_ = [id = std::string(row.id_), body = std::move(body)]() {
        ++g_editor.editorActionRuns_[id];
        body();
    };
    IRCommand::registerAction(std::move(spec));
}

// Register every action before loading keymap overrides.
void registerEditorActions() {
    IRCommand::actions().adoptNamedCommands("editor", adoptedCommandSection);
    static_assert(kSculptToolbarActions.size() == kSculptButtons.size());
    for (std::size_t i = 0; i < kSculptToolbarActions.size(); ++i)
        registerEditorAction(
            kSculptToolbarActions[i],
            [i]() { activateSculptButton(i); },
            kSculptButtons[i].shortcutNumber_
        );
    for (std::size_t i = 0; i < kWorkspaceActions.size(); ++i)
        registerEditorAction(kWorkspaceActions[i], [i]() { selectWorkspace(i); });
    registerEditorAction(kLocalEditAction, []() { toggleLocalPartEdit(); });
    registerEditorAction(kFocusAction, []() { focusEditorWorkarea(); });
    for (int axis = 0; axis < kPartSizeAxisCount; ++axis) {
        const auto index = static_cast<std::size_t>(axis);
        const auto revealField = [index]() {
            IRPrefab::ActionsWindow::setOpen(false);
            g_editor.actionsGuard_.prepare(g_editor.widgetHideReasons_);
            if (!IRPrefab::Widget::isVisible(g_editor.partDimensions_[index].widgets()[1]))
                selectWorkspace(0);
        };
        registerEditorAction(kPartSizeFocusActions[index], [index, revealField]() {
            revealField();
            IRPrefab::Widget::focus(g_editor.partDimensions_[index].widgets()[1]);
        });
        registerEditorAction(kPartSizeIncreaseActions[index], [index, revealField]() {
            revealField();
            const auto field = g_editor.partDimensions_[index].widgets()[1];
            IRPrefab::Widget::setNumberFieldValue(
                field,
                IRPrefab::Widget::numberFieldValue(field) + 1
            );
        });
        registerEditorAction(kPartSizeDecreaseActions[index], [index, revealField]() {
            revealField();
            const auto field = g_editor.partDimensions_[index].widgets()[1];
            IRPrefab::Widget::setNumberFieldValue(
                field,
                IRPrefab::Widget::numberFieldValue(field) - 1
            );
        });
    }
    IRPrefab::ActionsWindow::registerToggleAction();
    if (const auto load = IRPrefab::ActionsWindow::attachUserKeymap("voxel_editor");
        load && load->status_ != IRCommand::KeymapLoadStatus::LOADED &&
        load->status_ != IRCommand::KeymapLoadStatus::MISSING) {
        IR_LOG_WARN("Keymap not applied: {}", load->message_);
    }
}

void bindEditorActionWidgets() {
    IRPrefab::Widget::bindAction(g_editor.shapesPanel_.eraseButton(), "editor.erase_mode");
    for (std::size_t i = 0; i < g_editor.sculpt_.buttons_.size(); ++i) {
        IRPrefab::Widget::bindAction(g_editor.sculpt_.buttons_[i], kSculptToolbarActions[i].id_);
        g_editor.shortcutHints_.add(g_editor.sculpt_.buttons_[i], kSculptToolbarActions[i].label_);
    }
    for (std::size_t i = 0; i < g_editor.workspaceButtons_.size() && i < kWorkspaceActions.size();
         ++i)
        IRPrefab::Widget::bindAction(g_editor.workspaceButtons_[i], kWorkspaceActions[i].id_);
    if (g_editor.localEditButton_ != IREntity::kNullEntity)
        IRPrefab::Widget::bindAction(g_editor.localEditButton_, kLocalEditAction.id_);
    if (g_editor.focusButton_ != IREntity::kNullEntity)
        IRPrefab::Widget::bindAction(g_editor.focusButton_, kFocusAction.id_);
    for (int axis = 0; axis < kPartSizeAxisCount; ++axis) {
        const auto index = static_cast<std::size_t>(axis);
        const auto widgets = g_editor.partDimensions_[index].widgets();
        IRPrefab::Widget::bindAction(widgets[0], kPartSizeDecreaseActions[index].id_);
        IRPrefab::Widget::bindAction(widgets[1], kPartSizeFocusActions[index].id_);
        IRPrefab::Widget::bindAction(widgets[2], kPartSizeIncreaseActions[index].id_);
    }
    for (const auto &[widget, id] : IRPrefab::Widget::actionWidgets())
        g_editor.shortcutHints_.add(widget, "");
}

} // namespace IRVoxelEditor

void initSystems();
void initCommands();
void initEntities();

// Lua host for --module, in EVAL mode (hot reload matters here, per-tick cost
// does not). Must register before IREngine::init, which runs the callbacks; a
// registration after init never runs.
void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.registerTypeFromTraits<C_LocalTransform>();
        script.registerTypeFromTraits<C_AutoSpin>();
        // initSystems places this instance right after WIDGET_INPUT, where a
        // module's IRGui onClick handlers need it.
        IRVoxelEditor::g_editor.widgetLuaDispatchId_ =
            script.registerPrefabSystem<IRSystem::WIDGET_LUA_DISPATCH>();
        script.setEcsDefaultMode(IRScript::EcsMode::EVAL);
        IRVoxelEditor::g_editor.moduleHost_.bind(script);
    });
}

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: voxel_editor");
    registerLuaBindings();
    IR_LOG_INFO("  Left-drag: AABB box-fill between drag-start and drag-end");
    IR_LOG_INFO("  Shift + left-drag: line-fill along dominant axis");
    IR_LOG_INFO("  Ctrl + left-click: face-fill (flood-fill axis-plane of hit face)");
    IR_LOG_INFO("  Left-click (no drag): place single voxel adjacent to hit face");
    IR_LOG_INFO("  I + any place gesture: place on the FAR side of the hit face");
    IR_LOG_INFO("    (on a top face that is BELOW it — the only way to grow downward)");
    IR_LOG_INFO("  Right-drag / Alt+left-drag: rotate; I+left: place inward; ERASE or V: remove");
    IR_LOG_INFO("  V: toggle erase-fill mode (left-click place/box/line/face gestures erase)");
    IR_LOG_INFO("  Escape: cancel active drag without committing");
    IR_LOG_INFO("  Middle-drag: pan camera");
    IR_LOG_INFO("  Two-finger swipe: orbit yaw/pitch; pinch: zoom under pointer; Shift+swipe: pan");
    IR_LOG_INFO("  Q/E: snap-rotate 90 deg CCW/CW");
    IR_LOG_INFO("  Home: reset camera; Space+left: pan");
    if constexpr (IRPlatform::kIsMacOS)
        IR_LOG_INFO("  Mac: Fn+Left (Home) or Cmd+0 resets; Option+drag orbits at the pointer");
    IR_LOG_INFO("  Ctrl+Z: undo  Ctrl+Y / Ctrl+Shift+Z: redo");
    IR_LOG_INFO("  X/Y/Z: toggle X/Y/Z mirror symmetry");
    IR_LOG_INFO("  Left/Right arrow: previous/next frame");
    IR_LOG_INFO("  P: play/pause  Shift+A: add frame  Shift+D: duplicate  Backspace: delete frame");
    IR_LOG_INFO("  L: toggle loop mode (LOOP / PING-PONG)");
    IR_LOG_INFO("  F: toggle loft mode (paint XZ+YZ profiles)  Enter: stamp  C: clear masks");
    IR_LOG_INFO("  J: toggle joint authoring  B: add joint to chain  R: start new chain");
    IR_LOG_INFO("  N: toggle bone-paint mode (click swatch in BONE panel to pick bone)");
    IR_LOG_INFO("  Joint arrows place (re-binds at release); rings FK-pose (live deform)");
    IR_LOG_INFO("  T: set current pose as bind (joint mode)");
    IREngine::args().numbers(
        "--scene-size",
        "editable voxel grid dims: X Y Z (interactive default 32 32 16)",
        3
    );
    // Authoring sessions: replay a recipe of editor gestures
    // through the GUI-test harness instead of the standing shot table. Needs
    // --auto-screenshot as well (that is what wires the harness at all).
    IREngine::args().enumValue(
        "--gui-session",
        "replay an authoring session's scripted gestures",
        IRVoxelEditor::Session::names(),
        "none"
    );
    IREngine::args().string(
        "--module",
        "load a creation module: runs <dir>/init.lua in the editor's Lua VM",
        ""
    );
    IREngine::args()
        .string("--module-files", "bind IRFile in the module VM under an existing directory", "");
    IREngine::args().string("--module-arg", "pass one string to IREditor.moduleArg()", "");
    IREngine::args()
        .string("--module-session", "replay an authoring session registered by --module", "");
    IREngine::args().flag(
        IRPrefab::GuiAudit::kLayoutCheckFlag,
        IRPrefab::GuiAudit::kLayoutCheckFlagHelp
    );
    IREngine::args().flag(
        "--reference-scene",
        "open the seeded diagnostic scene instead of a blank sculpt"
    );
    IREngine::args()
        .integer("--profile-frames", "time a fixed voxel shadow scene for N frames and exit", 0)
        .number(
            "--home-zoom",
            "reset view zoom (0 keeps current zoom)",
            IRVoxelEditor::g_editor.homeZoom_
        )
        .number(
            "--scroll-zoom-rate",
            "zoom octaves per vertical scroll unit",
            IRVoxelEditor::g_editor.scrollZoomRate_
        )
        .number("--profile-yaw", "fixed shadow profile camera yaw in degrees", 30.0f)
        .number("--profile-zoom", "fixed shadow profile camera zoom", 4.0f)
        .flag("--no-stage-timing", "collect wall-frame timing without GPU stage timestamps");
    IREngine::args().flag("--legacy-view", "use the yaw-only camera for compatibility validation");
    IREngine::args().string("--scroll-input", "scroll device: auto, wheel, or trackpad", "auto");
    IREngine::init(argc, argv);
    IRVoxelEditor::g_editor.sculpt_.referenceScene_ = IREngine::args().getFlag("--reference-scene");
    IRVoxelEditor::g_editor.guiAssertLatch_.layoutCheck_ =
        IREngine::args().getFlag(IRPrefab::GuiAudit::kLayoutCheckFlag);
    const auto exitCleanly = [](int code) {
        IRWindow::closeWindow();
        IREngine::gameLoop();
        return code;
    };
    auto &navigation = IRVoxelEditor::g_editor;
    navigation.homeZoom_ = IREngine::args().getFloat("--home-zoom");
    navigation.scrollZoomRate_ = IREngine::args().getFloat("--scroll-zoom-rate");
    if (!IRMath::isFinite(navigation.homeZoom_) ||
        (navigation.homeZoom_ != 0 &&
         (navigation.homeZoom_ < IRConstants::kTrixelCanvasZoomMin.x ||
          navigation.homeZoom_ > IRConstants::kTrixelCanvasZoomMax.x)) ||
        !IRMath::isFinite(navigation.scrollZoomRate_) || navigation.scrollZoomRate_ <= 0) {
        IR_LOG_ERROR(
            "Home zoom must be 0 or within the camera zoom range; scroll rate must be finite and "
            "positive."
        );
        return exitCleanly(2);
    }
    if (IREngine::args().wasProvided("--profile-frames")) {
        auto &editor = IRVoxelEditor::g_editor;
        editor.profileFrames_ = IREngine::args().getInt("--profile-frames");
        editor.profileYawDegrees_ = IREngine::args().getFloat("--profile-yaw");
        editor.profileZoom_ = IREngine::args().getFloat("--profile-zoom");
        if (editor.profileFrames_ <= 0 || !IRMath::isFinite(editor.profileYawDegrees_) ||
            !IRMath::isFinite(editor.profileZoom_) || editor.profileZoom_ <= 0.0f) {
            IR_LOG_ERROR("Profile requires positive frames/zoom and finite yaw/zoom");
            return exitCleanly(2);
        }
        for (const char *flag :
             {"--auto-screenshot",
              "--auto-record",
              "--gui-session",
              "--module",
              "--module-session",
              "--reference-scene",
              "--scene-size"}) {
            if (IREngine::args().wasProvided(flag)) {
                IR_LOG_ERROR("--profile-frames cannot be combined with {}", flag);
                return exitCleanly(2);
            }
        }
        IREngine::enableFrameTiming(true);
        IRRender::gpuStageTiming().enabled_ = !IREngine::args().getFlag("--no-stage-timing");
    } else if (
        IREngine::args().wasProvided("--profile-yaw") ||
        IREngine::args().wasProvided("--profile-zoom") ||
        IREngine::args().wasProvided("--no-stage-timing")
    ) {
        IR_LOG_ERROR("Profile options require --profile-frames");
        return exitCleanly(2);
    }
    {
        const std::vector<float> &dims = IREngine::args().getFloats("--scene-size");
        if (dims.size() == 3 && dims[0] >= 1.0f && dims[1] >= 1.0f && dims[2] >= 1.0f) {
            IRVoxelEditor::g_editor.editableSceneSize_ = ivec3(
                static_cast<int>(dims[0]),
                static_cast<int>(dims[1]),
                static_cast<int>(dims[2])
            );
        } else if (
            IREngine::args().getEnum("--gui-session") == "none" &&
            IREngine::args().getString("--module-session").empty() &&
            !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
            !IREngine::args().wasProvided("--profile-frames") &&
            IREngine::args().autoScreenshotWarmupFrames() == 0
        ) {
            IRVoxelEditor::g_editor.editableSceneSize_ = {32, 32, 16};
        }
        IRVoxelEditor::g_editor.editableSceneOrigin_ =
            IRVoxelEditor::deriveSceneOrigin(IRVoxelEditor::g_editor.editableSceneSize_);
        IR_LOG_INFO(
            "Editor scene size: {}x{}x{} (origin {},{},{})",
            IRVoxelEditor::g_editor.editableSceneSize_.x,
            IRVoxelEditor::g_editor.editableSceneSize_.y,
            IRVoxelEditor::g_editor.editableSceneSize_.z,
            IRVoxelEditor::g_editor.editableSceneOrigin_.x,
            IRVoxelEditor::g_editor.editableSceneOrigin_.y,
            IRVoxelEditor::g_editor.editableSceneOrigin_.z
        );
    }
    // A module loads before the session builds: module_loaded resolves its
    // expectations against what the module registered.
    const std::string moduleDir = IREngine::args().getString("--module");
    const std::string moduleFiles = IREngine::args().getString("--module-files");
    const std::string moduleArg = IREngine::args().getString("--module-arg");
    const std::string moduleSession = IREngine::args().getString("--module-session");
    const std::string guiSession = IREngine::args().getEnum("--gui-session");
    const bool moduleFilesProvided = IREngine::args().wasProvided("--module-files");
    const bool moduleArgProvided = IREngine::args().wasProvided("--module-arg");
    if (moduleFilesProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-files requires --module <dir>");
        return exitCleanly(2);
    }
    if (moduleArgProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-arg requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && moduleDir.empty()) {
        IR_LOG_ERROR("--module-session requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && guiSession != "none") {
        IR_LOG_ERROR("--module-session cannot be combined with --gui-session {}", guiSession);
        return exitCleanly(2);
    }
    if (moduleFilesProvided) {
        std::error_code error;
        if (!std::filesystem::is_directory(moduleFiles, error)) {
            IR_LOG_ERROR("--module-files directory not found: {}", moduleFiles);
            return exitCleanly(2);
        }
        IRVoxelEditor::g_editor.moduleHost_.script().bindLuaFiles(moduleFiles);
    }
    IRVoxelEditor::g_editor.moduleHost_.setModuleArg(moduleArg);
    if (!moduleDir.empty()) {
        std::string error;
        if (!IRVoxelEditor::g_editor.moduleHost_.load(moduleDir, error)) {
            IR_LOG_ERROR("Module load failed: {}", error);
            return exitCleanly(2);
        }
        IR_LOG_INFO(
            "module_loaded dir={} components={} recipes={} panels={} sessions={}",
            moduleDir,
            IRVoxelEditor::g_editor.moduleHost_.componentCount(),
            IRVoxelEditor::g_editor.moduleHost_.recipes().size(),
            IRVoxelEditor::g_editor.moduleHost_.panelNames().size(),
            IRVoxelEditor::g_editor.moduleHost_.sessionNames().size()
        );
    }
    if (!moduleSession.empty()) {
        const std::vector<std::string> &names = IRVoxelEditor::g_editor.moduleHost_.sessionNames();
        if (std::find(names.begin(), names.end(), moduleSession) == names.end()) {
            std::string available;
            for (const std::string &name : names)
                available += (available.empty() ? "" : ", ") + name;
            IR_LOG_ERROR(
                "Unknown --module-session '{}'; registered module sessions: {}",
                moduleSession,
                available.empty() ? "(none)" : available
            );
            return exitCleanly(2);
        }
    }
    // Build the session recipe before the systems are wired — initSystems hands
    // its shot table to the harness. A recipe that cannot aim one of its
    // gestures is a hard error rather than a partial replay: a session that
    // silently drops an op authors the wrong entity and saves it anyway.
    IRVoxelEditor::g_editor.sessionId_ = moduleSession.empty()
                                             ? IRVoxelEditor::Session::idFromName(guiSession)
                                             : IRVoxelEditor::Session::Id::MODULE;
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IREngine::args().autoScreenshotWarmupFrames() > 0)
        IRVoxelEditor::g_editor.sessionId_ = IRVoxelEditor::Session::Id::SCULPT_WORKFLOW;
    if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
        const IRVoxelEditor::Session::ModuleSessionSpec moduleSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE_LOADED
                ? IRVoxelEditor::resolveModuleSessionSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::ModuleSessionSpec{};
        const IRVoxelEditor::Session::ComponentAttachSpec componentSpec =
            IRVoxelEditor::Session::usesComponentSpec(IRVoxelEditor::g_editor.sessionId_)
                ? IRVoxelEditor::resolveComponentAttachSpec(
                      IRVoxelEditor::g_editor,
                      IRVoxelEditor::g_editor.sessionId_
                  )
                : IRVoxelEditor::Session::ComponentAttachSpec{};
        const IRVoxelEditor::Session::CompositeProofSpec proofSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::COMPOSITE_PROOF
                ? IRVoxelEditor::resolveCompositeProofSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::CompositeProofSpec{};
        const std::optional<IRVoxelEditor::ModuleSessionView> moduleView =
            IRVoxelEditor::g_editor.moduleHost_.loaded()
                ? std::optional<IRVoxelEditor::ModuleSessionView>{IRVoxelEditor::g_editor
                                                                      .moduleHost_.sessionView()}
                : std::nullopt;
        IRVoxelEditor::g_editor.session_ =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE
                ? IRVoxelEditor::g_editor.moduleHost_.buildSession(
                      moduleSession,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_
                  )
                : IRVoxelEditor::Session::build(
                      IRVoxelEditor::g_editor.sessionId_,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_,
                      !IREngine::args().getFlag("--legacy-view"),
                      moduleSpec,
                      componentSpec,
                      proofSpec,
                      moduleView ? &*moduleView : nullptr
                  );
        if (!IRVoxelEditor::g_editor.session_.ok()) {
            for (const std::string &error : IRVoxelEditor::g_editor.session_.errors_)
                IR_LOG_ERROR("Session recipe error: {}", error);
            return exitCleanly(1);
        }
        // Resolve the shot table only now that the recipe sits in the storage
        // it keeps for the whole run — the shots point into its segments.
        IRVoxelEditor::Session::resolveShots(IRVoxelEditor::g_editor.session_);
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT) {
            for (int shot = 0;
                 shot < static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ = IRMath::radians(
                    static_cast<float>(IRVoxelEditor::screenAlignmentCase(shot).yawDegrees_)
                );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kViewportScrollShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::viewportScrollYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT) {
            for (int shot = 0; shot < IRVoxelEditor::kClickOrbitShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(static_cast<float>(IRVoxelEditor::clickOrbitYaw(shot)));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kArrayWorkflowShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::arrayWorkflowYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(shot % 2 == 0 ? 30.0f : 67.0f);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::workspaceControlsYaw(
                        IRVoxelEditor::g_editor.sessionId_ ==
                                IRVoxelEditor::Session::Id::WORKSPACE_RESTORE
                            ? 5
                            : static_cast<int>(shot)
                    );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeEraseWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kRegionToolShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::regionToolYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHADOW_ROTATION) {
            for (int shot = 0; shot < IRVoxelEditor::kShadowRotationShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(IRVoxelEditor::shadowRotationYawDegrees(shot));
        }
        IR_LOG_INFO(
            "Authoring session '{}': {} segments, {} checks",
            IRVoxelEditor::g_editor.session_.name_,
            IRVoxelEditor::g_editor.session_.segments_.size(),
            IRVoxelEditor::g_editor.session_.checkStorage_.size()
        );
        IRVoxelEditor::bindSessionChecks(IRVoxelEditor::g_editor);
    }
    IRVoxelEditor::g_editor.documentsEnabled_ =
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0) ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW;
    initSystems();
    const auto surfaceLighting = IRUtility::envValue("IR_PERAXIS_SURFACE_LIGHTING");
    IRPrefab::PerAxisSurfaceLighting::setEnabled(!surfaceLighting || *surfaceLighting != "0");
    initCommands();
    const bool layoutFixture =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS;
    const bool layoutRestore =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE;
    const std::string overridePath = IRUtility::envString("IR_EDITOR_LAYOUT_PATH");
    if (layoutFixture || layoutRestore || !overridePath.empty() ||
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0)) {
        const std::filesystem::path path = (layoutFixture || layoutRestore)
                                               ? "save_files/gui_layout_workflow.cfg"
                                           : !overridePath.empty() ? overridePath
                                                                   : "save_files/editor_layout.cfg";
        if (layoutFixture) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        IRVoxelEditor::g_editor.docks_.configure(path);
    }
    {
        auto &editor = IRVoxelEditor::g_editor;
        auto &preferences = editor.navigation_;
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
            editor.profileFrames_ == 0 && IRPrefab::ActionsWindow::userPreferencesAllowed()) {
            const std::string overridePath = IRUtility::envString("IR_EDITOR_NAVIGATION_PATH");
            const std::filesystem::path path =
                !overridePath.empty() ? overridePath : "save_files/editor_navigation.cfg";
            if (std::filesystem::exists(path)) {
                if (!preferences.load(path))
                    IR_LOG_WARN("Invalid navigation preferences: {}", path.string());
            } else if (!preferences.save(path)) {
                IR_LOG_WARN("Could not save navigation defaults: {}", path.string());
            }
        }
        if (IREngine::args().wasProvided("--home-zoom"))
            preferences.homeZoom_ = editor.homeZoom_;
        if (IREngine::args().wasProvided("--scroll-zoom-rate"))
            preferences.wheelZoomRate_ = editor.scrollZoomRate_;
        if (IREngine::args().wasProvided("--scroll-input")) {
            const auto mode = IREngine::args().getString("--scroll-input");
            if (mode == "wheel")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::WHEEL;
            else if (mode == "trackpad")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::TRACKPAD;
            else if (mode == "auto")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::AUTO;
            else {
                IR_LOG_ERROR("--scroll-input must be auto, wheel, or trackpad");
                return exitCleanly(2);
            }
        }
        editor.homeZoom_ = preferences.homeZoom_;
        editor.scrollZoomRate_ = preferences.wheelZoomRate_;
    }
    initEntities();
    IRRender::setHoveredTrixelVisible(false);
    if (!IRVoxelEditor::initModuleUi())
        return exitCleanly(2);
    IRVoxelEditor::initComponentsUi();
    IRVoxelEditor::updateWorkspaces();
    IRVoxelEditor::g_editor.docks_.load();
    // Let the transform pipeline complete once before framing world-space bounds.
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IRVoxelEditor::g_editor.profileFrames_ == 0)
        IRVoxelEditor::g_editor.initialFocusDelay_ = 2;
    if (IRVoxelEditor::g_editor.profileFrames_ > 0) {
        using namespace IRVoxelEditor;
        auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        if (!seedShadowRotationScene(set))
            return exitCleanly(2);
        g_editor.shadowRotationFingerprint_ = authoredVoxelFingerprint(set);
        g_editor.sculpt_.showGrid_ = false;
        hideSculptGhost();
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
        IRRender::setCameraPosition2DIso(vec2(0.0f));
        IRRender::setCameraZoom(g_editor.profileZoom_);
        IRPrefab::Camera::setYaw(IRMath::radians(g_editor.profileYawDegrees_));
        IRRender::setSunIntensity(1.0f);
        IRRender::setSunAmbient(0.2f);
        IRRender::setSunShadowsEnabled(true);
        IRRender::setAOEnabled(false);
        IR_LOG_INFO(
            "EDITOR-SHADOW-PROFILE frames={} yaw={} zoom={} active={} hash={} surface={}",
            g_editor.profileFrames_,
            g_editor.profileYawDegrees_,
            g_editor.profileZoom_,
            g_editor.shadowRotationFingerprint_.active_,
            g_editor.shadowRotationFingerprint_.hash_,
            IRPrefab::PerAxisSurfaceLighting::isEnabled() ? 1 : 0
        );
    }
    if (IRVoxelEditor::g_editor.documentsEnabled_) {
        IRWindow::setCloseGuard([]() {
            using namespace IRVoxelEditor;
            if (g_editor.documentCloseApproved_)
                return true;
            stopMotionPreview();
            settleDocumentEdits();
            if (!g_editor.document_.dirty())
                return true;
            requestDocumentAction(DocumentAction::CLOSE);
            return false;
        });
    }
    IREngine::gameLoop();
    return IRVoxelEditor::g_editor.profileFailed_ ? 1 : 0;
}

static void updateSwatchSelection(const std::vector<IREntity::EntityId> &swatches, int &activeIdx) {
    const int n = static_cast<int>(swatches.size());
    for (int i = 0; i < n; ++i) {
        if (IRPrefab::Widget::wasClicked(swatches[i])) {
            activeIdx = i;
            break;
        }
    }
    for (int i = 0; i < n; ++i) {
        IRPrefab::Widget::setColorSwatchSelected(swatches[i], i == activeIdx);
    }
}

void initSystems() {
    IRVoxelEditor::g_editor.authoringPrimitives_.create();
    IRVoxelEditor::g_editor.authoringLines_.reserve(256);
    IRVoxelEditor::g_editor.authoringTriangles_.reserve(18);
    using IRVoxelEditor::RotateParams;

    IRVoxelEditor::g_editor.rotationGroupScratch_.reserve(IRVoxelEditor::kArrayMaxCount);
    IRVoxelEditor::g_editor.rotationSetScratch_.reserve(IRVoxelEditor::kArrayMaxCount);

    // Loft-mask render: draws the XZ and YZ mask grids onto the GUI canvas.
    // Runs in the RENDER pipeline after TEXT_TO_TRIXEL (canvas clear) so
    // the grids paint over the cleared canvas. Pixel-packing + texture
    // upload live in IRRender::drawMaskGridOntoCanvas (mask_grid_painter.hpp);
    // scratch_ is grown to the largest grid size and reused across frames.
    struct LoftRenderParams {
        C_TriangleCanvasTextures *canvas_ = nullptr;
        IRRender::MaskGridPaintScratch scratch_;
        std::vector<IRRender::GlyphDrawCommand> textCmds_;
    };
    auto loftRenderData = std::make_unique<LoftRenderParams>();
    auto *lrp = loftRenderData.get();
    auto loftRenderSystem = IRSystem::createFrameSystem(
        "EditorLoftRender",
        [lrp]() {
            lrp->canvas_ =
                &IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
        },
        [lrp]() {
            if (!IRVoxelEditor::g_editor.loftTool_.active_ || !lrp->canvas_)
                return;
            auto &loft = IRVoxelEditor::g_editor.loftTool_;
            const int sx = IRVoxelEditor::g_editor.editableSceneSize_.x;
            const int sy = IRVoxelEditor::g_editor.editableSceneSize_.y;
            const int sz = IRVoxelEditor::g_editor.editableSceneSize_.z;
            IRRender::drawMaskGridOntoCanvas(
                *lrp->canvas_,
                loft.maskXZ_,
                ivec2(sx, sz),
                IRVoxelEditor::kLoftGridXZPos,
                IRVoxelEditor::kLoftCellPx,
                IRVoxelEditor::kLoftCellOn,
                IRVoxelEditor::kLoftCellOff,
                IRRender::kWidgetBackgroundDistance,
                lrp->scratch_
            );
            IRRender::drawMaskGridOntoCanvas(
                *lrp->canvas_,
                loft.maskYZ_,
                ivec2(sy, sz),
                IRVoxelEditor::kLoftGridYZPos,
                IRVoxelEditor::kLoftCellPx,
                IRVoxelEditor::kLoftCellOn,
                IRVoxelEditor::kLoftCellOff,
                IRRender::kWidgetBackgroundDistance,
                lrp->scratch_
            );
            const int gridH = sz * IRVoxelEditor::kLoftCellPx;
            const ivec2 canvasSize = lrp->canvas_->size_;
            IRPrefab::GuiText::queueGuiText(
                lrp->textCmds_,
                "XZ",
                IRVoxelEditor::kLoftGridXZPos + ivec2(0, -12),
                canvasSize,
                Color{200, 220, 200, 220},
                1
            );
            IRPrefab::GuiText::queueGuiText(
                lrp->textCmds_,
                "YZ",
                IRVoxelEditor::kLoftGridYZPos + ivec2(0, -12),
                canvasSize,
                Color{200, 220, 200, 220},
                1
            );
            IRPrefab::GuiText::queueGuiText(
                lrp->textCmds_,
                "LOFT  Shift=sym  C=clear  Enter=stamp  F=exit",
                ivec2(IRVoxelEditor::kLoftGridXZPos.x, IRVoxelEditor::kLoftGridXZPos.y + gridH + 4),
                canvasSize,
                Color{200, 200, 200, 180},
                1
            );
            // Inline dispatch (not deferred to endTick like the widget
            // render systems): the loft overlay is a single-canvas system
            // that runs its whole render once per frame in this tick body,
            // so queuing and dispatching here is equivalent to the deferred
            // pattern — there is no second tick that would append more glyphs
            // before the dispatch.
            IRPrefab::GuiText::dispatchGuiText(lrp->textCmds_);
        }
    );
    IRSystem::setSystemParams(loftRenderSystem, std::move(loftRenderData));

    // Hover-help render: draws the most-specific hovered widget's help text into
    // the HELP panel. Registered last among the GUI renders so the text lands
    // over the HELP panel background; reuses the batched GUI-text path.
    struct HelpRenderParams {
        C_TriangleCanvasTextures *canvas_ = nullptr;
        IRPrefab::Text::TextSpec text_;
        std::vector<IRRender::GlyphDrawCommand> textCmds_;
        // The text metrics `lines_` was measured under.
        ivec2 measuredCell_{0};
        int lines_ = 1;
        ivec2 textPos_{0};
    };
    auto dockRenderSystem = IRSystem::createFrameSystem(
        "EditorDockBackdrop",
        []() {},
        []() {
            auto &canvas =
                IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
            const auto &theme = IRPrefab::Widget::defaultTheme();
            const auto themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
            IRVoxelEditor::fitToolbar(themeText);
            IRVoxelEditor::g_editor.docks_.fitTitleBars(themeText, theme);
            IRVoxelEditor::g_editor.docks_.draw(canvas);
        }
    );
    auto helpRenderData = std::make_unique<HelpRenderParams>();
    auto *hrp = helpRenderData.get();
    auto helpRenderSystem = IRSystem::createFrameSystem(
        "EditorHelpRender",
        [hrp]() {
            hrp->text_ = IRPrefab::Text::resolve(IRVoxelEditor::helpTextSpec());
            const ivec2 cell(
                IRPrefab::Text::advance(hrp->text_),
                IRPrefab::Text::lineHeight(hrp->text_)
            );
            if (cell != hrp->measuredCell_) {
                hrp->measuredCell_ = cell;
                hrp->lines_ = IRVoxelEditor::helpTextLines(hrp->text_);
            }
            const auto helpPanel = IRVoxelEditor::g_editor.helpPanel_;
            const auto &theme = IRPrefab::Widget::defaultTheme();
            const int titleBar = IRPrefab::WidgetText::panelTitleBarHeight(
                IREntity::getComponent<IRComponents::C_WidgetPanel>(helpPanel),
                theme,
                IRPrefab::Widget::detail::resolveThemeText(theme)
            );
            IREntity::getComponent<C_Widget>(helpPanel).size_ =
                IRVoxelEditor::helpPanelSize(titleBar, hrp->lines_, hrp->text_);
            hrp->textPos_ =
                IRVoxelEditor::kHelpPanelPos + ivec2(IRVoxelEditor::kHelpTextInsetX, titleBar);
            hrp->canvas_ =
                &IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
        },
        [hrp]() {
            if (hrp->canvas_)
                IRVoxelEditor::g_editor.shortcutHints_.draw(
                    *hrp->canvas_,
                    IRPrefab::HelpOverlay::isVisible() ||
                        IRVoxelEditor::documentInteractionBlocked()
                );
            if (hrp->canvas_ == nullptr ||
                !IRPrefab::Widget::isVisible(IRVoxelEditor::g_editor.helpPanel_))
                return;
            const char *help = nullptr;
            int bestArea = 0;
            for (const auto &entry : IRVoxelEditor::g_editor.helpEntries_) {
                if (!IRPrefab::Widget::isVisible(entry.widget_))
                    continue;
                auto hitbox = IREntity::getComponentOptional<C_HitBox2DGui>(entry.widget_);
                if (!hitbox.has_value() || !(*hitbox)->hovered_)
                    continue;
                const int area = (*hitbox)->size_.x * (*hitbox)->size_.y;
                if (help == nullptr || area < bestArea) {
                    bestArea = area;
                    help = entry.text_;
                }
            }
            const char *shown =
                help != nullptr
                    ? help
                    : IRVoxelEditor::kWorkspaceGuides[static_cast<int>(IRVoxelEditor::g_editor
                                                                           .workspace_)];
            if (IRVoxelEditor::g_editor.shortcutHints_.lastBadgeCount() > 0)
                shown = IRVoxelEditor::kShortcutBadgeHelp;
            IRPrefab::WidgetText::queue(
                hrp->textCmds_,
                {.text_ = shown, .pos_ = hrp->textPos_, .spec_ = &hrp->text_},
                hrp->canvas_->size_,
                Color{187, 211, 233, 255}
            );
            IRPrefab::GuiText::dispatchGuiText(hrp->textCmds_);
        }
    );
    IRSystem::setSystemParams(helpRenderSystem, std::move(helpRenderData));

    // Loft-mask input: detects left-click / drag over the XZ and YZ grid
    // panels and toggles or paints mask cells. Toggle direction is fixed
    // at the first PRESSED event for the duration of the drag stroke; Shift
    // mirrors each painted cell horizontally within the same mask.
    struct LoftInputParams {
        vec2 mouseGuiTrixel_ = vec2(0.0f);
        bool painting_ = false;
        bool paintVal_ = true;
    };
    auto loftInputData = std::make_unique<LoftInputParams>();
    auto *lip = loftInputData.get();
    auto loftInputSystem = IRSystem::createFrameSystem(
        "EditorLoftInput",
        [lip]() { lip->mouseGuiTrixel_ = IRPrefab::Layout::mousePositionInGuiTrixels(); },
        [lip]() {
            if (IRVoxelEditor::authoringInteractionBlocked() ||
                !IRVoxelEditor::g_editor.loftTool_.active_)
                return;

            const bool leftPressed =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
            const bool leftHeld =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
            const bool leftReleased =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);

            if (leftReleased) {
                lip->painting_ = false;
                return;
            }
            if (!leftPressed && !leftHeld)
                return;
            // HELD reads true on the press frame as well, so "held with no
            // stroke under way" has to exclude the press that starts one.
            if (!lip->painting_ && !leftPressed)
                return;

            const ivec2 mouseGui(
                static_cast<int>(lip->mouseGuiTrixel_.x),
                static_cast<int>(lip->mouseGuiTrixel_.y)
            );
            const bool shiftHeld =
                IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
            const int sx = IRVoxelEditor::g_editor.editableSceneSize_.x;
            const int sy = IRVoxelEditor::g_editor.editableSceneSize_.y;
            const int sz = IRVoxelEditor::g_editor.editableSceneSize_.z;
            const int cell = IRVoxelEditor::kLoftCellPx;

            auto paintCell = [&](std::vector<bool> &mask, ivec2 cellHV, int sH) {
                const std::size_t flat = static_cast<std::size_t>(cellHV.x + cellHV.y * sH);
                if (leftPressed) {
                    lip->paintVal_ = !mask[flat];
                    lip->painting_ = true;
                }
                if (!lip->painting_)
                    return;
                mask[flat] = lip->paintVal_;
                if (shiftHeld) {
                    const int mirror = sH - 1 - cellHV.x;
                    if (mirror != cellHV.x)
                        mask[static_cast<std::size_t>(mirror + cellHV.y * sH)] = lip->paintVal_;
                }
            };

            if (auto hit = IRRender::hitTestGridCell(
                    mouseGui,
                    IRVoxelEditor::kLoftGridXZPos,
                    cell,
                    ivec2(sx, sz)
                )) {
                paintCell(IRVoxelEditor::g_editor.loftTool_.maskXZ_, *hit, sx);
                return;
            }
            if (auto hit = IRRender::hitTestGridCell(
                    mouseGui,
                    IRVoxelEditor::kLoftGridYZPos,
                    cell,
                    ivec2(sy, sz)
                )) {
                paintCell(IRVoxelEditor::g_editor.loftTool_.maskYZ_, *hit, sy);
                return;
            }

            // Click outside both grids — do not start a paint stroke.
            if (leftPressed)
                lip->painting_ = false;
        }
    );
    IRSystem::setSystemParams(loftInputSystem, std::move(loftInputData));

    // Palette swatch poller: detect which swatch fired this frame,
    // update the active index, and mirror the selection bit onto every
    // swatch so the render system can highlight the active one. Runs
    // in INPUT, AFTER WIDGET_INPUT so `fireAction_` is already set for
    // this frame's clicks.
    auto paletteUpdateSystem =
        IRSystem::createFrameSystem("EditorPaletteUpdate", []() {
            if (!IRVoxelEditor::authoringInteractionBlocked())
                IRVoxelEditor::g_editor.paletteUi_.update(
                    IRVoxelEditor::g_editor.palette_,
                    IRVoxelEditor::g_editor.activeSwatchIdx_
                );
        });

    // Bone-paint selector. Clicking a swatch sets activeBoneIdx_
    // and reconciles the selected-bit so the renderer highlights the active bone.
    auto bonePaintUpdateSystem =
        IRSystem::createFrameSystem("EditorBonePaintUpdate", []() {
            updateSwatchSelection(
                IRVoxelEditor::g_editor.bonePaint_.boneSwatches_,
                IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_
            );
        });

    // Place / erase / fill driver. Three left-click gestures:
    //   Ctrl + left-click       → face-fill (flood-fill the hit face's axis-plane)
    //   Shift + left-drag       → line-fill along the dominant axis
    //   left-drag (no modifier) → AABB box-fill
    //   left-click (no drag)    → single-voxel place (same as original behavior)
    // I modifies any of the place gestures: the hit face's normal inverts, so
    // the edit lands on the far side of the clicked face (editTargetCell).
    // Right-drag belongs to camera orbit.
    auto placeEraseSystem = IRSystem::createFrameSystem(
        "EditorPlaceErase",
        []() {},
        []() {
            IRVoxelEditor::updateWorkspaces();
            const bool cameraOwnsGesture = IRVoxelEditor::updateCameraGestureOwnership();
            if (cameraOwnsGesture || IRVoxelEditor::authoringInteractionBlocked()) {
                IRVoxelEditor::g_editor.shapePlacement_.cancel();
                return;
            }
            IRVoxelEditor::updateSculptToolbar();
            // All 3D editing is suppressed in loft mode — the loft input system
            // handles mouse events over the mask panels instead.
            if (IRVoxelEditor::g_editor.loftTool_.active_)
                return;

            IRVoxelEditor::updateHierarchyPanel();
            if (IRVoxelEditor::g_editor.fillModeLabel_ != IREntity::kNullEntity) {
                std::string status;
                const bool shiftNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                const bool ctrlNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
                if (IRVoxelEditor::g_editor.eraseMode_) {
                    // Erase mode takes precedence over bone-paint — erasing uses
                    // no color, so the active bone is irrelevant while it is on.
                    status = ctrlNow ? "ERASE FACE" : (shiftNow ? "ERASE LINE" : "ERASE BOX");
                } else if (IRVoxelEditor::g_editor.bonePaint_.active_) {
                    status = "BONE";
                } else if (IRVoxelEditor::g_editor.classPaintMode_) {
                    const IRVoxelEditor::EditorPart *part =
                        IRVoxelEditor::g_editor.entityScene_.selectedPart();
                    std::size_t recipeIndex = 0;
                    const IRVoxelEditor::ModuleRecipe *recipe =
                        part != nullptr ? IRVoxelEditor::boundRecipe(*part, recipeIndex) : nullptr;
                    status =
                        recipe != nullptr && IRVoxelEditor::g_editor.activeSwatchIdx_ >= 0 &&
                                IRVoxelEditor::g_editor.activeSwatchIdx_ <
                                    static_cast<int>(recipe->classes_.size())
                            ? "CLASS " +
                                  recipe->classes_[static_cast<std::size_t>(IRVoxelEditor::g_editor
                                                                                .activeSwatchIdx_)]
                            : "CLASS";
                } else {
                    status = ctrlNow ? "FACE" : (shiftNow ? "LINE" : "BOX");
                }
                if (!IRVoxelEditor::g_editor.bonePaint_.active_ &&
                    !IRVoxelEditor::g_editor.classPaintMode_ && !ctrlNow) {
                    if (IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH)
                        status = IRVoxelEditor::g_editor.eraseMode_ ? "ERASE BRUSH" : "ADD BRUSH";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT
                    )
                        status = "RECOLOR";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE
                    )
                        status = shiftNow ? "VERTICAL LINE" : "LINE   SHIFT+DRAG VERTICAL";
                }
                if (!IRVoxelEditor::g_editor.bonePaint_.active_ &&
                    !IRVoxelEditor::g_editor.classPaintMode_) {
                    if (IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BUCKET)
                        status = "BUCKET";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PICKER
                    )
                        status = "PICKER";
                }
                if (IRVoxelEditor::g_editor.editableVoxelSet_ != IREntity::kNullEntity &&
                    !IRVoxelEditor::isEditable(IRVoxelEditor::g_editor.editableVoxelSet_))
                    status += " | PART NEEDS LOCAL EDIT VIEW";
                // I inverts the hit-face normal on every place gesture, so the
                // edit lands on the far side of the clicked face (below it, for
                // the -z face). Erase has no far side to invert onto.
                if (!IRVoxelEditor::g_editor.eraseMode_ && IRVoxelEditor::farSidePlacementHeld()) {
                    status += " BELOW";
                }
                const auto &sym = IRVoxelEditor::g_editor.symmetry_;
                if (sym.enableX_ || sym.enableY_ || sym.enableZ_) {
                    status += " |";
                    if (sym.enableX_)
                        status += " X";
                    if (sym.enableY_)
                        status += " Y";
                    if (sym.enableZ_)
                        status += " Z";
                }
                if (sym.rotationalOrder_ > 1) {
                    status += " | ROT " + std::to_string(sym.rotationalOrder_);
                }
                if (IRVoxelEditor::g_editor.transformMode_) {
                    status = "TRANSFORM | " + status;
                }
                if (IRVoxelEditor::g_editor.shapesPanel_.visible())
                    status =
                        std::string(
                            IRVoxelEditor::g_editor.shapesPanel_.eraseMode() ? "ERASE " : "DRAW "
                        ) +
                        (IRVoxelEditor::g_editor.shapesPanel_.dragMode() ? "DRAG SHAPE"
                                                                         : "STAMP SHAPE");
                else if (!IRVoxelEditor::g_editor.sculpt_.feedback_.empty())
                    status += " | " + IRVoxelEditor::g_editor.sculpt_.feedback_;
                IRPrefab::Widget::setLabelText(
                    IRVoxelEditor::g_editor.fillModeLabel_,
                    std::move(status)
                );
            }

            bool overWidget = IRVoxelEditor::cursorOverEditorUi();

            // In transform mode a gizmo handle under the cursor owns the click,
            // the same way a widget does: GIZMO_DRAG starts its drag on this
            // press. Outside it the click passes through to the scene.
            overWidget = overWidget || (IRVoxelEditor::g_editor.transformMode_ &&
                                        IRVoxelEditor::cursorOnGizmoHandle());

            if (IRVoxelEditor::g_editor.shapesPanel_.visible()) {
                IRVoxelEditor::updateShapePlacement(overWidget);
                return;
            }
            IRVoxelEditor::g_editor.shapePlacement_.cancel();
            const bool inBoneMode = IRVoxelEditor::g_editor.bonePaint_.active_;
            const std::uint8_t placeBoneId =
                inBoneMode
                    ? static_cast<std::uint8_t>(IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_)
                    : std::uint8_t{0};
            const Color placeColor =
                inBoneMode
                    ? IRVoxelEditor::kBoneColors[IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_]
                    : IRVoxelEditor::g_editor.palette_.color(
                          IRVoxelEditor::g_editor.activeSwatchIdx_
                      );

            // Ctrl + left-click: face-fill (immediate, no drag).
            const bool ctrlDown = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
            // I: place on the far side of the hit face (editTargetCell). Read
            // live here; the drag path latches it at PRESS instead.
            const bool farSideDown = IRVoxelEditor::farSidePlacementHeld();
            const bool leftPressedNow =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
            const auto tool = IRVoxelEditor::g_editor.sculpt_.tool_;
            if ((tool == IRVoxelEditor::SculptTool::BUCKET ||
                 tool == IRVoxelEditor::SculptTool::PICKER) &&
                !IRVoxelEditor::g_editor.classPaintMode_ && !inBoneMode) {
                IRVoxelEditor::hideSculptGhost();
                if (overWidget || !leftPressedNow || ctrlDown)
                    return;
                if (tool == IRVoxelEditor::SculptTool::BUCKET) {
                    IRVoxelEditor::fillOutlinedPlane(placeColor);
                } else if (const auto color = IRVoxelEditor::pickSceneVoxelColor()) {
                    auto &editor = IRVoxelEditor::g_editor;
                    editor.paletteUi_
                        .selectSample(editor.palette_, editor.activeSwatchIdx_, *color);
                    IRVoxelEditor::g_editor.sculpt_.tool_ = IRVoxelEditor::SculptTool::PAINT;
                    IRVoxelEditor::g_editor.eraseMode_ = false;
                    IRVoxelEditor::g_editor.sculpt_.feedback_.clear();
                } else {
                    IRVoxelEditor::g_editor.sculpt_.feedback_ = "Click a visible voxel";
                }
                return;
            }
            if (!overWidget && ctrlDown && leftPressedNow) {
                const auto hit = IRVoxelEditor::pickEditable();
                if (hit && hit->faceNormal_ != ivec3(0)) {
                    auto &set = IREntity::getComponent<C_VoxelSetNew>(hit->entity_);
                    auto &gpos = IREntity::getComponent<C_WorldTransform>(hit->entity_);
                    // Erase mode floods the hit voxel's own face plane (removing
                    // the exposed layer); place mode floods the empty plane in
                    // front of the hit face, or behind it with I held. The flood
                    // axis stays the hit normal's axis either way — only which
                    // plane along it the flood starts in moves.
                    const bool erase = IRVoxelEditor::g_editor.eraseMode_;
                    const ivec3 faceStart = IRVoxelEditor::editTargetCell(*hit, erase, farSideDown);
                    IRVoxelEditor::applyFillFace(
                        hit->entity_,
                        set,
                        gpos,
                        faceStart,
                        hit->faceNormal_,
                        !erase,
                        placeColor,
                        placeBoneId
                    );
                    IRVoxelEditor::commitStroke();
                }
                return;
            }

            if ((IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH ||
                 IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT) &&
                !IRVoxelEditor::g_editor.classPaintMode_ &&
                !IRVoxelEditor::g_editor.bonePaint_.active_) {
                IRVoxelEditor::updateSculptBrush(
                    overWidget || ctrlDown,
                    placeColor,
                    placeBoneId,
                    farSideDown
                );
                return;
            }

            // Left drag state machine (no Ctrl): PRESSED→start, HELD→preview, RELEASED→commit.
            const bool noCtrl = !ctrlDown;
            const bool leftReleasedNow =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);

            const bool ordinaryRegion = !IRVoxelEditor::g_editor.classPaintMode_ &&
                                        !IRVoxelEditor::g_editor.bonePaint_.active_;
            if (noCtrl && !overWidget && !IRVoxelEditor::g_editor.fillTool_.dragging_ &&
                ordinaryRegion) {
                const auto target = IRVoxelEditor::sculptTarget(
                    IRVoxelEditor::g_editor.eraseMode_,
                    false,
                    farSideDown
                );
                if (target)
                    IRVoxelEditor::updateGhostShape(target->world_, target->world_, false);
                else
                    IRVoxelEditor::hideSculptGhost();
            } else if (overWidget && !IRVoxelEditor::g_editor.fillTool_.dragging_) {
                IRVoxelEditor::hideSculptGhost();
            }

            if (noCtrl && !overWidget && leftPressedNow) {
                const auto hit = IRVoxelEditor::pickEditable();
                const auto target = ordinaryRegion ? IRVoxelEditor::sculptTarget(
                                                         IRVoxelEditor::g_editor.eraseMode_,
                                                         false,
                                                         farSideDown
                                                     )
                                                   : std::nullopt;
                if (target || (!ordinaryRegion && hit && hit->faceNormal_ != ivec3(0))) {
                    auto &drag = IRVoxelEditor::g_editor.fillTool_;
                    drag.dragInverted_ = farSideDown;
                    const ivec3 startPos = target
                                               ? target->world_
                                               : (IRVoxelEditor::classPaintAppliesTo(hit->entity_)
                                                      ? hit->voxelPos_
                                                      : IRVoxelEditor::editTargetCell(
                                                            *hit,
                                                            IRVoxelEditor::g_editor.eraseMode_,
                                                            farSideDown
                                                        ));
                    drag.dragging_ = true;
                    drag.dragStartWorld_ = startPos;
                    drag.dragStartEntity_ =
                        target ? IRVoxelEditor::g_editor.editableVoxelSet_ : hit->entity_;
                    drag.lastEndWorld_ = startPos;
                    drag.floorPlane_ = target && target->floor_;
                    drag.verticalLine_ =
                        ordinaryRegion &&
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE &&
                        IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    drag.startPointer_ = IRInput::getMousePosition();
                    if (target) {
                        drag.planeAxis_ = target->axis_;
                        drag.planeSlice_ = target->local_[target->axis_];
                        drag.planeOffset_ = target->planeOffset_;
                    }
                    IRVoxelEditor::updateGhostShape(startPos, startPos, false);
                }
            }

            if (noCtrl && IRVoxelEditor::g_editor.fillTool_.dragging_ &&
                (IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD) ||
                 leftReleasedNow)) {
                auto &drag = IRVoxelEditor::g_editor.fillTool_;
                const auto hit = drag.floorPlane_ || drag.verticalLine_
                                     ? std::nullopt
                                     : IRVoxelEditor::pickEditable();
                std::optional<ivec3> endPos;
                if (drag.verticalLine_) {
                    const auto &set = IREntity::getComponent<C_VoxelSetNew>(drag.dragStartEntity_);
                    const auto &world =
                        IREntity::getComponent<C_WorldTransform>(drag.dragStartEntity_);
                    const auto origin = IRVoxelEditor::voxelSetCellOrigin(set, world);
                    const int dz = IRVoxelEditor::verticalVoxelDragDelta(
                        vec3(drag.dragStartWorld_),
                        IRInput::getMousePosition() - drag.startPointer_
                    );
                    endPos = drag.dragStartWorld_;
                    endPos->z = IRMath::clamp(endPos->z + dz, origin.z, origin.z + set.size_.z - 1);
                } else if (
                    hit && hit->faceNormal_ != ivec3(0) &&
                    (!ordinaryRegion || hit->entity_ == drag.dragStartEntity_)
                ) {
                    endPos = IRVoxelEditor::classPaintAppliesTo(hit->entity_)
                                 ? hit->voxelPos_
                                 : IRVoxelEditor::editTargetCell(
                                       *hit,
                                       IRVoxelEditor::g_editor.eraseMode_,
                                       drag.dragInverted_
                                   );
                } else if (ordinaryRegion) {
                    if (const auto local = IRVoxelEditor::pickEditablePlane(
                            drag.dragStartEntity_,
                            drag.planeAxis_,
                            drag.planeSlice_,
                            drag.planeOffset_
                        )) {
                        const auto &set =
                            IREntity::getComponent<C_VoxelSetNew>(drag.dragStartEntity_);
                        const auto &world =
                            IREntity::getComponent<C_WorldTransform>(drag.dragStartEntity_);
                        endPos = IRVoxelEditor::voxelSetCellOrigin(set, world) + *local;
                    }
                }
                if (endPos) {
                    drag.lastEndWorld_ = *endPos;
                    const bool line =
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                        IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    IRVoxelEditor::updateGhostShape(drag.dragStartWorld_, *endPos, line);
                }
            }

            if (leftReleasedNow && IRVoxelEditor::g_editor.fillTool_.dragging_) {
                IRVoxelEditor::g_editor.fillTool_.dragging_ = false;
                IRVoxelEditor::hideSculptGhost();
                const IREntity::EntityId targetEntity =
                    IRVoxelEditor::g_editor.fillTool_.dragStartEntity_;
                if (targetEntity == IREntity::kNullEntity)
                    return;
                auto &set = IREntity::getComponent<C_VoxelSetNew>(targetEntity);
                auto &gpos = IREntity::getComponent<C_WorldTransform>(targetEntity);
                const ivec3 startPos = IRVoxelEditor::g_editor.fillTool_.dragStartWorld_;
                const ivec3 endPos = IRVoxelEditor::g_editor.fillTool_.lastEndWorld_;
                const bool shiftHeld =
                    IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                    IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                // Erase mode flips the whole drag to removal; startPos / endPos
                // were already captured in the hit-cell frame at PRESS / HELD.
                const bool place = !IRVoxelEditor::g_editor.eraseMode_;

                const bool classPaint = IRVoxelEditor::classPaintAppliesTo(targetEntity);
                if (classPaint && startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::paintSelectedRecipeClass(local);
                } else if (classPaint) {
                    return;
                } else if (startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::applyEdit(
                            targetEntity,
                            set,
                            local,
                            flat,
                            place,
                            placeColor,
                            placeBoneId
                        );
                } else if (shiftHeld) {
                    IRVoxelEditor::applyFillLine(
                        targetEntity,
                        set,
                        gpos,
                        startPos,
                        endPos,
                        place,
                        placeColor,
                        placeBoneId
                    );
                } else {
                    IRVoxelEditor::applyFillAABB(
                        targetEntity,
                        set,
                        gpos,
                        startPos,
                        endPos,
                        place,
                        placeColor,
                        placeBoneId
                    );
                }
                IRVoxelEditor::commitStroke();
            }
        }
    );

    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.with_ = {IRPrefab::Pipeline::stage<IRSystem::GATE_VOXEL_SETS_BY_LOD>()}}
    );
    IRSystem::insertBefore(
        updatePipeline,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<IRSystem::GIZMO_SCREEN_SPACE_SIZE>()
    );
    updatePipeline.insert(
        updatePipeline.end(),
        {IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>(),
         IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>(),
         IRSystem::createSystem<IRSystem::LIFETIME>()}
    );
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    // INPUT pipeline. WIDGET_INPUT writes per-widget hover/press/fire
    // state; the palette poller reads that state to set the active
    // swatch; the place/erase system reads `isHovered` to suppress
    // scene clicks under the palette. Gizmo input lands after the
    // widget chain so an over-gizmo click doesn't trip the scene-
    // edit path either.
    auto rotState = std::make_shared<RotateParams>();
    rotState->focusOptions_.resolveSurface_ = &IRVoxelEditor::resolveOrbitFocus;
    const auto scrollSystem = IRSystem::createFrameSystem("EditorViewportScroll", [rotState]() {
        IRVoxelEditor::updateViewportScroll(*rotState);
    });
    auto rotateSystem =
        IRSystem::createFrameSystem("EditorViewportRotate", [rotState]() {
            if (IRVoxelEditor::g_editor.lodPreview_.active()) {
                rotState->anchor_.end();
                rotState->dragging_ = false;
                return;
            }
            if (IRRender::isSpatialViewEnabled()) {
                const auto pressed = [](IRInput::KeyMouseButtons button) {
                    return IRInput::checkKeyMouseButton(button, IRInput::PRESSED);
                };
                const bool alt = IRInput::checkKeyMouseModifiers(IRInput::kModifierAlt);
                const bool control = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl);
                const bool cursorOrbit = (alt && pressed(IRInput::kMouseButtonLeft)) ||
                                         (control && pressed(IRInput::kMouseButtonMiddle));
                if (!rotState->dragging_ && (pressed(IRInput::kMouseButtonRight) || cursorOrbit) &&
                    IRVoxelEditor::canStartEditorCameraGesture()) {
                    rotState->dragging_ = true;
                    rotState->dragButton_ =
                        pressed(IRInput::kMouseButtonRight)  ? IRInput::kMouseButtonRight
                        : pressed(IRInput::kMouseButtonLeft) ? IRInput::kMouseButtonLeft
                                                             : IRInput::kMouseButtonMiddle;
                    rotState->startMouse_ = IRInput::getMousePosition();
                    rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                    if (cursorOrbit)
                        rotState->anchor_.begin(true, rotState->focusOptions_);
                    else {
                        const auto center = IRVoxelEditor::editorPlaneCenter();
                        rotState->anchor_
                            .beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
                    }
                }
                if (rotState->dragging_) {
                    const bool rolling = rotState->dragButton_ == IRInput::kMouseButtonLeft &&
                                         IRInput::checkKeyMouseModifiers(IRInput::kModifierShift);
                    const auto delta = (IRInput::getMousePosition() - rotState->startMouse_) *
                                       IRVoxelEditor::g_editor.navigation_.dragSensitivity_;
                    const auto start = rotState->startOrbit_;
                    IRPrefab::Camera::setOrbitAngles(
                        start.azimuth_ + (rolling ? 0.0f : delta.x),
                        start.elevation_ + (rolling ? 0.0f : delta.y),
                        start.roll_ + (rolling ? delta.x : 0.0f)
                    );
                    rotState->startMouse_ = IRInput::getMousePosition();
                    rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                    rotState->anchor_.updateIndicator();
                    if (IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::RELEASED) ||
                        (!pressed(rotState->dragButton_) &&
                         !IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::HELD))) {
                        rotState->anchor_.end();
                        rotState->dragging_ = false;
                    }
                }
                return;
            }
            bool rightPressed =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED);
            bool rightHeld =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::HELD);
            bool rightReleased =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::RELEASED);

            if (rightPressed && !rotState->dragging_ &&
                IRVoxelEditor::canStartEditorCameraGesture()) {
                rotState->dragging_ = true;
                rotState->startMouseX_ = IRInput::getMousePositionScreen().x;
                rotState->startYaw_ = IRPrefab::Camera::getYaw();
                rotState->anchor_.begin(
                    IRInput::checkKeyMouseModifiers(IRInput::kModifierShift) !=
                        IRPrefab::Camera::cursorPivotByDefault(),
                    rotState->focusOptions_
                );
            }

            if (rotState->dragging_ && rightHeld) {
                const float deltaX = IRInput::getMousePositionScreen().x - rotState->startMouseX_;
                IRPrefab::Camera::setYaw(
                    rotState->startYaw_ + deltaX * IRVoxelEditor::kRotationSensitivity
                );
                rotState->anchor_.updateIndicator();
            }
            if (rotState->dragging_ && (rightReleased || (!rightPressed && !rightHeld))) {
                rotState->anchor_.end();
                rotState->dragging_ = false;
            }
        });
    IRPrefab::CursorPivot::installOrbitAnchorPreDestroyHook(
        rotState,
        [](const auto &owner) -> IRPrefab::CursorPivot::OrbitAnchor & { return owner->anchor_; },
        [](const auto &owner) {
            owner->dragging_ = false;
            owner->scrollOrbit_ = false;
        }
    );

    // Scrubber + FPS sync. Runs in INPUT, after WIDGET_APPLY_SLIDER
    // so the drag value is already committed to C_WidgetSlider::currentValue_.
    // When the slider is pressed (user dragging), drives switchToFrame.
    // When not pressed, mirrors g_editor.anim_.activeFrame_ back onto the slider so
    // keyboard nav and playback keep the thumb in sync. Also pulls the FPS
    // slider value into g_editor.anim_.fps_ each tick.
    auto scrubberSystem =
        IRSystem::createFrameSystem("EditorScrubberSync", []() {
            if (IRVoxelEditor::authoringInteractionBlocked())
                return;
            if (IRVoxelEditor::g_editor.scrubberSlider_ == IREntity::kNullEntity)
                return;
            if (IRVoxelEditor::g_editor.entitySceneMode_)
                return;
            if (IRPrefab::Widget::wasClicked(IRVoxelEditor::g_editor.addFrameButton_))
                IRVoxelEditor::addAnimationFrame();
            if (IRPrefab::Widget::wasClicked(IRVoxelEditor::g_editor.duplicateFrameButton_))
                IRVoxelEditor::duplicateAnimationFrame();
            auto &slider =
                IREntity::getComponent<C_WidgetSlider>(IRVoxelEditor::g_editor.scrubberSlider_);
            slider.maxValue_ = static_cast<float>(IRVoxelEditor::g_editor.anim_.frameCount() - 1);
            if (IRPrefab::Widget::isPressed(IRVoxelEditor::g_editor.scrubberSlider_)) {
                const int next = static_cast<int>(IRMath::round(slider.currentValue_));
                IRVoxelEditor::switchToFrame(next);
            } else {
                slider.currentValue_ = IRMath::clamp(
                    static_cast<float>(IRVoxelEditor::g_editor.anim_.activeFrame_),
                    slider.minValue_,
                    slider.maxValue_
                );
            }
            if (IRVoxelEditor::g_editor.fpsSlider_ != IREntity::kNullEntity) {
                const float fps = IRPrefab::Widget::sliderValue(IRVoxelEditor::g_editor.fpsSlider_);
                if (fps != IRVoxelEditor::g_editor.anim_.fps_) {
                    IRVoxelEditor::markDocumentEdited();
                    IRVoxelEditor::g_editor.anim_.fps_ = fps;
                }
            }
        });

    // Frame-based animation playback runs before the voxel-to-trixel stages
    // read C_VoxelSetNew::voxels_.
    // tickPlayback returns the next frame index via out-param without
    // touching g_editor.anim_.activeFrame_ — that lets switchToFrame snapshot
    // the old active frame's voxels before swapping in the new one.
    auto animPlaybackSystem = IRSystem::createFrameSystem("EditorAnimPlayback", []() {
        if (IRVoxelEditor::g_editor.entitySceneMode_)
            return;
        const float dt = static_cast<float>(IRTime::deltaTime(IRTime::Events::RENDER));
        int next = 0;
        if (IRVoxelEditor::tickPlayback(IRVoxelEditor::g_editor.anim_, dt, next))
            IRVoxelEditor::switchToFrame(next);
    });

    // LOD panel sync. Runs in INPUT after WIDGET_APPLY_SLIDER and
    // WIDGET_APPLY_CHECKBOX so this frame's drag or click is committed. A slider
    // acts while pressed and on its release frame; the band sliders keep
    // fine <= coarse by moving the slider not being dragged. The tier pin is
    // staged and flushes at this system's group boundary, before the UPDATE
    // LOD gate reads it.
    auto lodPanelSyncSystem = IRSystem::createFrameSystem(
        "EditorLodPanelSync",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked())
                return;
            if (g_editor.lodPanel_ == IREntity::kNullEntity)
                return;
            if (g_editor.suppressPartGesture_) {
                syncLodBandSliders();
                if (!IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD) &&
                    !IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED))
                    g_editor.suppressPartGesture_ = false;
                return;
            }
            const auto active = [](IREntity::EntityId widget) {
                return IRPrefab::Widget::isPressed(widget) || IRPrefab::Widget::wasClicked(widget);
            };

            if (IRPrefab::Widget::wasClicked(g_editor.lodFollowCheckbox_)) {
                setLodTierPin(
                    IRPrefab::Widget::checkboxState(g_editor.lodFollowCheckbox_)
                        ? std::nullopt
                        : std::optional{lodLevelFromSlider(g_editor.lodTierSlider_)}
                );
            } else if (active(g_editor.lodTierSlider_)) {
                setLodTierPin(lodLevelFromSlider(g_editor.lodTierSlider_));
            } else if (!g_editor.entityScene_.tierOverride()) {
                IRPrefab::Widget::setSliderValue(
                    g_editor.lodTierSlider_,
                    static_cast<float>(IRRender::getActiveLodLevel())
                );
            }

            const int selected = g_editor.entityScene_.selectedIndex();
            const bool finePressed = active(g_editor.lodFineSlider_);
            if (selected < 0 || (!finePressed && !active(g_editor.lodCoarseSlider_))) {
                if (g_editor.lodGesture_.active())
                    finishPartEdits();
                return;
            }
            const auto *part = g_editor.entityScene_.selectedPart();
            g_editor.lodGesture_.begin(part->id_, PartLodBand{part->lodMax_, part->lodMin_});
            IRRender::LodLevel fine = lodLevelFromSlider(g_editor.lodFineSlider_);
            IRRender::LodLevel coarse = lodLevelFromSlider(g_editor.lodCoarseSlider_);
            if (fine > coarse) {
                if (finePressed)
                    coarse = fine;
                else
                    fine = coarse;
            }
            g_editor.entityScene_.setPartBand(selected, fine, coarse);
            syncLodBandSliders();
            if (!IRPrefab::Widget::isPressed(g_editor.lodFineSlider_) &&
                !IRPrefab::Widget::isPressed(g_editor.lodCoarseSlider_))
                finishPartEdits();
        }
    );

    auto partSizePanelSyncSystem = IRSystem::createFrameSystem(
        "EditorPartSizePanelSync",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked() || g_editor.partSizePanel_ == IREntity::kNullEntity ||
                !IRPrefab::Widget::isVisible(g_editor.partSizePanel_))
                return;
            for (auto &dimension : g_editor.partDimensions_)
                dimension.update();
            if (IRPrefab::Widget::wasClicked(g_editor.createSizedPart_))
                addEditorVoxelPart();
        }
    );

    // Layer panel sync. Runs in INPUT after WIDGET_APPLY_LIST and
    // WIDGET_APPLY_CHECKBOX so click state is already committed. Syncs
    // g_editor.layerManager_ ↔ the LAYERS panel widgets in both directions:
    //   - list click → setActiveLayer; keyboard nav mirrors back to selection
    //   - checkbox click → toggleLayerVisibility + applyLayerVisibility
    //   - add/delete buttons → addLayer / deleteLayer with voxel migration
    //   - layer manager state always mirrored to list items and checkbox
    auto layerSyncSystem = IRSystem::createFrameSystem(
        "EditorLayerSync",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked())
                return;
            if (g_editor.entitySceneMode_ && g_editor.partsList_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.partsList_)) {
                const int selected = IRPrefab::Widget::listSelectedIndex(g_editor.partsList_);
                if (selected >= 0 &&
                    selected < static_cast<int>(g_editor.entityScene_.parts().size()) &&
                    selected != g_editor.entityScene_.selectedIndex()) {
                    selectEditorPart(selected);
                }
            }
            if (g_editor.entitySceneMode_ && g_editor.partModeDropdown_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.partModeDropdown_)) {
                setSelectedPartRotationMode(partModeFromRow(
                    IRPrefab::Widget::dropdownSelectedIndex(g_editor.partModeDropdown_)
                ));
            }
            if (g_editor.entitySceneMode_ && g_editor.partRemoveButton_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.partRemoveButton_)) {
                removeSelectedPart();
            }
            if (g_editor.layerList_ == IREntity::kNullEntity)
                return;

            auto &list = IREntity::getComponent<C_WidgetList>(g_editor.layerList_);
            const auto &layers = g_editor.layerManager_.layers();

            // List click → set active layer.
            if (IRPrefab::Widget::wasClicked(g_editor.layerList_)) {
                const int sel = list.selectedIndex_;
                if (sel >= 0 && sel < static_cast<int>(layers.size())) {
                    IRVoxelEditor::markDocumentEdited();
                    g_editor.layerManager_.setActiveLayer(
                        layers[static_cast<std::size_t>(sel)].id_
                    );
                }
            }

            // Checkbox click → toggle active layer visibility + update voxels.
            if (g_editor.layerVisCheckbox_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.layerVisCheckbox_)) {
                const std::uint8_t activeId = g_editor.layerManager_.activeLayerId();
                markDocumentEdited();
                bool nowVisible = g_editor.layerManager_.toggleLayerVisibility(activeId);
                applyLayerVisibility(activeId, nowVisible);
            }

            // Add button → new layer, auto-named, becomes active.
            if (g_editor.layerAddBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.layerAddBtn_)) {
                std::uint8_t id = g_editor.layerManager_.addLayer(
                    "layer " + std::to_string(g_editor.layerManager_.layers().size())
                );
                if (id != 0) {
                    IRVoxelEditor::markDocumentEdited();
                    g_editor.layerManager_.setActiveLayer(id);
                }
            }

            // Delete button → migrate voxels to default, then remove layer.
            if (g_editor.layerDelBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.layerDelBtn_)) {
                const std::uint8_t delId = g_editor.layerManager_.activeLayerId();
                if (delId != 0 && g_editor.sceneVoxelSetEntity_ != IREntity::kNullEntity) {
                    const bool defaultVisible = g_editor.layerManager_.isVisible(0);
                    auto &set =
                        IREntity::getComponent<C_VoxelSetNew>(g_editor.sceneVoxelSetEntity_);
                    set.editVoxels([&](int, C_Voxel &v, vec3) {
                        if (v.layer_id_ != delId)
                            return;
                        v.layer_id_ = 0;
                        if (defaultVisible)
                            v.activate();
                        else
                            v.deactivate();
                    });
                    IRVoxelEditor::markDocumentEdited();
                    g_editor.layerManager_.deleteLayer(delId);
                }
            }

            // Rebuild list items (names + "[H]" suffix for hidden layers).
            // Compare against the existing entry first so a clean frame
            // skips the per-layer std::string concatenation alloc.
            static constexpr const char *kHiddenSuffix = " [H]";
            static constexpr std::size_t kHiddenSuffixLen = 4; // strlen(" [H]")
            const auto &updatedLayers = g_editor.layerManager_.layers();
            if (list.items_.size() != updatedLayers.size())
                list.items_.resize(updatedLayers.size());
            for (std::size_t i = 0; i < updatedLayers.size(); ++i) {
                const auto &name = updatedLayers[i].name_;
                const bool hidden = !updatedLayers[i].visible_;
                const std::size_t suffixLen = hidden ? kHiddenSuffixLen : 0u;
                const std::string &existing = list.items_[i];
                if (existing.size() == name.size() + suffixLen &&
                    existing.compare(0, name.size(), name) == 0 &&
                    (!hidden || existing.compare(name.size(), suffixLen, kHiddenSuffix) == 0)) {
                    continue;
                }
                list.items_[i] = hidden ? name + kHiddenSuffix : name;
            }

            // Mirror active layer → list selection.
            const std::uint8_t activeId = g_editor.layerManager_.activeLayerId();
            for (int i = 0; i < static_cast<int>(updatedLayers.size()); ++i) {
                if (updatedLayers[static_cast<std::size_t>(i)].id_ == activeId) {
                    IRPrefab::Widget::setListSelectedIndex(g_editor.layerList_, i);
                    break;
                }
            }

            // Mirror active layer visibility → checkbox.
            if (g_editor.layerVisCheckbox_ != IREntity::kNullEntity)
                IRPrefab::Widget::setCheckboxState(
                    g_editor.layerVisCheckbox_,
                    g_editor.layerManager_.isVisible(activeId)
                );
        }
    );

    // Shape bake system: runs in INPUT after WIDGET_APPLY_LIST so the
    // list selection is committed, and after WIDGET_APPLY_SLIDER so slider
    // values are committed. Reads the BAKE button and fires applyFillSDF.
    auto bakeSystem = IRSystem::createFrameSystem(
        "EditorBake",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked())
                return;
            if (g_editor.bakeButton_ == IREntity::kNullEntity)
                return;
            if (!IRPrefab::Widget::wasClicked(g_editor.bakeButton_))
                return;
            if (g_editor.editableVoxelSet_ == IREntity::kNullEntity)
                return;

            const int sel = (g_editor.bakeShapeList_ != IREntity::kNullEntity)
                                ? IRPrefab::Widget::listSelectedIndex(g_editor.bakeShapeList_)
                                : kBakeDefaultShapeRow;
            const int idx = (sel >= 0 && sel < static_cast<int>(std::size(kBakeShapeTypes)))
                                ? sel
                                : kBakeDefaultShapeRow;
            const IRPrefab::Prefab::PrefabShapeDescription shape = selectedShapeDescription();

            const float p1 = (g_editor.bakeParam1Slider_ != IREntity::kNullEntity)
                                 ? IRPrefab::Widget::sliderValue(g_editor.bakeParam1Slider_)
                                 : 5.0f;
            const float p2 = (g_editor.bakeParam2Slider_ != IREntity::kNullEntity)
                                 ? IRPrefab::Widget::sliderValue(g_editor.bakeParam2Slider_)
                                 : 3.0f;

            auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
            IRPrefab::Voxel::fillSdf(
                set,
                shape.type_,
                shape.params_,
                shape.color_,
                true,
                [&](ivec3 local, std::size_t flat, bool place, Color color) {
                    if (flat < set.voxels_.size()) {
                        applyEdit(g_editor.editableVoxelSet_, set, local, flat, place, color);
                    }
                }
            );
            commitStroke(true);
            IR_LOG_INFO("Bake: shape {} P1={:.1f} P2={:.1f}", idx, p1, p2);
        }
    );

    auto arraySystem = IRSystem::createFrameSystem(
        "EditorArray",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked())
                return;
            using namespace IRPrefab::Widget;
            if (g_editor.arrayApplyButton_ == IREntity::kNullEntity)
                return;
            const bool available = g_editor.entitySceneMode_ &&
                                   g_editor.entityScene_.selectedPart() &&
                                   !g_editor.localEdit_.active();
            setDisabled(g_editor.arrayApplyButton_, !available);
            setDisabled(g_editor.arrayPreviewToggle_, !available);
            const bool requested = checkboxState(g_editor.arrayPreviewToggle_) && available &&
                                   isVisible(g_editor.arrayPanel_);
            const bool changed =
                wasClicked(g_editor.arrayPreviewToggle_) || wasClicked(g_editor.arrayTypeList_) ||
                isPressed(g_editor.arrayCountSlider_) || isPressed(g_editor.arrayDistanceSlider_) ||
                isPressed(g_editor.arrayStepYSlider_) || isPressed(g_editor.arrayStepZSlider_) ||
                isPressed(g_editor.arrayYawSlider_) ||
                g_editor.arrayPreviewSource_ != g_editor.entityScene_.selectedEntity() ||
                g_editor.arrayPreviewRefresh_;
            const int count = IRMath::roundHalfUp(sliderValue(g_editor.arrayCountSlider_));
            const bool radial = listSelectedIndex(g_editor.arrayTypeList_) != 1;
            const float radius = IRMath::round(sliderValue(g_editor.arrayDistanceSlider_));
            const float yaw = IRMath::radians(IRMath::round(sliderValue(g_editor.arrayYawSlider_)));
            const vec3 step(
                sliderValue(g_editor.arrayDistanceSlider_),
                sliderValue(g_editor.arrayStepYSlider_),
                sliderValue(g_editor.arrayStepZSlider_)
            );
            IREntity::getComponent<C_WidgetSlider>(g_editor.arrayDistanceSlider_).label_ =
                radial ? "RADIUS" : "STEP X";
            setDisabled(g_editor.arrayStepYSlider_, radial);
            setDisabled(g_editor.arrayStepZSlider_, radial);
            setDisabled(g_editor.arrayYawSlider_, !radial);
            if (requested && (changed || !g_editor.arrayPreviewEnabled_)) {
                const auto offsets =
                    radial ? IRPrefab::Arrays::radial(count, vec3(0, 0, 1), radius, yaw)
                           : IRPrefab::Arrays::linear(count, step);
                const auto result =
                    g_editor.arrayPreview_.rebuild(g_editor.entityScene_, offsets, radial, radius);
                g_editor.documentStatus_ =
                    !result.ok_ ? result.error_
                    : g_editor.arrayPreview_.sampledShape()
                        ? "Voxel approximation of shape. Apply creates shape copies."
                    : g_editor.arrayPreview_.authoredTransformPreview()
                        ? "Authored-cell preview; detached rendering may differ. Apply creates "
                          "editable copies."
                        : "Preview only. Apply creates editable copies; Undo removes them.";
                g_editor.arrayPreviewSource_ = g_editor.entityScene_.selectedEntity();
                g_editor.arrayPreviewRefresh_ = false;
            }
            g_editor.arrayPreviewEnabled_ = requested;
            setLabelText(
                g_editor.arrayPreviewStatus_,
                !available  ? "SELECT A PART"
                : requested ? std::to_string(g_editor.arrayPreview_.copyCount()) + " NEW COPIES"
                            : "PREVIEW THEN APPLY"
            );
            if (!wasClicked(g_editor.arrayApplyButton_))
                return;
            g_editor.arrayPreview_.clear();
            g_editor.arrayPreviewEnabled_ = false;
            IREntity::getComponent<C_WidgetCheckbox>(g_editor.arrayPreviewToggle_).checked_ = false;
            if (radial)
                applyRadialArray(count, radius, yaw);
            else
                applyLinearArray(count, step);
        }
    );

    // RECIPES panel: a list click re-targets the parameter sliders, APPLY
    // writes the selected recipe's cells. COMPONENTS: ATTACH / DETACH and the
    // field edits. Runs after WIDGET_APPLY_LIST / WIDGET_APPLY_SLIDER /
    // WIDGET_APPLY_TEXT_INPUT so this frame's selection and values are
    // committed.
    auto recipesSystem = IRSystem::createFrameSystem(
        "EditorRecipes",
        []() {},
        []() {
            if (IRVoxelEditor::authoringInteractionBlocked())
                return;
            IRVoxelEditor::updateRecipesPanel();
            IRVoxelEditor::updateComponentsPanel();
        }
    );

    // Joint-authoring bind-pose sync (placement-vs-posing split). A
    // TRANSLATE_ARROW drag on a rig joint is authoring: recapture
    // the bind pose once at gesture end so bindPose_ tracks the authored
    // rest. A ROTATE_RING drag is FK posing and must NOT recapture — the
    // pose deforms the skinned voxels away from the bind by design (T
    // captures explicitly). Release is edge-detected against GIZMO_DRAG's
    // own state (handle → kNullEntity) so a plain scene click — or a drag
    // of a non-rig showcase gizmo — never touches the rig.
    const IRSystem::SystemId gizmoDragId = IRSystem::createSystem<IRSystem::GIZMO_DRAG>();
    const IRSystem::SystemId gizmoHoverId = IRSystem::createSystem<IRSystem::GIZMO_HOVER>();
    IRVoxelEditor::g_editor.gizmoHoverSystem_ = gizmoHoverId;
    IRVoxelEditor::g_editor.gizmoDragSystem_ = gizmoDragId;
    IRVoxelEditor::setTransformMode(false);
    // Recipe handles: runs after GIZMO_HOVER, whose hover flag starts a drag.
    auto recipeHandleSystem = IRSystem::createFrameSystem(
        "EditorRecipeHandles",
        []() {},
        []() {
            if (!IRVoxelEditor::authoringInteractionBlocked())
                IRVoxelEditor::updateRecipeHandleDrag();
        }
    );
    auto partTransformHistorySystem = IRSystem::createFrameSystem(
        "EditorPartTransformHistory",
        []() {},
        []() { IRVoxelEditor::updatePartTransformHistory(); }
    );
    auto jointBindSyncSystem = IRSystem::createFrameSystem(
        "EditorJointBindSync",
        []() {},
        [gizmoDragId]() {
            const auto *drag =
                IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(gizmoDragId);
            if (drag->dragHandle_ != IREntity::kNullEntity &&
                IRVoxelEditor::isRigJoint(drag->dragAnchor_))
                IRVoxelEditor::markDocumentEdited();
            const bool releasedThisFrame =
                IRVoxelEditor::g_editor.jointTool_.lastDragHandle_ != IREntity::kNullEntity &&
                drag->dragHandle_ == IREntity::kNullEntity;
            IRVoxelEditor::g_editor.jointTool_.lastDragHandle_ = drag->dragHandle_;
            if (!releasedThisFrame)
                return;
            if (drag->dragKind_ != IRComponents::GizmoKind::TRANSLATE_ARROW)
                return; // rotate rings are FK posing, not bind authoring
            if (!IRVoxelEditor::isRigJoint(drag->dragAnchor_))
                return; // showcase / non-rig gizmos don't touch the rig
            IRVoxelEditor::recomputeJointBindPose();
        }
    );

    // Skeleton tree panel sync. Runs after WIDGET_APPLY_LIST so
    // list.selectedIndex_ already reflects any click from this frame.
    // Rebuilds list items from C_Skeleton.joints_ (names from C_JointName or
    // "bone_N" default), mirrors activeJointIdx_ <-> list selection, handles
    // rename button (writes C_JointName), and reparent button (rewrites
    // CHILD_OF + updates parentIdx_ + refreshes bindPose_).
    auto jointTreeSyncSystem = IRSystem::createFrameSystem(
        "EditorJointTreeSync",
        []() {},
        []() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked())
                return;
            if (g_editor.skeletonList_ == IREntity::kNullEntity)
                return;

            auto &list = IREntity::getComponent<C_WidgetList>(g_editor.skeletonList_);

            if (g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
                const auto &skeleton =
                    IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_);
                const int count = static_cast<int>(skeleton.joints_.size());
                if (static_cast<int>(list.items_.size()) != count)
                    list.items_.resize(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i) {
                    const IREntity::EntityId joint = skeleton.joints_[static_cast<std::size_t>(i)];
                    auto nameOpt = IREntity::getComponentOptional<C_JointName>(joint);
                    // Label is rebuilt each frame; a mutation counter on C_Skeleton
                    // could skip this for unchanged rigs (deferred — benign at ≤10 joints).
                    std::string label = (nameOpt.has_value() && !(*nameOpt)->name_.empty())
                                            ? std::to_string(i) + " " + (*nameOpt)->name_
                                            : "bone_" + std::to_string(i);
                    if (list.items_[static_cast<std::size_t>(i)] != label)
                        list.items_[static_cast<std::size_t>(i)] = std::move(label);
                }

                // Mirror activeJointIdx_ → list selection.
                if (list.selectedIndex_ != g_editor.jointTool_.activeJointIdx_)
                    IRPrefab::Widget::setListSelectedIndex(
                        g_editor.skeletonList_,
                        g_editor.jointTool_.activeJointIdx_
                    );
            } else {
                list.items_.clear();
                list.selectedIndex_ = -1;
            }

            // List click → update activeJointIdx_ and pre-fill rename input.
            if (IRPrefab::Widget::wasClicked(g_editor.skeletonList_)) {
                g_editor.jointTool_.activeJointIdx_ = list.selectedIndex_;
                if (g_editor.jointRenameInput_ != IREntity::kNullEntity &&
                    g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                    list.selectedIndex_ >= 0) {
                    const auto &sk =
                        IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_);
                    const int idx = list.selectedIndex_;
                    if (idx < static_cast<int>(sk.joints_.size())) {
                        auto nameOpt = IREntity::getComponentOptional<C_JointName>(
                            sk.joints_[static_cast<std::size_t>(idx)]
                        );
                        IRPrefab::Widget::setTextInputValue(
                            g_editor.jointRenameInput_,
                            (nameOpt.has_value() && !(*nameOpt)->name_.empty()) ? (*nameOpt)->name_
                                                                                : ""
                        );
                    }
                }
            }

            // Rename button → write C_JointName on the active joint.
            if (g_editor.jointRenameBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.jointRenameBtn_) &&
                g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                g_editor.jointTool_.activeJointIdx_ >= 0) {
                const auto &sk = IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_);
                const int idx = g_editor.jointTool_.activeJointIdx_;
                if (idx < static_cast<int>(sk.joints_.size())) {
                    const std::string &newName =
                        IRPrefab::Widget::textInputValue(g_editor.jointRenameInput_);
                    IREntity::setComponent(
                        sk.joints_[static_cast<std::size_t>(idx)],
                        C_JointName{newName}
                    );
                    markDocumentEdited();
                }
            }

            // Reparent button → rewrite CHILD_OF for the active joint.
            if (g_editor.jointReparentBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(g_editor.jointReparentBtn_) &&
                g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                g_editor.jointTool_.activeJointIdx_ >= 0) {
                const auto &sk = IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_);
                const int idx = g_editor.jointTool_.activeJointIdx_;
                const int count = static_cast<int>(sk.joints_.size());
                if (idx < count) {
                    int newParentIdx = -1;
                    try {
                        newParentIdx = std::stoi(
                            IRPrefab::Widget::textInputValue(g_editor.jointReparentInput_)
                        );
                    } catch (...) {
                        newParentIdx = -1;
                    }
                    const IREntity::EntityId joint = sk.joints_[static_cast<std::size_t>(idx)];
                    // Guard: can't parent to self or out-of-range bone.
                    // No cycle detection — A→B→A passes this guard and produces a stale
                    // bindPose_ from recomputeJointBindPose (bounded loop, no crash).
                    if (newParentIdx != idx && (newParentIdx < 0 || newParentIdx < count)) {
                        const IREntity::EntityId newParentEntity =
                            (newParentIdx < 0) ? g_editor.jointTool_.rigRoot_
                                               : sk.joints_[static_cast<std::size_t>(newParentIdx)];
                        IREntity::setParent(joint, newParentEntity);
                        markDocumentEdited();
                        g_editor.jointTool_.parentIdx_[static_cast<std::size_t>(idx)] =
                            newParentIdx;
                        recomputeJointBindPose();
                    }
                }
            }
        }
    );

    const auto documentSystem = IRSystem::createFrameSystem(
        "EditorDocuments",
        []() {},
        []() { IRVoxelEditor::updateDocuments(); }
    );

    const auto motionPreviewSystem = IRSystem::createFrameSystem(
        "EditorMotionPreview",
        []() {},
        []() {
            IRVoxelEditor::updateLodComparison();
            IRVoxelEditor::updateMotionPreview();
        }
    );
    const auto helpPrepareSystem =
        IRSystem::createFrameSystem("EditorHelpPrepare", []() {
            const bool helpOpened = IRVoxelEditor::g_editor.helpGuard_.prepare(
                IRVoxelEditor::g_editor.widgetHideReasons_
            );
            const bool actionsOpened = IRVoxelEditor::g_editor.actionsGuard_.prepare(
                IRVoxelEditor::g_editor.widgetHideReasons_
            );
            if (helpOpened || actionsOpened) {
                IRVoxelEditor::settleDocumentEdits();
                IRVoxelEditor::setTransformMode(false);
            }
        });
    const auto helpCaptureSystem = IRSystem::createFrameSystem("EditorHelpCapture", []() {
        IRVoxelEditor::g_editor.helpGuard_.capture();
        IRVoxelEditor::g_editor.actionsGuard_.capture(IRVoxelEditor::g_editor.widgetHideReasons_);
    });
    std::list<IRSystem::SystemId> inputPipeline = {
        helpPrepareSystem,
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    auto widgetInputSystems = IRPrefab::Widget::inputSystems(
        {IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::DROPDOWN,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::COLOR_SWATCH}
    );
    widgetInputSystems.insert(
        std::next(widgetInputSystems.begin()),
        {IRVoxelEditor::g_editor.widgetLuaDispatchId_, helpCaptureSystem}
    );
    inputPipeline.splice(inputPipeline.end(), widgetInputSystems);
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_SYNC_ACTION_HINTS>::create(),
         IRSystem::System<IRSystem::ACTIONS_WINDOW>::create(),
         documentSystem,
         motionPreviewSystem,
         scrollSystem,
         scrubberSystem,
         layerSyncSystem,
         lodPanelSyncSystem,
         partSizePanelSyncSystem,
         loftInputSystem,
         bakeSystem,
         arraySystem,
         recipesSystem,
         paletteUpdateSystem,
         bonePaintUpdateSystem,
         placeEraseSystem,
         gizmoHoverId,
         gizmoDragId,
         partTransformHistorySystem,
         recipeHandleSystem,
         jointBindSyncSystem,
         jointTreeSyncSystem}
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    IRPrefab::Camera::setGestureStartPredicate(IRVoxelEditor::canStartEditorCameraGesture);
    IRPrefab::Camera::setCursorPivotByDefault(true);
    IRPrefab::Camera::setCursorPivotOptions(rotState->focusOptions_);
    const auto legacyRotateStart = []() {
        return !IRRender::isSpatialViewEnabled() && IRVoxelEditor::canStartEditorCameraGesture();
    };
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_MOUSE_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_MOUSE_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_KEY_DRAG_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_KEY_DRAG_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    renderPipeline.push_front(animPlaybackSystem);
    renderPipeline.push_front(rotateSystem);
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    std::list<IRSystem::SystemId> worldPipeline = IRPrefab::Pipeline::worldRender(
        {IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>(),
         IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
         IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}
    );
    IRSystem::insertBefore(
        worldPipeline,
        IRSystem::BUILD_LIGHT_OCCLUSION_GRID,
        IRSystem::createFrameSystem("EditorLodStableView", []() {
            IRVoxelEditor::holdLodComparisonView();
        })
    );
    renderPipeline.splice(renderPipeline.end(), worldPipeline);
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {IRComponents::WidgetKind::PANEL,
         IRComponents::WidgetKind::IMAGE,
         IRComponents::WidgetKind::LABEL,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::COLOR_SWATCH,
         IRComponents::WidgetKind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::next(widgetRenderSystems.begin()),
        {loftRenderSystem, dockRenderSystem}
    );
    widgetRenderSystems.insert(std::prev(widgetRenderSystems.end()), helpRenderSystem);
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    // Registry-driven command help overlay: draws every named PRESSED
    // binding, including the ad-hoc lambdas above now that they pass
    // name/description. Must land after TEXT_TO_TRIXEL (already registered
    // above) and before the composite.
    renderPipeline.splice(renderPipeline.end(), IRPrefab::PerfHud::systems());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::HelpOverlay::systems());
    std::list<IRSystem::SystemId> presentPipeline = IRPrefab::Pipeline::present(
        {.with_ = {
             IRPrefab::Pipeline::stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>(),
             IRPrefab::Pipeline::stage<IRSystem::DEBUG_OVERLAY>(),
             IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>(),
             IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()
         }}
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER,
        IRSystem::createFrameSystem("EditorAuthoringPrimitives", []() {
            IRVoxelEditor::drawAuthoringPrimitives();
        })
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::FRAMEBUFFER_TO_SCREEN,
        IRSystem::createFrameSystem("EditorLodCapture", []() {
            IRVoxelEditor::captureLodComparison();
        })
    );
    renderPipeline.splice(renderPipeline.end(), presentPipeline);

    if (IREngine::args().autoScreenshotWarmupFrames() > 0) {
        IRVideo::GuiTestConfig cfg{};
        cfg.warmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
        cfg.settleFrames_ = 3;
        // An authoring session replaces the standing table with
        // its own segments; the Recipe owns that storage for the whole run.
        if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
            cfg.shots_ = IRVoxelEditor::g_editor.session_.shots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
        } else {
            IRVoxelEditor::buildStandingShots(IRVoxelEditor::g_editor);
            cfg.shots_ = IRVoxelEditor::g_editor.standingShots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.standingShots_.size());
        }
        // Evaluate GUI assertions at each shot's capture frame. The
        // assertion tables themselves are populated later in initEntities (once
        // the widget entities exist), before the game loop fires this callback.
        cfg.onAssertFrame_ = [](int shotIndex, bool isCaptureFrame) {
            IRVoxelEditor::onGuiAssertFrame(IRVoxelEditor::g_editor, shotIndex, isCaptureFrame);
        };
        renderPipeline.push_back(IRVideo::createGuiTestSystem(cfg));
    }

    if (IRVoxelEditor::g_editor.profileFrames_ > 0) {
        renderPipeline
            .push_back(
                IRSystem::createFrameSystem("EditorShadowProfile", []() {
                    using namespace IRVoxelEditor;
                    if (++g_editor.profileFramesSeen_ < g_editor.profileFrames_)
                        return;
                    const auto &set =
                        IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
                    const auto fingerprint = authoredVoxelFingerprint(set);
                    const float yawError = IRMath::abs(
                        IRMath::wrapAnglePi(
                            IRPrefab::Camera::getYaw() -
                            IRMath::radians(g_editor.profileYawDegrees_)
                        )
                    );
                    g_editor.profileFailed_ =
                        fingerprint != g_editor.shadowRotationFingerprint_ ||
                        fingerprint.active_ != 219 || yawError > 0.0002f ||
                        IRRender::getCameraZoom() != vec2(g_editor.profileZoom_) ||
                        IRRender::getCameraPosition2DIso() != vec2(0.0f) ||
                        !IRRender::getSunShadowsEnabled() || IRRender::getAOEnabled();
                    IR_LOG_INFO(
                        "EDITOR-SHADOW-PROFILE complete frames={} unchanged={}",
                        g_editor.profileFramesSeen_,
                        g_editor.profileFailed_ ? 0 : 1
                    );
                    IRWindow::closeWindow();
                })
            );
    }
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    // The full camera suite minus Escape→CLOSE_WINDOW, which would conflict
    // with this editor's own drag-cancel handler. The S pan pair rides the
    // suite like every other axis: `CommandManager` decides a bare start/end
    // pair's eligibility once, at the press, so the Ctrl+S save chord shadows
    // both halves or neither, and no per-creation mask is needed.
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRPrefab::Undo::materialize();
    const auto historyCommand =
        [](IRInput::KeyMouseButtons key, unsigned required, unsigned excluded, bool redo) {
            IRCommand::createCommand(
                IRInput::KEY_MOUSE,
                IRInput::PRESSED,
                key,
                [redo]() {
                    if (IRVoxelEditor::cancelPartEdits())
                        return;
                    IRVoxelEditor::finishSculptStroke();
                    if (redo)
                        IRVoxelEditor::replayDocumentUndo(true);
                    else
                        IRVoxelEditor::replayDocumentUndo(false);
                },
                required,
                excluded,
                redo ? "REDO" : "UNDO",
                redo ? "REDO LAST EDIT" : "UNDO LAST EDIT"
            );
        };
    historyCommand(IRInput::kKeyButtonZ, IRInput::kModifierControl, IRInput::kModifierShift, false);
    historyCommand(
        IRInput::kKeyButtonY,
        IRInput::kModifierControl,
        IRInput::kModifierShift | IRInput::kModifierAlt,
        true
    );
    historyCommand(
        IRInput::kKeyButtonZ,
        IRInput::kModifierControl | IRInput::kModifierShift,
        0u,
        true
    );

    if constexpr (IRPlatform::kIsMacOS) {
        using namespace IRInput;
        const auto macShortcut = [](KeyMouseButtons key,
                                    bool shift,
                                    auto action,
                                    const char *name,
                                    const char *description) {
            const KeyModifierMask required = kModifierSuper | (shift ? kModifierShift : 0);
            IRCommand::createCommand(
                KEY_MOUSE,
                PRESSED,
                key,
                action,
                required,
                kModifierAll & ~required,
                name,
                description
            );
        };
        historyCommand(kKeyButtonZ, kModifierSuper, kModifierAll & ~kModifierSuper, false);
        historyCommand(
            kKeyButtonZ,
            kModifierSuper | kModifierShift,
            kModifierControl | kModifierAlt,
            true
        );
        macShortcut(
            kKeyButton0,
            false,
            &IRVoxelEditor::resetEditorView,
            "RESET CAMERA",
            "RESET VIEW"
        );
        if (IRVoxelEditor::g_editor.documentsEnabled_) {
            macShortcut(
                kKeyButtonS,
                false,
                [] { IRVoxelEditor::beginDocumentSave(false); },
                "SAVE",
                "SAVE CURRENT DOCUMENT"
            );
            macShortcut(
                kKeyButtonS,
                true,
                [] { IRVoxelEditor::beginDocumentSave(true); },
                "SAVE AS",
                "SAVE AT THE NAME AND FOLDER IN THE DOCUMENT BAR"
            );
            macShortcut(
                kKeyButtonO,
                false,
                [] {
                    IRVoxelEditor::requestDocumentAction(
                        IRVoxelEditor::DocumentAction::OPEN,
                        IRVoxelEditor::g_editor.documentPanel_.target()
                    );
                },
                "OPEN",
                "OPEN THE NAME AND FOLDER IN THE DOCUMENT BAR"
            );
            macShortcut(
                kKeyButtonN,
                false,
                [] {
                    IRVoxelEditor::requestDocumentAction(
                        IRVoxelEditor::DocumentAction::NEW_DOCUMENT
                    );
                },
                "NEW",
                "START A NEW DOCUMENT"
            );
        }
    }

    // F1 opens the registry-driven command help overlay. Every
    // named PRESSED binding registered below appears automatically.
    IRPrefab::HelpOverlay::registerToggleCommand();
    IRPrefab::HelpOverlay::registerToggleCommand(IRInput::kKeyButtonGraveAccent);
    // F3 shows the frame-rate HUD.
    IRPrefab::PerfHud::registerToggleCommand();

    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonF12,
        []() { IRVideo::requestScreenshot(); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "SCREENSHOT",
        "SAVE SCREENSHOT TO SAVE_FILES/SCREENSHOTS"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonQ,
        []() {
            if (IRRender::isSpatialViewEnabled()) {
                const auto orbit = IRPrefab::Camera::getOrbitAngles();
                IRPrefab::Camera::setOrbitAngles(
                    (IRMath::round(orbit.azimuth_ / IRMath::kHalfPi) - 1) * IRMath::kHalfPi,
                    orbit.elevation_,
                    orbit.roll_
                );
            } else {
                auto q =
                    static_cast<int>(IRMath::round(IRPrefab::Camera::getYaw() / IRMath::kHalfPi));
                IRPrefab::Camera::setYaw(static_cast<float>(q - 1) * IRMath::kHalfPi);
            }
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "YAW CCW",
        "ROTATE CAMERA YAW 90 COUNTERCLOCKWISE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonE,
        []() {
            if (IRRender::isSpatialViewEnabled()) {
                const auto orbit = IRPrefab::Camera::getOrbitAngles();
                IRPrefab::Camera::setOrbitAngles(
                    (IRMath::round(orbit.azimuth_ / IRMath::kHalfPi) + 1) * IRMath::kHalfPi,
                    orbit.elevation_,
                    orbit.roll_
                );
            } else {
                auto q =
                    static_cast<int>(IRMath::round(IRPrefab::Camera::getYaw() / IRMath::kHalfPi));
                IRPrefab::Camera::setYaw(static_cast<float>(q + 1) * IRMath::kHalfPi);
            }
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "YAW CW",
        "ROTATE CAMERA YAW 90 CLOCKWISE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonHome,
        &IRVoxelEditor::resetEditorView,
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "RESET CAMERA",
        IRPlatform::kIsMacOS ? "RESET VIEW (HOME / FN+LEFT / CMD+0)" : "RESET VIEW"
    );

    // X/Y/Z: toggle mirror-symmetry axis. When an axis turns ON, seat its mirror
    // plane at the editable set's centre ((size-1)/2, pairing cell 0 with size-1)
    // so the edit reflection (applyEdit → applyMirrors) lands within [0, size); the
    // default offset 0 would map cell v to -v, out of bounds, dropping every
    // mirror. There is no UI for a non-centre plane, so the centre is the only
    // meaningful position; leaving the offset alone on toggle-OFF keeps a
    // symmetry-disabled scene's saved META (sym_offset_*) untouched.
    auto logSymmetry = []() {
        IR_LOG_INFO(
            "Symmetry: X={} Y={} Z={}",
            IRVoxelEditor::g_editor.symmetry_.enableX_ ? "ON" : "OFF",
            IRVoxelEditor::g_editor.symmetry_.enableY_ ? "ON" : "OFF",
            IRVoxelEditor::g_editor.symmetry_.enableZ_ ? "ON" : "OFF"
        );
    };
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonX,
        [logSymmetry]() {
            IRVoxelEditor::markDocumentEdited();
            IRVoxelEditor::g_editor.symmetry_.enableX_ =
                !IRVoxelEditor::g_editor.symmetry_.enableX_;
            if (IRVoxelEditor::g_editor.symmetry_.enableX_)
                IRVoxelEditor::seatEditorMirrorAxis(0);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "MIRROR X",
        "TOGGLE X-AXIS MIRROR SYMMETRY"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonY,
        [logSymmetry]() {
            IRVoxelEditor::markDocumentEdited();
            IRVoxelEditor::g_editor.symmetry_.enableY_ =
                !IRVoxelEditor::g_editor.symmetry_.enableY_;
            if (IRVoxelEditor::g_editor.symmetry_.enableY_)
                IRVoxelEditor::seatEditorMirrorAxis(1);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "MIRROR Y",
        "TOGGLE Y-AXIS MIRROR SYMMETRY"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonZ,
        [logSymmetry]() {
            IRVoxelEditor::markDocumentEdited();
            IRVoxelEditor::g_editor.symmetry_.enableZ_ =
                !IRVoxelEditor::g_editor.symmetry_.enableZ_;
            if (IRVoxelEditor::g_editor.symmetry_.enableZ_)
                IRVoxelEditor::seatEditorMirrorAxis(2);
            logSymmetry();
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "MIRROR Z",
        "TOGGLE Z-AXIS MIRROR SYMMETRY"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonR,
        []() { IRVoxelEditor::applyRadialArray(6, 4.0f, 0.0f); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "RADIAL ARRAY",
        "MAKE SIX RADIAL COPIES OF THE SELECTED PART"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonL,
        []() { IRVoxelEditor::applyLinearArray(3, IRMath::vec3(2.0f, 0.0f, 0.0f)); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "LINEAR ARRAY",
        "MAKE THREE LINEAR COPIES OF THE SELECTED PART"
    );
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonY,
        []() { IRVoxelEditor::toggleRotationalSymmetry(); },
        IRInput::kModifierControl | IRInput::kModifierAlt,
        IRInput::kModifierNone,
        "ROTATIONAL SYMMETRY",
        "TOGGLE N-WAY SYMMETRY FOR THE SELECTED ARRAY GROUP"
    );

    // V — toggle erase-fill mode: the left-click place / box /
    // line / face gestures ERASE instead of place while it is on. Right-click
    // single-voxel erase is unaffected.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonV,
        []() {
            IRVoxelEditor::finishSculptStroke();
            IRVoxelEditor::g_editor.shapePlacement_.cancel();
            IRVoxelEditor::g_editor.eraseMode_ = !IRVoxelEditor::g_editor.eraseMode_;
            IRVoxelEditor::g_editor.shapesPanel_.setEraseMode(IRVoxelEditor::g_editor.eraseMode_);
            IR_LOG_INFO("Erase-fill mode: {}", IRVoxelEditor::g_editor.eraseMode_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ERASE MODE",
        "TOGGLE ERASE-FILL MODE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonU,
        []() {
            IRVoxelEditor::finishSculptStroke();
            if (IRVoxelEditor::localToolUnsupported("Class painting"))
                return;
            IRVoxelEditor::g_editor.classPaintMode_ = !IRVoxelEditor::g_editor.classPaintMode_;
            IR_LOG_INFO(
                "Class paint mode: {}",
                IRVoxelEditor::g_editor.classPaintMode_ ? "ON" : "OFF"
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CLASS PAINT",
        "TOGGLE RECIPE CLASS PAINT MODE"
    );

    // G — toggle transform mode: gizmo handles take clicks only while it is on.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonG,
        []() {
            IRVoxelEditor::setTransformMode(!IRVoxelEditor::g_editor.transformMode_);
            IR_LOG_INFO(
                "Transform mode: {}",
                IRVoxelEditor::g_editor.transformMode_ ? "ON" : "OFF"
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "TRANSFORM MODE",
        "GIZMOS TAKE CLICKS (PART MOVE/TURN, JOINT PLACE, FK POSE)"
    );

    // Frame-based animation controls. Keys not taken by the gizmo
    // controls (Q/E/Space/Z), symmetry (X/Y/Z), or the layer system
    // (K/[/]/H): Left/Right for frame nav, P play/pause, Shift+A add
    // blank frame, Shift+D duplicate, Backspace delete, L loop-mode toggle.

    // Left arrow — go to previous frame.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonLeft,
        []() { IRVoxelEditor::switchToFrame(IRVoxelEditor::g_editor.anim_.activeFrame_ - 1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PREV FRAME",
        "GO TO PREVIOUS ANIMATION FRAME"
    );

    // Right arrow — go to next frame.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonRight,
        []() { IRVoxelEditor::switchToFrame(IRVoxelEditor::g_editor.anim_.activeFrame_ + 1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "NEXT FRAME",
        "GO TO NEXT ANIMATION FRAME"
    );

    // P — toggle play / pause; reset the elapsed timer and forward
    // direction so resuming always starts cleanly.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        []() {
            if (!IRVoxelEditor::canEditAnimationFrames())
                return;
            auto &anim = IRVoxelEditor::g_editor.anim_;
            anim.playing_ = !anim.playing_;
            anim.elapsed_ = 0.0f;
            if (anim.playing_)
                anim.playDirection_ = 1;
            IR_LOG_INFO(
                "Playback: {}  ({} frames at {:.0f} FPS)",
                anim.playing_ ? "PLAYING" : "PAUSED",
                anim.frameCount(),
                anim.fps_
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "PLAY/PAUSE",
        "TOGGLE FRAME PLAYBACK"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonA,
        &IRVoxelEditor::addAnimationFrame,
        IRInput::kModifierShift,
        IRInput::kModifierControl | IRInput::kModifierAlt,
        "ADD FRAME",
        "ADD BLANK FRAME (SINGLE VOXEL ASSET)"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonD,
        &IRVoxelEditor::duplicateAnimationFrame,
        IRInput::kModifierShift,
        IRInput::kModifierControl | IRInput::kModifierAlt,
        "DUPLICATE FRAME",
        "DUPLICATE FRAME (SINGLE VOXEL ASSET)"
    );

    // Backspace — delete the current frame (minimum 1 frame). The deleted
    // frame's history context is discarded and the surviving frame's context
    // becomes active.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonBackspace,
        []() {
            if (!IRVoxelEditor::canEditAnimationFrames())
                return;
            auto &anim = IRVoxelEditor::g_editor.anim_;
            if (anim.frameCount() <= 1) {
                IR_LOG_INFO("Cannot delete the only frame.");
                return;
            }
            const int deletedFrame = anim.activeFrame_;
            auto &contexts = IRVoxelEditor::g_editor.frameUndoContexts_;
            if (deletedFrame < static_cast<int>(contexts.size())) {
                IRVoxelEditor::markDocumentEdited();
                IRPrefab::Undo::eraseContext(contexts[deletedFrame]);
                contexts.erase(contexts.begin() + deletedFrame);
            }
            anim.deleteCurrentFrame();
            if (anim.activeFrame_ < static_cast<int>(contexts.size())) {
                IRPrefab::Undo::selectContext(contexts[anim.activeFrame_]);
            }
            IRVoxelEditor::loadFrameToLive(anim.activeFrame_);
            IR_LOG_INFO("Deleted frame (now {} / {})", anim.activeFrame_ + 1, anim.frameCount());
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "DELETE FRAME",
        "DELETE THE CURRENT FRAME"
    );

    // L — toggle loop mode between LOOP and PING-PONG.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonL,
        []() {
            if (!IRVoxelEditor::canEditAnimationFrames())
                return;
            auto &anim = IRVoxelEditor::g_editor.anim_;
            IRVoxelEditor::markDocumentEdited();
            anim.loopMode_ = (anim.loopMode_ == IRVoxelEditor::LoopMode::LOOP)
                                 ? IRVoxelEditor::LoopMode::PING_PONG
                                 : IRVoxelEditor::LoopMode::LOOP;
            IR_LOG_INFO(
                "Loop mode: {}",
                anim.loopMode_ == IRVoxelEditor::LoopMode::LOOP ? "LOOP" : "PING-PONG"
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "LOOP MODE",
        "TOGGLE LOOP / PING-PONG PLAYBACK"
    );

    // Escape: cancel drag if active, otherwise close the window.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonEscape,
        []() {
            auto &editor = IRVoxelEditor::g_editor;
            if (editor.docks_.cancelDrag())
                return;
            if (editor.shapesPanel_.visible()) {
                const bool sizing =
                    editor.shapePlacement_.phase() != IRVoxelEditor::ShapePlacementPhase::HOVER;
                editor.shapePlacement_.cancel();
                if (!sizing)
                    editor.shapesPanel_.setVisible(false);
                else
                    editor.shapesPanel_.showStatus("Cancelled / drag a new footprint");
                return;
            }
            if (IRVoxelEditor::cancelPartEdits())
                return;
            if (IRVoxelEditor::g_editor.sculpt_.dragging_) {
                IRVoxelEditor::cancelSculptStroke();
                return;
            }
            if (IRVoxelEditor::g_editor.fillTool_.dragging_) {
                IRVoxelEditor::g_editor.fillTool_.dragging_ = false;
                IRVoxelEditor::hideSculptGhost();
                IR_LOG_INFO("Fill drag cancelled (Escape).");
                return;
            }
            if (IRVoxelEditor::g_editor.localEdit_.active()) {
                IRVoxelEditor::closeLocalPartEdit();
                return;
            }
            IRWindow::closeWindow();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CANCEL / QUIT",
        "CANCEL DRAG OR CLOSE WINDOW"
    );

    // F — toggle loft mode on/off. Cancels any active fill drag and hides
    // the ghost shape so it doesn't linger over the mask panels.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonF,
        []() {
            IRVoxelEditor::finishSculptStroke();
            if (IRVoxelEditor::localToolUnsupported("Loft"))
                return;
            auto &loft = IRVoxelEditor::g_editor.loftTool_;
            loft.active_ = !loft.active_;
            IRVoxelEditor::g_editor.fillTool_.dragging_ = false;
            IRVoxelEditor::hideSculptGhost();
            IR_LOG_INFO("Loft mode: {}", loft.active_ ? "ON" : "OFF");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "LOFT MODE",
        "TOGGLE LOFT MASK MODE"
    );

    // Enter — stamp the current loft masks into the scene using the active
    // palette color. Does nothing if loft mode is inactive or masks are empty.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonEnter,
        []() {
            if (!IRVoxelEditor::g_editor.loftTool_.active_)
                return;
            const Color placeColor =
                IRVoxelEditor::g_editor.palette_.color(IRVoxelEditor::g_editor.activeSwatchIdx_);
            if (IRVoxelEditor::applyLoft(placeColor))
                IR_LOG_INFO("Loft stamped.");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "STAMP LOFT",
        "STAMP LOFT MASKS INTO SCENE"
    );

    // C — clear both loft masks when in loft mode. No-op outside loft mode
    // so the key stays available for future bindings.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonC,
        []() {
            if (!IRVoxelEditor::g_editor.loftTool_.active_)
                return;
            auto &loft = IRVoxelEditor::g_editor.loftTool_;
            std::fill(loft.maskXZ_.begin(), loft.maskXZ_.end(), false);
            std::fill(loft.maskYZ_.begin(), loft.maskYZ_.end(), false);
            IR_LOG_INFO("Loft masks cleared.");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "CLEAR LOFT",
        "CLEAR LOFT MASKS"
    );

    // K: add a new layer (auto-named from count, immediately becomes active).
    // N is reserved for frame-animation's "add blank frame" binding.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonK,
        []() {
            if (IRVoxelEditor::localToolUnsupported("Layers"))
                return;
            std::uint8_t id = IRVoxelEditor::g_editor.layerManager_.addLayer(
                "layer " + std::to_string(IRVoxelEditor::g_editor.layerManager_.layers().size())
            );
            if (id != 0) {
                IRVoxelEditor::markDocumentEdited();
                IRVoxelEditor::g_editor.layerManager_.setActiveLayer(id);
            }
            IR_LOG_INFO("Layers after add:");
            IRVoxelEditor::logLayerState();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ADD LAYER",
        "ADD A NEW LAYER"
    );

    // [: select previous layer in display order (wraps around)
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonLeftBracket,
        []() {
            if (IRVoxelEditor::localToolUnsupported("Layers"))
                return;
            IRVoxelEditor::markDocumentEdited();
            IRVoxelEditor::g_editor.layerManager_.selectPrevLayer();
            IRVoxelEditor::logLayerState();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "PREV LAYER",
        "SELECT PREVIOUS LAYER"
    );

    // ]: select next layer in display order (wraps around)
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonRightBracket,
        []() {
            if (IRVoxelEditor::localToolUnsupported("Layers"))
                return;
            IRVoxelEditor::markDocumentEdited();
            IRVoxelEditor::g_editor.layerManager_.selectNextLayer();
            IRVoxelEditor::logLayerState();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "NEXT LAYER",
        "SELECT NEXT LAYER"
    );

    // J — toggle skeletal joint-authoring mode. While on, B adds a
    // joint and R starts a fresh chain off the rig root.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonJ,
        []() {
            if (IRVoxelEditor::localToolUnsupported("Joint authoring"))
                return;
            IRVoxelEditor::g_editor.jointTool_.active_ =
                !IRVoxelEditor::g_editor.jointTool_.active_;
            IR_LOG_INFO(
                "Joint authoring: {}",
                IRVoxelEditor::g_editor.jointTool_.active_ ? "ON" : "OFF"
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "JOINT MODE",
        "TOGGLE JOINT AUTHORING MODE"
    );

    // B — add a joint, chained to the active joint (or the rig root). No-op
    // outside joint mode so the key stays free for other tools.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonB,
        []() {
            if (!IRVoxelEditor::g_editor.jointTool_.active_)
                return;
            IRVoxelEditor::addJointAuthored();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "ADD JOINT",
        "ADD JOINT TO ACTIVE CHAIN"
    );

    // R — start a new bone chain: the next B parents to the rig root rather
    // than the last-added joint. No-op outside joint mode.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonR,
        []() {
            if (!IRVoxelEditor::g_editor.jointTool_.active_)
                return;
            IRVoxelEditor::resetJointChain();
        },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "NEW CHAIN",
        "START A NEW BONE CHAIN"
    );

    // N — toggle bone-paint mode. While on, left-click writes
    // bone_id_ to the hit voxel and tints it with the selected bone's
    // display color. The bone selector swatch panel drives activeBoneIdx_.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonN,
        []() {
            IRVoxelEditor::finishSculptStroke();
            IRVoxelEditor::g_editor.bonePaint_.active_ =
                !IRVoxelEditor::g_editor.bonePaint_.active_;
            IR_LOG_INFO(
                "Bone paint mode: {}  (active bone: {})",
                IRVoxelEditor::g_editor.bonePaint_.active_ ? "ON" : "OFF",
                IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "BONE PAINT",
        "TOGGLE BONE PAINT MODE"
    );

    // T — set current pose as bind: the posed joint chain becomes
    // the new rest, skin matrices return to identity, and the rig's voxels
    // relax in place. No-op outside joint mode.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonT,
        []() {
            if (!IRVoxelEditor::g_editor.jointTool_.active_)
                return;
            IRVoxelEditor::setCurrentPoseAsBind();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "SET BIND POSE",
        "SET CURRENT POSE AS BIND"
    );

    // H: toggle active layer visibility. Iterates C_VoxelSetNew and updates
    // voxel alpha so hidden layers vanish from the viewport immediately.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonH,
        []() {
            if (IRVoxelEditor::localToolUnsupported("Layers"))
                return;
            const std::uint8_t layerId = IRVoxelEditor::g_editor.layerManager_.activeLayerId();
            IRVoxelEditor::markDocumentEdited();
            bool nowVisible = IRVoxelEditor::g_editor.layerManager_.toggleLayerVisibility(layerId);
            IRVoxelEditor::applyLayerVisibility(layerId, nowVisible);
            IR_LOG_INFO("Layer {} visibility -> {}", layerId, nowVisible ? "shown" : "hidden");
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "TOGGLE LAYER VIS",
        "TOGGLE ACTIVE LAYER VISIBILITY"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        []() { IRVoxelEditor::addEditorVoxelPart(); },
        IRInput::kModifierControl,
        IRInput::kModifierShift,
        "ADD PART",
        "ENTER ENTITY SCENE MODE AND ADD A VOXEL PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        []() { IRVoxelEditor::addEditorShapePart(); },
        IRInput::kModifierControl | IRInput::kModifierShift,
        IRInput::kModifierNone,
        "ADD SHAPE PART",
        "ADD THE BAKE PANEL'S SDF PRIMITIVE AS AN ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonM,
        []() { IRVoxelEditor::cycleSelectedPartRotationMode(); },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "CYCLE PART MODE",
        "CYCLE GRID, DETACHED, AND DETACHED REVOXELIZE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonM,
        []() { IRVoxelEditor::toggleModePreviewTwin(); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "TOGGLE MODE PREVIEW",
        "SHOW THE SELECTED PART BESIDE ITS NEXT RENDER MODE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonDelete,
        []() { IRVoxelEditor::removeSelectedPart(); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "REMOVE PART",
        "REMOVE THE SELECTED ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonTab,
        []() { IRVoxelEditor::selectRelativeEditorPart(1); },
        IRInput::kModifierNone,
        IRInput::kModifierShift,
        "NEXT PART",
        "SELECT THE NEXT ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonTab,
        []() { IRVoxelEditor::selectRelativeEditorPart(-1); },
        IRInput::kModifierShift,
        IRInput::kModifierNone,
        "PREVIOUS PART",
        "SELECT THE PREVIOUS ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonComma,
        []() { IRVoxelEditor::stepLodTierPin(-1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "FINER TIER",
        "PIN THE LOD PREVIEW ONE TIER FINER"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonPeriod,
        []() { IRVoxelEditor::stepLodTierPin(1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "COARSER TIER",
        "PIN THE LOD PREVIEW ONE TIER COARSER"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonBackspace,
        []() {
            if (IRVoxelEditor::g_editor.documentsEnabled_) {
                IRVoxelEditor::requestDocumentAction(IRVoxelEditor::DocumentAction::NEW_DOCUMENT);
                return;
            }
            if (IRVoxelEditor::g_editor.entitySceneMode_) {
                IRVoxelEditor::clearEntitySceneForLoad();
            }
        },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "CLEAR ENTITY SCENE",
        "CLEAR PARTS WHILE KEEPING ENTITY-SCENE MODE"
    );

    // Ctrl+S — save scene (all frames + layer metadata) to disk.
    // Snapshots the live voxels into the active frame before writing.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonS,
        []() {
            if (IRVoxelEditor::g_editor.documentsEnabled_) {
                IRVoxelEditor::beginDocumentSave(false);
                return;
            }
            IRVoxelEditor::finishSculptStroke();
            IRVoxelEditor::finishPartEdits();
            if (IRVoxelEditor::g_editor.entitySceneMode_) {
                const auto result = IRVoxelEditor::g_editor.entityScene_.save(
                    std::string(IRVoxelEditor::kSceneSaveDir),
                    std::string(IRVoxelEditor::kSceneBaseName),
                    IRVoxelEditor::g_editor.moduleHost_.recipes()
                );
                IRVoxelEditor::g_editor.documentStatus_ =
                    result.ok_ ? "SAVED COMPOSITE" : "SAVE FAILED: " + result.error_;
                if (result.ok_) {
                    IR_LOG_INFO(
                        "Entity scene saved to {}/{}.prefab.lua",
                        IRVoxelEditor::kSceneSaveDir,
                        IRVoxelEditor::kSceneBaseName
                    );
                } else {
                    IR_LOG_ERROR("Entity scene save failed: {}", result.error_);
                }
                return;
            }
            auto &anim = IRVoxelEditor::g_editor.anim_;
            IRVoxelEditor::snapshotLiveToFrame(anim.activeFrame_);
            std::vector<std::vector<IRComponents::C_Voxel>> snapshots;
            snapshots.reserve(static_cast<std::size_t>(anim.frameCount()));
            for (const auto &f : anim.frames_)
                snapshots.push_back(f.voxels_);
            auto res = IRVoxelEditor::saveEditorScene(
                std::string(IRVoxelEditor::kSceneSaveDir),
                std::string(IRVoxelEditor::kSceneBaseName),
                snapshots,
                IRVoxelEditor::g_editor.editableSceneSize_,
                IRVoxelEditor::g_editor.layerManager_,
                anim,
                IRVoxelEditor::g_editor.symmetry_
            );
            IRVoxelEditor::g_editor.documentStatus_ =
                res.ok_ ? "SAVED VOXEL ASSET" : "SAVE FAILED: " + res.errorMsg_;
            if (res.ok_)
                IR_LOG_INFO(
                    "Scene saved to {}/{}",
                    IRVoxelEditor::kSceneSaveDir,
                    IRVoxelEditor::kSceneBaseName
                );
            else
                IR_LOG_ERROR("Save failed: {}", res.errorMsg_);
        },
        IRInput::kModifierControl,
        IRInput::kModifierShift,
        "SAVE SCENE",
        "SAVE ALL FRAMES AND LAYERS"
    );

    // Interactive documents use Save As; legacy scripted sessions export the rig separately.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonS,
        []() {
            if (IRVoxelEditor::g_editor.documentsEnabled_) {
                IRVoxelEditor::beginDocumentSave(true);
                return;
            }
            if (IRVoxelEditor::g_editor.jointTool_.rigRoot_ == IREntity::kNullEntity) {
                IR_LOG_WARN("No rig to save — author joints with J + B first.");
                return;
            }
            auto res = IRVoxelEditor::saveRigScene(
                std::string(IRVoxelEditor::kSceneSaveDir),
                std::string(IRVoxelEditor::kSceneBaseName),
                IRVoxelEditor::g_editor.jointTool_.rigRoot_,
                IRVoxelEditor::g_editor.jointTool_.parentIdx_
            );
            if (res.ok_)
                IR_LOG_INFO(
                    "Rig saved to {}/{}",
                    IRVoxelEditor::kSceneSaveDir,
                    IRVoxelEditor::kSceneBaseName
                );
            else
                IR_LOG_ERROR("Rig save failed: {}", res.errorMsg_);
        },
        IRInput::kModifierControl | IRInput::kModifierShift,
        IRInput::kModifierNone,
        "SAVE AS / LEGACY RIG SAVE",
        "SAVE DOCUMENT AT NAME AND DIRECTORY; LEGACY SESSIONS SAVE RIG"
    );

    // Ctrl+O — load scene from disk, replacing all frames and layer state.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonO,
        []() {
            if (IRVoxelEditor::g_editor.documentsEnabled_) {
                IRVoxelEditor::requestDocumentAction(
                    IRVoxelEditor::DocumentAction::OPEN,
                    IRVoxelEditor::g_editor.documentPanel_.target()
                );
                return;
            }
            if (IRVoxelEditor::g_editor.entitySceneMode_) {
                IRVoxelEditor::cancelSculptStroke();
                IRVoxelEditor::closeLocalPartEdit();
                IRVoxelEditor::cancelPartEdits();
                const auto loaded = IRVoxelEditor::g_editor.entityScene_.load(
                    IRVoxelEditor::g_editor.moduleHost_.script(),
                    std::string(IRVoxelEditor::kSceneSaveDir),
                    std::string(IRVoxelEditor::kSceneBaseName),
                    IRVoxelEditor::g_editor.moduleHost_.recipes()
                );
                if (!loaded.ok_) {
                    IR_LOG_ERROR("Entity scene load failed: {}", loaded.error_);
                    return;
                }
                IRVoxelEditor::clearUndoHistory();
                IRVoxelEditor::selectEditorPart(
                    IRVoxelEditor::g_editor.entityScene_.selectedIndex()
                );
                IR_LOG_INFO(
                    "Entity scene loaded: {} parts",
                    IRVoxelEditor::g_editor.entityScene_.parts().size()
                );
                return;
            }
            auto loaded = IRVoxelEditor::loadEditorScene(
                std::string(IRVoxelEditor::kSceneSaveDir),
                std::string(IRVoxelEditor::kSceneBaseName)
            );
            if (!loaded.ok_) {
                IR_LOG_ERROR("Load failed: {}", loaded.errorMsg_);
                return;
            }
            auto &anim = IRVoxelEditor::g_editor.anim_;
            // Replace animation frames.
            anim.frames_.clear();
            for (auto &snap : loaded.frameSnapshots_)
                anim.frames_.push_back(IRVoxelEditor::VoxelFrame{std::move(snap)});
            if (anim.frames_.empty())
                anim.frames_.emplace_back();
            anim.fps_ = loaded.fps_;
            anim.loopMode_ = loaded.loopMode_;
            anim.playing_ = false;
            anim.elapsed_ = 0.0f;
            anim.activeFrame_ = IRMath::clamp(loaded.activeFrame_, 0, anim.frameCount() - 1);

            IRVoxelEditor::g_editor.symmetry_ = loaded.symmetry_;

            if (!loaded.layers_.empty())
                IRVoxelEditor::g_editor.layerManager_
                    .resetAndLoad(loaded.layers_, loaded.activeLayerId_, loaded.nextLayerId_);

            IRVoxelEditor::clearUndoHistory();

            IRVoxelEditor::loadFrameToLive(anim.activeFrame_);

            // Re-apply visibility for any hidden layers.
            for (const auto &layer : IRVoxelEditor::g_editor.layerManager_.layers()) {
                if (!layer.visible_)
                    IRVoxelEditor::applyLayerVisibility(layer.id_, false);
            }

            IR_LOG_INFO(
                "Scene loaded from {}/{} ({} frames)",
                IRVoxelEditor::kSceneSaveDir,
                IRVoxelEditor::kSceneBaseName,
                anim.frameCount()
            );
        },
        IRInput::kModifierControl,
        IRInput::kModifierShift,
        "LOAD SCENE",
        "LOAD SCENE, REPLACE ALL FRAMES"
    );

    // Standalone rig import is restricted to legacy scripted sessions.
    // Destroys existing joint entities and their gizmo children, then
    // reconstructs the skeleton from the saved .rig file.
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonO,
        []() {
            if (IRVoxelEditor::g_editor.documentsEnabled_) {
                IRVoxelEditor::g_editor.document_.failed(
                    "Use OPEN to load the document and its rig together."
                );
                return;
            }
            auto loaded = IRVoxelEditor::loadRigScene(
                std::string(IRVoxelEditor::kSceneSaveDir),
                std::string(IRVoxelEditor::kSceneBaseName)
            );
            if (!loaded.ok_) {
                IR_LOG_ERROR("Rig load failed: {}", loaded.errorMsg_);
                return;
            }

            // Collect existing joint ids.
            std::vector<IREntity::EntityId> oldJointIds;
            IREntity::forEachComponent<IRComponents::C_Joint>(
                [&](IREntity::EntityId id, IRComponents::C_Joint &) { oldJointIds.push_back(id); }
            );

            // Collect gizmo handles anchored to those joints, then destroy
            // gizmos first so no child tries to read a destroyed parent.
            {
                IRPrefab::Gizmo::destroyForAnchors(oldJointIds);
            }
            for (const auto id : oldJointIds)
                IREntity::destroyEntity(id);

            // Reset skeleton and authoring tool state.
            const IREntity::EntityId rigRoot = IRVoxelEditor::ensureRigRoot();
            {
                auto &skeleton = IREntity::getComponent<IRComponents::C_Skeleton>(rigRoot);
                skeleton.joints_.clear();
                skeleton.bindPose_.clear();
            }
            IRVoxelEditor::g_editor.jointTool_.parentIdx_.clear();
            IRVoxelEditor::g_editor.jointTool_.activeJointIdx_ = -1;
            IRVoxelEditor::g_editor.jointTool_.bindPoseRecaptured_ = false;

            // Reconstruct joint entities from the loaded rig.
            const auto &rig = loaded.rig_;
            const std::size_t count = rig.joints_.size();
            std::vector<IREntity::EntityId> newJoints;
            newJoints.reserve(count);

            for (std::size_t i = 0; i < count; ++i) {
                const auto &j = rig.joints_[i];
                const IRMath::vec3 t{j.translation_.x, j.translation_.y, j.translation_.z};
                const IREntity::EntityId joint = IREntity::createEntity(
                    IRComponents::C_LocalTransform{t, j.rotation_},
                    IRComponents::C_Joint{}
                );
                const bool atRigRoot = j.parentIndex_ == static_cast<std::uint32_t>(i) ||
                                       j.parentIndex_ >= static_cast<std::uint32_t>(count);
                IR_ASSERT(
                    atRigRoot || j.parentIndex_ < i,
                    ".rig parentIndex forward-reference — not supported by linear reconstruction"
                );
                const IREntity::EntityId parentEntity =
                    atRigRoot ? rigRoot : newJoints[j.parentIndex_];
                IREntity::setParent(joint, parentEntity);
                IRPrefab::Gizmo::createJointMarker(joint);
                IRPrefab::Gizmo::createTranslateGizmoForAnchor(joint);
                newJoints.push_back(joint);
                IRVoxelEditor::g_editor.jointTool_.parentIdx_.push_back(
                    atRigRoot ? -1 : static_cast<int>(j.parentIndex_)
                );
            }

            // Re-fetch skeleton after all createEntity calls to avoid
            // stale references, then populate joints and bind pose.
            {
                auto &skeleton = IREntity::getComponent<IRComponents::C_Skeleton>(rigRoot);
                skeleton.joints_.insert(skeleton.joints_.end(), newJoints.begin(), newJoints.end());
                skeleton.bindPose_ = IRPrefab::Rig::bindPose(rig);
            }

            IR_LOG_INFO(
                "Rig loaded: {} joints from {}/{}",
                count,
                IRVoxelEditor::kSceneSaveDir,
                IRVoxelEditor::kSceneBaseName
            );
        },
        IRInput::kModifierControl | IRInput::kModifierShift,
        IRInput::kModifierNone,
        "LOAD RIG",
        "LOAD SKELETON FROM .RIG FILE"
    );
    IRVoxelEditor::registerEditorActions();
}

void initEntities() {
    using IRVoxelEditor::g_editor;

    // Pre-size the in-flight stroke buffer so a click's append doesn't
    // pay a first-time allocation cost.
    g_editor.pendingStroke_.reserve(IRVoxelEditor::kUndoStrokeReserve);
    IRVoxelEditor::clearUndoHistory();

    // An entity-authoring session builds on a bare stage — nothing but the
    // editable set — so its captures show the entity alone and no gizmo handle
    // is drawn over a cell the recipe clicks. The edit pick passes through the
    // reference furniture below (floor slab, axis bars, centre cube, perimeter
    // gizmos, starter rig, satellite sets) either way; a session that proves
    // exactly that asks for it with referenceFurniture_.
    const bool ordinaryWorkspace =
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         !IRVoxelEditor::g_editor.sculpt_.referenceScene_) ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCULPT_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CAMERA_GESTURES ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::LOD_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SPATIAL_NAVIGATION ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_RESTART;
    IRVoxelEditor::g_editor.sculpt_.tool_ =
        ordinaryWorkspace ? IRVoxelEditor::SculptTool::BRUSH : IRVoxelEditor::SculptTool::BOX;
    IRVoxelEditor::g_editor.sculpt_.showGrid_ = ordinaryWorkspace;
    g_editor.workspace_ =
        ordinaryWorkspace ? IRVoxelEditor::Workspace::SCULPT : IRVoxelEditor::Workspace::ALL;
    const bool sessionScene =
        ordinaryWorkspace ||
        (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE &&
         !IRVoxelEditor::g_editor.session_.referenceFurniture_);
    const bool legacyView =
        IREngine::args().getFlag("--legacy-view") ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL;
    IRPrefab::Camera::setSpatialViewEnabled(!legacyView);
    IRPrefab::Camera::setZoomContinuous(true);
    if (ordinaryWorkspace)
        IRRender::setCameraZoom(4.0f);

    constexpr float kFloorZ = 2.0f;

    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(40.0f, 40.0f, 1.0f, 0.0f),
                Color{55, 60, 75, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(16.0f, 0.5f, 0.5f, 0.0f),
                Color{180, 60, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(0.5f, 16.0f, 0.5f, 0.0f),
                Color{60, 180, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(1.5f, 1.5f, 1.5f, 0.0f),
                Color{220, 220, 240, 255}
            }
        );
    }

    // Gizmo primitives around the perimeter: visual references for the
    // gizmo render pass.
    if (!sessionScene) {
        IREntity::EntityId translateGizmo = IRPrefab::Gizmo::createTranslateGizmo();
        IREntity::getComponent<C_LocalTransform>(translateGizmo).translation_ =
            vec3(-12.0f, 12.0f, -3.0f);

        IREntity::EntityId rotateGizmo = IRPrefab::Gizmo::createRotateGizmo();
        IREntity::getComponent<C_LocalTransform>(rotateGizmo).translation_ =
            vec3(12.0f, 12.0f, -3.0f);

        IREntity::EntityId scaleGizmo = IRPrefab::Gizmo::createScaleGizmo();
        IREntity::getComponent<C_LocalTransform>(scaleGizmo).translation_ =
            vec3(-12.0f, -12.0f, -3.0f);

        IREntity::EntityId jointMarker = IRPrefab::Gizmo::createJointMarker();
        IREntity::getComponent<C_LocalTransform>(jointMarker).translation_ =
            vec3(8.0f, -12.0f, -3.0f);

        IREntity::EntityId bindPointMarker = IRPrefab::Gizmo::createBindPointMarker();
        IREntity::getComponent<C_LocalTransform>(bindPointMarker).translation_ =
            vec3(12.0f, -12.0f, -3.0f);

        IREntity::EntityId ikMarker = IRPrefab::Gizmo::createIKMarker();
        IREntity::getComponent<C_LocalTransform>(ikMarker).translation_ =
            vec3(16.0f, -12.0f, -3.0f);
    }

    // Joint-authoring starter rig — a short bone chain so the
    // feature is visible on launch and in auto-screenshots (same spirit as the
    // perimeter gizmo references above). Author more with J (toggle mode) + B
    // (add joint); R starts a new chain off the rig root.
    if (!sessionScene)
        IRVoxelEditor::seedDemoSkeleton();

    // Editable voxel set — the place/erase target. Allocated empty
    // (default color, alpha=255 so cells are active at start) then
    // every voxel is deactivated so the user starts from an empty
    // scene. A single floor row stays activated as a "ground" for the
    // first click to land on. The size is a named constant on the
    // editor side, not hardcoded inline.
    g_editor.editableVoxelSet_ = IREntity::createEntity(
        C_LocalTransform{IRVoxelEditor::g_editor.editableSceneOrigin_},
        C_VoxelSetNew{IRVoxelEditor::g_editor.editableSceneSize_, Color{200, 200, 210, 255}}
    );
    IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = g_editor.editableVoxelSet_;
    {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        const int sx = set.size_.x;
        const int sy = set.size_.y;
        const int sz = set.size_.z;
        IRVoxelEditor::g_editor.loftTool_.maskXZ_.assign(static_cast<std::size_t>(sx * sz), false);
        IRVoxelEditor::g_editor.loftTool_.maskYZ_.assign(static_cast<std::size_t>(sy * sz), false);
        set.deactivateAll();
        // Ground plane at z == size_.z - 1: flat gray, gives the user
        // something to click before placing any voxels themselves.
        if (!ordinaryWorkspace)
            set.fillPlane(2, set.size_.z - 1, Color{120, 120, 130, 255});
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS)
            IRVoxelEditor::Session::seedMaterialTools(set);
    }

    // Smaller satellite voxel sets — reference furniture a click passes
    // through, with fixed colors so they read as distinct from the editable
    // set.
    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(-16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{120, 180, 240, 255}},
            C_EditorReference{}
        );
        IREntity::createEntity(
            C_LocalTransform{vec3(16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{240, 180, 120, 255}},
            C_EditorReference{}
        );
    }

    // Render the GUI at native framebuffer resolution so panels/text are
    // small and crisp instead of the coarse iso-canvas default. The editor
    // lays its widgets out relative to the resulting GUI canvas size below.
    IRRender::setGuiCanvasFullResolution();
    auto &theme = IRPrefab::Widget::defaultTheme();
    theme.borderThickness_ = 1;
    theme.backgroundIdle_ = Color{36, 52, 69, 255};
    theme.backgroundHover_ = Color{41, 85, 98, 255};
    theme.backgroundPressed_ = Color{25, 101, 104, 255};
    theme.panelBackground_ = Color{18, 25, 35, 248};
    theme.panelTitleBackground_ = Color{32, 47, 62, 255};
    theme.borderIdle_ = Color{69, 87, 105, 255};
    theme.borderHover_ = Color{108, 218, 207, 255};
    theme.borderFocused_ = theme.borderHover_;
    theme.focusRing_ = theme.borderFocused_;
    theme.textIdle_ = Color{231, 239, 247, 255};
    theme.textDisabled_ = Color{148, 166, 185, 255};
    theme.listRowSelected_ = Color{28, 94, 101, 255};
    theme.listRowHover_ = theme.backgroundHover_;
    const IRComponents::WidgetFont toolbarFont{theme.font_, 16};
    g_editor.toolbarFont_ = toolbarFont;
    const IRRender::FontId panelTitleFont =
        IRPrefab::Text::loadFont("data/fonts/irreden_mono/irreden_mono_10x16b.bdf");
    IR_ASSERT(
        panelTitleFont != IRRender::kInvalidFontId,
        "Voxel editor panel titles require Irreden Mono Bold"
    );
    g_editor.panelTitleFont_ = {panelTitleFont, IRVoxelEditor::kPanelTitleSizePx};

    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));

    g_editor.paletteUi_.create(
        IRVoxelEditor::kPalettePanelPos,
        IRVoxelEditor::kPalettePanelSize,
        g_editor.panelTitleFont_
    );
    g_editor.palettePanel_ = g_editor.paletteUi_.panel();
    g_editor.paletteSwatches_.assign(
        g_editor.paletteUi_.swatches().begin(),
        g_editor.paletteUi_.swatches().end()
    );

    g_editor.docks_.add(
        "palette",
        g_editor.palettePanel_,
        IRVoxelEditor::DockSide::LEFT,
        g_editor.paletteUi_.widgets()
    );
    auto dockBefore = g_editor.docks_.before();

    // panel. Frame scrubber: drag to navigate frames smoothly. FPS slider:
    // drag to adjust playback speed (1–30 FPS). Both update in real time;
    // keyboard nav (Left/Right) and playback keep the scrubber thumb in sync.
    g_editor.animationPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kAnimPanelPos,
        IRVoxelEditor::kAnimPanelSize,
        "ANIM",
        g_editor.panelTitleFont_
    );
    IRVoxelEditor::g_editor.scrubberSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kScrubberSliderGeometry.pos_,
        IRVoxelEditor::kScrubberSliderGeometry.size_,
        "FRAME",
        IRVoxelEditor::kScrubberSliderMinValue,
        static_cast<float>(IRVoxelEditor::g_editor.anim_.frameCount() - 1),
        0.0f
    );
    IRVoxelEditor::g_editor.fpsSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kFpsSliderGeometry.pos_,
        IRVoxelEditor::kFpsSliderGeometry.size_,
        "FPS",
        IRVoxelEditor::kFpsSliderMinValue,
        IRVoxelEditor::kFpsSliderMaxValue,
        IRVoxelEditor::g_editor.anim_.fps_
    );

    g_editor.addFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kAddFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "ADD"
    );
    g_editor.duplicateFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kDuplicateFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "DUP"
    );
    IRVoxelEditor::syncAnimationControls();

    g_editor.docks_
        .collect("animation", g_editor.animationPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = g_editor.docks_.before();
    // Layer panel — second column alongside the PALETTE panel.
    // The list shows all layers with a "[H]" suffix on hidden ones. The
    // visibility checkbox and add/delete buttons are below the list. Keyboard
    // shortcuts K/[/]/H still work; the panel just makes the state visible.
    constexpr ivec2 kLayerPanelPos{4, 558};
    constexpr ivec2 kLayerPanelSize{120, 96};
    IRVoxelEditor::g_editor.layerPanel_ = IRVoxelEditor::makeEditorPanel(
        kLayerPanelPos,
        kLayerPanelSize,
        "LAYERS",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.layerPanel_,
        IRComponents::C_HitBox2DGui{kLayerPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.layerPanel_).zOrder_ =
        -1;

    IRVoxelEditor::g_editor.layerList_ = IRPrefab::Widget::makeList(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 18),
        ivec2(112, 52),
        {"default"},
        0,
        13
    );
    // The checkbox is wide enough for its box, the gap and "visible"; the two
    // narrow buttons take the rest of the row.
    IRVoxelEditor::g_editor.layerVisCheckbox_ = IRPrefab::Widget::makeCheckbox(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 74),
        ivec2(80, 14),
        "visible",
        true
    );
    IRVoxelEditor::g_editor.layerAddBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 86, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "+"
    );
    IRVoxelEditor::g_editor.layerDelBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 102, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "-"
    );

    g_editor.docks_.collect(
        "layers",
        IRVoxelEditor::g_editor.layerPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.partsPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartsPanelPos,
        IRVoxelEditor::kPartsPanelSize,
        "PARTS",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.partsPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartsPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.partsPanel_).zOrder_ =
        -1;
    IRVoxelEditor::g_editor.partsList_ = IRPrefab::Widget::makeList(
        IRVoxelEditor::kPartsListPos,
        IRVoxelEditor::kPartsListSize,
        {},
        -1,
        IRVoxelEditor::kPartsListItemHeight
    );
    IRVoxelEditor::g_editor.partModeDropdown_ = IRPrefab::Widget::makeDropdown(
        IRVoxelEditor::kPartModeDropdownPos,
        IRVoxelEditor::kPartModeDropdownSize,
        IRVoxelEditor::partModeItems(),
        0,
        IRVoxelEditor::kPartModeDropdownItemHeight,
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::g_editor.partRemoveButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartRemoveButtonPos,
        IRVoxelEditor::kPartRemoveButtonSize,
        "REMOVE"
    );
    IRPrefab::Widget::setDisabled(IRVoxelEditor::g_editor.partRemoveButton_, true);

    g_editor.docks_.collect(
        "parts",
        IRVoxelEditor::g_editor.partsPanel_,
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.lodPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kLodPanelPos,
        IRVoxelEditor::kLodPanelSize,
        "LOD",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.lodPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kLodPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.lodPanel_).zOrder_ = -1;
    const auto makeLodSlider = [](const IRVoxelEditor::SliderGeometry &geom,
                                  std::string label,
                                  IRRender::LodLevel initial) {
        return IRPrefab::Widget::makeSlider(
            geom.pos_,
            geom.size_,
            std::move(label),
            IRVoxelEditor::kLodTierSliderMin,
            IRVoxelEditor::kLodTierSliderMax,
            static_cast<float>(initial)
        );
    };
    IRVoxelEditor::g_editor.lodFineSlider_ =
        makeLodSlider(IRVoxelEditor::kLodFineSliderGeometry, "FINE", IRRender::LodLevel::LOD_0);
    IRVoxelEditor::g_editor.lodCoarseSlider_ =
        makeLodSlider(IRVoxelEditor::kLodCoarseSliderGeometry, "COARSE", IRRender::LodLevel::LOD_4);
    IRVoxelEditor::g_editor.lodTierSlider_ =
        makeLodSlider(IRVoxelEditor::kLodTierSliderGeometry, "TIER", IRRender::LodLevel::LOD_4);
    IRVoxelEditor::g_editor.lodFollowCheckbox_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kLodFollowCheckboxPos,
        IRVoxelEditor::kLodFollowCheckboxSize,
        "FOLLOW ZOOM",
        true
    );
    IRVoxelEditor::syncLodBandSliders();
    g_editor.lodCompareButton_ = IRPrefab::Widget::makeButton(
        {872, 322},
        {170, 20},
        "COMPARE LODS",
        IRRender::TextSize::SMALL
    );
    g_editor.workspaceMembers_.emplace(
        g_editor.lodCompareButton_,
        IRVoxelEditor::WorkspaceMember{
            IRVoxelEditor::workspaceMask(IRVoxelEditor::Workspace::ASSEMBLE)
        }
    );
    if (!g_editor.docks_.path().empty()) {
        const ivec2 panelSize = IRVoxelEditor::kLodPanelSize + ivec2(0, 28);
        IREntity::getComponent<C_Widget>(IRVoxelEditor::g_editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_HitBox2DGui>(IRVoxelEditor::g_editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_GuiPosition>(g_editor.lodCompareButton_).pos_ =
            IRVoxelEditor::kLodPanelPos + ivec2(4, 100);
        IREntity::getComponent<C_Widget>(g_editor.lodCompareButton_).size_ = {112, 20};
        IREntity::getComponent<C_HitBox2DGui>(g_editor.lodCompareButton_).size_ = {112, 20};
    }
    g_editor.docks_.collect(
        "lod",
        IRVoxelEditor::g_editor.lodPanel_,
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    g_editor.lodPreviewPanel_.create({220, 180}, {128, 96}, g_editor.panelTitleFont_);

    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.arrayPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kArrayPanelPos,
        IRVoxelEditor::kArrayPanelSize,
        "ARRAY",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.arrayPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kArrayPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.arrayPanel_).zOrder_ =
        -1;
    IRVoxelEditor::g_editor.arrayTypeList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 18),
        ivec2(122, 28),
        {"RADIAL", "LINEAR"},
        0,
        13
    );
    IRVoxelEditor::g_editor.arrayCountSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayCountSliderGeometry.pos_,
        IRVoxelEditor::kArrayCountSliderGeometry.size_,
        "COUNT",
        2.0f,
        static_cast<float>(IRVoxelEditor::kArrayMaxCount),
        6.0f
    );
    IRVoxelEditor::g_editor.arrayDistanceSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayRadiusSliderGeometry.pos_,
        IRVoxelEditor::kArrayRadiusSliderGeometry.size_,
        "RADIUS/X",
        IRVoxelEditor::kArrayRadiusSliderMin,
        IRVoxelEditor::kArrayRadiusSliderMax,
        static_cast<float>(IRVoxelEditor::kArrayDefaultRadius)
    );
    IRVoxelEditor::g_editor.arrayStepYSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 86),
        ivec2(121, 14),
        "STEP Y",
        -12.0f,
        12.0f,
        0.0f
    );
    IRVoxelEditor::g_editor.arrayStepZSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 104),
        ivec2(121, 14),
        "STEP Z",
        -12.0f,
        12.0f,
        0.0f
    );
    IRVoxelEditor::g_editor.arrayYawSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayYawSliderGeometry.pos_,
        IRVoxelEditor::kArrayYawSliderGeometry.size_,
        "TURN DEG",
        IRVoxelEditor::kArrayYawSliderMin,
        IRVoxelEditor::kArrayYawSliderMax,
        0.0f
    );
    g_editor.arrayPreviewToggle_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 142),
        ivec2(122, 16),
        "PREVIEW",
        false,
        IRRender::TextSize::SMALL
    );
    g_editor.arrayPreviewStatus_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 188),
        "SELECT A PART",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 206),
        "SOURCE IS KEPT",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 222),
        "ONE APPLY = ONE UNDO",
        {},
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::g_editor.arrayApplyButton_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 164),
        ivec2(122, 14),
        "APPLY COPIES",
        IRRender::TextSize::SMALL
    );

    g_editor.docks_.collect(
        "array",
        IRVoxelEditor::g_editor.arrayPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.partSizePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartSizePanelPos,
        IRVoxelEditor::kPartSizePanelSize,
        "NEW GRID SIZE",
        g_editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.partSizePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartSizePanelSize}
    );
    constexpr const char *axisLabels[] = {"Length (X)", "Width (Y)", "Height (Z)"};
    for (int axis = 0; axis < IRVoxelEditor::kPartSizeAxisCount; ++axis) {
        const auto row = IRVoxelEditor::partSizeRowPos(axis);
        IRPrefab::Widget::makeLabel(
            {IRVoxelEditor::kPartSizePanelPos.x + 8, row.y + 1},
            axisLabels[axis],
            Color{173, 203, 230, 255},
            IRRender::TextSize::SMALL,
            toolbarFont
        );
        IRVoxelEditor::g_editor.partDimensions_[axis].create(
            row,
            IRVoxelEditor::g_editor.editableSceneSize_[axis],
            1,
            IRVoxelEditor::partSizeMax(IRVoxelEditor::g_editor.editableSceneSize_[axis])
        );
    }
    IRVoxelEditor::g_editor.createSizedPart_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartSizeCreatePos,
        IRVoxelEditor::kPartSizeCreateSize,
        "Create part",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    IRVoxelEditor::g_editor.partSizeReadout_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kPartSizeReadoutPos,
        "",
        {},
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::syncPartSizeReadout();

    g_editor.docks_.collect(
        "grid",
        IRVoxelEditor::g_editor.partSizePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Shape list selects the SDF primitive; P1/P2 sliders set the primary and
    // secondary params; BAKE writes DENSE voxels into the active entity.
    // List itemHeight is one glyph row + 2-trixel gap so the 6 shape rows
    // don't touch (itemHeight == glyph height made adjacent rows overlap). The
    // sub-controls sit below the now-taller 6-row list (18 + 6*13 = 96).
    using IRVoxelEditor::kBakePanelPos;
    using IRVoxelEditor::kBakePanelSize;
    IRVoxelEditor::g_editor.bakePanel_ = IRVoxelEditor::makeEditorPanel(
        kBakePanelPos,
        kBakePanelSize,
        "BAKE",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.bakePanel_,
        IRComponents::C_HitBox2DGui{kBakePanelSize}
    );
    IRVoxelEditor::g_editor.bakeShapeList_ = IRPrefab::Widget::makeList(
        ivec2(kBakePanelPos.x + 4, kBakePanelPos.y + 18),
        ivec2(112, 78),
        {"BOX", "SPHERE", "CYLINDER", "TORUS", "CONE", "ELLIPSOID"},
        IRVoxelEditor::kBakeDefaultShapeRow,
        13
    );
    IRVoxelEditor::g_editor.bakeParam1Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam1SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam1SliderGeometry.size_,
        "P1",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam1Default
    );
    IRVoxelEditor::g_editor.bakeParam2Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam2SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam2SliderGeometry.size_,
        "P2",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam2Default
    );
    IRVoxelEditor::g_editor.bakeButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kBakeButtonPos,
        IRVoxelEditor::kBakeButtonSize,
        "BAKE"
    );

    // Bone selector panel. kBoneSwatchCount swatches in a 2×4
    // grid; index 0 = identity (gray), indices 1..7 cycle through distinct hues.
    g_editor.docks_.collect(
        "bake",
        IRVoxelEditor::g_editor.bakePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Clicking a swatch sets g_editor.bonePaint_.activeBoneIdx_; N enables bone-paint mode.
    // BONE occupies the x=378 column above SKELETON.
    constexpr int kBoneSwatchSize = 20;
    constexpr int kBoneSwatchGap = 4;
    constexpr int kBoneSwatchOriginX = IRVoxelEditor::kBonePanelPos.x + 8;
    constexpr int kBoneSwatchOriginY = IRVoxelEditor::kBonePanelPos.y + 36;
    constexpr int kBoneGridCols = 4;

    IRVoxelEditor::g_editor.bonePaint_.bonePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kBonePanelPos,
        IRVoxelEditor::kBonePanelSize,
        "BONE",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kBonePanelSize}
    );
    IRPrefab::Widget::makeLabel(
        ivec2(IRVoxelEditor::kBonePanelPos.x + 8, IRVoxelEditor::kBonePanelPos.y + 22),
        "N:ON/OFF"
    );

    IRVoxelEditor::g_editor.bonePaint_.boneSwatches_.reserve(IRVoxelEditor::kBoneSwatchCount);
    for (int i = 0; i < IRVoxelEditor::kBoneSwatchCount; ++i) {
        const int row = i / kBoneGridCols;
        const int col = i % kBoneGridCols;
        const ivec2 pos(
            kBoneSwatchOriginX + col * (kBoneSwatchSize + kBoneSwatchGap),
            kBoneSwatchOriginY + row * (kBoneSwatchSize + kBoneSwatchGap)
        );
        IRVoxelEditor::g_editor.bonePaint_.boneSwatches_.push_back(
            IRPrefab::Widget::makeColorSwatch(
                pos,
                ivec2(kBoneSwatchSize, kBoneSwatchSize),
                IRVoxelEditor::kBoneColors[i],
                i == 0
            )
        );
    }

    // Shows the live joint list from C_Skeleton.joints_; clicking a row
    // selects that joint as the active bone (for B-chaining). The rename
    // row writes C_JointName; the reparent row rewrites the CHILD_OF
    // relation and updates parentIdx_ + bindPose_.
    g_editor.docks_.collect(
        "bones",
        IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.skeletonPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kSkeletonPanelPos,
        IRVoxelEditor::kSkeletonPanelSize,
        "SKELETON",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.skeletonPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kSkeletonPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.skeletonPanel_).zOrder_ =
        -1;

    IRVoxelEditor::g_editor.skeletonList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 18),
        ivec2(112, 52),
        {},
        -1,
        13
    );
    IRVoxelEditor::g_editor.jointRenameInput_ = IRPrefab::Widget::makeTextInput(
        IRVoxelEditor::Session::kJointRenameInputPos,
        IRVoxelEditor::Session::kJointRenameInputSize,
        "",
        24
    );
    IRVoxelEditor::g_editor.jointRenameBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 74),
        ivec2(26, 14),
        "REN"
    );
    IRVoxelEditor::g_editor.jointReparentInput_ = IRPrefab::Widget::makeTextInput(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(82, 14),
        "-1",
        4
    );
    IRVoxelEditor::g_editor.jointReparentBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(26, 14),
        "PAR"
    );

    g_editor.docks_.collect(
        "skeleton",
        IRVoxelEditor::g_editor.skeletonPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Hover-help panel shows the help text of
    // whatever panel/control is hovered (drawn by the EditorHelpRender system).
    g_editor.helpPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kHelpPanelPos,
        {IRVoxelEditor::kHelpPanelWidth, 0},
        "Quick help",
        g_editor.panelTitleFont_
    );
    IRVoxelEditor::g_editor.helpEntries_ = {
        {g_editor.palettePanel_,
         "Palette starts with 16 named colors. Edit/Add use hex RGB; Load/Save use .gpl. Existing "
         "voxels keep their colors."},
        {g_editor.animationPanel_, "ANIM: single voxel assets only; entity parts are static."},
        {g_editor.addFrameButton_, "ADD: blank frame (Shift+A). Single voxel assets only."},
        {g_editor.duplicateFrameButton_, "DUP: copy frame (Shift+D). Single voxel assets only."},
        {IRVoxelEditor::g_editor.scrubberSlider_, "FRAME: scrub single-asset frames (Left/Right)."},
        {IRVoxelEditor::g_editor.fpsSlider_, "FPS: animation playback speed (1-30)."},
        {IRVoxelEditor::g_editor.layerPanel_, "LAYERS: edit-layer stack. Keys K [ ] H also work."},
        {IRVoxelEditor::g_editor.layerList_, "LAYERS: click a layer row to make it active."},
        {IRVoxelEditor::g_editor.layerVisCheckbox_,
         "VISIBLE: toggle the active layer's visibility (H)."},
        {IRVoxelEditor::g_editor.layerAddBtn_, "ADD: create a new edit layer."},
        {IRVoxelEditor::g_editor.layerDelBtn_, "DEL: remove the active edit layer."},
        {IRVoxelEditor::g_editor.partsPanel_,
         "PARTS: Ctrl+P adds voxels; Ctrl+Shift+P adds an SDF; Tab selects."},
        {IRVoxelEditor::g_editor.partsList_,
         "PARTS: select the voxel set or shape edited in place."},
        {IRVoxelEditor::g_editor.lodPanel_,
         "LOD: the selected part's tier band and the tier preview."},
        {IRVoxelEditor::g_editor.lodFineSlider_,
         "FINE: finest tier (0..4) the selected part exists at."},
        {IRVoxelEditor::g_editor.lodCoarseSlider_,
         "COARSE: coarsest tier the selected part exists at."},
        {IRVoxelEditor::g_editor.lodTierSlider_,
         "TIER: preview the parts at a tier (, and . step it)."},
        {IRVoxelEditor::g_editor.lodFollowCheckbox_,
         "FOLLOW ZOOM: preview the camera zoom's own tier."},
        {IRVoxelEditor::g_editor.arrayPanel_,
         "Copy the selected part (not its children). Preview shows the new copies; Apply keeps the "
         "source. Undo removes the copies."},
        {IRVoxelEditor::g_editor.arrayApplyButton_,
         "APPLY: create the configured part array as one undo."},
        {IRVoxelEditor::g_editor.partModeDropdown_,
         "MODE: preview GRID, DETACHED, or DETACHED REVOXELIZE (M cycles)."},
        {IRVoxelEditor::g_editor.partSizePanel_,
         "Set whole-cell dimensions for File > New or Create Part."},
        {IRVoxelEditor::g_editor.createSizedPart_,
         "Create an empty voxel part at these grid dimensions."},
        {IRVoxelEditor::g_editor.bakePanel_,
         "BAKE: pick a shape, set P1/P2, then BAKE the active entity."},
        {IRVoxelEditor::g_editor.bakeShapeList_, "SHAPE: choose the SDF primitive to voxelize."},
        {IRVoxelEditor::g_editor.bakeParam1Slider_, "P1: primary shape parameter (size / radius)."},
        {IRVoxelEditor::g_editor.bakeParam2Slider_, "P2: secondary shape parameter."},
        {IRVoxelEditor::g_editor.bakeButton_,
         "BAKE: voxelize the selected shape into the active entity."},
        {IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
         "BONE: click a swatch to pick a bone; N toggles paint."},
        {IRVoxelEditor::g_editor.skeletonPanel_,
         "SKELETON: click a joint to select it; REN/PAR edit it."},
        {IRVoxelEditor::g_editor.skeletonList_,
         "JOINTS: click a row to select that joint as active bone."},
        {IRVoxelEditor::g_editor.jointRenameBtn_,
         "REN: rename the selected joint to the text at left."},
        {IRVoxelEditor::g_editor.jointReparentBtn_,
         "PAR: reparent selected joint to the index at left."},
    };

    // Fill-mode status label. Updated each frame
    // by placeEraseSystem to show the active mode (BOX / LINE / FACE) and which
    // symmetry axes are active so the user can see modifier state at a glance.
    IRVoxelEditor::g_editor.fillModeLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(650, 34),
        "Box",
        theme.borderFocused_,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &tool = IRVoxelEditor::kSculptButtons[i];
        const auto button = IRPrefab::Widget::makeButton(
            IRVoxelEditor::sculptButtonPos(static_cast<int>(i)),
            IRVoxelEditor::sculptButtonSize(static_cast<int>(i)),
            tool.label_,
            IRRender::TextSize::SMALL,
            i == 3 ? IRComponents::WidgetFont{} : toolbarFont
        );
        IRVoxelEditor::g_editor.sculpt_.buttons_.push_back(button);
        IRVoxelEditor::g_editor.helpEntries_.push_back({button, tool.help_});
    }

    g_editor.helpGuard_.create();
    g_editor.shapesPanel_.create(
        IRVoxelEditor::g_editor.sculpt_.buttons_[3],
        g_editor.panelTitleFont_
    );
    g_editor.docks_.add(
        "shapes",
        g_editor.shapesPanel_.widgets().front(),
        IRVoxelEditor::DockSide::RIGHT,
        g_editor.shapesPanel_.widgets()
    );
    for (int i = 0; i < static_cast<int>(IRVoxelEditor::kWorkspaceLabels.size()); ++i) {
        g_editor.workspaceButtons_.push_back(
            IRPrefab::Widget::makeButton(
                ivec2(0),
                ivec2(0),
                IRVoxelEditor::kWorkspaceLabels[i],
                IRRender::TextSize::SMALL,
                toolbarFont
            )
        );
    }
    g_editor.localEditButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kLocalEditButtonPos,
        IRVoxelEditor::kLocalEditButtonSize,
        "Local edit",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.motionButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kMotionPreviewButtonPos,
        IRVoxelEditor::kMotionPreviewButtonSize,
        "Preview",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.motionPanel_.create(g_editor.panelTitleFont_);
    g_editor.focusButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kFocusButtonPos,
        IRVoxelEditor::kFocusButtonSize,
        "Focus",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.resetViewButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetViewLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.resetLayoutButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetLayoutLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    IRVoxelEditor::fitToolbar(IRPrefab::WidgetText::latticeThemeText());
    IRVoxelEditor::g_editor.helpEntries_.push_back(
        {g_editor.resetLayoutButton_, "Restore the default panel slots and save the layout."}
    );
    IRVoxelEditor::bindEditorActionWidgets();
    g_editor.documentStatusLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(4, 88),
        "",
        theme.borderFocused_,
        IRRender::TextSize::SMALL
    );
    if (g_editor.documentsEnabled_) {
        const bool fixture =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW;
        const IRVoxelEditor::DocumentLocation location =
            fixture ? IRVoxelEditor::DocumentLocation{"data/gui_document_workflow", "draft"}
                    : IRVoxelEditor::legacyDocumentLocation();
        g_editor.documentPanel_.create(location, g_editor.panelTitleFont_);
        if (fixture) {
            IRVoxelEditor::AnimationState animation;
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
            const std::vector<std::vector<C_Voxel>> empty{
                std::vector<C_Voxel>(set.recordCount(), C_Voxel{Color{0, 0, 0, 0}})
            };
            const auto saved = IRVoxelEditor::saveEditorScene(
                location.directory_,
                location.baseName_,
                empty,
                set.size_,
                IRVoxelEditor::EditorLayerManager{},
                animation,
                IRVoxelEditor::SymmetryState{}
            );
            IR_ASSERT(saved.ok_, "Could not prepare named-document GUI fixture");
        }
    }
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &button = IRVoxelEditor::kSculptButtons[i];
        if (button.shortcutNumber_ || i == 6 || i == 7)
            g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.sculpt_.buttons_[i], button.label_);
    }
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.sculpt_.buttons_[5], "ADD PART");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.createSizedPart_, "ADD PART");
    g_editor.shortcutHints_.add(g_editor.resetViewButton_, "RESET CAMERA");
    g_editor.shortcutHints_.add(g_editor.addFrameButton_, "ADD FRAME");
    g_editor.shortcutHints_.add(g_editor.duplicateFrameButton_, "DUPLICATE FRAME");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.layerAddBtn_, "ADD LAYER");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.layerVisCheckbox_, "TOGGLE LAYER VIS");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.partRemoveButton_, "REMOVE PART");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.partModeDropdown_, "CYCLE PART MODE");
    if (g_editor.documentsEnabled_) {
        const auto &fileButtons = g_editor.documentPanel_.commandButtons();
        constexpr std::array<const char *, 4> actions =
            IRPlatform::kIsMacOS ? std::array{"SAVE", "SAVE AS", "OPEN", "NEW"}
                                 : std::array{
                                       "SAVE SCENE",
                                       "SAVE AS / LEGACY RIG SAVE",
                                       "LOAD SCENE",
                                       "CLEAR ENTITY SCENE"
                                   };
        for (std::size_t i = 0; i < fileButtons.size(); ++i)
            g_editor.shortcutHints_.add(fileButtons[i], actions[i]);
    }
    dockBefore = g_editor.docks_.before();
    g_editor.hierarchy_.create(g_editor.panelTitleFont_);
    g_editor.docks_.collect(
        "hierarchy",
        g_editor.hierarchy_.panel(),
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    IRVoxelEditor::g_editor.helpEntries_.push_back(
        {g_editor.hierarchy_.panel(),
         "PARENT: attach parts while preserving world pose; ROOT detaches."}
    );

    const bool modePreviewSession =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW_SHOTS;
    if (modePreviewSession) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        constexpr ivec3 kPreviewSize{6, 6, 6};
        const IREntity::EntityId part = IRVoxelEditor::g_editor.entityScene_.addVoxelPart(
            kPreviewSize,
            vec3(0.0f),
            EntityAnchor::CENTER,
            Color{150, 205, 235, 255}
        );
        auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
        set.carve([](vec3 local) {
            return local.x >= 1.5f && local.y <= -0.5f && local.z <= 0.5f;
        });
        IREntity::getComponent<C_LocalTransform>(part).rotation_ =
            IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 6.0f);
        IRVoxelEditor::selectEditorPart(0, false);
        g_editor.editableVoxelSet_ = part;
        IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = part;
        IRVoxelEditor::g_editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }
    // No GUI gesture makes a corner-anchored part, so this session's is built
    // here.
    if (IRVoxelEditor::g_editor.sessionId_ ==
        IRVoxelEditor::Session::Id::CORNER_PART_REVOX_REFUSED) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        constexpr ivec3 kCornerPartSize{6, 6, 6};
        IRVoxelEditor::g_editor.entityScene_.addVoxelPart(
            kCornerPartSize,
            IRVoxelEditor::deriveSceneOrigin(kCornerPartSize),
            EntityAnchor::CORNER
        );
        IRVoxelEditor::selectEditorPart(0, false);
        IRVoxelEditor::g_editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }

    // Composite-only recipes declare an empty document fixture. Conversion
    // recipes keep the single-set fixture and exercise the production adoption path.
    if (IRVoxelEditor::g_editor.session_.startWithEmptyComposite_) {
        if (g_editor.editableVoxelSet_ != IREntity::kNullEntity)
            IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        g_editor.editableVoxelSet_ = IREntity::kNullEntity;
        IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = IREntity::kNullEntity;
    }

    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::LOCAL_CANVAS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        auto &scene = IRVoxelEditor::g_editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::getComponent<C_VoxelSetNew>(child).deactivateAll();
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        IRVoxelEditor::selectEditorPart(1, false);
        IRVoxelEditor::setSelectedPartRotationMode(RotationMode::DETACHED_REVOXELIZE);
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
            auto &set = IREntity::getComponent<C_VoxelSetNew>(child);
            const auto center =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(ivec3(2), set.size_));
            set.mutableAuthoredRecords()[center].color_ = Color{48, 184, 212, 255};
            set.resyncAfterAuthoredEdits();
        }
    }

    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        auto &scene = IRVoxelEditor::g_editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        for (auto &part : scene.parts()) {
            auto spin = IRVoxelEditor::makeComponentRecord(
                IRVoxelEditor::g_editor.moduleHost_.script(),
                "C_AutoSpin"
            );
            spin.overrides_ = "{ axis = { 0, 0, 1 }, radiansPerFrame = 0.02 }";
            const auto error = IRVoxelEditor::applyComponentRecord(
                IRVoxelEditor::g_editor.moduleHost_.script(),
                part.entity_,
                spin
            );
            IR_ASSERT(!error, "Could not prepare motion-preview component fixture");
            part.components_.push_back(std::move(spin));
        }
        IRVoxelEditor::selectEditorPart(1, false);
        IRVoxelEditor::setSelectedPartRotationMode(RotationMode::DETACHED_REVOXELIZE);
        g_editor.documentPanel_.setTarget({"data/editor_motion_workflow", "motion"});
        IRVoxelEditor::markDocumentEdited();
    }

    // HOVERS reads the topmost hovered widget from this singleton, one per world.
    IRPrefab::Widget::makeGuiHoverState();
    // A session replays its own per-segment assertion tables instead.
    if (!sessionScene)
        IRVoxelEditor::buildStandingAssertions(IRVoxelEditor::g_editor);
}
