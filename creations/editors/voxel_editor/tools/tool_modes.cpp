#include "tools.hpp"

#include "../panels/panel_dependencies.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

void updateSculptBrush(
    EditorState &editor, bool blocked, Color color, std::uint8_t bone, bool inverted
) {
    const bool pressed = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool held = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
    const bool released =
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (editor.sculpt_.dragging_ && released) {
        finishSculptStroke(editor);
        return;
    }
    if (blocked) {
        hideSculptGhost(editor);
        return;
    }
    if (editor.sculpt_.dragging_) {
        if (!held)
            return;
        const auto local = pickEditablePlane(
            editor.sculpt_.target_,
            editor.sculpt_.planeAxis_,
            editor.sculpt_.planeSlice_,
            editor.sculpt_.planeOffset_
        );
        if (!local) {
            hideSculptGhost(editor);
            return;
        }
        forEachStrokeCell(editor.sculpt_.lastCell_, *local, [&](ivec3 cell) {
            applySculptCell(editor, cell);
        });
        editor.sculpt_.lastCell_ = *local;
        refreshPendingSculptSets(editor);
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sculpt_.target_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(editor.sculpt_.target_);
        const auto cell = voxelSetCellOrigin(set, world) + *local;
        updateGhostShape(editor, cell, cell, false);
        return;
    }
    const auto target = sculptTarget(
        editor,
        editor.eraseMode_,
        editor.sculpt_.tool_ == SculptTool::PAINT,
        inverted
    );
    if (!target) {
        hideSculptGhost(editor);
        return;
    }
    updateGhostShape(editor, target->world_, target->world_, false);
    if (!pressed)
        return;
    editor.anim_.playing_ = false;
    editor.sculpt_.dragging_ = true;
    editor.sculpt_.erase_ = editor.eraseMode_;
    editor.sculpt_.paint_ = editor.sculpt_.tool_ == SculptTool::PAINT;
    editor.sculpt_.target_ = editor.editableVoxelSet_;
    editor.sculpt_.planeAxis_ = target->axis_;
    editor.sculpt_.planeSlice_ = target->local_[target->axis_];
    editor.sculpt_.planeOffset_ = target->planeOffset_;
    editor.sculpt_.lastCell_ = target->local_;
    editor.sculpt_.color_ = color;
    editor.sculpt_.bone_ = bone;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sculpt_.target_);
    editor.sculpt_.visited_.assign(set.voxels_.size(), false);
    applySculptCell(editor, target->local_);
    refreshPendingSculptSets(editor);
}

std::size_t eraseEditorShape(EditorState &editor, const ShapePlacementProposal &proposal) {
    const auto entity = editor.editableVoxelSet_;
    if (authoringInteractionBlocked() || entity == IREntity::kNullEntity || !isEditable(entity))
        return 0;
    const auto canonical = editor.localEdit_.canonical(editor.entityScene_, entity);
    if (canonical == IREntity::kNullEntity)
        return 0;
    finishSculptStroke(editor);
    auto &set = IREntity::getComponent<C_VoxelSetNew>(canonical);
    const auto low = IRMath::max(proposal.lower_, ivec3(0));
    const auto high =
        IRMath::min(proposal.lower_ + proposal.size_ - ivec3(1), set.size_ - ivec3(1));
    std::size_t changed = 0;
    IRMath::iterateAABB(low, high, [&](int x, int y, int z) {
        const ivec3 cell(x, y, z);
        const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
        const auto &voxel = set.authoredRecords()[flat];
        if (voxel.color_.alpha_ == 0 || !editor.layerManager_.isVisible(voxel.layer_id_) ||
            !primitiveShapeCell(proposal.shape_, cell - proposal.lower_, proposal.size_))
            return;
        // The cutter bounds this edit: mirrors and rotational groups must not
        // erase outside its preview or into another selected-part sibling.
        applyEditRaw(editor, canonical, set, cell, flat, false, Color{}, 0);
        ++changed;
    });
    if (changed != 0) {
        editor.anim_.playing_ = false;
        commitStroke(editor);
    }
    editor.documentStatus_ = "Shape erased " + std::to_string(changed) + " occupied cells.";
    return changed;
}

