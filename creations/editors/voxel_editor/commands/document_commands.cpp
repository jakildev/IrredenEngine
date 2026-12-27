#include "commands.hpp"
#include "../document/document.hpp"
#include "../tools/tools.hpp"

#include "../editor_operations.hpp"
#include "../rig_scene_io.hpp"
#include "../scene_io.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/render/gizmo.hpp>
#include <irreden/voxel/rig_bridge.hpp>
#include <irreden/voxel/components/component_joint.hpp>

namespace IRVoxelEditor {

void registerPartCommands(EditorState &editor) {
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        [&editor]() { addEditorVoxelPart(editor); },
        IRInput::kModifierControl,
        IRInput::kModifierShift,
        "ADD PART",
        "ENTER ENTITY SCENE MODE AND ADD A VOXEL PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonP,
        [&editor]() { addEditorShapePart(editor); },
        IRInput::kModifierControl | IRInput::kModifierShift,
        IRInput::kModifierNone,
        "ADD SHAPE PART",
        "ADD THE BAKE PANEL'S SDF PRIMITIVE AS AN ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonM,
        [&editor]() { cycleSelectedPartRotationMode(editor); },
        IRInput::kModifierNone,
        IRInput::kModifierControl,
        "CYCLE PART MODE",
        "CYCLE GRID, DETACHED, AND DETACHED REVOXELIZE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonM,
        [&editor]() { toggleModePreviewTwin(editor); },
        IRInput::kModifierControl,
        IRInput::kModifierNone,
        "TOGGLE MODE PREVIEW",
        "SHOW THE SELECTED PART BESIDE ITS NEXT RENDER MODE"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonDelete,
        [&editor]() { removeSelectedPart(editor); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "REMOVE PART",
        "REMOVE THE SELECTED ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonTab,
        [&editor]() { selectRelativeEditorPart(editor, 1); },
        IRInput::kModifierNone,
        IRInput::kModifierShift,
        "NEXT PART",
        "SELECT THE NEXT ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonTab,
        [&editor]() { selectRelativeEditorPart(editor, -1); },
        IRInput::kModifierShift,
        IRInput::kModifierNone,
        "PREVIOUS PART",
        "SELECT THE PREVIOUS ENTITY-SCENE PART"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonComma,
        [&editor]() { stepLodTierPin(editor, -1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "FINER TIER",
        "PIN THE LOD PREVIEW ONE TIER FINER"
    );

    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonPeriod,
        [&editor]() { stepLodTierPin(editor, 1); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "COARSER TIER",
        "PIN THE LOD PREVIEW ONE TIER COARSER"
    );
}

void registerDocumentCommands(EditorState &editor) {
    IRCommand::createCommand(
        IRInput::InputTypes::KEY_MOUSE,
        IRInput::ButtonStatuses::PRESSED,
        IRInput::KeyMouseButtons::kKeyButtonBackspace,
        [&editor]() {
            if (editor.documentsEnabled_) {
                requestDocumentAction(editor, DocumentAction::NEW_DOCUMENT);
                return;
            }
            if (editor.entitySceneMode_) {
                clearEntitySceneForLoad(editor);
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
        [&editor]() {
            if (editor.documentsEnabled_) {
                beginDocumentSave(editor, false);
                return;
            }
            finishSculptStroke(editor);
            finishPartEdits();
            if (editor.entitySceneMode_) {
                const auto result = editor.entityScene_.save(
                    std::string(kSceneSaveDir),
                    std::string(kSceneBaseName),
                    editor.moduleHost_.recipes()
                );
                editor.documentStatus_ =
                    result.ok_ ? "SAVED COMPOSITE" : "SAVE FAILED: " + result.error_;
                if (result.ok_) {
                    IR_LOG_INFO(
                        "Entity scene saved to {}/{}.prefab.lua",
                        kSceneSaveDir,
                        kSceneBaseName
                    );
                } else {
                    IR_LOG_ERROR("Entity scene save failed: {}", result.error_);
                }
                return;
            }
            auto &anim = editor.anim_;
            snapshotLiveToFrame(editor, anim.activeFrame_);
            std::vector<std::vector<IRComponents::C_Voxel>> snapshots;
            snapshots.reserve(static_cast<std::size_t>(anim.frameCount()));
            for (const auto &f : anim.frames_)
                snapshots.push_back(f.voxels_);
            auto res = saveEditorScene(
                std::string(kSceneSaveDir),
                std::string(kSceneBaseName),
                snapshots,
                editor.editableSceneSize_,
                editor.layerManager_,
                anim,
                editor.symmetry_
            );
            editor.documentStatus_ =
                res.ok_ ? "SAVED VOXEL ASSET" : "SAVE FAILED: " + res.errorMsg_;
            if (res.ok_)
                IR_LOG_INFO("Scene saved to {}/{}", kSceneSaveDir, kSceneBaseName);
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
        [&editor]() {
            if (editor.documentsEnabled_) {
                beginDocumentSave(editor, true);
                return;
            }
            if (editor.jointTool_.rigRoot_ == IREntity::kNullEntity) {
                IR_LOG_WARN("No rig to save — author joints with J + B first.");
                return;
            }
            auto res = saveRigScene(
                std::string(kSceneSaveDir),
                std::string(kSceneBaseName),
                editor.jointTool_.rigRoot_,
                editor.jointTool_.parentIdx_
            );
            if (res.ok_)
                IR_LOG_INFO("Rig saved to {}/{}", kSceneSaveDir, kSceneBaseName);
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
        [&editor]() {
            if (editor.documentsEnabled_) {
                requestDocumentAction(editor, DocumentAction::OPEN, editor.documentPanel_.target());
                return;
            }
            if (editor.entitySceneMode_) {
                cancelSculptStroke(editor);
                closeLocalPartEdit(editor);
                cancelPartEdits();
                const auto loaded = editor.entityScene_.load(
                    editor.moduleHost_.script(),
                    std::string(kSceneSaveDir),
                    std::string(kSceneBaseName),
                    editor.moduleHost_.recipes()
                );
                if (!loaded.ok_) {
                    IR_LOG_ERROR("Entity scene load failed: {}", loaded.error_);
                    return;
                }
                clearUndoHistory(editor);
                selectEditorPart(editor, editor.entityScene_.selectedIndex());
                IR_LOG_INFO("Entity scene loaded: {} parts", editor.entityScene_.parts().size());
                return;
            }
            auto loaded = loadEditorScene(std::string(kSceneSaveDir), std::string(kSceneBaseName));
            if (!loaded.ok_) {
                IR_LOG_ERROR("Load failed: {}", loaded.errorMsg_);
                return;
            }
            auto &anim = editor.anim_;
            // Replace animation frames.
            anim.frames_.clear();
            for (auto &snap : loaded.frameSnapshots_)
                anim.frames_.push_back(VoxelFrame{std::move(snap)});
            if (anim.frames_.empty())
                anim.frames_.emplace_back();
            anim.fps_ = loaded.fps_;
            anim.loopMode_ = loaded.loopMode_;
            anim.playing_ = false;
            anim.elapsed_ = 0.0f;
            anim.activeFrame_ = IRMath::clamp(loaded.activeFrame_, 0, anim.frameCount() - 1);

            editor.symmetry_ = loaded.symmetry_;

            if (!loaded.layers_.empty())
                editor.layerManager_
                    .resetAndLoad(loaded.layers_, loaded.activeLayerId_, loaded.nextLayerId_);

            clearUndoHistory(editor);

            loadFrameToLive(editor, anim.activeFrame_);

            // Re-apply visibility for any hidden layers.
            for (const auto &layer : editor.layerManager_.layers()) {
                if (!layer.visible_)
                    applyLayerVisibility(editor, layer.id_, false);
            }

            IR_LOG_INFO(
                "Scene loaded from {}/{} ({} frames)",
                kSceneSaveDir,
                kSceneBaseName,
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
        [&editor]() {
            if (editor.documentsEnabled_) {
                editor.document_.failed("Use OPEN to load the document and its rig together.");
                return;
            }
            auto loaded = loadRigScene(std::string(kSceneSaveDir), std::string(kSceneBaseName));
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
            const IREntity::EntityId rigRoot = ensureRigRoot(editor);
            {
                auto &skeleton = IREntity::getComponent<IRComponents::C_Skeleton>(rigRoot);
                skeleton.joints_.clear();
                skeleton.bindPose_.clear();
            }
            editor.jointTool_.parentIdx_.clear();
            editor.jointTool_.activeJointIdx_ = -1;
            editor.jointTool_.bindPoseRecaptured_ = false;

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
                editor.jointTool_.parentIdx_.push_back(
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

            IR_LOG_INFO("Rig loaded: {} joints from {}/{}", count, kSceneSaveDir, kSceneBaseName);
        },
        IRInput::kModifierControl | IRInput::kModifierShift,
        IRInput::kModifierNone,
        "LOAD RIG",
        "LOAD SKELETON FROM .RIG FILE"
    );
}

} // namespace IRVoxelEditor
