#include "session_checks.hpp"

#include "../document/document.hpp"
#include "../editor_operations.hpp"
#include "../panels/panels.hpp"

#include <irreden/voxel/components/component_joint_name.hpp>

#include <map>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor {

void prepareLodWorkflowShot(EditorState &editor) {
    if (editor.lodWorkflowPrepared_)
        return;
    editor.lodWorkflowPrepared_ = true;
    editor.editableVoxelSet_ = prepareLodWorkflow(editor.entityScene_);
    editor.entitySceneMode_ = true;
    selectEditorPart(editor, 0, false);
    editor.workspace_ = Workspace::ASSEMBLE;
    setTransformMode(editor, false);
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
    IRPrefab::Undo::clear();
}

void prepareArrayWorkflow(EditorState &editor, int shotIndex) {
    if (editor.arrayWorkflowShot_ == shotIndex)
        return;
    editor.arrayWorkflowShot_ = shotIndex;
    if (shotIndex % Session::kArrayWorkflowPhaseCount != 0)
        return;
    editor.arrayPreview_.clear();
    editor.arrayPreviewEnabled_ = false;
    IRPrefab::Undo::clear();
    editor.entityScene_.begin();
    editor.entitySceneMode_ = true;
    const auto entity =
        editor.entityScene_
            .addVoxelPart(ivec3(2, 1, 1), vec3(0), EntityAnchor::CENTER, Color{220, 100, 60, 255});
    editor.editableVoxelSet_ = entity;
    selectEditorPart(editor, 0, false);
    editor.workspace_ = Workspace::ASSEMBLE;
    setTransformMode(editor, false);
    IRPrefab::Widget::setSliderValue(editor.arrayCountSlider_, 2);
    IRPrefab::Widget::setSliderValue(editor.arrayDistanceSlider_, 4);
    IRPrefab::Widget::setSliderValue(editor.arrayStepYSlider_, 0);
    IRPrefab::Widget::setSliderValue(editor.arrayStepZSlider_, 0);
    IRPrefab::Widget::setSliderValue(editor.arrayYawSlider_, 0);
    IREntity::getComponent<C_WidgetCheckbox>(editor.arrayPreviewToggle_).checked_ = false;
    editor.sculpt_.showGrid_ = true;
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
    IRPrefab::Undo::clear();
}

void prepareRegionTools(EditorState &editor, int shotIndex) {
    if (shotIndex < 20 || editor.regionForeign_ != IREntity::kNullEntity)
        return;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
    const ivec3 size = set.size_;
    const vec3 origin = vec3(voxelSetCellOrigin(set, world));
    editor.regionForeign_ = IREntity::createEntity(
        C_LocalTransform{origin + vec3(0, 0, size.z - 3)},
        C_VoxelSetNew{ivec3(size.x, size.y, 1), Color{60, 120, 220, 255}}
    );
    editor.regionForeignFingerprint_ =
        authoredVoxelFingerprint(IREntity::getComponent<C_VoxelSetNew>(editor.regionForeign_));
}

void prepareShapesErase(EditorState &editor) {
    if (editor.shapeEraseWorkflow_.selected_ != IREntity::kNullEntity)
        return;
    editor.editableVoxelSet_ =
        Session::seedShapeEraseWorkflow(editor.shapeEraseWorkflow_, editor.entityScene_);
    editor.entitySceneMode_ = true;
    selectEditorPart(editor, 0, false);
    setTransformMode(editor, false);
    editor.sculpt_.tool_ = SculptTool::BRUSH;
    editor.eraseMode_ = false;
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
}

vec2 resolveWorkspaceAim(const EditorState &editor, vec2 point) {
    if (point.x != -1.0f)
        return point;
    IREntity::EntityId widget = IREntity::kNullEntity;
    const auto kind = static_cast<Session::WorkspaceAim>(static_cast<int>(point.y));
    if (kind <= Session::WorkspaceAim::GRID_PLUS)
        widget = editor.partDimensions_[0].widgets()[static_cast<std::size_t>(kind)];
    else if (kind == Session::WorkspaceAim::PALETTE_TITLE)
        widget = editor.paletteUi_.panel();
    else if (kind == Session::WorkspaceAim::PALETTE_SWATCH)
        widget = editor.paletteUi_.swatches()[4];
    else if (kind >= Session::WorkspaceAim::WORKSPACE_TAB)
        widget = editor.workspaceButtons_.at(
            static_cast<std::size_t>(kind) -
            static_cast<std::size_t>(Session::WorkspaceAim::WORKSPACE_TAB)
        );
    else
        widget = editor.resetLayoutButton_;
    const auto pos = IREntity::getComponent<C_GuiPosition>(widget).pos_;
    const auto size = IREntity::getComponent<C_Widget>(widget).size_;
    return vec2(pos) +
           (kind == Session::WorkspaceAim::PALETTE_TITLE ? vec2(30, 6) : vec2(size) * 0.5f);
}