void updateShapePlacement(EditorState &editor, bool blocked) {
    auto &draft = editor.shapePlacement_;
    auto &panel = editor.shapesPanel_;
    hideSculptGhost(editor);
    const bool press = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool release = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (blocked) {
        draft.cancel();
        return;
    }
    const auto request = panel.selection();
    const bool erase = panel.eraseMode();
    const auto entity = editor.editableVoxelSet_;
    if (erase && (entity == IREntity::kNullEntity || !isEditable(entity))) {
        draft.cancel();
        panel.showStatus("Select a part / use Local Edit");
        return;
    }
    if (editor.shapeEraseTarget_ != entity) {
        draft.cancel();
        editor.shapeEraseTarget_ = entity;
    }
    const auto editPlane = erase ? constructionPlane(entity) : std::nullopt;
    if (erase && !editPlane) {
        draft.cancel();
        return;
    }
    const auto plane = editPlane.value_or(editorStampPlane(editor));
    const auto ray = IRRender::mouseWorldPos3DAtIsoDepthExact(0);
    const auto direction = IRRender::mouseWorldPos3DAtIsoDepthExact(3) - ray;
    std::optional<ivec3> bottom;
    float footprintPlaneOffset = .5f;
    if (erase) {
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
        if (draft.phase() == ShapePlacementPhase::FOOTPRINT) {
            bottom = pickSculptPlane(
                ray - plane.origin_,
                direction,
                plane.size_,
                2,
                draft.anchor().z,
                editor.shapeEraseFootprintPlaneOffset_
            );
        } else {
            const auto visibleHit = pickEditable();
            if (visibleHit && visibleHit->entity_ != entity &&
                draft.phase() == ShapePlacementPhase::HOVER) {
                draft.cancel();
                return;
            }
            const auto records = set.authoredRecords();
            const auto hit = IRPrefab::Picking::castGridRay(
                ray - plane.origin_,
                direction,
                set.size_,
                [&](ivec3 cell) {
                    const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
                    return voxel.color_.alpha_ != 0 &&
                           editor.layerManager_.isVisible(voxel.layer_id_);
                }
            );
            if (hit) {
                bottom = hit->cell_ - ivec3(0, 0, panel.placementHeight());
                // Keep the interaction plane at the clicked surface, even when
                // Above Floor shifts the cutter away from that surface. Moving
                // it to the cell center would change XY under a stationary ray.
                footprintPlaneOffset = (ray - plane.origin_ + direction * hit->rayT_).z - bottom->z;
                if (!panel.dragMode())
                    *bottom += ivec3(0, 0, (request.size_.z - 1) / 2);
            } else {
                bottom = pickSculptPlane(
                    ray - plane.origin_,
                    direction,
                    plane.size_,
                    2,
                    plane.size_.z - 1 - panel.placementHeight(),
                    .5f
                );
            }
        }
    } else {
        const auto elevatedOrigin = plane.origin_ - vec3(0, 0, panel.placementHeight());
        const auto local = pickSculptPlane(
            ray - elevatedOrigin,
            direction,
            plane.size_,
            2,
            plane.size_.z - 1,
            .5f
        );
        if (local)
            bottom = ivec3(elevatedOrigin) + *local;
    }
    const auto commit = [&]() {
        const auto proposal = *draft.proposal();
        if (erase) {
            const auto count = eraseEditorShape(editor, proposal);
            panel.showStatus("Erased " + std::to_string(count) + " cells / click again");
        } else {
            const auto pivot =
                vec3(proposal.lower_) - anchorOffset(EntityAnchor::CENTER, proposal.size_);
            finishPartEdits();
            const bool placed = spawnEditorShape(proposal.shape_, proposal.size_, pivot);
            panel.showStatus(placed ? "Placed / click again" : "Cannot place: see status");
        }
        draft.cancel();
    };
    if (!panel.dragMode()) {
        if (!bottom) {
            draft.cancel();
            return;
        }
        draft.hover(request.shape_, request.size_, *bottom);
        if (press)
            commit();
        return;
    }
    const vec2 pointer = IRInput::getMousePosition();
    if (draft.phase() == ShapePlacementPhase::HEIGHT) {
        const auto base = vec3(draft.proposal()->lower_) + (erase ? plane.origin_ : vec3(0));
        const int previousHeight = draft.proposal()->size_.z;
        draft.sizeHeight(verticalVoxelDragDelta(base, pointer - draft.releasePointer()), erase);
        if (draft.proposal()->size_.z != previousHeight)
            panel.showStatus(
                "Height " + std::to_string(draft.proposal()->size_.z) +
                (erase ? " / click to erase" : " / click to place")
            );
        if (press)
            commit();
        return;
    }
    if (!bottom) {
        draft.cancel();
        return;
    }
    if (draft.phase() == ShapePlacementPhase::HOVER) {
        draft.hover(request.shape_, ivec3(1), *bottom);
        if (!press)
            return;
        if (erase)
            editor.shapeEraseFootprintPlaneOffset_ = footprintPlaneOffset;
        draft.beginFootprint(request.shape_, *bottom);
    }
    const auto previousSize = draft.proposal()->size_;
    draft.sizeFootprint(*bottom);
    const auto size = draft.proposal()->size_;
    if (size != previousSize)
        panel.showStatus("Base " + std::to_string(size.x) + " x " + std::to_string(size.y));
    if (release) {
        draft.finishFootprint(pointer);
        panel.showStatus(erase ? "Move up/down / click to erase" : "Move up / click to set height");
    }
}

