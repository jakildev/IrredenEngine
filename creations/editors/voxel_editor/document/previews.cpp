#include "document.hpp"

#include "../panels/panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

void stopMotionPreview(EditorState &editor) {
    if (!editor.motionPreview_.active())
        return;
    editor.motionPreview_.stop();
    editor.motionPlaying_ = false;
    editor.motionElapsed_ = 0.0f;
    editor.motionFocusDelay_ = 0;
    editor.motionPanel_.setVisible(false);
    editor.widgetHideReasons_.removeEverywhere(HideReason::MOTION_PREVIEW);
    editor.motionView_.restore();
    IRPrefab::Widget::setButtonLabel(editor.motionButton_, "Preview");
    editor.documentStatus_ = "Motion preview closed; authored poses unchanged.";
}

void toggleMotionPreview(EditorState &editor) {
    if (editor.motionPreview_.active()) {
        stopMotionPreview(editor);
        return;
    }
    settleDocumentEdits(editor);
    closeLocalPartEdit(editor);
    setTransformMode(editor, false);
    editor.loftTool_.active_ = false;
    editor.jointTool_.active_ = false;
    editor.bonePaint_.active_ = false;
    editor.motionView_.capture();
    ivec3 stageSize(16);
    if (const auto *part = editor.entityScene_.selectedPart()) {
        if (const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(part->entity_))
            stageSize = (*set)->size_;
    }
    const vec3 offset = localEditStageOrigin(editor.entityScene_, stageSize);
    const auto result = editor.motionPreview_.begin(editor.entityScene_, offset);
    if (!result.ok_) {
        editor.documentStatus_ = result.error_;
        return;
    }
    const auto &documents = editor.documentPanel_.widgets();
    const auto &preview = editor.motionPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (id == editor.motionButton_ || id == editor.focusButton_ ||
            std::find(documents.begin(), documents.end(), id) != documents.end() ||
            std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        editor.widgetHideReasons_.add(id, widget, HideReason::MOTION_PREVIEW);
    });
    editor.motionView_.focus(offset);
    editor.motionPanel_.setVisible(true);
    editor.motionPanel_.update(0, false);
    // Clone world transforms become available after the next transform pipeline.
    editor.motionFocusDelay_ = 2;
    IRPrefab::Widget::setButtonLabel(editor.motionButton_, "Done preview");
    editor.documentStatus_ = "AUTO SPIN PREVIEW: seek, play, reset; save keeps authored poses.";
}

void updateMotionPreview(EditorState &editor) {
    if (documentInteractionBlocked(editor))
        return;
    if (IRPrefab::Widget::wasClicked(editor.motionButton_))
        toggleMotionPreview(editor);
    if (!editor.motionPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            editor.motionButton_,
            !editor.entityScene_.active() || editor.entityScene_.parts().empty()
        );
        return;
    }
    if (IRPrefab::Widget::wasClicked(editor.focusButton_))
        focusEditorWorkarea(editor);
    if (editor.motionFocusDelay_ > 0 && --editor.motionFocusDelay_ == 0) {
        std::vector<vec3> points;
        for (const auto &part : editor.entityScene_.parts())
            appendEditorFocusBounds(editor.motionPreview_.part(part.id_), points);
        if (!focusEditorPoints(points))
            editor.motionFocusDelay_ = 1;
    }
    const auto action = editor.motionPanel_.poll();
    if (action == MotionPreviewAction::DONE ||
        (!editor.documentEscapeHandled_ &&
         IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED))) {
        IRCommand::getCommandManager().setKeyboardCaptured(true);
        stopMotionPreview(editor);
        return;
    }
    if (IRInput::checkKeyMouseButton(IRInput::kKeyButtonS, IRInput::PRESSED) &&
        IRInput::checkKeyMouseModifiers(IRInput::kModifierControl))
        beginDocumentSave(editor, IRInput::checkKeyMouseModifiers(IRInput::kModifierShift));
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    if (action == MotionPreviewAction::PLAY_PAUSE) {
        editor.motionPlaying_ = !editor.motionPlaying_;
        editor.motionElapsed_ = 0.0f;
        if (editor.motionPlaying_ && editor.motionPreview_.tick() == kMotionPreviewLastTick)
            editor.motionPreview_.seek(0);
    } else if (action == MotionPreviewAction::STEP) {
        editor.motionPlaying_ = false;
        editor.motionPreview_.seek(
            IRMath::min(editor.motionPreview_.tick() + 1, kMotionPreviewLastTick)
        );
    } else if (action == MotionPreviewAction::RESET) {
        editor.motionPlaying_ = false;
        editor.motionElapsed_ = 0.0f;
        editor.motionPreview_.seek(0);
    } else if (editor.motionPanel_.requestedTick() != editor.motionPreview_.tick()) {
        editor.motionPlaying_ = false;
        editor.motionElapsed_ = 0.0f;
        editor.motionPreview_.seek(editor.motionPanel_.requestedTick());
    }
    if (editor.motionPlaying_ && !editor.motionPanel_.scrubbing()) {
        editor.motionElapsed_ += static_cast<float>(IRTime::deltaTime(IRTime::Events::UPDATE)) *
                                 kMotionPreviewTicksPerSecond;
        const int elapsedTicks = static_cast<int>(editor.motionElapsed_);
        editor.motionElapsed_ -= static_cast<float>(elapsedTicks);
        editor.motionPreview_.seek(
            IRMath::min(editor.motionPreview_.tick() + elapsedTicks, kMotionPreviewLastTick)
        );
        if (editor.motionPreview_.tick() == kMotionPreviewLastTick)
            editor.motionPlaying_ = false;
    }
    editor.motionPanel_.update(editor.motionPreview_.tick(), editor.motionPlaying_);
}

