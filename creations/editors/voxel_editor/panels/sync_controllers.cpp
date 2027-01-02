#include "panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

IRSystem::SystemId createScrubberSystem(EditorState &editor) {
    return IRSystem::createFrameSystem("EditorScrubberSync", [&editor]() {
        if (IRVoxelEditor::authoringInteractionBlocked(editor))
            return;
        if (editor.scrubberSlider_ == IREntity::kNullEntity)
            return;
        if (editor.entitySceneMode_)
            return;
        if (IRPrefab::Widget::wasClicked(editor.addFrameButton_))
            IRVoxelEditor::addAnimationFrame(editor);
        if (IRPrefab::Widget::wasClicked(editor.duplicateFrameButton_))
            IRVoxelEditor::duplicateAnimationFrame(editor);
        auto &slider = IREntity::getComponent<C_WidgetSlider>(editor.scrubberSlider_);
        slider.maxValue_ = static_cast<float>(editor.anim_.frameCount() - 1);
        if (IRPrefab::Widget::isPressed(editor.scrubberSlider_)) {
            const int next = static_cast<int>(IRMath::round(slider.currentValue_));
            IRVoxelEditor::switchToFrame(editor, next);
        } else {
            slider.currentValue_ = IRMath::clamp(
                static_cast<float>(editor.anim_.activeFrame_),
                slider.minValue_,
                slider.maxValue_
            );
        }
        if (editor.fpsSlider_ != IREntity::kNullEntity) {
            const float fps = IRPrefab::Widget::sliderValue(editor.fpsSlider_);
            if (fps != editor.anim_.fps_) {
                IRVoxelEditor::markDocumentEdited(editor);
                editor.anim_.fps_ = fps;
            }
        }
    });
}

IRSystem::SystemId createAnimationPlaybackSystem(EditorState &editor) {
    return IRSystem::createFrameSystem("EditorAnimPlayback", [&editor]() {
        if (editor.entitySceneMode_)
            return;
        const float dt = static_cast<float>(IRTime::deltaTime(IRTime::Events::RENDER));
        int next = 0;
        if (IRVoxelEditor::tickPlayback(editor.anim_, dt, next))
            IRVoxelEditor::switchToFrame(editor, next);
    });
}

IRSystem::SystemId createLodPanelSyncSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorLodPanelSync",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor))
                return;
            if (editor.lodPanel_ == IREntity::kNullEntity)
                return;
            if (editor.suppressPartGesture_) {
                syncLodBandSliders(editor);
                if (!IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD) &&
                    !IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED))
                    editor.suppressPartGesture_ = false;
                return;
            }
            const auto active = [](IREntity::EntityId widget) {
                return IRPrefab::Widget::isPressed(widget) || IRPrefab::Widget::wasClicked(widget);
            };

            if (IRPrefab::Widget::wasClicked(editor.lodFollowCheckbox_)) {
                setLodTierPin(
                    editor,
                    IRPrefab::Widget::checkboxState(editor.lodFollowCheckbox_)
                        ? std::nullopt
                        : std::optional{lodLevelFromSlider(editor.lodTierSlider_)}
                );
            } else if (active(editor.lodTierSlider_)) {
                setLodTierPin(editor, lodLevelFromSlider(editor.lodTierSlider_));
            } else if (!editor.entityScene_.tierOverride()) {
                IRPrefab::Widget::setSliderValue(
                    editor.lodTierSlider_,
                    static_cast<float>(IRRender::getActiveLodLevel())
                );
            }

            const int selected = editor.entityScene_.selectedIndex();
            const bool finePressed = active(editor.lodFineSlider_);
            if (selected < 0 || (!finePressed && !active(editor.lodCoarseSlider_))) {
                if (editor.lodGesture_.active())
                    finishPartEdits();
                return;
            }
            const auto *part = editor.entityScene_.selectedPart();
            editor.lodGesture_.begin(part->id_, PartLodBand{part->lodMax_, part->lodMin_});
            IRRender::LodLevel fine = lodLevelFromSlider(editor.lodFineSlider_);
            IRRender::LodLevel coarse = lodLevelFromSlider(editor.lodCoarseSlider_);
            if (fine > coarse) {
                if (finePressed)
                    coarse = fine;
                else
                    fine = coarse;
            }
            editor.entityScene_.setPartBand(selected, fine, coarse);
            syncLodBandSliders(editor);
            if (!IRPrefab::Widget::isPressed(editor.lodFineSlider_) &&
                !IRPrefab::Widget::isPressed(editor.lodCoarseSlider_))
                finishPartEdits();
        }
    );
}