void activateSculptButton(EditorState &editor, std::size_t i) {
    finishSculptStroke(editor);
    editor.fillTool_.dragging_ = false;
    hideSculptGhost(editor);
    editor.sculpt_.feedback_.clear();
    editor.shapePlacement_.cancel();
    if (const auto tool = kSculptButtons[i].tool_) {
        editor.shapesPanel_.setVisible(false);
        editor.sculpt_.tool_ = *tool;
        editor.eraseMode_ = i == 1;
        editor.classPaintMode_ = false;
        editor.bonePaint_.active_ = false;
        editor.sculpt_.showGrid_ = true;
        editor.loftTool_.active_ = false;
    } else if (i == 5) {
        addEditorVoxelPart();
    } else if (i == 6) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(false);
    } else if (i == 7) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(true);
    } else if (i == 8) {
        editor.sculpt_.showGrid_ = !editor.sculpt_.showGrid_;
    } else if (i == 11) {
        if (!editor.shapesPanel_.visible() && editor.localEdit_.active())
            editor.eraseMode_ = true;
        editor.shapesPanel_.setEraseMode(editor.eraseMode_);
        editor.shapesPanel_.setVisible(!editor.shapesPanel_.visible());
        editor.classPaintMode_ = false;
        editor.bonePaint_.active_ = false;
        editor.loftTool_.active_ = false;
    }
}

void updateSculptToolbar(EditorState &editor) {
    for (std::size_t i = 0; i < editor.sculpt_.buttons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(editor.sculpt_.buttons_[i]))
            IRCommand::invokeAction(kSculptToolbarActions[i].id_);
    }
    auto &panel = editor.shapesPanel_;
    panel.setEraseMode(editor.eraseMode_);
    const bool previousDrag = panel.dragMode();
    const auto request = panel.update();
    if (panel.eraseMode() != editor.eraseMode_ || panel.dragMode() != previousDrag) {
        editor.shapePlacement_.cancel();
        editor.eraseMode_ = panel.eraseMode();
    }
    if (panel.visible() && !panel.eraseMode() && editor.localEdit_.active()) {
        closeLocalPartEdit();
        editor.workspace_ = Workspace::SCULPT;
        editor.shapePlacement_.cancel();
    }
    if (request) {
        finishSculptStroke(editor);
        if (panel.eraseMode()) {
            const auto entity = editor.editableVoxelSet_;
            if (entity != IREntity::kNullEntity && isEditable(entity)) {
                const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
                auto lower = (set.size_ - request->size_) / 2;
                lower.z = set.size_.z - request->size_.z - panel.placementHeight();
                const auto count =
                    eraseEditorShape(editor, {request->shape_, request->size_, lower});
                panel.showStatus("Erased " + std::to_string(count) + " cells / Undo available");
            } else
                panel.showStatus("Select a part / use Local Edit");
        } else {
            finishPartEdits();
            const bool spawned = spawnEditorShape(request->shape_, request->size_);
            panel.showStatus(
                spawned ? "Part created / Undo available" : "Not created: see status above"
            );
        }
        editor.shapePlacement_.cancel();
    }
    int active = -1;
    if (!editor.bonePaint_.active_ && !editor.classPaintMode_ && !editor.loftTool_.active_) {
        for (std::size_t i = 0; i < editor.sculpt_.buttons_.size(); ++i) {
            if (kSculptButtons[i].tool_ == editor.sculpt_.tool_ &&
                (editor.sculpt_.tool_ != SculptTool::BRUSH || (i == 1) == editor.eraseMode_)) {
                active = static_cast<int>(i);
                break;
            }
        }
    }
    if (editor.shapesPanel_.visible())
        active = 11;
    if (active != editor.sculpt_.highlightedButton_) {
        if (editor.sculpt_.highlightedButton_ >= 0)
            IRPrefab::Widget::setButtonLabel(
                editor.sculpt_.buttons_[editor.sculpt_.highlightedButton_],
                kSculptButtons[editor.sculpt_.highlightedButton_].label_
            );
        if (active >= 0)
            IRPrefab::Widget::setButtonLabel(
                editor.sculpt_.buttons_[active],
                "[" + std::string(kSculptButtons[active].label_) + "]"
            );
        editor.sculpt_.highlightedButton_ = active;
    }
}

