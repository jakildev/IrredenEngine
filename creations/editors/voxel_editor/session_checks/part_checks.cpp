#include "session_checks.hpp"

#include "../editor_operations.hpp"
#include "../panels/panels.hpp"
#include "../scene_io.hpp"

#include <irreden/render/systems/system_gizmo_drag.hpp>

#include <filesystem>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor::Session {

namespace {

// Process start on the filesystem clock: a session's manifest check accepts
// only a file written after it.
const std::filesystem::file_time_type g_runStartFileTime =
    std::filesystem::file_time_type::clock::now();

const EditorPart *sessionPart(EditorState &editor, int index, std::string &actual) {
    if (index < 0 || index >= static_cast<int>(editor.entityScene_.parts().size())) {
        actual = "part index out of range";
        return nullptr;
    }
    return &editor.entityScene_.parts()[static_cast<std::size_t>(index)];
}

// The binding of part @p partIndex and its recipe's index, or null with
// @p actual saying why.
const PartRecipeBinding *
partBindingFor(EditorState &editor, int partIndex, std::size_t &recipeIndex, std::string &actual) {
    const EditorPart *part = sessionPart(editor, partIndex, actual);
    if (part == nullptr)
        return nullptr;
    if (!part->recipeBinding_) {
        actual = "part has no recipe binding";
        return nullptr;
    }
    if (boundRecipe(editor, *part, recipeIndex) == nullptr) {
        actual = "bound recipe '" + part->recipeBinding_->recipe_ + "' is not registered";
        return nullptr;
    }
    return &*part->recipeBinding_;
}

} // namespace

bool evaluatePartTransformCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartTransformCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const vec3 translation = IREntity::getComponent<C_LocalTransform>(entity).translation_;
    const vec3 delta = translation - check.expected_;
    const bool equal = IRMath::abs(delta.x) <= check.tolerance_ &&
                       IRMath::abs(delta.y) <= check.tolerance_ &&
                       IRMath::abs(delta.z) <= check.tolerance_;
    actual = "translation=(" + std::to_string(translation.x) + "," + std::to_string(translation.y) +
             "," + std::to_string(translation.z) + ")";
    return equal == check.expectEqual_;
}

bool evaluatePartCountCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartCountCheck>(context);
    const int count = static_cast<int>(editor.entityScene_.parts().size());
    actual = "parts=" + std::to_string(count) + " want=" + std::to_string(check.expected_);
    return count == check.expected_;
}

bool evaluatePartIdCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartIdCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const std::string &id = part->id_;
    actual = "id=" + id + " want=" + check.expected_;
    return id == check.expected_;
}

bool evaluatePartAuthoredCountCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartAuthoredCountCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
    int count = 0;
    for (const C_Voxel &voxel : set.authoredRecords()) {
        if (voxel.color_.alpha_ != 0) {
            ++count;
        }
    }
    actual = "authored=" + std::to_string(count) + " want=" + std::to_string(check.expected_);
    return count == check.expected_;
}

bool evaluatePartClassMaskCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartClassMaskCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const RecipeClassMaskEntry *entry = nullptr;
    if (part->recipeBinding_) {
        const auto found = std::find_if(
            part->recipeBinding_->mask_.begin(),
            part->recipeBinding_->mask_.end(),
            [&](const auto &candidate) { return candidate.local_ == check.local_; }
        );
        if (found != part->recipeBinding_->mask_.end())
            entry = &*found;
    }
    const std::optional<std::string> observed =
        entry != nullptr ? std::optional<std::string>(entry->className_) : std::nullopt;
    actual = "class=" + observed.value_or("<none>") + " want=" + check.expected_.value_or("<none>");
    return observed == check.expected_;
}

bool evaluatePartEditableCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartEditableCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const bool editable = isEditable(entity);
    actual = "editable=" + std::string(editable ? "yes" : "no") +
             " want=" + (check.expected_ ? "yes" : "no");
    return editable == check.expected_;
}

bool evaluateCanvasCountCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<CanvasCountCheck>(context);
    const int count = IRPrefab::EntityCanvas::count();
    const int expected = editor.modePreviewBaseCanvasCount_ + check.expectedOffset_;
    actual = "canvases=" + std::to_string(count) + " want=" + std::to_string(expected);
    return count == expected;
}