namespace Session {

namespace {

std::string joinedKeys(const IRCommand::ActionInfo &info) {
    std::string keys;
    for (const IRCommand::KeyChord &chord : info.chords_)
        keys += (keys.empty() ? "" : " ") + IRCommand::chordToken(chord);
    return keys;
}

// Panels and labels are surfaces, not actionable controls.
bool auditEditorActions(const EditorState &editor, std::string &actual) {
    std::map<std::string, std::vector<std::string>> sections;
    for (const auto &[widget, id] : IRPrefab::Widget::actionWidgets()) {
        const auto info = IRCommand::actions().findAction(id);
        sections[info ? info->section_ : "UNREGISTERED"].push_back(info ? info->label_ : id);
    }
    std::vector<IREntity::EntityId> required(
        editor.sculpt_.buttons_.begin(),
        editor.sculpt_.buttons_.end()
    );
    required
        .insert(required.end(), editor.workspaceButtons_.begin(), editor.workspaceButtons_.end());
    required.push_back(editor.localEditButton_);
    required.push_back(editor.focusButton_);
    for (const auto &dimension : editor.partDimensions_) {
        const auto widgets = dimension.widgets();
        required.insert(required.end(), widgets.begin(), widgets.end());
    }
    int unbound = 0;
    for (const IREntity::EntityId widget : required) {
        if (widget == IREntity::kNullEntity ||
            !IREntity::getComponentOptional<IRComponents::C_WidgetAction>(widget))
            ++unbound;
    }
    int otherControls = 0;
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (widget.kind_ == IRComponents::WidgetKind::PANEL ||
            widget.kind_ == IRComponents::WidgetKind::LABEL ||
            !IREntity::getComponentOptional<IRComponents::C_WidgetState>(id) ||
            IREntity::getComponentOptional<IRComponents::C_WidgetAction>(id))
            return;
        ++otherControls;
    });
    const bool steps = IRCommand::actions().isRegistered(kPartSizeIncreaseActions[0].id_) &&
                       IRCommand::actions().isRegistered(kPartSizeDecreaseActions[0].id_);
    for (const auto &[section, labels] : sections) {
        actual += section + "[";
        for (std::size_t i = 0; i < labels.size(); ++i)
            actual += (i == 0 ? "" : ",") + labels[i];
        actual += "] ";
    }
    actual += "required_unbound=" + std::to_string(unbound) +
              " other_controls_unbound=" + std::to_string(otherControls) +
              (steps ? " steps=registered" : " steps=missing");
    return unbound == 0 && steps && sections.contains("TOOLS") && sections.contains("VIEW") &&
           sections.contains("PART SIZE") && sections.contains("WORKSPACES");
}

} // namespace

bool evaluateActionCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ActionCheck>(context);
    const auto info = IRCommand::actions().findAction(check.actionId_);
    switch (check.kind_) {
    case ActionCheckKind::KEYS:
        actual = info ? joinedKeys(*info) : "<unregistered>";
        return info && actual == check.text_;
    case ActionCheckKind::RUNS: {
        const auto found = editor.editorActionRuns_.find(check.actionId_);
        const int runs = found == editor.editorActionRuns_.end() ? 0 : found->second;
        actual = std::to_string(runs);
        return runs == check.expected_;
    }
    case ActionCheckKind::BADGE: {
        const IREntity::EntityId widget = IRPrefab::Widget::actionWidget(check.actionId_);
        const auto hotkey =
            widget == IREntity::kNullEntity
                ? std::nullopt
                : IREntity::getComponentOptional<IRComponents::C_WidgetHotkey>(widget);
        actual = hotkey ? (*hotkey)->hint_ : "<no widget>";
        return hotkey && (*hotkey)->hint_ == check.text_ && IRPrefab::Widget::hintsVisible();
    }
    case ActionCheckKind::LISTED: {
        for (const std::string &id : IRPrefab::ActionsWindow::listedActionIds())
            actual += (actual.empty() ? "" : ",") + id;
        return actual == check.text_;
    }
    case ActionCheckKind::ROW_CONTAINS: {
        const auto ids = IRPrefab::ActionsWindow::listedActionIds();
        const auto rows = IRPrefab::ActionsWindow::listedRowText();
        for (std::size_t i = 0; i < ids.size() && i < rows.size(); ++i) {
            if (ids[i] == check.actionId_) {
                actual = rows[i];
                return actual.find(check.text_) != std::string::npos;
            }
        }
        actual = "<not listed>";
        return false;
    }
    case ActionCheckKind::STATUS:
        actual = IRPrefab::ActionsWindow::statusText();
        return actual.find(check.text_) != std::string::npos;
    case ActionCheckKind::WINDOW_OPEN:
        actual = IRPrefab::ActionsWindow::isOpen() ? "1" : "0";
        return (IRPrefab::ActionsWindow::isOpen() ? 1 : 0) == check.expected_;
    case ActionCheckKind::AUDIT:
        return auditEditorActions(editor, actual);
    }
    return false;
}

bool evaluateLodWorkflowCheck(const void *context, std::string &actual) {
    const auto [editor, phase] = boundCheck<int>(context);
    return editor.lodWorkflow_.evaluate(
        phase,
        editor.entityScene_,
        editor.lodCapture_,
        editor.lodPreviewPanel_,
        editor.lodPreview_.active(),
        actual
    );
}