IRSystem::SystemId createPartSizePanelSyncSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorPartSizePanelSync",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor) ||
                editor.partSizePanel_ == IREntity::kNullEntity ||
                !IRPrefab::Widget::isVisible(editor.partSizePanel_))
                return;
            for (auto &dimension : editor.partDimensions_)
                dimension.update();
            if (IRPrefab::Widget::wasClicked(editor.createSizedPart_))
                addEditorVoxelPart(editor);
        }
    );
}

IRSystem::SystemId createLayerSyncSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorLayerSync",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor))
                return;
            if (editor.entitySceneMode_ && editor.partsList_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.partsList_)) {
                const int selected = IRPrefab::Widget::listSelectedIndex(editor.partsList_);
                if (selected >= 0 &&
                    selected < static_cast<int>(editor.entityScene_.parts().size()) &&
                    selected != editor.entityScene_.selectedIndex()) {
                    selectEditorPart(editor, selected);
                }
            }
            if (editor.entitySceneMode_ && editor.partModeDropdown_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.partModeDropdown_)) {
                setSelectedPartRotationMode(
                    editor,
                    partModeFromRow(
                        IRPrefab::Widget::dropdownSelectedIndex(editor.partModeDropdown_)
                    )
                );
            }
            if (editor.entitySceneMode_ && editor.partRemoveButton_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.partRemoveButton_)) {
                removeSelectedPart(editor);
            }
            if (editor.layerList_ == IREntity::kNullEntity)
                return;

            auto &list = IREntity::getComponent<C_WidgetList>(editor.layerList_);
            const auto &layers = editor.layerManager_.layers();

            // List click → set active layer.
            if (IRPrefab::Widget::wasClicked(editor.layerList_)) {
                const int sel = list.selectedIndex_;
                if (sel >= 0 && sel < static_cast<int>(layers.size())) {
                    IRVoxelEditor::markDocumentEdited(editor);
                    editor.layerManager_.setActiveLayer(layers[static_cast<std::size_t>(sel)].id_);
                }
            }

            // Checkbox click → toggle active layer visibility + update voxels.
            if (editor.layerVisCheckbox_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.layerVisCheckbox_)) {
                const std::uint8_t activeId = editor.layerManager_.activeLayerId();
                markDocumentEdited(editor);
                bool nowVisible = editor.layerManager_.toggleLayerVisibility(activeId);
                applyLayerVisibility(editor, activeId, nowVisible);
            }

            // Add button → new layer, auto-named, becomes active.
            if (editor.layerAddBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.layerAddBtn_)) {
                std::uint8_t id = editor.layerManager_.addLayer(
                    "layer " + std::to_string(editor.layerManager_.layers().size())
                );
                if (id != 0) {
                    IRVoxelEditor::markDocumentEdited(editor);
                    editor.layerManager_.setActiveLayer(id);
                }
            }

            // Delete button → migrate voxels to default, then remove layer.
            if (editor.layerDelBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.layerDelBtn_)) {
                const std::uint8_t delId = editor.layerManager_.activeLayerId();
                if (delId != 0 && editor.sceneVoxelSetEntity_ != IREntity::kNullEntity) {
                    const bool defaultVisible = editor.layerManager_.isVisible(0);
                    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sceneVoxelSetEntity_);
                    set.editVoxels([&](int, C_Voxel &v, vec3) {
                        if (v.layer_id_ != delId)
                            return;
                        v.layer_id_ = 0;
                        if (defaultVisible)
                            v.activate();
                        else
                            v.deactivate();
                    });
                    IRVoxelEditor::markDocumentEdited(editor);
                    editor.layerManager_.deleteLayer(delId);
                }
            }

            // Rebuild list items (names + "[H]" suffix for hidden layers).
            // Compare against the existing entry first so a clean frame
            // skips the per-layer std::string concatenation alloc.
            static constexpr const char *kHiddenSuffix = " [H]";
            static constexpr std::size_t kHiddenSuffixLen = 4; // strlen(" [H]")
            const auto &updatedLayers = editor.layerManager_.layers();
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
            const std::uint8_t activeId = editor.layerManager_.activeLayerId();
            for (int i = 0; i < static_cast<int>(updatedLayers.size()); ++i) {
                if (updatedLayers[static_cast<std::size_t>(i)].id_ == activeId) {
                    IRPrefab::Widget::setListSelectedIndex(editor.layerList_, i);
                    break;
                }
            }

            // Mirror active layer visibility → checkbox.
            if (editor.layerVisCheckbox_ != IREntity::kNullEntity)
                IRPrefab::Widget::setCheckboxState(
                    editor.layerVisCheckbox_,
                    editor.layerManager_.isVisible(activeId)
                );
        }
    );
}