bool evaluateRotationModeCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<RotationModeCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const RotationMode mode = IREntity::getComponent<C_RotationMode>(entity).mode_;
    bool canvasSizeMatches = part->canvasSize_ == IRMath::ivec2{0};
    if (IRPrefab::RotationMode::ownsEntityCanvas(mode)) {
        const auto canvas = IREntity::getComponentOptional<C_EntityCanvas>(entity);
        canvasSizeMatches = canvas && part->canvasSize_.x > 0 && part->canvasSize_.y > 0 &&
                            part->canvasSize_ == canvas.value()->canvasSize_;
    }
    actual = "mode=" + std::to_string(partModeRow(mode)) +
             " want=" + std::to_string(partModeRow(check.expected_)) +
             " stored_canvas=" + std::to_string(part->canvasSize_.x) + "x" +
             std::to_string(part->canvasSize_.y);
    return mode == check.expected_ && canvasSizeMatches;
}

bool evaluatePartAnchorCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartAnchorCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    if (part->kind_ != EditorPartKind::VOXEL_SET) {
        actual = "part is not a voxel set";
        return false;
    }
    const EntityAnchor anchor = IREntity::getComponent<C_VoxelSetNew>(part->entity_).anchor_;
    actual = "anchor=" + std::to_string(static_cast<int>(anchor)) +
             " want=" + std::to_string(static_cast<int>(check.expected_));
    return anchor == check.expected_;
}

bool evaluatePartYawCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartYawCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const vec4 rotation = IREntity::getComponent<C_LocalTransform>(entity).rotation_;
    constexpr float kTiltTolerance = 1e-4f;
    if (IRMath::abs(rotation.x) > kTiltTolerance || IRMath::abs(rotation.y) > kTiltTolerance) {
        actual = "rotation is not about z";
        return false;
    }
    const float yaw = IRMath::quatExtractZAngle(rotation);
    // degrees(1.0f) is the folded 180/pi ratio; degrees(x) multiplies first and
    // rounds differently.
    constexpr float kRatio = IRMath::degrees(1.0f);
    const float off = IRMath::wrapAnglePi(yaw - check.expectedDegrees_ / kRatio) * kRatio;
    actual = "yaw=" + std::to_string(IRMath::wrapAngleTwoPi(yaw) * kRatio) +
             " want=" + std::to_string(check.expectedDegrees_);
    return IRMath::abs(off) <= check.toleranceDegrees_;
}

bool evaluateGizmoDragCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<GizmoDragCheck>(context);
    const IREntity::EntityId handle =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(editor.gizmoDragSystem_)
            ->dragHandle_;
    const bool active = handle != IREntity::kNullEntity;
    actual = std::string(active ? "drag=" + std::to_string(handle) : "no-drag") +
             " transformMode=" + (editor.transformMode_ ? "ON" : "OFF");
    return active == check.expectActive_;
}

bool evaluateRecipeValueCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<RecipeValueCheck>(context);
    std::size_t recipeIndex = 0;
    const PartRecipeBinding *binding =
        partBindingFor(editor, check.partIndex_, recipeIndex, actual);
    if (binding == nullptr)
        return false;
    const ModuleRecipe &recipe = editor.moduleHost_.recipes()[recipeIndex];
    for (std::size_t i = 0; i < recipe.params_.size(); ++i) {
        if (recipe.params_[i].name_ != check.param_)
            continue;
        actual = recipe.name_ + "." + check.param_ + "=" + std::to_string(binding->values_[i]) +
                 " want=" + std::to_string(check.expected_);
        return IRMath::abs(binding->values_[i] - check.expected_) <= 1e-5f;
    }
    actual = "recipe '" + recipe.name_ + "' has no param '" + check.param_ + "'";
    return false;
}

bool evaluatePartRecipeMatchCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartRecipeMatchCheck>(context);
    std::size_t recipeIndex = 0;
    const PartRecipeBinding *binding =
        partBindingFor(editor, check.partIndex_, recipeIndex, actual);
    if (binding == nullptr)
        return false;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(
        editor.entityScene_.parts()[static_cast<std::size_t>(check.partIndex_)].entity_
    );
    std::vector<RecipeCell> cells;
    if (!evaluateRecipeCells(editor, recipeIndex, binding->values_, binding->mask_, set, cells)) {
        actual = "recipe evaluation failed";
        return false;
    }
    // A turned GRID part's span holds this frame's re-voxelized cells.
    const std::span<const C_Voxel> records = set.authoredRecords();
    std::vector<bool> expected(
        static_cast<std::size_t>(set.size_.x * set.size_.y * set.size_.z),
        false
    );
    for (const RecipeCell &cell : cells)
        expected[static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell.local_, set.size_))] = true;
    int filled = 0;
    std::optional<ivec3> differing;
    IRMath::iterateAABB(ivec3(0), set.size_ - ivec3(1), [&](int x, int y, int z) {
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(ivec3(x, y, z), set.size_));
        const bool occupied = flat < records.size() && records[flat].color_.alpha_ != 0;
        filled += occupied ? 1 : 0;
        if (occupied != expected[flat] && !differing)
            differing = ivec3(x, y, z);
    });
    if (differing) {
        const ivec3 cell = *differing;
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
        actual = "cell=(" + std::to_string(cell.x) + "," + std::to_string(cell.y) + "," +
                 std::to_string(cell.z) + ") recipe=" + (expected[flat] ? "yes" : "no");
        return false;
    }
    actual = "cells=" + std::to_string(filled);
    return true;
}

bool evaluatePartTurnAxisCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartTurnAxisCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const vec4 rotation = IREntity::getComponent<C_LocalTransform>(entity).rotation_;
    const vec3 imaginary(rotation.x, rotation.y, rotation.z);
    const float sinHalf = IRMath::length(imaginary);
    const float degrees =
        2.0f * IRMath::atan2(sinHalf, IRMath::abs(rotation.w)) * IRMath::degrees(1.0f);
    // The share of the turn's axis that lies along the expected one; 0 for
    // an unturned part, which has no axis.
    constexpr float kNoTurn = 1e-6f;
    const float along =
        sinHalf > kNoTurn ? IRMath::abs(IRMath::dot(imaginary, check.axis_)) / sinHalf : 0.0f;
    actual = "turn=" + std::to_string(degrees) + " along_axis=" + std::to_string(along) +
             " want_axis=(" + std::to_string(check.axis_.x) + "," + std::to_string(check.axis_.y) +
             "," + std::to_string(check.axis_.z) + ") min=" + std::to_string(check.minDegrees_);
    constexpr float kAxisTolerance = 1e-4f;
    return degrees >= check.minDegrees_ && along >= 1.0f - kAxisTolerance;
}

bool evaluatePartSpinCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartSpinCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const IREntity::EntityId entity = part->entity_;
    const auto spin = IREntity::getComponentOptional<C_AutoSpin>(entity);
    if (!spin) {
        actual = "no C_AutoSpin";
        return !check.expectEqual_;
    }
    const float rate = spin.value()->radiansPerFrame_;
    constexpr float kRateTolerance = 1e-6f;
    actual = "radiansPerFrame=" + std::to_string(rate) +
             (check.expectEqual_ ? " want=" : " want!=") + std::to_string(check.radiansPerFrame_);
    return (IRMath::abs(rate - check.radiansPerFrame_) <= kRateTolerance) == check.expectEqual_;
}

bool evaluatePartModeDropdownCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartModeDropdownCheck>(context);
    if (editor.partModeDropdown_ == IREntity::kNullEntity) {
        actual = "no mode dropdown";
        return false;
    }
    const int row = IRPrefab::Widget::dropdownSelectedIndex(editor.partModeDropdown_);
    const bool open = IRPrefab::Widget::isDropdownOpen(editor.partModeDropdown_);
    actual = "row=" + std::to_string(row) +
             " want=" + std::to_string(partModeRow(check.expected_)) +
             " open=" + (open ? "yes" : "no");
    return row == partModeRow(check.expected_) && !open;
}