void closeLodComparison(EditorState &editor) {
    if (!editor.lodPreview_.active())
        return;
    editor.lodPreviewPanel_.setVisible(false);
    editor.lodPreview_.stop();
    editor.widgetHideReasons_.removeEverywhere(HideReason::LOD_COMPARISON);
    editor.lodView_.restore();
    editor.documentStatus_ = "LOD comparison closed; authored parts unchanged.";
}

void prepareLodCapture(EditorState &editor) {
    const auto request = editor.lodCapture_.request();
    if (!request)
        return;
    editor.lodPreview_.setTier(request->tier_);
    IRRender::setCameraZoom(request->zoom_);
    editor.lodCaptureSettle_ = 3;
}

void openLodComparison(EditorState &editor) {
    if (!editor.entityScene_.active() || editor.entityScene_.parts().empty()) {
        editor.documentStatus_ = "Create a part before comparing its LODs.";
        return;
    }
    settleDocumentEdits(editor);
    closeLocalPartEdit(editor);
    stopMotionPreview(editor);
    setTransformMode(editor, false);
    hideSculptGhost(editor);
    editor.lodView_.capture();
    const auto offset = localEditStageOrigin(editor.entityScene_, ivec3(16));
    const auto result = editor.lodPreview_.begin(editor.entityScene_, offset);
    if (!result.ok_) {
        editor.documentStatus_ = result.error_;
        return;
    }
    std::vector<vec3> points;
    for (const auto &part : editor.entityScene_.parts())
        appendEditorFocusBounds(part.entity_, points);
    vec3 low = points.empty() ? vec3(0) : points.front();
    vec3 high = low;
    for (const auto point : points) {
        low = IRMath::min(low, point);
        high = IRMath::max(high, point);
    }
    editor.lodStageCenter_ = (low + high) * 0.5f + offset;
    editor.lodView_.focus(editor.lodStageCenter_);
    IRRender::setCameraVisualYaw(IRMath::degrees(editor.lodView_.yaw_));
    const auto &preview = editor.lodPreviewPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        editor.widgetHideReasons_.add(id, widget, HideReason::LOD_COMPARISON);
    });
    const auto viewport = IRRender::getViewport();
    const int width = IRMath::min(1024, viewport.x / 16 * 16);
    const int height = IRMath::min(768, viewport.y / 16 * 16);
    IRRender::setCameraZoom(16.0f);
    editor.lodStageView_.capture();
    bool clipped = false;
    for (const auto point : points) {
        const vec2 pixel = IRRender::windowPointsToFramebufferPx(
            vec2(IRRender::worldPos3DToMouseScreenPxExact(point + offset))
        );
        const vec2 delta = IRMath::abs(pixel - vec2(viewport) * 0.5f);
        clipped = clipped || delta.x >= width * 0.5f || delta.y >= height * 0.5f;
    }
    editor.lodCapture_.begin({width, height}, clipped);
    prepareLodCapture(editor);
}

void holdLodComparisonView(EditorState &editor) {
    if (!editor.lodPreview_.active())
        return;
    if (const auto request = editor.lodCapture_.request()) {
        editor.lodStageView_.restore();
        IRRender::setCameraZoom(request->zoom_);
    } else {
        editor.lodView_.restore();
    }
}

