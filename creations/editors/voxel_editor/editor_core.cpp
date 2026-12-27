#include "panels/panel_dependencies.hpp"
#include "document/document.hpp"
#include "tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

void markDocumentEdited(EditorState &editor) {
    editor.arrayPreviewRefresh_ = true;
    if (editor.documentsEnabled_)
        editor.document_.markEdited();
}

bool documentInteractionBlocked(const EditorState &editor) {
    return editor.documentsEnabled_ &&
           (editor.document_.pendingAction() != DocumentAction::NONE || editor.overwriteTarget_);
}

bool authoringInteractionBlocked(const EditorState &editor) {
    return IRPrefab::ActionsWindow::isOpen() || editor.helpGuard_.blocked() ||
           documentInteractionBlocked(editor) || editor.motionPreview_.active() ||
           editor.lodPreview_.active();
}

bool canStartEditorCameraGesture(const EditorState &editor) {
    return !authoringInteractionBlocked(editor) &&
           !editor.docks_.contains(IRPrefab::Layout::mousePositionInGuiTrixels()) &&
           IRPrefab::Widget::hoveredWidget() == IREntity::kNullEntity;
}

bool pushDocumentUndo(EditorState &editor, IRPrefab::Undo::Record record) {
    const bool pushed = IRPrefab::Undo::push(std::move(record));
    if (pushed)
        markDocumentEdited(editor);
    return pushed;
}

void replayDocumentUndo(EditorState &editor, bool redo) {
    if (redo ? IRPrefab::Undo::redo() : IRPrefab::Undo::undo())
        markDocumentEdited(editor);
}

void disableJointAuthoringForLocalEdit(EditorState &editor);
void refreshLocalPartEdit(EditorState &editor);

// Transform mode. Gizmo handles take clicks only while it is ON. Outside it
// GIZMO_HOVER and GIZMO_DRAG are gated off, the handles draw dimmed, and a click
// on a handle's pixels edits the scene beneath it. The gate covers every handle:
// a part's move and rotate gizmo and the starter rig's joint gizmos, so J-mode
// joint placement and FK posing need it too. Toggled with G; starts OFF.
void setTransformMode(EditorState &editor, bool on) {
    if (on)
        closeLocalPartEdit(editor);
    using IRSystem::System;
    editor.transformMode_ = on;
    IRSystem::getSystemParams<System<IRSystem::GIZMO_HOVER>>(editor.gizmoHoverSystem_)->enabled_ =
        on;
    IRSystem::getSystemParams<System<IRSystem::GIZMO_DRAG>>(editor.gizmoDragSystem_)->enabled_ = on;
    refreshRecipeHandles(editor);
}

// LOD panel widgets (lod_panel.hpp). The band sliders edit the selected part;
// the tier slider and FOLLOW ZOOM drive EntityScene::setTierOverride and never
// the camera zoom.

IRRender::LodLevel lodLevelFromSlider(IREntity::EntityId slider) {
    const float value =
        IRMath::clamp(IRPrefab::Widget::sliderValue(slider), kLodTierSliderMin, kLodTierSliderMax);
    return static_cast<IRRender::LodLevel>(IRMath::roundHalfUp(value));
}

void syncLodBandSliders(const EditorState &editor) {
    if (editor.lodFineSlider_ == IREntity::kNullEntity) {
        return;
    }
    const int selected = editor.entityScene_.selectedIndex();
    const bool hasPart = selected >= 0;
    IRPrefab::Widget::setDisabled(editor.lodFineSlider_, !hasPart);
    IRPrefab::Widget::setDisabled(editor.lodCoarseSlider_, !hasPart);
    if (!hasPart) {
        return;
    }
    const EditorPart &part = editor.entityScene_.parts()[static_cast<std::size_t>(selected)];
    IRPrefab::Widget::setSliderValue(editor.lodFineSlider_, static_cast<float>(part.lodMax_));
    IRPrefab::Widget::setSliderValue(editor.lodCoarseSlider_, static_cast<float>(part.lodMin_));
}

// nullopt follows the camera-zoom tier. The panel mirrors the state so a
// hotkey and the widgets never disagree.
void setLodTierPin(EditorState &editor, std::optional<IRRender::LodLevel> tier) {
    editor.entityScene_.setTierOverride(tier);
    if (editor.lodFollowCheckbox_ == IREntity::kNullEntity) {
        return;
    }
    IRPrefab::Widget::setCheckboxState(editor.lodFollowCheckbox_, !tier.has_value());
    if (tier) {
        IRPrefab::Widget::setSliderValue(editor.lodTierSlider_, static_cast<float>(*tier));
    }
}