bool evaluateArrayWorkflowCheck(const void *context, std::string &actual) {
    const auto [editor, phase] = boundCheck<int>(context);
    return editor.arrayWorkflow_.evaluate(
        phase,
        editor.entityScene_,
        editor.arrayPreview_,
        editor.arrayPreviewEnabled_,
        IRMath::roundHalfUp(IRPrefab::Widget::sliderValue(editor.arrayCountSlider_)),
        IRPrefab::Widget::sliderValue(editor.arrayDistanceSlider_),
        IRPrefab::Undo::canUndo(),
        actual
    );
}

bool evaluatePaletteWorkflowCheck(const void *context, std::string &actual) {
    const auto [editor, phase] = boundCheck<int>(context);
    return checkPaletteWorkflow(
        phase,
        editor.palette_,
        editor.activeSwatchIdx_,
        IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_),
        actual
    );
}

bool evaluateWorkspaceControlCheck(const void *context, std::string &actual) {
    using Check = WorkspaceCheck;
    const auto [editor, check] = boundCheck<Check>(context);
    const auto entity = editor.editableVoxelSet_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
    const auto active = authoredVoxelFingerprint(set).active_;
    auto &docks = editor.docks_;
    const auto palette = editor.paletteUi_.panel();
    const auto swatch = editor.paletteUi_.swatches()[4];
    const auto livePos = [](IREntity::EntityId id) {
        return IREntity::getComponent<C_GuiPosition>(id).pos_;
    };
    const auto paletteAt = [&](ivec2 pos) {
        return docks.position("palette") == pos && livePos(palette) == pos &&
               livePos(swatch) ==
                   paletteSwatchPos(4) + pos - kPalettePanelPos + docks.contentOffset("palette");
    };
    const auto paletteNearTarget = [&]() {
        const auto pos = livePos(palette);
        const auto difference = IRMath::abs(pos - kMovedPalette);
        return difference.x <= 1 && difference.y <= 1 && paletteAt(pos);
    };
    const auto count = editor.shortcutHints_.lastBadgeCount();
    const auto overFloor = pickEditablePlane(entity, 2, set.size_.z - 1, 0.5f);
    bool ok = active == (check == Check::EXPOSED_FLOOR || check == Check::SAVE_LAYOUT ? 1u : 0u);
    switch (check) {
    case Check::HELP:
        ok = ok && IRPrefab::HelpOverlay::isVisible() &&
             IRPrefab::HelpOverlay::lastGlyphCommandCount() > 0 &&
             IRPrefab::HoverHelp::state().idleHint_.empty() &&
             evaluateChordOverlayRows(context, actual);
        break;
    case Check::HELP_BLOCKS:
        ok =
            ok && IRPrefab::HelpOverlay::isVisible() && editor.sculpt_.tool_ == SculptTool::BRUSH &&
            IRMath::length(IRRender::getCameraPosition2DIso()) < 0.001f &&
            IRMath::abs(IRMath::wrapAnglePi(IRPrefab::Camera::getYaw() - workspaceControlsYaw(1))) <
                0.001f;
        break;
    case Check::CLOSE_HELP:
        ok = ok && !IRPrefab::HelpOverlay::isVisible() &&
             IRPrefab::HelpOverlay::lastGlyphCommandCount() == 0;
        break;
    case Check::CAPTURE_TEXT:
        ok = ok && editor.sculpt_.tool_ == SculptTool::BRUSH &&
             !IRPrefab::HelpOverlay::isVisible() &&
             IRPrefab::Widget::focusedWidget() != IREntity::kNullEntity;
        break;
    case Check::PICKER_KEY:
        ok = ok && editor.sculpt_.tool_ == SculptTool::PICKER;
        break;
    case Check::HINTS: {
        std::vector<IRPrefab::GuiRect> seen;
        const IRPrefab::GuiRect canvas{{0, 0}, IRPrefab::Layout::guiCanvasSize()};
        ok = ok && count >= 7 && IRPrefab::HoverHelp::currentText().ends_with(kShortcutBadgeHelp);
        for (int button : {0, 1, 2, 9, 10, 11, 4}) {
            const auto badge = editor.shortcutHints_.lastBadge(editor.sculpt_.buttons_[button]);
            if (!badge || !IRPrefab::contains(canvas, *badge)) {
                ok = false;
                break;
            }
            for (const auto &prior : seen)
                ok = ok && !IRPrefab::intersects(prior, *badge);
            seen.push_back(*badge);
        }
        break;
    }
    case Check::ORBIT:
        ok = ok && IRMath::abs(
                       IRMath::wrapAnglePi(IRPrefab::Camera::getYaw() - workspaceControlsYaw(6))
                   ) > 0.01f;
        break;
    case Check::RELEASE:
        ok = ok && count == 0;
        break;
    case Check::GRID_MINUS:
    case Check::GRID_FIELD:
    case Check::GRID_PLUS: {
        const auto text = IRPrefab::HoverHelp::currentText();
        actual = text;
        const auto &action = check == Check::GRID_MINUS  ? kPartSizeDecreaseActions[0]
                             : check == Check::GRID_PLUS ? kPartSizeIncreaseActions[0]
                                                         : kPartSizeFocusActions[0];
        ok = ok && text == action.description_;
        break;
    }
    case Check::SAVE_LAYOUT:
    case Check::RESTORED:
    case Check::MOVE_DOCK:
        ok = ok && paletteNearTarget();
        break;
    case Check::RESTORED_SWATCH:
    case Check::MOVED_SWATCH:
        ok = ok && overFloor && paletteNearTarget() && editor.activeSwatchIdx_ == 4;
        break;
    case Check::UI_ORBIT:
    case Check::UI_PAN:
    case Check::UI_MIDDLE:
    case Check::SCROLL_OVER_DOCK:
        ok = ok && IRMath::length(IRRender::getCameraPosition2DIso()) < 0.001f && overFloor &&
             IRMath::abs(
                 IRMath::wrapAnglePi(IRPrefab::Camera::getYaw() - workspaceControlsYaw(11))
             ) < 0.001f;
        break;
    case Check::RESTORE: {
        const auto saved = livePos(palette);
        const bool wasPlaced = paletteNearTarget();
        docks.reset(false);
        ok = ok && wasPlaced && paletteAt(kPalettePanelPos) && docks.load() && paletteAt(saved);
        break;
    }
    case Check::SNAP: {
        const auto pos = livePos(palette);
        const auto canvas = IRPrefab::Layout::guiCanvasSize();
        const auto size = IREntity::getComponent<C_Widget>(palette).size_;
        ok = ok && paletteAt(pos) && pos.x + size.x == canvas.x - 4 &&
             IRPrefab::contains({{0, 0}, canvas}, {pos, size});
        break;
    }
    case Check::RESET:
        ok = ok && paletteAt(kPalettePanelPos);
        break;
    case Check::EXPOSED_FLOOR: {
        if (!overFloor) {
            ok = false;
            break;
        }
        const auto index = IRMath::index3DtoIndex1D(*overFloor, set.size_);
        ok = ok &&
             set.authoredRecords()[index].color_.toPackedRGBA() ==
                 kPaletteColors[4].toPackedRGBA() &&
             IRPrefab::Undo::canUndo();
        break;
    }
    }
    actual += " active=" + std::to_string(active) + " hints=" + std::to_string(count) +
              " paletteX=" + std::to_string(livePos(palette).x) +
              " paletteY=" + std::to_string(livePos(palette).y) +
              " swatch=" + std::to_string(editor.activeSwatchIdx_) +
              " floor=" + std::to_string(overFloor.has_value()) +
              " yaw=" + std::to_string(IRPrefab::Camera::getYaw());
    return ok;
}