bool evaluateEditorInputCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<EditorInputCheck>(context);
    int focusedTextInputs = 0;
    int tabCandidates = 0;
    IREntity::forEachComponent<C_HitBox2DGui>([&](IREntity::EntityId &id, C_HitBox2DGui &) {
        const auto &widget = IREntity::getComponent<C_Widget>(id);
        const auto &state = IREntity::getComponent<C_WidgetState>(id);
        if (widget.kind_ == WidgetKind::TEXT_INPUT && state.focused_) {
            ++focusedTextInputs;
        }
        if (IRPrefab::Widget::isTabFocusCandidate(widget)) {
            ++tabCandidates;
        }
    });

    const int selectedPart = editor.entityScene_.selectedIndex();
    if (check.kind_ == EditorInputCheckKind::SELECTED_PART_NO_TEXT_FOCUS ||
        check.kind_ == EditorInputCheckKind::TEXT_FOCUS_RELEASED) {
        actual = "selectedPart=" + std::to_string(selectedPart) +
                 " want=" + std::to_string(check.expectedPart_) +
                 " focusedTextInputs=" + std::to_string(focusedTextInputs);
        return selectedPart == check.expectedPart_ && focusedTextInputs == 0;
    }
    if (check.kind_ == EditorInputCheckKind::TEXT_CAPTURED_X) {
        const std::string &text = IRPrefab::Widget::textInputValue(editor.jointRenameInput_);
        actual = "text=\"" + text + "\" symmetryX=" + (editor.symmetry_.enableX_ ? "on" : "off") +
                 " focusedTextInputs=" + std::to_string(focusedTextInputs);
        return text.find('x') != std::string::npos && !editor.symmetry_.enableX_ &&
               focusedTextInputs == 1;
    }
    if (check.kind_ == EditorInputCheckKind::X_SYMMETRY_ENABLED) {
        actual = "symmetryX=" + std::string(editor.symmetry_.enableX_ ? "on" : "off") +
                 " selectedPart=" + std::to_string(selectedPart);
        return editor.symmetry_.enableX_ && selectedPart == check.expectedPart_;
    }

    actual = "walkPresses=" + std::to_string(kTabWalkPresses) +
             " tabCandidates=" + std::to_string(tabCandidates) +
             " focusedWidget=" + std::to_string(IRPrefab::Widget::focusedWidget());
    return kTabWalkPresses > tabCandidates &&
           IRPrefab::Widget::focusedWidget() == IREntity::kNullEntity;
}

// Reads one PartsListCheck against the PARTS list widget and the entity scene.
bool evaluatePartsListCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartsListCheck>(context);
    if (editor.partsList_ == IREntity::kNullEntity) {
        actual = "widget not built";
        return false;
    }
    const auto &list = IREntity::getComponent<C_WidgetList>(editor.partsList_);
    const int viewHeight = IREntity::getComponent<C_Widget>(editor.partsList_).size_.y;
    const int top = list.topIndex(viewHeight);
    const int rows = list.visibleRows(viewHeight);
    const int sceneSelected = editor.entityScene_.selectedIndex();
    actual = "listSelected=" + std::to_string(list.selectedIndex_) +
             " sceneSelected=" + std::to_string(sceneSelected) + " top=" + std::to_string(top) +
             " rows=" + std::to_string(rows);
    bool pass = true;
    if (check.expectedSelected_ >= 0) {
        actual += " wantSelected=" + std::to_string(check.expectedSelected_);
        pass = list.selectedIndex_ == check.expectedSelected_ &&
               sceneSelected == check.expectedSelected_ && list.selectedIndex_ >= top &&
               list.selectedIndex_ < top + rows;
    }
    if (check.expectedTop_ >= 0) {
        actual += " wantTop=" + std::to_string(check.expectedTop_);
        pass = pass && top == check.expectedTop_;
    }
    return pass;
}

bool evaluateCameraZoomCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<CameraZoomCheck>(context);
    const float zoom = IRRender::getCameraZoom().x;
    actual = "zoom=" + std::to_string(zoom) + (check.expectEqual_ ? " want=" : " wantNot=") +
             std::to_string(check.zoom_);
    return (IRMath::abs(zoom - check.zoom_) <= 0.001f) == check.expectEqual_;
}

