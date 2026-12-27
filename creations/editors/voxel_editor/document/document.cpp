#include "document.hpp"

#include "../panels/panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

DocumentLocation legacyDocumentLocation() {
    return {std::string(kSceneSaveDir), std::string(kSceneBaseName)};
}

void settleDocumentEdits(EditorState &editor) {
    endRecipeHandleDrag(editor);
    finishSculptStroke(editor);
    finishPartEdits();
    for (const auto &row : editor.componentFieldRows_) {
        if (row.input_ != IREntity::kNullEntity && !row.checkbox_)
            IREntity::getComponent<C_WidgetState>(row.input_).focused_ = false;
    }
    updateComponentsPanel(editor);
    editor.fillTool_.dragging_ = false;
    hideSculptGhost(editor);
    editor.anim_.playing_ = false;
}

void clearDocumentRig(EditorState &editor) {
    if (editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
        IREntity::entityExists(editor.jointTool_.rigRoot_))
        IREntity::destroyTree(editor.jointTool_.rigRoot_);
    editor.jointTool_ = {};
}

void installDocumentRig(EditorState &editor, const std::optional<IRAsset::Rig> &rig) {
    clearDocumentRig(editor);
    if (!rig)
        return;
    const auto root = ensureRigRoot(editor);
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
        editor.jointTool_.parentIdx_.push_back(atRoot ? -1 : static_cast<int>(joint.parentIndex_));
    }
    auto &skeleton = IREntity::getComponent<C_Skeleton>(root);
    skeleton.joints_ = std::move(joints);
    skeleton.bindPose_ = IRPrefab::Rig::bindPose(*rig);
}

std::string compositeDocumentError(const EditorState &editor) {
    if (editor.anim_.frameCount() != 1 || hasRigForCompositeConversion(editor))
        return "Composite documents cannot save animation frames or rigs yet.";
    const auto &layers = editor.layerManager_.layers();
    if (layers.size() != 1 || layers[0].id_ != 0 || layers[0].name_ != "default" ||
        !layers[0].visible_ || editor.layerManager_.activeLayerId() != 0 ||
        layers[0].colorTag_.red_ != 180 || layers[0].colorTag_.green_ != 180 ||
        layers[0].colorTag_.blue_ != 200 || layers[0].colorTag_.alpha_ != 255)
        return "Composite documents cannot save layer metadata yet.";
    return {};
}

bool saveDocumentAt(EditorState &editor, const DocumentLocation &location) {
    settleDocumentEdits(editor);
    if (!location.valid()) {
        editor.document_.failed("Enter a directory and a single filename for this document.");
        return false;
    }
    std::string error;
    const auto opposite =
        std::filesystem::path(location.directory_) /
        (editor.entitySceneMode_ ? IRAsset::voxelFrameFileName(location.baseName_, 0)
                                 : location.baseName_ + ".prefab.lua");
    std::error_code pathError;
    if (std::filesystem::exists(opposite, pathError) || pathError) {
        editor.document_.failed(
            "Target already belongs to another document kind; use a different name."
        );
        return false;
    }
    if (editor.entitySceneMode_) {
        error = compositeDocumentError(editor);
        if (error.empty()) {
            const auto saved = editor.entityScene_.save(
                location.directory_,
                location.baseName_,
                editor.moduleHost_.recipes()
            );
            if (!saved.ok_)
                error = saved.error_;
        }
    } else {
        snapshotLiveToFrame(editor, editor.anim_.activeFrame_);
        std::vector<std::vector<C_Voxel>> snapshots;
        for (const auto &frame : editor.anim_.frames_)
            snapshots.push_back(frame.voxels_);
        std::optional<IRAsset::Rig> rig;
        if (editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
            rig = skeletonToRig(editor.jointTool_.rigRoot_, editor.jointTool_.parentIdx_);
            const auto &joints =
                IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_).joints_;
            for (std::size_t index = 0; index < rig->joints_.size(); ++index) {
                const auto name = IREntity::getComponentOptional<C_JointName>(joints[index]);
                if (name)
                    rig->joints_[index].name_ = (*name)->name_;
            }
        }
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto saved = saveEditorScene(
            location.directory_,
            location.baseName_,
            snapshots,
            set.size_,
            editor.layerManager_,
            editor.anim_,
            editor.symmetry_,
            rig ? &*rig : nullptr
        );
        if (!saved.ok_)
            error = saved.errorMsg_;
    }
    if (!error.empty()) {
        editor.document_.failed(error);
        editor.documentStatus_ = "SAVE FAILED: " + error;
        return false;
    }
    editor.document_.saved(location);
    editor.documentPanel_.setTarget(location);
    editor.documentStatus_ = "SAVED " + location.baseName_;
    return true;
}

