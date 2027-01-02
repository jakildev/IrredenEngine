#include "tools.hpp"

#include "../document/document.hpp"
#include "../panels/panel_dependencies.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

IRSystem::SystemId createLoftRenderSystem(EditorState &editor) {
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
        [lrp, &editor]() {
            auto &loft = editor.loftTool_;
            loft.caption_ = {};
            if (!loft.active_ || !lrp->canvas_)
                return;
            loft.caption_ = "LOFT MASKS";
            const int sx = editor.editableSceneSize_.x;
            const int sy = editor.editableSceneSize_.y;
            const int sz = editor.editableSceneSize_.z;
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
                std::string(loft.caption_),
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
    return loftRenderSystem;
}

IRSystem::SystemId createLoftInputSystem(EditorState &editor) {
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
        [lip, &editor]() {
            if (IRVoxelEditor::authoringInteractionBlocked(editor) || !editor.loftTool_.active_)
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
            const bool shiftHeld = editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                                   IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
            const int sx = editor.editableSceneSize_.x;
            const int sy = editor.editableSceneSize_.y;
            const int sz = editor.editableSceneSize_.z;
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
                paintCell(editor.loftTool_.maskXZ_, *hit, sx);
                return;
            }
            if (auto hit = IRRender::hitTestGridCell(
                    mouseGui,
                    IRVoxelEditor::kLoftGridYZPos,
                    cell,
                    ivec2(sy, sz)
                )) {
                paintCell(editor.loftTool_.maskYZ_, *hit, sy);
                return;
            }

            // Click outside both grids — do not start a paint stroke.
            if (leftPressed)
                lip->painting_ = false;
        }
    );
    IRSystem::setSystemParams(loftInputSystem, std::move(loftInputData));
    return loftInputSystem;
}