bool evaluateShapeGestureCheck(const void *context, std::string &actual) {
    using Shot = ShapeGestureShot;
    const auto [editor, shot] = boundCheck<Shot>(context);
    const auto &parts = editor.entityScene_.parts();
    const auto &placement = editor.shapePlacement_;
    const auto proposal = placement.proposal();
    const auto stampLower = [](ivec3 anchor) { return anchor - ivec3(1, 1, 17); };
    const auto preview = [&](PrimitiveShape shape, ivec3 lower, ivec3 size) {
        return proposal && proposal->shape_ == shape && proposal->lower_ == lower &&
               proposal->size_ == size;
    };
    const auto partMatches = [&](std::size_t index, ivec3 lower, ivec3 size, bool solid) {
        if (index >= parts.size() || parts[index].kind_ != EditorPartKind::VOXEL_SET)
            return false;
        const auto entity = parts[index].entity_;
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
        const auto &world = IREntity::getComponent<C_WorldTransform>(entity);
        const auto records = set.authoredRecords();
        const auto color = kPaletteColors[2];
        return set.size_ == size && voxelSetCellOrigin(set, world) == lower &&
               std::all_of(records.begin(), records.end(), [&](const auto &record) {
                   return solid ? record.color_.toPackedRGBA() == color.toPackedRGBA()
                                : record.color_.alpha_ == 0;
               });
    };
    const auto stamp = [&](std::size_t index, ivec3 anchor) {
        return partMatches(index, stampLower(anchor), {2, 2, 17}, true);
    };
    const auto dragSize = ivec3(4, 3, 4);
    const auto dragLower = kStampStart - ivec3(0, 0, 3);
    bool ok = false;
    switch (shot) {
    case Shot::STAMP_HOVER:
        ok = parts.empty() && !IRPrefab::Undo::canUndo() &&
             preview(PrimitiveShape::CUBE, stampLower(kStampStart), {2, 2, 17});
        break;
    case Shot::STAMP_FIRST:
    case Shot::UNDO_REPEAT:
        ok = parts.size() == 1 && stamp(0, kStampStart);
        break;
    case Shot::STAMP_REPEAT:
        ok = parts.size() == 2 && stamp(0, kStampStart) && stamp(1, kStampRepeat);
        break;
    case Shot::FOOTPRINT:
        ok = parts.empty() && placement.phase() == ShapePlacementPhase::FOOTPRINT &&
             preview(PrimitiveShape::CUBE, kStampStart, {4, 3, 1});
        break;
    case Shot::HEIGHT:
        ok = parts.empty() && placement.phase() == ShapePlacementPhase::HEIGHT &&
             preview(PrimitiveShape::CUBE, dragLower, dragSize);
        break;
    case Shot::DRAG_COMMIT:
        ok = parts.size() == 1 && partMatches(0, dragLower, dragSize, true);
        break;
    case Shot::UNDO_DRAG:
    case Shot::CANCEL_HEIGHT:
    case Shot::CANCEL_RADIAL:
        ok = parts.empty() && !IRPrefab::Undo::canUndo() &&
             placement.phase() == ShapePlacementPhase::HOVER;
        break;
    case Shot::RADIAL:
        ok = parts.empty() && placement.phase() == ShapePlacementPhase::FOOTPRINT &&
             preview(PrimitiveShape::SPHERE, kStampStart - ivec3(2, 2, 0), {5, 5, 1});
        break;
    case Shot::PART_GRID: {
        const auto size = editor.editableSceneSize_ + ivec3(1, -1, 0);
        ok = parts.size() == 1 &&
             partMatches(0, IRMath::roundVec3HalfUp(deriveSceneOrigin(size)), size, false) &&
             nextPartSize(editor) == size + ivec3(0, 0, 1) && editor.document_.dirty() &&
             editor.document_.pendingAction() == DocumentAction::NEW_DOCUMENT;
        break;
    }
    case Shot::NEW_GRID: {
        const auto size = nextPartSize(editor);
        const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto floor = constructionPlane(editor.editableVoxelSet_);
        const vec3 center{
            size.x % 2 ? 0.0f : -0.5f,
            size.y % 2 ? 0.0f : -0.5f,
            kSeedGroundPlaneWorldZ + 0.5f
        };
        ok = !editor.entitySceneMode_ && parts.empty() && set && (*set)->size_ == size &&
             (*set)->recordCount() == static_cast<unsigned>(size.x * size.y * size.z) &&
             authoredVoxelFingerprint(**set).active_ == 0 && editor.editableSceneSize_ == size &&
             floor && floor->size_ == size && floor->center() == center &&
             !editor.document_.dirty() &&
             editor.document_.pendingAction() == DocumentAction::NONE &&
             !IRPrefab::Undo::canUndo() && !IRPrefab::Undo::canRedo();
        break;
    }
    }
    if (!parts.empty())
        ok = ok && editor.editableVoxelSet_ == editor.entityScene_.selectedEntity() &&
             IRPrefab::Undo::canUndo();
    actual = "parts=" + std::to_string(parts.size()) +
             " phase=" + std::to_string(static_cast<int>(placement.phase()));
    if (proposal) {
        for (int axis = 0; axis < 3; ++axis)
            actual += " axis" + std::to_string(axis) + "=" +
                      std::to_string(proposal->lower_[axis]) + "/" +
                      std::to_string(proposal->size_[axis]);
    }
    return ok;
}

bool evaluateShapesWorkflowCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ShapesWorkflowCheck>(context);
    const bool history =
        check.occupied_ == 0 ? IRPrefab::Undo::canRedo() : IRPrefab::Undo::canUndo();
    const bool editable =
        check.occupied_ == 0 || editor.editableVoxelSet_ == editor.entityScene_.selectedEntity();
    return shapesWorkflowMatches(editor.entityScene_, check, actual) && history && editable;
}

bool evaluateShapeEraseCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<ShapeEraseCheck>(context);
    return evaluateShapeEraseWorkflow(
        editor.shapeEraseWorkflow_,
        editor.entityScene_,
        editor.shapesPanel_,
        editor.shapePlacement_,
        &check,
        actual
    );
}

bool evaluateMaterialToolCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<MaterialToolCheck>(context);
    const auto phase = &check - kMaterialToolChecks.data();
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    bool ok = materialToolColorsMatch(set, check, actual);
    if (phase == 0)
        ok = ok && editor.sculpt_.tool_ == SculptTool::BUCKET && !IRPrefab::Undo::canUndo();
    if (phase == 1)
        ok = ok && editor.sculpt_.tool_ == SculptTool::BRUSH && !editor.eraseMode_;
    if (phase == 5 || phase == 6) {
        const auto rgb = editor.palette_.color(editor.activeSwatchIdx_);
        ok = ok && editor.sculpt_.tool_ == SculptTool::PAINT && editor.activeSwatchIdx_ == -1 &&
             rgb.red_ == kSampledWallColor.red_ && rgb.green_ == kSampledWallColor.green_ &&
             rgb.blue_ == kSampledWallColor.blue_ && editor.palette_.size() == kPaletteCount;
    }
    actual += " tool=" + std::to_string(static_cast<int>(editor.sculpt_.tool_)) +
              " swatch=" + std::to_string(editor.activeSwatchIdx_);
    return ok;
}