// The replacement set allocates while the current document remains alive.
// A failed allocation or decode leaves the current selection and history intact.
bool replaceWithSingleDocument(
    EditorState &editor, LoadResult loaded, const DocumentLocation &location, bool newlyCreated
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
        editor.document_.failed(
            "Not enough voxel storage to open this document; current document kept."
        );
        return false;
    }
    closeLocalPartEdit(editor);
    destroyRecipeHandles(editor);
    const auto oldSingle =
        editor.entitySceneMode_ ? IREntity::kNullEntity : editor.editableVoxelSet_;
    editor.entityScene_.clear();
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    editor.entitySceneMode_ = false;
    editor.editableVoxelSet_ = replacement;
    editor.sceneVoxelSetEntity_ = replacement;
    editor.editableSceneSize_ = loaded.gridSize_;
    editor.editableSceneOrigin_ = origin;
    editor.anim_ = {};
    editor.anim_.frames_.clear();
    for (auto &frame : loaded.frameSnapshots_)
        editor.anim_.frames_.push_back(VoxelFrame{std::move(frame)});
    editor.anim_.fps_ = loaded.fps_;
    editor.anim_.loopMode_ = loaded.loopMode_;
    editor.anim_.activeFrame_ = loaded.activeFrame_;
    editor.symmetry_ = loaded.symmetry_;
    editor.layerManager_.resetAndLoad(loaded.layers_, loaded.activeLayerId_, loaded.nextLayerId_);
    installDocumentRig(editor, loaded.rig_);
    editor.loftTool_.maskXZ_.assign(
        static_cast<std::size_t>(editor.editableSceneSize_.x) * editor.editableSceneSize_.z,
        false
    );
    editor.loftTool_.maskYZ_.assign(
        static_cast<std::size_t>(editor.editableSceneSize_.y) * editor.editableSceneSize_.z,
        false
    );
    if (editor.partsList_ != IREntity::kNullEntity)
        IRPrefab::Widget::setListItems(editor.partsList_, {});
    clearUndoHistory(editor);
    syncAnimationControls(editor);
    syncPartSizeReadout(editor);
    if (editor.fpsSlider_ != IREntity::kNullEntity) {
        auto &slider = IREntity::getComponent<C_WidgetSlider>(editor.fpsSlider_);
        slider.minValue_ = IRMath::min(slider.minValue_, editor.anim_.fps_);
        slider.maxValue_ = IRMath::max(slider.maxValue_, editor.anim_.fps_);
        slider.currentValue_ = editor.anim_.fps_;
    }
    for (const auto &layer : editor.layerManager_.layers()) {
        if (!layer.visible_)
            applyLayerVisibility(editor, layer.id_, false);
    }
    if (newlyCreated) {
        editor.document_.created();
        editor.initialFocusDelay_ = 2;
    } else
        editor.document_.opened(location);
    editor.documentStatus_ =
        newlyCreated ? "NEW UNTITLED DOCUMENT" : "OPENED " + location.baseName_;
    return true;
}

bool openDocumentAt(EditorState &editor, const DocumentLocation &location) {
    if (!location.valid()) {
        editor.document_.failed("Enter a valid document directory and name.");
        return false;
    }
    std::error_code error;
    const auto directory = std::filesystem::path(location.directory_);
    const bool composite =
        std::filesystem::exists(directory / (location.baseName_ + ".prefab.lua"), error);
    if (error) {
        editor.document_.failed(error.message());
        return false;
    }
    const bool single = std::filesystem::exists(
        directory / IRAsset::voxelFrameFileName(location.baseName_, 0),
        error
    );
    if (error || composite == single) {
        editor.document_.failed(
            composite ? "Ambiguous name: both voxel and composite documents exist."
                      : "No document found at this directory and name."
        );
        return false;
    }
    if (!composite) {
        auto loaded = loadEditorScene(location.directory_, location.baseName_);
        if (!loaded.ok_) {
            editor.document_.failed(loaded.errorMsg_);
            return false;
        }
        return replaceWithSingleDocument(editor, std::move(loaded), location, false);
    }
    closeLocalPartEdit(editor);
    const auto oldSingle =
        editor.entitySceneMode_ ? IREntity::kNullEntity : editor.editableVoxelSet_;
    const auto loaded = editor.entityScene_.load(
        editor.moduleHost_.script(),
        location.directory_,
        location.baseName_,
        editor.moduleHost_.recipes()
    );
    if (!loaded.ok_) {
        editor.document_.failed(loaded.error_);
        return false;
    }
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    clearDocumentRig(editor);
    editor.layerManager_ = {};
    editor.anim_ = {};
    editor.symmetry_ = {};
    enterEntitySceneMode(editor);
    clearUndoHistory(editor);
    selectEditorPart(editor, editor.entityScene_.selectedIndex());
    editor.document_.opened(location);
    editor.documentStatus_ = "OPENED " + location.baseName_;
    return true;
}

