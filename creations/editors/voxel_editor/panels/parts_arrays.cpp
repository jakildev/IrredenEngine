#include "panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

void enterEntitySceneMode(EditorState &editor) {
    editor.entitySceneMode_ = true;
    editor.anim_.playing_ = false;
    editor.anim_.elapsed_ = 0.0f;
    syncAnimationControls(editor);
}

bool canEditAnimationFrames(const EditorState &editor) {
    if (!editor.entitySceneMode_)
        return true;
    IR_LOG_INFO("Frame animation is available for single voxel assets; entity parts are static.");
    return false;
}

void selectEditorPart(EditorState &editor, int index, bool createGizmos) {
    finishPartEdits();
    cancelSculptStroke(editor);
    closeLocalPartEdit(editor);
    const IREntity::EntityId selected = editor.entityScene_.select(index, createGizmos);
    if (editor.entityScene_.previewSourceEntity() != IREntity::kNullEntity &&
        selected != editor.entityScene_.previewSourceEntity()) {
        editor.entityScene_.destroyPreview();
    }
    for (const EditorPart &part : editor.entityScene_.parts()) {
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
    editor.editableVoxelSet_ = voxelPart ? selected : IREntity::kNullEntity;
    editor.sceneVoxelSetEntity_ = voxelPart ? selected : IREntity::kNullEntity;
    if (editor.partsList_ != IREntity::kNullEntity) {
        auto &list = IREntity::getComponent<C_WidgetList>(editor.partsList_);
        list.items_.clear();
        for (const EditorPart &part : editor.entityScene_.parts()) {
            list.items_.push_back(part.id_);
        }
        IRPrefab::Widget::setListSelectedIndex(
            editor.partsList_,
            editor.entityScene_.selectedIndex()
        );
    }
    if (editor.partRemoveButton_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setDisabled(editor.partRemoveButton_, selected == IREntity::kNullEntity);
    }
    syncLodBandSliders(editor);
    syncPartModeDropdown(editor);
    reseatEditorMirrorAxes(editor);
    syncPartSizeReadout(editor);
    refreshRecipeHandles(editor);
}

void closeLocalPartEdit(EditorState &editor) {
    if (!editor.localEdit_.active())
        return;
    finishSculptStroke(editor);
    const auto source = editor.localEdit_.source(editor.entityScene_);
    editor.localEdit_.close();
    editor.localEditView_.restore();
    editor.workspace_ = editor.workspaceBeforeLocalEdit_;
    editor.editableVoxelSet_ = source;
    editor.sceneVoxelSetEntity_ = source;
    editor.documentStatus_ = "Returned to assembly; local edits kept.";
    reseatEditorMirrorAxes(editor);
    refreshRecipeHandles(editor);
}

void refreshLocalPartEdit(EditorState &editor) {
    if (editor.localEdit_.active() && !editor.localEdit_.refresh(editor.entityScene_)) {
        closeLocalPartEdit(editor);
        editor.documentStatus_ = "Local edit closed: source part changed or was removed.";
    }
}

bool localToolUnsupported(EditorState &editor, const char *tool) {
    if (!editor.localEdit_.active())
        return false;
    editor.documentStatus_ =
        std::string(tool) + " is unavailable in local canvas; use DONE EDIT first.";
    return true;
}

void toggleLocalPartEdit(EditorState &editor) {
    if (editor.localEdit_.active()) {
        closeLocalPartEdit(editor);
        return;
    }
    const auto *part = editor.entityScene_.selectedPart();
    if (!part || part->kind_ != EditorPartKind::VOXEL_SET) {
        editor.documentStatus_ = "Select a voxel part to edit its local canvas.";
        return;
    }
    finishSculptStroke(editor);
    finishPartEdits();
    setTransformMode(editor, false);
    const std::string partId = part->id_;
    const auto size = IREntity::getComponent<C_VoxelSetNew>(part->entity_).size_;
    const vec3 origin = localEditStageOrigin(editor.entityScene_, size);
    editor.localEditView_.capture();
    if (!editor.localEdit_.begin(editor.entityScene_, partId, origin)) {
        editor.documentStatus_ = "Cannot open local canvas for this part.";
        return;
    }
    editor.workspaceBeforeLocalEdit_ = editor.workspace_;
    editor.workspace_ = Workspace::SCULPT;
    editor.editableVoxelSet_ = editor.localEdit_.proxy();
    editor.sceneVoxelSetEntity_ = editor.localEdit_.source(editor.entityScene_);
    editor.sculpt_.tool_ = SculptTool::BRUSH;
    editor.sculpt_.showGrid_ = true;
    editor.eraseMode_ = false;
    editor.classPaintMode_ = false;
    editor.bonePaint_.active_ = false;
    editor.loftTool_.active_ = false;
    disableJointAuthoringForLocalEdit(editor);
    editor.localEditView_.focus(origin + vec3(size - ivec3(1)) * 0.5f);
    editor.documentStatus_ = "LOCAL CANVAS: " + partId + " | DONE EDIT returns to assembly.";
    reseatEditorMirrorAxes(editor);
}

void selectRelativeEditorPart(EditorState &editor, int offset) {
    if (!editor.entitySceneMode_ || editor.entityScene_.parts().empty()) {
        return;
    }
    const int count = static_cast<int>(editor.entityScene_.parts().size());
    selectEditorPart(editor, (editor.entityScene_.selectedIndex() + offset + count) % count);
}

bool hasRigForCompositeConversion(const EditorState &editor);
void commitPartCreation(EditorState &editor, std::vector<IREntity::EntityId> created);

bool ensureEntitySceneForPartCreation(EditorState &editor) {
    if (editor.entitySceneMode_)
        return true;
    if (editor.anim_.frameCount() > 1) {
        editor.documentStatus_ = "NEW PART refused: animated assets need a single frame first.";
        return false;
    }
    const auto &layers = editor.layerManager_.layers();
    if (layers.size() != 1 || layers[0].id_ != 0 || layers[0].name_ != "default" ||
        !layers[0].visible_ || editor.layerManager_.activeLayerId() != 0 ||
        layers[0].colorTag_.red_ != 180 || layers[0].colorTag_.green_ != 180 ||
        layers[0].colorTag_.blue_ != 200 || layers[0].colorTag_.alpha_ != 255) {
        editor.documentStatus_ = "NEW PART refused: composite layer metadata is not supported.";
        return false;
    }
    if (hasRigForCompositeConversion(editor)) {
        editor.documentStatus_ =
            "NEW PART refused: rigged assets cannot convert to composites yet.";
        return false;
    }
    if (editor.editableVoxelSet_ != IREntity::kNullEntity &&
        editor.entityScene_.adoptVoxelPart(editor.editableVoxelSet_) == IREntity::kNullEntity) {
        editor.documentStatus_ = "NEW PART refused: the current voxel asset could not be adopted.";
        return false;
    }
    cancelSculptStroke(editor);
    enterEntitySceneMode(editor);
    clearUndoHistory(editor);
    if (!editor.entityScene_.active())
        editor.entityScene_.begin();
    editor.documentStatus_ = "Existing voxel asset preserved as the first part.";
    return true;
}

bool checkEditorPartCapacity(EditorState &editor, ivec3 size) {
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
        editor.documentStatus_ = "Not enough voxel storage. Choose smaller dimensions.";
    return capacity;
}

void addEditorVoxelPart(EditorState &editor) {
    const ivec3 size = nextPartSize(editor);
    if (!checkEditorPartCapacity(editor, size) || !ensureEntitySceneForPartCreation(editor))
        return;
    cancelSculptStroke(editor);
    const IREntity::EntityId part =
        editor.entityScene_.addVoxelPart(size, derivePartPivot(size), EntityAnchor::CENTER);
    auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
    set.deactivateAll();
    commitPartCreation(editor, {part});
}

bool spawnEditorShape(
    EditorState &editor, PrimitiveShape shape, ivec3 size, std::optional<vec3> placement
) {
    if (authoringInteractionBlocked(editor))
        return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (size[axis] < 1 || size[axis] > 64) {
            editor.documentStatus_ = "Dimensions must be whole voxels from 1 to 64.";
            return false;
        }
    }
    if (!checkEditorPartCapacity(editor, size) || !ensureEntitySceneForPartCreation(editor))
        return false;
    finishSculptStroke(editor);
    closeLocalPartEdit(editor);
    const Color color = editor.palette_.color(editor.activeSwatchIdx_);
    const auto part = editor.entityScene_.addVoxelPart(
        size,
        placement.value_or(
            derivePartPivot(size) - vec3(0, 0, editor.shapesPanel_.placementHeight())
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
    commitPartCreation(editor, {part});
    editor.sculpt_.feedback_ = "Shape created";
    editor.documentStatus_ = "Shape created as an editable voxel part.";
    if (!placement)
        editor.initialFocusDelay_ = 2;
    return true;
}

void clearEntitySceneForLoad(EditorState &editor) {
    cancelSculptStroke(editor);
    closeLocalPartEdit(editor);
    clearUndoHistory(editor);
    editor.entityScene_.clear();
    refreshRecipeHandles(editor);
    editor.editableVoxelSet_ = IREntity::kNullEntity;
    editor.sceneVoxelSetEntity_ = IREntity::kNullEntity;
    if (editor.partsList_ != IREntity::kNullEntity) {
        auto &list = IREntity::getComponent<C_WidgetList>(editor.partsList_);
        list.items_.clear();
        list.selectedIndex_ = -1;
    }
    syncLodBandSliders(editor);
    syncPartModeDropdown(editor);
    syncPartSizeReadout(editor);
}

// Fill-mode status label updated each frame with the
// active fill mode (BOX / LINE / FACE), the erase-mode prefix, and active
// symmetry axes.

// Current text of the fill-mode status label (the erase probe reads it
// to verify the erase-mode toggle). Empty when the label isn't built yet.
std::string fillModeLabelText(const EditorState &editor) {
    if (editor.fillModeLabel_ == IREntity::kNullEntity)
        return {};
    return IREntity::getComponent<C_WidgetLabel>(editor.fillModeLabel_).text_;
}

// Parametric shape bake panel widget entity IDs.

IRPrefab::Prefab::PrefabShapeDescription selectedShapeDescription(const EditorState &editor) {
    const int selected = editor.bakeShapeList_ != IREntity::kNullEntity
                             ? IRPrefab::Widget::listSelectedIndex(editor.bakeShapeList_)
                             : kBakeDefaultShapeRow;
    const int index = selected >= 0 && selected < static_cast<int>(std::size(kBakeShapeTypes))
                          ? selected
                          : kBakeDefaultShapeRow;
    const float p1 = editor.bakeParam1Slider_ != IREntity::kNullEntity
                         ? IRPrefab::Widget::sliderValue(editor.bakeParam1Slider_)
                         : 5.0f;
    const float p2 = editor.bakeParam2Slider_ != IREntity::kNullEntity
                         ? IRPrefab::Widget::sliderValue(editor.bakeParam2Slider_)
                         : 3.0f;
    return {
        kBakeShapeTypes[index],
        bakeShapeParams(kBakeShapeTypes[index], p1, p2),
        editor.palette_.color(editor.activeSwatchIdx_),
        IRMath::SDF::SHAPE_FLAG_VISIBLE
    };
}

void addEditorShapePart(EditorState &editor) {
    if (!ensureEntitySceneForPartCreation(editor))
        return;
    cancelSculptStroke(editor);
    const auto part = editor.entityScene_.addShapePart(
        selectedShapeDescription(editor),
        IRComponents::C_LocalTransform{editor.editableSceneOrigin_}
    );
    commitPartCreation(editor, {part});
}

std::optional<RemovedEditorPart>
snapshotEditorPartById(const EditorState &editor, const std::string &partId) {
    for (const EditorPart &part : editor.entityScene_.parts()) {
        if (part.id_ == partId) {
            return editor.entityScene_.snapshotPart(part.entity_);
        }
    }
    return std::nullopt;
}

void removeSelectedPart(EditorState &editor) {
    finishPartEdits();
    cancelSculptStroke(editor);
    closeLocalPartEdit(editor);
    if (!editor.entitySceneMode_ || editor.entityScene_.selectedPart() == nullptr) {
        return;
    }
    std::optional<RemovedEditorPart> removed = editor.entityScene_.removeSelectedPart();
    if (!removed) {
        return;
    }
    auto state = std::make_shared<RemovedEditorPart>(std::move(*removed));
    IRVoxelEditor::pushDocumentUndo(
        editor,
        {
            "REMOVE PART",
            [&editor, state]() {
                const EntitySceneRestoreResult restored =
                    editor.entityScene_.restorePart(editor.moduleHost_.script(), *state);
                if (!restored.ok()) {
                    IR_LOG_ERROR("Part restore failed: {}", restored.error_);
                    return;
                }
                selectEditorPart(editor, editor.entityScene_.selectedIndex());
            },
            [&editor, state]() {
                std::optional<RemovedEditorPart> live =
                    snapshotEditorPartById(editor, state->part_.id_);
                if (!live) {
                    return;
                }
                const IREntity::EntityId entity = live->part_.entity_;
                *state = std::move(*live);
                editor.entityScene_.removeParts({entity});
                selectEditorPart(editor, editor.entityScene_.selectedIndex());
            },
            {},
        }
    );
    selectEditorPart(editor, editor.entityScene_.selectedIndex());
}

void commitPartCreation(EditorState &editor, std::vector<IREntity::EntityId> created) {
    if (created.empty()) {
        return;
    }
    auto states = std::make_shared<std::vector<RemovedEditorPart>>();
    states->reserve(created.size());
    for (IREntity::EntityId entity : created) {
        if (auto snapshot = editor.entityScene_.snapshotPart(entity)) {
            states->push_back(std::move(*snapshot));
        }
    }
    IRVoxelEditor::pushDocumentUndo(
        editor,
        {
            "CREATE PARTS",
            [&editor, states]() {
                std::vector<IREntity::EntityId> entities;
                entities.reserve(states->size());
                for (RemovedEditorPart &state : *states) {
                    std::optional<RemovedEditorPart> live =
                        snapshotEditorPartById(editor, state.part_.id_);
                    if (!live) {
                        continue;
                    }
                    entities.push_back(live->part_.entity_);
                    state = std::move(*live);
                }
                editor.entityScene_.removeParts(entities);
                selectEditorPart(editor, editor.entityScene_.selectedIndex());
            },
            [&editor, states]() {
                for (RemovedEditorPart &state : *states) {
                    const EntitySceneRestoreResult restored =
                        editor.entityScene_.restorePart(editor.moduleHost_.script(), state);
                    if (!restored.ok()) {
                        IR_LOG_ERROR("Part restore failed: {}", restored.error_);
                        continue;
                    }
                }
                selectEditorPart(editor, editor.entityScene_.selectedIndex());
            },
            {},
        }
    );
    selectEditorPart(editor, editor.entityScene_.selectedIndex());
}

void commitPartClones(EditorState &editor, EntitySceneCloneResult result) {
    if (!result.error_.empty()) {
        IR_LOG_ERROR("Part array failed: {}", result.error_);
        return;
    }
    commitPartCreation(editor, std::move(result.entities_));
}

void applyRadialArray(EditorState &editor, int count, float radius, float perCopyYaw) {
    if (!editor.entitySceneMode_ || editor.entityScene_.selectedEntity() == IREntity::kNullEntity) {
        return;
    }
    constexpr vec3 kAxis(0.0f, 0.0f, 1.0f);
    commitPartClones(
        editor,
        editor.entityScene_.cloneSelected(
            editor.moduleHost_.script(),
            IRPrefab::Arrays::radial(count, kAxis, radius, perCopyYaw),
            kAxis,
            count
        )
    );
}

void applyLinearArray(EditorState &editor, int count, vec3 step) {
    if (!editor.entitySceneMode_ || editor.entityScene_.selectedEntity() == IREntity::kNullEntity) {
        return;
    }
    commitPartClones(
        editor,
        editor.entityScene_.cloneSelected(
            editor.moduleHost_.script(),
            IRPrefab::Arrays::linear(count, step),
            vec3(0.0f, 0.0f, 1.0f),
            0
        )
    );
}

void toggleRotationalSymmetry(EditorState &editor) {
    if (editor.symmetry_.rotationalOrder_ > 0) {
        editor.symmetry_.rotationalOrder_ = 0;
        return;
    }
    const IREntity::EntityId selected = editor.entityScene_.selectedEntity();
    for (const EditorPart &part : editor.entityScene_.parts()) {
        if (part.entity_ == selected && part.rotationalOrder_ > 1) {
            editor.symmetry_.rotationalOrder_ = part.rotationalOrder_;
            editor.symmetry_.rotationalAxis_ = part.groupAxis_;
            return;
        }
    }
}

} // namespace IRVoxelEditor