bool evaluateRegionToolCheck(const void *context, std::string &actual) {
    const auto [editor, shot] = boundCheck<int>(context);
    const int phase = shot % kRegionToolPhaseCount;
    const bool line = regionToolIsLine(shot);
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
    const ivec3 start = regionToolStart(set.size_);
    ivec3 end = regionToolEnd(set.size_);
    if (regionToolIsVertical(shot))
        end = start - ivec3(0, 0, 4);
    else if (line)
        end.y = start.y;
    bool cellsMatch = true;
    std::size_t occupied = 0;
    const auto records = set.authoredRecords();
    for (int z = 0; z < set.size_.z; ++z)
        for (int y = 0; y < set.size_.y; ++y)
            for (int x = 0; x < set.size_.x; ++x) {
                const bool active =
                    records[IRMath::index3DtoIndex1D({x, y, z}, set.size_)].color_.alpha_ != 0;
                occupied += active;
                const bool expected = phase == 2 && x >= start.x && x <= end.x && y >= start.y &&
                                      y <= end.y && z >= end.z && z <= start.z;
                cellsMatch = cellsMatch && active == expected;
            }
    bool preview = true;
    if (phase == 0 || phase == 1) {
        const ivec3 origin = voxelSetCellOrigin(set, world);
        const auto tip = phase == 0 ? start : end;
        const auto expected =
            fillGhostBox(origin + IRMath::min(start, tip), origin + IRMath::max(start, tip));
        preview = editor.fillTool_.ghostVisible_ &&
                  editor.fillTool_.ghostBox_.center_ == expected.center_ &&
                  editor.fillTool_.ghostBox_.params_ == expected.params_;
    }
    const bool dragging = editor.fillTool_.dragging_ == (phase == 1);
    const bool history = IRPrefab::Undo::canUndo() == (phase == 2);
    const bool tool = editor.sculpt_.tool_ == (line ? SculptTool::LINE : SculptTool::BOX);
    bool foreign = true;
    if (shot >= 20 && shot < 25) {
        foreign = editor.regionForeign_ != IREntity::kNullEntity &&
                  authoredVoxelFingerprint(
                      IREntity::getComponent<C_VoxelSetNew>(editor.regionForeign_)
                  ) == editor.regionForeignFingerprint_;
        if (phase == 0 || phase == 1) {
            const auto hit = pickEditable();
            foreign = foreign && hit && hit->entity_ == editor.regionForeign_;
        }
        if (phase == 1)
            foreign = foreign && editor.fillTool_.floorPlane_;
    }
    actual = "cells=" + std::to_string(occupied) + " exact=" + std::to_string(cellsMatch) +
             " tool=" + std::to_string(tool) + " foreign=" + std::to_string(foreign) +
             " preview=" + std::to_string(preview) +
             " dragging=" + std::to_string(editor.fillTool_.dragging_) +
             " undo=" + std::to_string(IRPrefab::Undo::canUndo()) +
             " yaw=" + std::to_string(IRPrefab::Camera::getYaw());
    return cellsMatch && preview && dragging && history && tool && foreign &&
           IRMath::abs(IRMath::wrapAnglePi(IRPrefab::Camera::getYaw() - regionToolYaw(shot))) <
               0.001f;
}

bool evaluateWorkareaFocusCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<WorkareaFocusCheck>(context);
    const auto area = visibleEditorWorkarea();
    const auto points = editorFocusPoints(editor);
    if (!area || points.empty()) {
        actual = "no clear workarea or selected bounds";
        return false;
    }
    const vec2 low(IRRender::guiTrixelToScreenPx(area->min_));
    const vec2 high(IRRender::guiTrixelToScreenPx(area->max_));
    bool contained = true;
    for (const auto point : points) {
        const vec2 screen(IRRender::worldPos3DToMouseScreenPxExact(point));
        contained = contained && screen.x >= low.x - 2.0f && screen.y >= low.y - 2.0f &&
                    screen.x <= high.x + 2.0f && screen.y <= high.y + 2.0f;
    }
    const bool turned = IRMath::abs(IRPrefab::Camera::getYaw()) > 0.1f;
    actual = "contained=" + std::to_string(contained) +
             " local=" + std::to_string(editor.localEdit_.active()) +
             " turned=" + std::to_string(turned);
    return contained && editor.localEdit_.active() == check.local_ && turned == check.turned_;
}

bool evaluateWorkspaceCheck(const void *context, std::string &actual) {
    const auto [editor, workspace] = boundCheck<int>(context);
    const bool all = workspace == 4;
    const bool palette = IRPrefab::Widget::isVisible(editor.palettePanel_);
    const bool hierarchy = IRPrefab::Widget::isVisible(editor.hierarchy_.panel());
    const bool bake = IRPrefab::Widget::isVisible(editor.bakePanel_);
    const bool animation = IRPrefab::Widget::isVisible(editor.animationPanel_);
    actual = "workspace=" + std::to_string(static_cast<int>(editor.workspace_)) +
             "; palette=" + std::to_string(palette) + "; hierarchy=" + std::to_string(hierarchy) +
             "; bake=" + std::to_string(bake) + "; animation=" + std::to_string(animation);
    return static_cast<int>(editor.workspace_) == workspace &&
           palette == (all || workspace == 0 || workspace == 2) &&
           hierarchy == (all || workspace == 1) && bake == (all || workspace == 2) &&
           animation == (all || workspace == 3);
}

