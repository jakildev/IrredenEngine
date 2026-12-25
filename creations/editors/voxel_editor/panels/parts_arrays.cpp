#include "panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

extern EditorState g_editor;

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
    cancelSculptStroke(g_editor);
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
    refreshRecipeHandles(g_editor);
}

void closeLocalPartEdit() {
    if (!g_editor.localEdit_.active())
        return;
    finishSculptStroke(g_editor);
    const auto source = g_editor.localEdit_.source(g_editor.entityScene_);
    g_editor.localEdit_.close();
    g_editor.localEditView_.restore();
    g_editor.workspace_ = g_editor.workspaceBeforeLocalEdit_;
    g_editor.editableVoxelSet_ = source;
    g_editor.sceneVoxelSetEntity_ = source;
    g_editor.documentStatus_ = "Returned to assembly; local edits kept.";
    reseatEditorMirrorAxes();
    refreshRecipeHandles(g_editor);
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
    finishSculptStroke(g_editor);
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
    cancelSculptStroke(g_editor);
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
    cancelSculptStroke(g_editor);
    const IREntity::EntityId part =
        g_editor.entityScene_.addVoxelPart(size, derivePartPivot(size), EntityAnchor::CENTER);
    auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
    set.deactivateAll();
    commitPartCreation({part});
}

bool spawnEditorShape(PrimitiveShape shape, ivec3 size, std::optional<vec3> placement) {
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
    finishSculptStroke(g_editor);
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
    cancelSculptStroke(g_editor);
    closeLocalPartEdit();
    clearUndoHistory();
    g_editor.entityScene_.clear();
    refreshRecipeHandles(g_editor);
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
    cancelSculptStroke(g_editor);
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
    cancelSculptStroke(g_editor);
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

} // namespace IRVoxelEditor