void performPendingDocumentAction(EditorState &editor) {
    auto &document = editor.document_;
    if (!document.pendingReady())
        return;
    const auto action = document.pendingAction();
    const auto target = document.pendingLocation();
    bool success = true;
    if (action == DocumentAction::CLOSE) {
        editor.documentCloseApproved_ = true;
        IRWindow::closeWindow();
        return;
    }
    if (action == DocumentAction::NEW_DOCUMENT) {
        LoadResult blank;
        blank.gridSize_ = nextPartSize(editor);
        blank.layers_ = EditorLayerManager{}.layers();
        const std::size_t count =
            static_cast<std::size_t>(blank.gridSize_.x) * blank.gridSize_.y * blank.gridSize_.z;
        blank.frameSnapshots_.push_back(std::vector<C_Voxel>(count, C_Voxel{Color{0, 0, 0, 0}}));
        success = replaceWithSingleDocument(editor, std::move(blank), {}, true);
    } else if (action == DocumentAction::OPEN || action == DocumentAction::RELOAD) {
        success = openDocumentAt(editor, target);
        if (success)
            editor.documentPanel_.setTarget(target);
    }
    if (!success) {
        const auto error = document.error();
        document.cancelPending();
        document.failed(error);
    }
}

void requestDocumentAction(EditorState &editor, DocumentAction action, DocumentLocation target) {
    stopMotionPreview(editor);
    settleDocumentEdits(editor);
    closeLocalPartEdit(editor);
    setTransformMode(editor, false);
    editor.loftTool_.active_ = false;
    editor.jointTool_.active_ = false;
    editor.document_.request(action, std::move(target));
    performPendingDocumentAction(editor);
}

void beginDocumentSave(EditorState &editor, bool saveAs) {
    settleDocumentEdits(editor);
    const auto target = saveAs || !editor.document_.location().valid()
                            ? editor.documentPanel_.target()
                            : editor.document_.location();
    if (!target.valid()) {
        editor.document_.failed("Enter a directory and document name before saving.");
        return;
    }
    const auto path = std::filesystem::path(target.directory_) /
                      (editor.entitySceneMode_ ? target.baseName_ + ".prefab.lua"
                                               : IRAsset::voxelFrameFileName(target.baseName_, 0));
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) {
        editor.document_.failed(error.message());
        return;
    }
    if (exists && (saveAs || target != editor.document_.location())) {
        editor.overwriteTarget_ = target;
        setTransformMode(editor, false);
        editor.loftTool_.active_ = false;
        return;
    }
    if (saveDocumentAt(editor, target))
        performPendingDocumentAction(editor);
}

void restoreDocumentModalWidgets(EditorState &editor) {
    editor.widgetHideReasons_.removeEverywhere(HideReason::DOCUMENT_MODAL);
}

void updateDocumentModalWidgets(EditorState &editor) {
    const bool blocked = documentInteractionBlocked(editor);
    const auto &documentWidgets = editor.documentPanel_.widgets();
    if (!blocked) {
        restoreDocumentModalWidgets(editor);
        return;
    }
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        editor.widgetHideReasons_.add(id, widget, HideReason::DOCUMENT_MODAL, true);
        if (auto state = IREntity::getComponentOptional<C_WidgetState>(id))
            **state = {};
    });
    IRCommand::getCommandManager().setKeyboardCaptured(true);
}

void updateDocuments(EditorState &editor) {
    if (editor.helpGuard_.blocked())
        return;
    editor.documentEscapeHandled_ = false;
    if (!editor.documentsEnabled_)
        return;
    const auto action = editor.documentPanel_.poll();
    const bool escape = documentInteractionBlocked(editor) &&
                        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED);
    if (action != DocumentPanelAction::NONE || escape)
        restoreDocumentModalWidgets(editor);
    editor.documentEscapeHandled_ = escape;
    if (action == DocumentPanelAction::CANCEL || escape) {
        editor.overwriteTarget_.reset();
        editor.document_.cancelPending();
    } else if (action == DocumentPanelAction::CONFIRM_OVERWRITE && editor.overwriteTarget_) {
        const auto target = *editor.overwriteTarget_;
        editor.overwriteTarget_.reset();
        if (saveDocumentAt(editor, target))
            performPendingDocumentAction(editor);
    } else if (action == DocumentPanelAction::DISCARD) {
        editor.document_.discardPendingChanges();
        performPendingDocumentAction(editor);
    } else if (action == DocumentPanelAction::SAVE_CHANGES || action == DocumentPanelAction::SAVE) {
        beginDocumentSave(editor, false);
    } else if (action == DocumentPanelAction::SAVE_AS) {
        beginDocumentSave(editor, true);
    } else if (action == DocumentPanelAction::OPEN) {
        requestDocumentAction(editor, DocumentAction::OPEN, editor.documentPanel_.target());
    } else if (action == DocumentPanelAction::NEW_DOCUMENT) {
        requestDocumentAction(editor, DocumentAction::NEW_DOCUMENT);
    }
    editor.documentPanel_.update(editor.document_, editor.overwriteTarget_.has_value());
    updateDocumentModalWidgets(editor);
}

IRSystem::SystemId createDocumentSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorDocuments",
        []() {},
        [&editor]() { updateDocuments(editor); }
    );
}

} // namespace IRVoxelEditor