// Passes when the bold heading face loaded and every titled panel draws its
// title in that face's 16 px strike on this frame's route. A face that failed to
// load or to resolve natively falls back to the theme face silently.
bool evaluatePanelTitlesNative(const void *context, std::string &actual) {
    const IRComponents::WidgetFont titleFont = boundEditor(context).panelTitleFont_;
    const auto &theme = IRPrefab::Widget::defaultTheme();
    const auto themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
    int titled = 0;
    std::string failed;
    IREntity::forEachComponent<IRComponents::C_WidgetPanel>(
        [&](IREntity::EntityId, const IRComponents::C_WidgetPanel &panel) {
            if (panel.title_.empty())
                return;
            ++titled;
            const auto spec = IRPrefab::Widget::detail::widgetTextSpec(
                themeText,
                IRRender::TextSize::LARGE,
                panel.font_
            );
            const bool bold16 = panel.font_.font_ == titleFont.font_ &&
                                panel.font_.sizePx_ == titleFont.sizePx_ &&
                                IRPrefab::Text::isNative(spec) && spec.font_ == titleFont.font_ &&
                                spec.native_.strike_->pixelSize_ == kPanelTitleSizePx;
            if (!bold16)
                failed += (failed.empty() ? "" : ",") + panel.title_;
        }
    );
    const bool loaded = titleFont.font_ != IRRender::kInvalidFontId;
    actual = "font_loaded=" + std::to_string(loaded) + " titled=" + std::to_string(titled) +
             " not_bold16=[" + failed + "]";
    return loaded && titled > 0 && failed.empty();
}

bool evaluateLocalCanvasCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<LocalCanvasCheck>(context);
    const auto *part = editor.entityScene_.findPart("part_1");
    const auto *parent = editor.entityScene_.findPart("part_0");
    if (!part || !parent) {
        actual = "source or parent missing";
        return false;
    }
    const auto expected = localCanvasChildTransform();
    const auto expectedParent = localCanvasParentTransform();
    const auto &local = IREntity::getComponent<C_LocalTransform>(part->entity_);
    const auto &parentLocal = IREntity::getComponent<C_LocalTransform>(parent->entity_);
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const auto records = set.authoredRecords();
    const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(ivec3(2, 2, 4), set.size_));
    const bool occupied = flat < records.size() && records[flat].color_.alpha_ != 0;
    const bool pose =
        IRMath::length(local.translation_ - expected.translation_) < 0.001f &&
        IRMath::length(local.rotation_ - expected.rotation_) < 0.001f &&
        IRMath::length(local.scale_ - expected.scale_) < 0.001f &&
        IRMath::length(parentLocal.translation_ - expectedParent.translation_) < 0.001f &&
        IRMath::length(parentLocal.rotation_ - expectedParent.rotation_) < 0.001f &&
        IRMath::length(parentLocal.scale_ - expectedParent.scale_) < 0.001f;
    const bool hierarchy = part->parentId_ == "part_0" &&
                           IREntity::getEntityManager().getParent(part->entity_) == parent->entity_;
    const bool mode = part->mode_ == RotationMode::DETACHED_REVOXELIZE &&
                      IREntity::getComponent<C_RotationMode>(part->entity_).mode_ == part->mode_ &&
                      IREntity::getComponentOptional<C_EntityCanvas>(part->entity_).has_value();
    actual = "editing=" + std::to_string(editor.localEdit_.active()) +
             " occupied=" + std::to_string(occupied) + " pose=" + std::to_string(pose) +
             " hierarchy=" + std::to_string(hierarchy) + " mode=" + std::to_string(mode);
    return editor.localEdit_.active() == check.editing_ && occupied == check.occupied_ && pose &&
           hierarchy && mode && set.anchor_ == EntityAnchor::CENTER;
}

bool evaluateMotionPreviewCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<MotionPreviewCheck>(context);
    const auto *parent = editor.entityScene_.findPart("part_0");
    const auto *child = editor.entityScene_.findPart("part_1");
    if (!parent || !child) {
        actual = "authored hierarchy missing";
        return false;
    }
    const auto samePose = [](const C_LocalTransform &first, const C_LocalTransform &second) {
        return IRMath::length(first.translation_ - second.translation_) < 0.001f &&
               IRMath::length(first.rotation_ - second.rotation_) < 0.001f &&
               IRMath::length(first.scale_ - second.scale_) < 0.001f;
    };
    const bool authored = samePose(
                              IREntity::getComponent<C_LocalTransform>(parent->entity_),
                              localCanvasParentTransform()
                          ) &&
                          samePose(
                              IREntity::getComponent<C_LocalTransform>(child->entity_),
                              localCanvasChildTransform()
                          );
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(child->entity_);
    const bool payload = set.anchor_ == EntityAnchor::CENTER &&
                         set.authoredRecords().size() == 125 &&
                         set.authoredRecords()[0].color_.alpha_ == 255;
    const bool hierarchy =
        child->parentId_ == "part_0" &&
        IREntity::getEntityManager().getParent(child->entity_) == parent->entity_;
    const bool mode = child->mode_ == RotationMode::DETACHED_REVOXELIZE &&
                      IREntity::getComponentOptional<C_EntityCanvas>(child->entity_).has_value();
    const auto &preview = editor.motionPreview_;
    bool clone = true;
    if (preview.active()) {
        const auto childCopy = preview.part("part_1");
        const auto expected = sampleSpinPreview(
            localCanvasChildTransform(),
            C_AutoSpin{vec3(0, 0, 1), 0.02f},
            preview.tick()
        );
        clone = childCopy != child->entity_ &&
                IREntity::getEntityManager().getParent(childCopy) == preview.part("part_0") &&
                IREntity::getComponentOptional<C_EntityCanvas>(childCopy).has_value() &&
                samePose(IREntity::getComponent<C_LocalTransform>(childCopy), expected);
    }
    const bool saved =
        !check.saved_ || (!editor.document_.dirty() && editor.document_.error().empty());
    const WorkareaFocusCheck framing{false, false};
    const SessionCheckBinding boundFraming{editor, &framing};
    std::string framingStatus;
    const bool framed =
        !check.checkFraming_ || evaluateWorkareaFocusCheck(&boundFraming, framingStatus);
    actual = "active=" + std::to_string(preview.active()) +
             " playing=" + std::to_string(editor.motionPlaying_) +
             " tick=" + std::to_string(preview.tick()) + " authored=" + std::to_string(authored) +
             " hierarchy=" + std::to_string(hierarchy) + " mode=" + std::to_string(mode) +
             " clone=" + std::to_string(clone) + " saved=" + std::to_string(saved) +
             " framed=" + std::to_string(framed);
    return preview.active() == check.active_ && editor.motionPlaying_ == check.playing_ &&
           preview.tick() >= check.minTick_ && preview.tick() <= check.maxTick_ && authored &&
           payload && hierarchy && mode && clone && saved && framed &&
           !documentInteractionBlocked(editor);
}

bool evaluateDocumentWorkflowCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<DocumentWorkflowCheck>(context);
    const auto &document = editor.document_;
    const bool pending = document.pendingAction() != DocumentAction::NONE;
    const bool overwrite = editor.overwriteTarget_.has_value();
    const bool animationControlsDisabled =
        IREntity::getComponent<C_Widget>(editor.scrubberSlider_).disabled_ &&
        IREntity::getComponent<C_Widget>(editor.fpsSlider_).disabled_ &&
        IREntity::getComponent<C_Widget>(editor.addFrameButton_).disabled_ &&
        IREntity::getComponent<C_Widget>(editor.duplicateFrameButton_).disabled_;
    bool occupied = false;
    if (editor.editableVoxelSet_ != IREntity::kNullEntity) {
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const auto records = set.authoredRecords();
        const auto flat = static_cast<std::size_t>(
            IRMath::index3DtoIndex1D(ivec3(3, 3, set.size_.z - 2), set.size_)
        );
        occupied = flat < records.size() && records[flat].color_.alpha_ != 0;
    }
    std::string jointName;
    bool jointNameMatches = check.jointName_ == nullptr;
    if (check.jointName_ && editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
        const auto &joints = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_).joints_;
        if (!joints.empty()) {
            const auto name = IREntity::getComponentOptional<C_JointName>(joints.front());
            if (name)
                jointName = (*name)->name_;
            jointNameMatches = name && jointName == check.jointName_;
        }
    }
    actual = "jointName=" + jointName + " name=" + document.location().baseName_ +
             " dirty=" + std::to_string(document.dirty()) + " pending=" + std::to_string(pending) +
             " overwrite=" + std::to_string(overwrite) + " occupied=" + std::to_string(occupied) +
             " entityMode=" + std::to_string(editor.entitySceneMode_) +
             " animationControlsDisabled=" + std::to_string(animationControlsDisabled) +
             " error=" + document.error();
    return jointNameMatches && editor.entitySceneMode_ == check.entityMode_ &&
           (!check.checkAnimationControls_ ||
            animationControlsDisabled == check.animationControlsDisabled_) &&
           document.location().baseName_ == check.name_ && document.dirty() == check.dirty_ &&
           pending == check.pending_ && overwrite == check.overwrite_ &&
           !document.error().empty() == check.error_ && occupied == check.occupied_;
}

bool evaluateAnimationBoundaryCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<AnimationBoundaryCheck>(context);
    const bool disabled = IREntity::getComponent<C_Widget>(editor.scrubberSlider_).disabled_ &&
                          IREntity::getComponent<C_Widget>(editor.fpsSlider_).disabled_ &&
                          IREntity::getComponent<C_Widget>(editor.addFrameButton_).disabled_ &&
                          IREntity::getComponent<C_Widget>(editor.duplicateFrameButton_).disabled_;
    const vec2 camera = IRRender::getCameraPosition2DIso();
    const bool stationary = IRMath::length(camera) < 0.001f;
    actual = "frames=" + std::to_string(editor.anim_.frameCount()) +
             " active=" + std::to_string(editor.anim_.activeFrame_) +
             " playing=" + std::to_string(editor.anim_.playing_) +
             " entity=" + std::to_string(editor.entitySceneMode_) +
             " controlsDisabled=" + std::to_string(disabled) +
             " cameraOffset=" + std::to_string(IRMath::length(camera));
    return editor.anim_.frameCount() == check.frames_ &&
           (check.active_ < 0 || editor.anim_.activeFrame_ == check.active_) &&
           editor.anim_.playing_ == check.playing_ &&
           editor.entitySceneMode_ == check.entityMode_ && disabled == check.entityMode_ &&
           stationary == check.cameraStationary_;
}

} // namespace Session

} // namespace IRVoxelEditor