IRSystem::SystemId createPlaceEraseSystem(EditorState &editor) {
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
        [&editor]() {
            IRVoxelEditor::updateWorkspaces(editor);
            const bool cameraOwnsGesture = IRVoxelEditor::updateCameraGestureOwnership(editor);
            if (cameraOwnsGesture || IRVoxelEditor::authoringInteractionBlocked(editor)) {
                editor.shapePlacement_.cancel();
                return;
            }
            IRVoxelEditor::updateSculptToolbar(editor);
            // All 3D editing is suppressed in loft mode — the loft input system
            // handles mouse events over the mask panels instead.
            if (editor.loftTool_.active_)
                return;

            IRVoxelEditor::updateHierarchyPanel(editor);
            if (editor.fillModeLabel_ != IREntity::kNullEntity) {
                std::string status;
                const bool shiftNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                const bool ctrlNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
                if (editor.eraseMode_) {
                    // Erase mode takes precedence over bone-paint — erasing uses
                    // no color, so the active bone is irrelevant while it is on.
                    status = ctrlNow ? "ERASE FACE" : (shiftNow ? "ERASE LINE" : "ERASE BOX");
                } else if (editor.bonePaint_.active_) {
                    status = "BONE";
                } else if (editor.classPaintMode_) {
                    const IRVoxelEditor::EditorPart *part = editor.entityScene_.selectedPart();
                    std::size_t recipeIndex = 0;
                    const IRVoxelEditor::ModuleRecipe *recipe =
                        part != nullptr ? IRVoxelEditor::boundRecipe(editor, *part, recipeIndex)
                                        : nullptr;
                    status =
                        recipe != nullptr && editor.activeSwatchIdx_ >= 0 &&
                                editor.activeSwatchIdx_ < static_cast<int>(recipe->classes_.size())
                            ? "CLASS " +
                                  recipe
                                      ->classes_[static_cast<std::size_t>(editor.activeSwatchIdx_)]
                            : "CLASS";
                } else {
                    status = ctrlNow ? "FACE" : (shiftNow ? "LINE" : "BOX");
                }
                if (!editor.bonePaint_.active_ && !editor.classPaintMode_ && !ctrlNow) {
                    if (editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH)
                        status = editor.eraseMode_ ? "ERASE BRUSH" : "ADD BRUSH";
                    else if (editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT)
                        status = "RECOLOR";
                    else if (editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE)
                        status = shiftNow ? "VERTICAL LINE" : "LINE";
                }
                if (!editor.bonePaint_.active_ && !editor.classPaintMode_) {
                    if (editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BUCKET)
                        status = "BUCKET";
                    else if (editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PICKER)
                        status = "PICKER";
                }
                if (editor.editableVoxelSet_ != IREntity::kNullEntity &&
                    !IRVoxelEditor::isEditable(editor.editableVoxelSet_))
                    status += " | PART NEEDS LOCAL EDIT VIEW";
                // I inverts the hit-face normal on every place gesture, so the
                // edit lands on the far side of the clicked face (below it, for
                // the -z face). Erase has no far side to invert onto.
                if (!editor.eraseMode_ && IRVoxelEditor::farSidePlacementHeld()) {
                    status += " BELOW";
                }
                const auto &sym = editor.symmetry_;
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
                if (editor.transformMode_) {
                    status = "TRANSFORM | " + status;
                }
                if (editor.shapesPanel_.visible())
                    status = std::string(editor.shapesPanel_.eraseMode() ? "ERASE " : "DRAW ") +
                             (editor.shapesPanel_.dragMode() ? "DRAG SHAPE" : "STAMP SHAPE");
                else if (!editor.sculpt_.feedback_.empty())
                    status += " | " + editor.sculpt_.feedback_;
                IRPrefab::Widget::setLabelText(editor.fillModeLabel_, std::move(status));
            }

            bool overWidget = IRVoxelEditor::cursorOverEditorUi(editor);

            // In transform mode a gizmo handle under the cursor owns the click,
            // the same way a widget does: GIZMO_DRAG starts its drag on this
            // press. Outside it the click passes through to the scene.
            overWidget =
                overWidget || (editor.transformMode_ && IRVoxelEditor::cursorOnGizmoHandle());

            if (editor.shapesPanel_.visible()) {
                IRVoxelEditor::updateShapePlacement(editor, overWidget);
                return;
            }
            editor.shapePlacement_.cancel();
            const bool inBoneMode = editor.bonePaint_.active_;
            const std::uint8_t placeBoneId =
                inBoneMode ? static_cast<std::uint8_t>(editor.bonePaint_.activeBoneIdx_)
                           : std::uint8_t{0};
            const Color placeColor =
                inBoneMode ? IRVoxelEditor::kBoneColors[editor.bonePaint_.activeBoneIdx_]
                           : editor.palette_.color(editor.activeSwatchIdx_);

            // Ctrl + left-click: face-fill (immediate, no drag).
            const bool ctrlDown = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
            // I: place on the far side of the hit face (editTargetCell). Read
            // live here; the drag path latches it at PRESS instead.
            const bool farSideDown = IRVoxelEditor::farSidePlacementHeld();
            const bool leftPressedNow =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
            const auto tool = editor.sculpt_.tool_;
            if ((tool == IRVoxelEditor::SculptTool::BUCKET ||
                 tool == IRVoxelEditor::SculptTool::PICKER) &&
                !editor.classPaintMode_ && !inBoneMode) {
                IRVoxelEditor::hideSculptGhost(editor);
                if (overWidget || !leftPressedNow || ctrlDown)
                    return;
                if (tool == IRVoxelEditor::SculptTool::BUCKET) {
                    IRVoxelEditor::fillOutlinedPlane(editor, placeColor);
                } else if (const auto color = IRVoxelEditor::pickSceneVoxelColor()) {
                    editor.paletteUi_
                        .selectSample(editor.palette_, editor.activeSwatchIdx_, *color);
                    editor.sculpt_.tool_ = IRVoxelEditor::SculptTool::PAINT;
                    editor.eraseMode_ = false;
                    editor.sculpt_.feedback_.clear();
                } else {
                    editor.sculpt_.feedback_ = "Click a visible voxel";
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
                    const bool erase = editor.eraseMode_;
                    const ivec3 faceStart = IRVoxelEditor::editTargetCell(*hit, erase, farSideDown);
                    IRVoxelEditor::applyFillFace(
                        editor,
                        hit->entity_,
                        set,
                        gpos,
                        faceStart,
                        hit->faceNormal_,
                        !erase,
                        placeColor,
                        placeBoneId
                    );
                    IRVoxelEditor::commitStroke(editor);
                }
                return;
            }

            if ((editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH ||
                 editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT) &&
                !editor.classPaintMode_ && !editor.bonePaint_.active_) {
                IRVoxelEditor::updateSculptBrush(
                    editor,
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

            const bool ordinaryRegion = !editor.classPaintMode_ && !editor.bonePaint_.active_;
            if (noCtrl && !overWidget && !editor.fillTool_.dragging_ && ordinaryRegion) {
                const auto target =
                    IRVoxelEditor::sculptTarget(editor, editor.eraseMode_, false, farSideDown);
                if (target)
                    IRVoxelEditor::updateGhostShape(editor, target->world_, target->world_, false);
                else
                    IRVoxelEditor::hideSculptGhost(editor);
            } else if (overWidget && !editor.fillTool_.dragging_) {
                IRVoxelEditor::hideSculptGhost(editor);
            }

            if (noCtrl && !overWidget && leftPressedNow) {
                const auto hit = IRVoxelEditor::pickEditable();
                const auto target =
                    ordinaryRegion
                        ? IRVoxelEditor::sculptTarget(editor, editor.eraseMode_, false, farSideDown)
                        : std::nullopt;
                if (target || (!ordinaryRegion && hit && hit->faceNormal_ != ivec3(0))) {
                    auto &drag = editor.fillTool_;
                    drag.dragInverted_ = farSideDown;
                    const ivec3 startPos =
                        target ? target->world_
                               : (IRVoxelEditor::classPaintAppliesTo(editor, hit->entity_)
                                      ? hit->voxelPos_
                                      : IRVoxelEditor::editTargetCell(
                                            *hit,
                                            editor.eraseMode_,
                                            farSideDown
                                        ));
                    drag.dragging_ = true;
                    drag.dragStartWorld_ = startPos;
                    drag.dragStartEntity_ = target ? editor.editableVoxelSet_ : hit->entity_;
                    drag.lastEndWorld_ = startPos;
                    drag.floorPlane_ = target && target->floor_;
                    drag.verticalLine_ =
                        ordinaryRegion && editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE &&
                        IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    drag.startPointer_ = IRInput::getMousePosition();
                    if (target) {
                        drag.planeAxis_ = target->axis_;
                        drag.planeSlice_ = target->local_[target->axis_];
                        drag.planeOffset_ = target->planeOffset_;
                    }
                    IRVoxelEditor::updateGhostShape(editor, startPos, startPos, false);
                }
            }

            if (noCtrl && editor.fillTool_.dragging_ &&
                (IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD) ||
                 leftReleasedNow)) {
                auto &drag = editor.fillTool_;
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
                    endPos = IRVoxelEditor::classPaintAppliesTo(editor, hit->entity_)
                                 ? hit->voxelPos_
                                 : IRVoxelEditor::editTargetCell(
                                       *hit,
                                       editor.eraseMode_,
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
                    const bool line = editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                                      IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    IRVoxelEditor::updateGhostShape(editor, drag.dragStartWorld_, *endPos, line);
                }
            }

            if (leftReleasedNow && editor.fillTool_.dragging_) {
                editor.fillTool_.dragging_ = false;
                IRVoxelEditor::hideSculptGhost(editor);
                const IREntity::EntityId targetEntity = editor.fillTool_.dragStartEntity_;
                if (targetEntity == IREntity::kNullEntity)
                    return;
                auto &set = IREntity::getComponent<C_VoxelSetNew>(targetEntity);
                auto &gpos = IREntity::getComponent<C_WorldTransform>(targetEntity);
                const ivec3 startPos = editor.fillTool_.dragStartWorld_;
                const ivec3 endPos = editor.fillTool_.lastEndWorld_;
                const bool shiftHeld = editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                                       IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                // Erase mode flips the whole drag to removal; startPos / endPos
                // were already captured in the hit-cell frame at PRESS / HELD.
                const bool place = !editor.eraseMode_;

                const bool classPaint = IRVoxelEditor::classPaintAppliesTo(editor, targetEntity);
                if (classPaint && startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::paintSelectedRecipeClass(editor, local);
                } else if (classPaint) {
                    return;
                } else if (startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::applyEdit(
                            editor,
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
                        editor,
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
                        editor,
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
                IRVoxelEditor::commitStroke(editor);
            }
        }
    );
    return placeEraseSystem;
}

} // namespace IRVoxelEditor