IRSystem::SystemId createBakeSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorBake",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor))
                return;
            if (editor.bakeButton_ == IREntity::kNullEntity)
                return;
            if (!IRPrefab::Widget::wasClicked(editor.bakeButton_))
                return;
            if (editor.editableVoxelSet_ == IREntity::kNullEntity)
                return;

            const int sel = (editor.bakeShapeList_ != IREntity::kNullEntity)
                                ? IRPrefab::Widget::listSelectedIndex(editor.bakeShapeList_)
                                : kBakeDefaultShapeRow;
            const int idx = (sel >= 0 && sel < static_cast<int>(std::size(kBakeShapeTypes)))
                                ? sel
                                : kBakeDefaultShapeRow;
            const IRPrefab::Prefab::PrefabShapeDescription shape = selectedShapeDescription(editor);

            const float p1 = (editor.bakeParam1Slider_ != IREntity::kNullEntity)
                                 ? IRPrefab::Widget::sliderValue(editor.bakeParam1Slider_)
                                 : 5.0f;
            const float p2 = (editor.bakeParam2Slider_ != IREntity::kNullEntity)
                                 ? IRPrefab::Widget::sliderValue(editor.bakeParam2Slider_)
                                 : 3.0f;

            auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
            IRPrefab::Voxel::fillSdf(
                set,
                shape.type_,
                shape.params_,
                shape.color_,
                true,
                [&](ivec3 local, std::size_t flat, bool place, Color color) {
                    if (flat < set.voxels().size()) {
                        applyEdit(editor, editor.editableVoxelSet_, set, local, flat, place, color);
                    }
                }
            );
            commitStroke(editor, true);
            IR_LOG_INFO("Bake: shape {} size={:.1f} second size={:.1f}", idx, p1, p2);
        }
    );
}