void captureLodComparison(EditorState &editor) {
    if (!editor.lodPreview_.active() || !editor.lodCapture_.request())
        return;
    if (editor.lodCaptureSettle_-- > 0)
        return;
    const auto request = *editor.lodCapture_.request();
    const auto origin = (IRRender::getViewport() - request.size_) / 2;
    auto image = IRRender::captureComparisonImage(origin, request.size_);
    if (!image || !editor.lodCapture_.accept(std::move(*image))) {
        closeLodComparison(editor);
        editor.documentStatus_ = "Could not capture LOD comparison.";
        return;
    }
    if (editor.lodCapture_.complete()) {
        const vec2 pixelScale = IRRender::windowPointsToFramebufferPx(
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(128))) -
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(0)))
                                ) /
                                128.0f;
        const int scale = IRMath::roundHalfUp(pixelScale.x);
        if (scale < 1 || IRMath::abs(pixelScale.x - scale) > 0.001f ||
            IRMath::abs(pixelScale.y - scale) > 0.001f ||
            !editor.lodPreviewPanel_.setImages(editor.lodCapture_, scale)) {
            closeLodComparison(editor);
            editor.documentStatus_ =
                "LOD native-size comparison requires uniform integer UI scale.";
            return;
        }
        editor.lodPreviewPanel_.setVisible(true);
        editor.lodView_.restore();
    } else
        prepareLodCapture(editor);
}

void updateLodComparison(EditorState &editor) {
    if (documentInteractionBlocked(editor) || editor.motionPreview_.active())
        return;
    if (IRPrefab::Widget::wasClicked(editor.lodCompareButton_))
        openLodComparison(editor);
    if (!editor.lodPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            editor.lodCompareButton_,
            !editor.entityScene_.active() || editor.entityScene_.parts().empty()
        );
        return;
    }
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    editor.lodPreviewPanel_.updateSelection();
    const auto action = editor.lodPreviewPanel_.poll();
    if (action == LodComparisonAction::DONE ||
        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED)) {
        closeLodComparison(editor);
    } else if (action == LodComparisonAction::REFRESH) {
        closeLodComparison(editor);
        openLodComparison(editor);
    } else if (action == LodComparisonAction::DERIVE) {
        const auto *source = editor.entityScene_.selectedPart();
        const auto derived =
            source ? deriveLodPart(
                         editor.entityScene_,
                         source->id_,
                         static_cast<IRRender::LodLevel>(editor.lodPreviewPanel_.selectedTier())
                     )
                   : std::nullopt;
        closeLodComparison(editor);
        if (!derived)
            return;
        const auto restored =
            restoreDerivedLodPart(editor.entityScene_, editor.moduleHost_.script(), *derived);
        if (!restored.ok()) {
            editor.documentStatus_ = restored.error_;
            return;
        }
        commitPartCreation(editor, {restored.entity_});
        editor.documentStatus_ =
            derived->overlapsSourceBand_
                ? "LOD copy created. Source also uses this tier: narrow its band before editing."
                : "LOD copy created at the same size and origin. Edit this tier independently.";
    }
}

IRSystem::SystemId createMotionPreviewSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorMotionPreview",
        []() {},
        [&editor]() {
            updateLodComparison(editor);
            updateMotionPreview(editor);
        }
    );
}

IRSystem::SystemId createLodStableViewSystem(EditorState &editor) {
    return IRSystem::createFrameSystem("EditorLodStableView", [&editor]() {
        holdLodComparisonView(editor);
    });
}

IRSystem::SystemId createLodCaptureSystem(EditorState &editor) {
    return IRSystem::createFrameSystem("EditorLodCapture", [&editor]() {
        captureLodComparison(editor);
    });
}

IRSystem::SystemId createShadowProfileSystem(EditorState &editor) {
    return IRSystem::createFrameSystem("EditorShadowProfile", [&editor]() {
        if (++editor.profileFramesSeen_ < editor.profileFrames_)
            return;
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto fingerprint = authoredVoxelFingerprint(set);
        const float yawError = IRMath::abs(
            IRMath::wrapAnglePi(
                IRPrefab::Camera::getYaw() - IRMath::radians(editor.profileYawDegrees_)
            )
        );
        editor.profileFailed_ = fingerprint != editor.shadowRotationFingerprint_ ||
                                fingerprint.active_ != 219 || yawError > 0.0002f ||
                                IRRender::getCameraZoom() != vec2(editor.profileZoom_) ||
                                IRRender::getCameraPosition2DIso() != vec2(0.0f) ||
                                !IRRender::getSunShadowsEnabled() || IRRender::getAOEnabled();
        IR_LOG_INFO(
            "EDITOR-SHADOW-PROFILE complete frames={} unchanged={}",
            editor.profileFramesSeen_,
            editor.profileFailed_ ? 0 : 1
        );
        IRWindow::closeWindow();
    });
}

} // namespace IRVoxelEditor

static_assert(sizeof(int) >= 4, "editor build probe");