// Reads one SliderCheck against the live ANIM panel widget it names — the
// positive fire for dragGuiSlider: a drag that missed the track never
// presses the widget, so its value stays put and this fails instead of
// quietly passing.
bool evaluateSliderCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<SliderCheck>(context);
    IREntity::EntityId widget = IREntity::kNullEntity;
    switch (check.target_) {
    case SliderTarget::FPS:
        widget = editor.fpsSlider_;
        break;
    case SliderTarget::SCRUBBER:
        widget = editor.scrubberSlider_;
        break;
    case SliderTarget::LOD_FINE:
        widget = editor.lodFineSlider_;
        break;
    case SliderTarget::LOD_COARSE:
        widget = editor.lodCoarseSlider_;
        break;
    case SliderTarget::LOD_TIER:
        widget = editor.lodTierSlider_;
        break;
    }
    if (widget == IREntity::kNullEntity) {
        actual = "widget not built";
        return false;
    }
    const float value = IRPrefab::Widget::sliderValue(widget);
    actual = "value=" + std::to_string(value);
    return IRMath::abs(value - check.expected_) <= check.tolerance_;
}

bool evaluatePartGateCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartGateCheck>(context);
    IREntity::EntityId entity = editor.entityScene_.previewEntity();
    if (check.partIndex_ != -1) {
        const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
        if (part == nullptr)
            return false;
        entity = part->entity_;
    }
    if (entity == IREntity::kNullEntity || !IREntity::entityExists(entity)) {
        actual = "target entity does not exist";
        return false;
    }
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    if (!set) {
        actual = "part has no voxel set";
        return false;
    }
    const bool gated = (*set)->lodCulled_;
    const auto pin = IREntity::getComponentOptional<C_LodTierOverride>(entity);
    const int pinnedTier = pin ? static_cast<int>((*pin)->tier_) : -1;
    actual = "band=[" + std::to_string(static_cast<int>((*set)->lodMax_)) + "," +
             std::to_string(static_cast<int>((*set)->lodMin_)) +
             "] gated=" + (gated ? "yes" : "no") + " pinned=" + std::to_string(pinnedTier) +
             " active=" + std::to_string(static_cast<int>(IRRender::getActiveLodLevel()));
    return gated == check.expectGated_ && pinnedTier == check.expectPinnedTier_;
}

bool evaluatePartExtentCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PartExtentCheck>(context);
    const EditorPart *part = sessionPart(editor, check.partIndex_, actual);
    if (part == nullptr)
        return false;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(part->entity_);
    if (!set) {
        actual = "part has no voxel set";
        return false;
    }
    const ivec3 size = (*set)->size_;
    actual = "extent=" + std::to_string(size.x) + "x" + std::to_string(size.y) + "x" +
             std::to_string(size.z);
    return size == check.expected_;
}

bool evaluateMirrorCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<MirrorCheck>(context);
    const auto axis = [](const char *name, bool enabled, float offset) {
        return std::string(name) + "=" +
               (enabled ? "on@" + std::to_string(offset) : std::string("off"));
    };
    actual = axis("x", editor.symmetry_.enableX_, editor.symmetry_.offsetX_) + " " +
             axis("y", editor.symmetry_.enableY_, editor.symmetry_.offsetY_) + " " +
             axis("z", editor.symmetry_.enableZ_, editor.symmetry_.offsetZ_);
    return mirrorPlanesMatch(editor.symmetry_, check.expected_);
}

bool evaluateLoftMaskCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<LoftMaskCheck>(context);
    const bool front = check.mask_ == LoftMask::XZ;
    const std::vector<bool> &mask = front ? editor.loftTool_.maskXZ_ : editor.loftTool_.maskYZ_;
    const int stride = front ? editor.editableSceneSize_.x : editor.editableSceneSize_.y;
    const std::size_t flat = static_cast<std::size_t>(check.cell_.x + check.cell_.y * stride);
    if (check.cell_.x < 0 || check.cell_.x >= stride || check.cell_.y < 0 || flat >= mask.size()) {
        actual = "cell outside the mask";
        return false;
    }
    const bool on = mask[flat];
    actual = std::string(front ? "XZ" : "YZ") + " cell=(" + std::to_string(check.cell_.x) + "," +
             std::to_string(check.cell_.y) + ") " + (on ? "on" : "off");
    return on == check.expectOn_;
}

bool evaluateManifestCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ManifestCheck>(context);
    const std::filesystem::path path =
        IRUtility::joinPath(std::string(kSceneSaveDir), std::string(kSceneBaseName), ".prefab.lua");
    std::error_code error;
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(path, error);
    if (error) {
        actual = "no manifest at " + path.string();
        return false;
    }
    if (written < g_runStartFileTime) {
        actual = "manifest predates this run";
        return false;
    }
    const std::optional<std::string> text = IRUtility::readFile(path);
    if (!text) {
        actual = "cannot read manifest at " + path.string();
        return false;
    }
    const bool found = text->find(check.text_) != std::string::npos;
    actual = std::string(found ? "found" : "missing") + " in " + path.string();
    return found == check.expectContains_;
}