IRSystem::SystemId createArraySystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorArray",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor))
                return;
            using namespace IRPrefab::Widget;
            if (editor.arrayApplyButton_ == IREntity::kNullEntity)
                return;
            const bool available = editor.entitySceneMode_ && editor.entityScene_.selectedPart() &&
                                   !editor.localEdit_.active();
            setDisabled(editor.arrayApplyButton_, !available);
            setDisabled(editor.arrayPreviewToggle_, !available);
            const bool requested = checkboxState(editor.arrayPreviewToggle_) && available &&
                                   isVisible(editor.arrayPanel_);
            const bool changed =
                wasClicked(editor.arrayPreviewToggle_) || wasClicked(editor.arrayTypeList_) ||
                isPressed(editor.arrayCountSlider_) || isPressed(editor.arrayDistanceSlider_) ||
                isPressed(editor.arrayStepYSlider_) || isPressed(editor.arrayStepZSlider_) ||
                isPressed(editor.arrayYawSlider_) ||
                editor.arrayPreviewSource_ != editor.entityScene_.selectedEntity() ||
                editor.arrayPreviewRefresh_;
            const int count = IRMath::roundHalfUp(sliderValue(editor.arrayCountSlider_));
            const bool radial = listSelectedIndex(editor.arrayTypeList_) != 1;
            const float radius = IRMath::round(sliderValue(editor.arrayDistanceSlider_));
            const float yaw = IRMath::radians(IRMath::round(sliderValue(editor.arrayYawSlider_)));
            const vec3 step(
                sliderValue(editor.arrayDistanceSlider_),
                sliderValue(editor.arrayStepYSlider_),
                sliderValue(editor.arrayStepZSlider_)
            );
            IREntity::getComponent<C_WidgetSlider>(editor.arrayDistanceSlider_).label_ =
                radial ? "RADIUS" : "STEP X";
            setDisabled(editor.arrayStepYSlider_, radial);
            setDisabled(editor.arrayStepZSlider_, radial);
            setDisabled(editor.arrayYawSlider_, !radial);
            if (requested && (changed || !editor.arrayPreviewEnabled_)) {
                const auto offsets =
                    radial ? IRPrefab::Arrays::radial(count, vec3(0, 0, 1), radius, yaw)
                           : IRPrefab::Arrays::linear(count, step);
                const auto result =
                    editor.arrayPreview_.rebuild(editor.entityScene_, offsets, radial, radius);
                editor.documentStatus_ =
                    !result.ok_ ? result.error_
                    : editor.arrayPreview_.sampledShape()
                        ? "Voxel approximation of shape. Apply creates shape copies."
                    : editor.arrayPreview_.authoredTransformPreview()
                        ? "Authored-cell preview; detached rendering may differ. Apply creates "
                          "editable copies."
                        : "Preview only. Apply creates editable copies; Undo removes them.";
                editor.arrayPreviewSource_ = editor.entityScene_.selectedEntity();
                editor.arrayPreviewRefresh_ = false;
            }
            editor.arrayPreviewEnabled_ = requested;
            setLabelText(
                editor.arrayPreviewStatus_,
                !available  ? "SELECT A PART"
                : requested ? std::to_string(editor.arrayPreview_.copyCount()) + " NEW COPIES"
                            : "PREVIEW THEN APPLY"
            );
            if (!wasClicked(editor.arrayApplyButton_))
                return;
            editor.arrayPreview_.clear();
            editor.arrayPreviewEnabled_ = false;
            IREntity::getComponent<C_WidgetCheckbox>(editor.arrayPreviewToggle_).checked_ = false;
            if (radial)
                applyRadialArray(editor, count, radius, yaw);
            else
                applyLinearArray(editor, count, step);
        }
    );
}

IRSystem::SystemId createPartTransformHistorySystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorPartTransformHistory",
        [&editor]() {},
        [&editor]() { IRVoxelEditor::updatePartTransformHistory(); }
    );
}

IRSystem::SystemId createJointBindSyncSystem(EditorState &editor, IRSystem::SystemId gizmoDragId) {
    return IRSystem::createFrameSystem(
        "EditorJointBindSync",
        [&editor]() {},
        [&editor, gizmoDragId]() {
            const auto *drag =
                IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(gizmoDragId);
            if (drag->dragHandle_ != IREntity::kNullEntity &&
                IRVoxelEditor::isRigJoint(editor, drag->dragAnchor_))
                IRVoxelEditor::markDocumentEdited(editor);
            const bool releasedThisFrame =
                editor.jointTool_.lastDragHandle_ != IREntity::kNullEntity &&
                drag->dragHandle_ == IREntity::kNullEntity;
            editor.jointTool_.lastDragHandle_ = drag->dragHandle_;
            if (!releasedThisFrame)
                return;
            if (drag->dragKind_ != IRComponents::GizmoKind::TRANSLATE_ARROW)
                return; // rotate rings are FK posing, not bind authoring
            if (!IRVoxelEditor::isRigJoint(editor, drag->dragAnchor_))
                return; // showcase / non-rig gizmos don't touch the rig
            IRVoxelEditor::recomputeJointBindPose(editor);
        }
    );
}