// Steps the pinned tier by @p delta (negative = finer). From follow-zoom the
// step starts at the live zoom tier.
void stepLodTierPin(EditorState &editor, int delta) {
    const IRRender::LodLevel from =
        editor.entityScene_.tierOverride().value_or(IRRender::getActiveLodLevel());
    const int stepped = IRMath::clamp(
        static_cast<int>(from) + delta,
        static_cast<int>(kLodTierSliderMin),
        static_cast<int>(kLodTierSliderMax)
    );
    setLodTierPin(editor, static_cast<IRRender::LodLevel>(stepped));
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

void syncPartModeDropdown(const EditorState &editor) {
    if (editor.partModeDropdown_ == IREntity::kNullEntity) {
        return;
    }
    const EditorPart *part = editor.entityScene_.selectedPart();
    IRPrefab::Widget::setDropdownSelectedIndex(
        editor.partModeDropdown_,
        part != nullptr ? partModeRow(part->mode_) : 0
    );
}

void stageRotationMode(
    EditorState &editor,
    IREntity::EntityId entity,
    IRComponents::RotationMode mode,
    bool persistPart = false
) {
    IREntity::getEntityManager().stageStructuralChange([&editor, entity, mode, persistPart]() {
        if (IREntity::entityExists(entity)) {
            IRPrefab::RotationMode::setMode(entity, mode);
            if (persistPart) {
                IRMath::ivec2 canvasSize{0};
                if (auto canvas = IREntity::getComponentOptional<C_EntityCanvas>(entity)) {
                    canvasSize = canvas.value()->canvasSize_;
                }
                editor.entityScene_.setPartRenderState(entity, mode, canvasSize);
            }
        }
    });
}

void createModePreviewTwin(EditorState &editor) {
    const EditorPart *part = editor.entityScene_.selectedPart();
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
    IREntity::setParent(preview, editor.entityScene_.root());
    editor.entityScene_.setPreviewEntity(preview);
    stageRotationMode(editor, preview, nextRotationMode(*part));
}

// A request the part cannot take leaves its mode as it was and re-syncs the
// dropdown to it.
void setSelectedPartRotationMode(EditorState &editor, IRComponents::RotationMode mode) {
    markDocumentEdited(editor);
    closeLocalPartEdit(editor);
    EditorPart *part = editor.entityScene_.selectedPart();
    if (part == nullptr || part->kind_ != EditorPartKind::VOXEL_SET || part->mode_ == mode ||
        (mode == IRComponents::RotationMode::DETACHED_REVOXELIZE && !partCanRevoxelize(*part))) {
        syncPartModeDropdown(editor);
        return;
    }
    const bool refreshPreview = editor.entityScene_.previewEntity() != IREntity::kNullEntity;
    editor.entityScene_.destroyPreview();
    part->mode_ = mode;
    if (!IRPrefab::RotationMode::ownsEntityCanvas(mode)) {
        part->canvasSize_ = IRMath::ivec2{0};
    }
    stageRotationMode(editor, part->entity_, mode, true);
    syncPartModeDropdown(editor);
    if (refreshPreview) {
        createModePreviewTwin(editor);
    }
}

void cycleSelectedPartRotationMode(EditorState &editor) {
    const EditorPart *part = editor.entityScene_.selectedPart();
    if (part != nullptr) {
        setSelectedPartRotationMode(editor, nextRotationMode(*part));
    }
}

void toggleModePreviewTwin(EditorState &editor) {
    if (editor.entityScene_.previewEntity() != IREntity::kNullEntity) {
        editor.entityScene_.destroyPreview();
        return;
    }
    createModePreviewTwin(editor);
}

// PART SIZE panel widgets (part_size_panel.hpp), indexed x / y / z.

// Extent the next Ctrl+P voxel part is created at.
ivec3 nextPartSize(const EditorState &editor) {
    if (editor.partSizePanel_ == IREntity::kNullEntity) {
        return editor.editableSceneSize_;
    }
    return ivec3(
        editor.partDimensions_[0].value(),
        editor.partDimensions_[1].value(),
        editor.partDimensions_[2].value()
    );
}

// Extent of the editable voxel set; nullopt while nothing editable is selected.
std::optional<ivec3> editableSetSize(const EditorState &editor) {
    if (editor.editableVoxelSet_ == IREntity::kNullEntity) {
        return std::nullopt;
    }
    return IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_).size_;
}

void syncPartSizeReadout(const EditorState &editor) {
    if (editor.partSizeReadout_ == IREntity::kNullEntity) {
        return;
    }
    std::string text = "Selected: none";
    if (const std::optional<ivec3> size = editableSetSize(editor)) {
        text = "Selected: " + std::to_string(size->x) + "x" + std::to_string(size->y) + "x" +
               std::to_string(size->z);
    }
    IRPrefab::Widget::setLabelText(editor.partSizeReadout_, std::move(text));
}

// Mirror planes are seated on the editable set's own extent, so the reflection
// applyEdit runs stays within [0, size). With nothing editable selected the
// planes stay put until a voxel set is selected again.
void seatEditorMirrorAxis(EditorState &editor, int axis) {
    if (const std::optional<ivec3> size = editableSetSize(editor)) {
        seatMirrorAxis(editor.symmetry_, axis, *size);
    }
}

void reseatEditorMirrorAxes(EditorState &editor) {
    if (const std::optional<ivec3> size = editableSetSize(editor)) {
        seatEnabledMirrorAxes(editor.symmetry_, *size);
    }
}

void clearUndoHistory(EditorState &editor) {
    cancelPartEdits();
    cancelSculptStroke(editor);
    IRPrefab::Undo::clear();
    editor.pendingStroke_.clear();
    editor.pendingStroke_.reserve(kUndoStrokeReserve);
    editor.frameUndoContexts_.clear();
    const int contextCount = editor.entitySceneMode_ ? 1 : editor.anim_.frameCount();
    for (int i = 0; i < contextCount; ++i) {
        editor.frameUndoContexts_.push_back(IRPrefab::Undo::createContext());
    }
    if (!editor.frameUndoContexts_.empty()) {
        IRPrefab::Undo::selectContext(
            editor.frameUndoContexts_[editor.entitySceneMode_ ? 0 : editor.anim_.activeFrame_]
        );
    }
}

void syncAnimationControls(const EditorState &editor) {
    if (editor.animationPanel_ == IREntity::kNullEntity)
        return;
    IREntity::getComponent<C_WidgetPanel>(editor.animationPanel_).title_ =
        editor.entitySceneMode_ ? "STATIC PARTS" : "ANIM";
    for (const auto widget :
         {editor.scrubberSlider_,
          editor.fpsSlider_,
          editor.addFrameButton_,
          editor.duplicateFrameButton_}) {
        IRPrefab::Widget::setDisabled(widget, editor.entitySceneMode_);
    }
}

} // namespace IRVoxelEditor