void updateHierarchyPanel(EditorState &editor) {
    if (auto edit = editor.hierarchy_.update(editor.entityScene_)) {
        const auto replay = [edit = *edit, &editor](bool redo) {
            const auto result = applyReparentEdit(editor.entityScene_, edit, redo);
            if (!result.ok_) {
                editor.hierarchy_.showError(result.error_);
                IR_LOG_ERROR("Cannot restore parent: {}", result.error_);
            }
            selectEditorPart(editor.entityScene_.selectedIndex());
        };
        IRVoxelEditor::pushDocumentUndo(
            {"REPARENT PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
        );
        selectEditorPart(editor.entityScene_.selectedIndex());
    }
}
// Loft mask cell colors. Painted onto the GUI canvas by
// IRRender::drawMaskGridOntoCanvas in the EditorLoftRender system.
// Place voxels in the editable set wherever both loft masks agree (CSG
// intersection). Works entirely in local voxel indices: mask[x + z*sizeX]
// is true when the front (XZ) profile includes column x at height z, and
// mask[y + z*sizeY] when the side (YZ) profile includes column y at z.
// The masks are indexed at the scene size's stride, so a set of any other
// extent is refused: read at that set's stride, a painted cell would land in a
// different column. Returns whether the stamp ran.
bool applyLoft(EditorState &editor, Color color) {
    if (editor.editableVoxelSet_ == IREntity::kNullEntity)
        return false;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    if (set.size_ != editor.editableSceneSize_) {
        IR_LOG_WARN(
            "Loft works on a {}x{}x{} set; the selected part is {}x{}x{}. Nothing stamped.",
            editor.editableSceneSize_.x,
            editor.editableSceneSize_.y,
            editor.editableSceneSize_.z,
            set.size_.x,
            set.size_.y,
            set.size_.z
        );
        return false;
    }
    const int sx = set.size_.x;
    const int sy = set.size_.y;
    const int sz = set.size_.z;
    if (static_cast<int>(editor.loftTool_.maskXZ_.size()) < sx * sz)
        return false;
    if (static_cast<int>(editor.loftTool_.maskYZ_.size()) < sy * sz)
        return false;
    IRMath::apply3DMaskIntersection(
        editor.loftTool_.maskXZ_,
        {sx, sz},
        editor.loftTool_.maskYZ_,
        sy,
        [&](int x, int y, int z) {
            const int flat = IRMath::index3DtoIndex1D({x, y, z}, set.size_);
            if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels_.size())
                return;
            applyEdit(
                editor,
                editor.editableVoxelSet_,
                set,
                {x, y, z},
                static_cast<std::size_t>(flat),
                true,
                color
            );
        }
    );
    commitStroke(editor);
    return true;
}

} // namespace IRVoxelEditor