bool evaluateComponentCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ComponentCheck>(context);
    for (const IRScript::LuaTypedComponentInfo &info :
         editor.moduleHost_.script().luaTypedComponents()) {
        if (info.name_ != check.componentName_)
            continue;
        actual = "component=" + info.name_ + " fields=" + std::to_string(info.fields_.size()) +
                 " want=" + std::to_string(check.fieldCount_);
        return static_cast<int>(info.fields_.size()) == check.fieldCount_;
    }
    actual = "component=" + check.componentName_ + " not enumerated";
    return false;
}

// Collects the label widgets positioned inside the docked panel's rectangle —
// the panel's build function places them, so there is no other handle to
// them — and passes when any of them reads check.label_.
bool evaluatePanelLabelCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PanelLabelCheck>(context);
    const std::vector<std::string> &names = editor.moduleHost_.panelNames();
    const auto it = std::find(names.begin(), names.end(), check.panelName_);
    const std::size_t index = static_cast<std::size_t>(it - names.begin());
    if (it == names.end() || index >= editor.dockedModulePanels_.size()) {
        actual = "panel=" + check.panelName_ + " not docked";
        return false;
    }
    const ivec2 lo = editor.dockedModulePanels_[index].pos_;
    const ivec2 hi = lo + kModulePanelSize;
    int labels = 0;
    bool found = false;
    std::string texts;
    IREntity::forEachComponent<C_WidgetLabel>([&](IREntity::EntityId &id, C_WidgetLabel &label) {
        const ivec2 pos = IREntity::getComponent<C_GuiPosition>(id).pos_;
        if (pos.x < lo.x || pos.y < lo.y || pos.x >= hi.x || pos.y >= hi.y)
            return;
        ++labels;
        found = found || label.text_ == check.label_;
        texts += (texts.empty() ? "\"" : ",\"") + label.text_ + "\"";
    });
    actual = "labels=" + std::to_string(labels) + " texts=[" + texts + "]";
    return found;
}

bool evaluateRecipePagerCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<RecipePagerCheck>(context);
    const bool present = editor.recipePageNextBtn_ != IREntity::kNullEntity;
    actual = std::string("recipe pager ") + (present ? "present" : "absent");
    return present == check.present_;
}

// Reads the component's field straight from the target's live entity row, so
// a reloaded scene is checked against what the manifest spawned, not against
// the panel's record of it.
bool evaluateComponentValueCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ComponentValueCheck>(context);
    const std::string where =
        "target=" + std::to_string(check.target_) + " " + check.component_ + "." + check.field_;
    const IREntity::EntityId entity = editor.entityScene_.targetEntity(check.target_);
    if (entity == IREntity::kNullEntity) {
        actual = where + " no-target";
        return false;
    }
    IRScript::LuaScript &script = editor.moduleHost_.script();
    const IRScript::LuaTypedComponentInfo *info =
        IRVoxelEditor::detail::findModuleComponent(script, check.component_);
    const sol::object row =
        info ? script.readLuaTypedComponent(entity, info->componentId_) : sol::object{};
    if (row.get_type() != sol::type::table) {
        actual = where + " absent";
        return !check.expected_.has_value();
    }
    if (!check.expected_) {
        actual = where + " attached";
        return false;
    }
    const auto field =
        std::find_if(info->fields_.begin(), info->fields_.end(), [&check](const auto &f) {
            return f.name_ == check.field_;
        });
    if (field == info->fields_.end()) {
        actual = where + " no-such-field";
        return false;
    }
    const ComponentFieldValue value =
        IRVoxelEditor::detail::fieldValueFromRow(field->type_, row.as<sol::table>()[check.field_]);
    actual = where + " value=" + formatFieldValue(value) +
             (check.expectEqual_ ? " want=" : " want!=") + formatFieldValue(*check.expected_);
    return (value == *check.expected_) == check.expectEqual_;
}

} // namespace IRVoxelEditor::Session