IRSystem::SystemId createJointTreeSyncSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorJointTreeSync",
        [&editor]() {},
        [&editor]() {
            using namespace IRVoxelEditor;
            if (authoringInteractionBlocked(editor))
                return;
            if (editor.skeletonList_ == IREntity::kNullEntity)
                return;

            auto &list = IREntity::getComponent<C_WidgetList>(editor.skeletonList_);

            if (editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
                const auto &skeleton =
                    IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_);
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
                if (list.selectedIndex_ != editor.jointTool_.activeJointIdx_)
                    IRPrefab::Widget::setListSelectedIndex(
                        editor.skeletonList_,
                        editor.jointTool_.activeJointIdx_
                    );
            } else {
                list.items_.clear();
                list.selectedIndex_ = -1;
            }

            // List click → update activeJointIdx_ and pre-fill rename input.
            if (IRPrefab::Widget::wasClicked(editor.skeletonList_)) {
                editor.jointTool_.activeJointIdx_ = list.selectedIndex_;
                if (editor.jointRenameInput_ != IREntity::kNullEntity &&
                    editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                    list.selectedIndex_ >= 0) {
                    const auto &sk = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_);
                    const int idx = list.selectedIndex_;
                    if (idx < static_cast<int>(sk.joints_.size())) {
                        auto nameOpt = IREntity::getComponentOptional<C_JointName>(
                            sk.joints_[static_cast<std::size_t>(idx)]
                        );
                        IRPrefab::Widget::setTextInputValue(
                            editor.jointRenameInput_,
                            (nameOpt.has_value() && !(*nameOpt)->name_.empty()) ? (*nameOpt)->name_
                                                                                : ""
                        );
                    }
                }
            }

            // Rename button → write C_JointName on the active joint.
            if (editor.jointRenameBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.jointRenameBtn_) &&
                editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                editor.jointTool_.activeJointIdx_ >= 0) {
                const auto &sk = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_);
                const int idx = editor.jointTool_.activeJointIdx_;
                if (idx < static_cast<int>(sk.joints_.size())) {
                    const std::string &newName =
                        IRPrefab::Widget::textInputValue(editor.jointRenameInput_);
                    IREntity::setComponent(
                        sk.joints_[static_cast<std::size_t>(idx)],
                        C_JointName{newName}
                    );
                    markDocumentEdited(editor);
                }
            }

            // Reparent button → rewrite CHILD_OF for the active joint.
            if (editor.jointReparentBtn_ != IREntity::kNullEntity &&
                IRPrefab::Widget::wasClicked(editor.jointReparentBtn_) &&
                editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
                editor.jointTool_.activeJointIdx_ >= 0) {
                const auto &sk = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_);
                const int idx = editor.jointTool_.activeJointIdx_;
                const int count = static_cast<int>(sk.joints_.size());
                if (idx < count) {
                    int newParentIdx = -1;
                    try {
                        newParentIdx =
                            std::stoi(IRPrefab::Widget::textInputValue(editor.jointReparentInput_));
                    } catch (...) {
                        newParentIdx = -1;
                    }
                    const IREntity::EntityId joint = sk.joints_[static_cast<std::size_t>(idx)];
                    // Guard: can't parent to self or out-of-range bone.
                    // No cycle detection — A→B→A passes this guard and produces a stale
                    // bindPose_ from recomputeJointBindPose (bounded loop, no crash).
                    if (newParentIdx != idx && (newParentIdx < 0 || newParentIdx < count)) {
                        const IREntity::EntityId newParentEntity =
                            (newParentIdx < 0) ? editor.jointTool_.rigRoot_
                                               : sk.joints_[static_cast<std::size_t>(newParentIdx)];
                        IREntity::setParent(joint, newParentEntity);
                        markDocumentEdited(editor);
                        editor.jointTool_.parentIdx_[static_cast<std::size_t>(idx)] = newParentIdx;
                        recomputeJointBindPose(editor);
                    }
                }
            }
        }
    );
}

} // namespace IRVoxelEditor
