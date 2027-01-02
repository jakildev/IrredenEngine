#include "tools.hpp"

#include "../panels/panel_dependencies.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

// Apply a single placement / erasure edit to one cell, appending the prior
// state to the in-flight stroke buffer. `flat` is the linear pool index so the
// per-voxel mutation reuses the precomputed offset. `boneId` is 0 (identity) for
// normal color-paint; the active bone index in bone-paint mode. Writes
// the authored local records — callers always finish a batch of these
// (single edit, line, AABB, face-fill, or SDF bake) with one `commitStroke(editor)`,
// which resyncs derived state once for the whole batch. Not called directly:
// applyEdit fans an edit out across the enabled mirror planes into this.
void applyEditRaw(
    EditorState &editor,
    IREntity::EntityId voxelSetEntity,
    C_VoxelSetNew &set,
    ivec3 localIdx,
    std::size_t flat,
    bool place,
    Color placeColor,
    std::uint8_t boneId,
    bool paintOnly
) {
    if (paintOnly && set.mutableAuthoredRecords()[flat].color_.alpha_ == 0)
        return;
    UndoEdit edit{voxelSetEntity, localIdx, set.mutableAuthoredRecords()[flat], {}};
    if (paintOnly) {
        set.mutableAuthoredRecords()[flat].color_ = placeColor;
    } else if (place) {
        set.mutableAuthoredRecords()[flat].color_ = placeColor;
        set.mutableAuthoredRecords()[flat].bone_id_ = boneId;
        set.mutableAuthoredRecords()[flat].layer_id_ = editor.layerManager_.activeLayerId();
        // Keep hidden when placed onto a currently-hidden layer.
        if (editor.layerManager_.isVisible(set.mutableAuthoredRecords()[flat].layer_id_))
            set.mutableAuthoredRecords()[flat].activate();
        else
            set.mutableAuthoredRecords()[flat].deactivate();
    } else {
        set.mutableAuthoredRecords()[flat].deactivate();
        set.mutableAuthoredRecords()[flat].layer_id_ = 0;
    }
    edit.after_ = set.mutableAuthoredRecords()[flat];
    editor.localEdit_.mirrorCell(editor.entityScene_, voxelSetEntity, flat, edit.after_);
    editor.pendingStroke_.push_back(std::move(edit));
}

// Scratch buffer for the mirror expansion, retained across edits so a symmetric
// stroke doesn't reallocate per voxel (applyMirrors clears it on entry).

// Apply a placement / erasure at `localIdx`, mirrored across every enabled
// symmetry plane. Every mirror copy lands in the one pending stroke, so a
// single Ctrl+Z restores the whole symmetric edit and the derived-state resync
// still runs once per stroke in commitStroke. With symmetry off this is a thin
// pass-through to applyEditRaw. `flat` is localIdx's precomputed pool index.
void applyEdit(
    EditorState &editor,
    IREntity::EntityId voxelSetEntity,
    C_VoxelSetNew &set,
    ivec3 localIdx,
    std::size_t flat,
    bool place,
    Color placeColor,
    std::uint8_t boneId,
    bool paintOnly
) {
    const auto canonical = editor.localEdit_.canonical(editor.entityScene_, voxelSetEntity);
    if (canonical != voxelSetEntity) {
        if (canonical != IREntity::kNullEntity)
            applyEdit(
                editor,
                canonical,
                IREntity::getComponent<C_VoxelSetNew>(canonical),
                localIdx,
                flat,
                place,
                placeColor,
                boneId,
                paintOnly
            );
        return;
    }
    if (editor.symmetry_.enableX_ || editor.symmetry_.enableY_ || editor.symmetry_.enableZ_) {
        applyMirrors(localIdx, editor.symmetry_, editor.mirrorScratch_);
    } else {
        editor.mirrorScratch_.clear();
        editor.mirrorScratch_.push_back(localIdx);
    }

    const EditorPart *sourcePart = nullptr;
    editor.rotationGroupScratch_.clear();
    editor.rotationSetScratch_.clear();
    if (editor.symmetry_.rotationalOrder_ > 1) {
        for (const EditorPart &part : editor.entityScene_.parts()) {
            if (part.entity_ == voxelSetEntity) {
                sourcePart = &part;
                break;
            }
        }
        if (sourcePart != nullptr && sourcePart->groupId_ != 0) {
            for (const EditorPart &part : editor.entityScene_.parts()) {
                if (part.groupId_ == sourcePart->groupId_ &&
                    part.parentId_ == sourcePart->parentId_ &&
                    part.kind_ == EditorPartKind::VOXEL_SET) {
                    editor.rotationGroupScratch_.push_back(&part);
                    editor.rotationSetScratch_.push_back(
                        &IREntity::getComponent<C_VoxelSetNew>(part.entity_)
                    );
                }
            }
        }
    }

    if (editor.rotationGroupScratch_.size() !=
        static_cast<std::size_t>(editor.symmetry_.rotationalOrder_)) {
        editor.rotationGroupScratch_.clear();
        editor.rotationSetScratch_.clear();
    }
    std::size_t sourceGroupIndex = 0;
    for (std::size_t i = 0; i < editor.rotationGroupScratch_.size(); ++i) {
        if (editor.rotationGroupScratch_[i]->entity_ == voxelSetEntity) {
            sourceGroupIndex = i;
            break;
        }
    }

    for (const ivec3 &mirroredCell : editor.mirrorScratch_) {
        if (editor.rotationGroupScratch_.empty()) {
            if (mirroredCell.x < 0 || mirroredCell.x >= set.size_.x || mirroredCell.y < 0 ||
                mirroredCell.y >= set.size_.y || mirroredCell.z < 0 ||
                mirroredCell.z >= set.size_.z) {
                continue;
            }
            const std::size_t mirroredFlat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(mirroredCell, set.size_));
            if (mirroredFlat < set.mutableAuthoredRecords().size()) {
                applyEditRaw(
                    editor,
                    voxelSetEntity,
                    set,
                    mirroredCell,
                    mirroredFlat,
                    place,
                    placeColor,
                    boneId,
                    paintOnly
                );
            }
            continue;
        }

        for (std::size_t i = 0; i < editor.rotationGroupScratch_.size(); ++i) {
            C_VoxelSetNew &targetSet = *editor.rotationSetScratch_[i];
            const int steps = static_cast<int>(i) - static_cast<int>(sourceGroupIndex);
            const ivec3 targetCell = rotateCell(
                mirroredCell,
                targetSet.size_,
                editor.symmetry_.rotationalAxis_,
                steps,
                editor.symmetry_.rotationalOrder_
            );
            if (targetCell.x < 0 || targetCell.x >= targetSet.size_.x || targetCell.y < 0 ||
                targetCell.y >= targetSet.size_.y || targetCell.z < 0 ||
                targetCell.z >= targetSet.size_.z) {
                continue;
            }
            const std::size_t targetFlat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(targetCell, targetSet.size_));
            if (targetFlat < targetSet.mutableAuthoredRecords().size()) {
                applyEditRaw(
                    editor,
                    editor.rotationGroupScratch_[i]->entity_,
                    targetSet,
                    targetCell,
                    targetFlat,
                    place,
                    placeColor,
                    boneId,
                    paintOnly
                );
            }
        }
    }
}

void commitStroke(
    EditorState &editor,
    bool derivedStateAlreadySynced,
    std::optional<RecipeBindingChange> bindingChange
) {
    if (editor.pendingStroke_.empty() && !bindingChange) {
        return;
    }
    std::vector<std::pair<IREntity::EntityId, std::string>> editedSets;
    for (const UndoEdit &edit : editor.pendingStroke_) {
        const auto existing =
            std::find_if(editedSets.begin(), editedSets.end(), [&](const auto &set) {
                return set.first == edit.voxelSet_;
            });
        if (existing != editedSets.end()) {
            continue;
        }
        std::string partId;
        for (const EditorPart &part : editor.entityScene_.parts()) {
            if (part.entity_ == edit.voxelSet_) {
                partId = part.id_;
                break;
            }
        }
        editedSets.emplace_back(edit.voxelSet_, std::move(partId));
    }
    auto edits = std::make_shared<std::vector<UndoEdit>>(std::move(editor.pendingStroke_));
    auto applyEdits = [edits, editedSets, bindingChange, &editor](bool redo) {
        std::unordered_map<IREntity::EntityId, IREntity::EntityId> liveEntities;
        liveEntities.reserve(editedSets.size());
        for (const auto &[originalEntity, partId] : editedSets) {
            IREntity::EntityId liveEntity = originalEntity;
            if (!partId.empty()) {
                liveEntity = IREntity::kNullEntity;
                for (const EditorPart &part : editor.entityScene_.parts()) {
                    if (part.id_ == partId) {
                        liveEntity = part.entity_;
                        break;
                    }
                }
            }
            liveEntities.emplace(originalEntity, liveEntity);
        }
        std::vector<IREntity::EntityId> touchedSets;
        auto apply = [&](const UndoEdit &edit) {
            const IREntity::EntityId entity = liveEntities.at(edit.voxelSet_);
            if (entity == IREntity::kNullEntity || !IREntity::entityExists(entity)) {
                return;
            }
            auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
            const std::size_t flat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(edit.localIdx_, set.size_));
            if (flat < set.mutableAuthoredRecords().size()) {
                set.mutableAuthoredRecords()[flat] = redo ? edit.after_ : edit.before_;
            }
            if (std::find(touchedSets.begin(), touchedSets.end(), entity) == touchedSets.end()) {
                touchedSets.push_back(entity);
            }
        };
        if (redo) {
            for (const UndoEdit &edit : *edits) {
                apply(edit);
            }
        } else {
            for (auto it = edits->rbegin(); it != edits->rend(); ++it) {
                apply(*it);
            }
        }
        for (IREntity::EntityId entity : touchedSets) {
            IREntity::getComponent<C_VoxelSetNew>(entity).resyncAfterAuthoredEdits();
        }
        refreshLocalPartEdit(editor);
        if (bindingChange) {
            setPartBinding(
                editor,
                bindingChange->partId_,
                redo ? bindingChange->after_ : bindingChange->before_,
                bindingChange->sliderSync_
            );
        }
    };
    IRVoxelEditor::pushDocumentUndo(
        editor,
        {
            "VOXEL STROKE",
            [applyEdits]() { applyEdits(false); },
            [applyEdits]() { applyEdits(true); },
            {},
        }
    );
    editor.pendingStroke_.clear();
    editor.pendingStroke_.reserve(kUndoStrokeReserve);
    if (!derivedStateAlreadySynced) {
        for (const auto &editedSet : editedSets) {
            IREntity::getComponent<C_VoxelSetNew>(editedSet.first).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit(editor);
}
int verticalVoxelDragDelta(vec3 worldStart, vec2 pointerDelta) {
    const vec2 step = IRRender::worldPos3DToWindowPointsExact(worldStart + vec3(0, 0, 1)) -
                      IRRender::worldPos3DToWindowPointsExact(worldStart);
    const float lengthSquared = IRMath::dot(step, step);
    if (lengthSquared < 0.25f)
        return IRMath::roundHalfUp(
            pointerDelta.y / IRMath::max(1.0f, IRRender::getCameraZoom().y * 2.0f)
        );
    return IRMath::roundHalfUp(IRMath::dot(pointerDelta, step) / lengthSquared);
}

ConstructionPlane editorStampPlane(const EditorState &editor) {
    return {vec3(IRMath::roundVec3HalfUp(editor.editableSceneOrigin_)), editor.editableSceneSize_};
}

std::optional<ConstructionPlane> editorConstructionPlane(const EditorState &editor) {
    if (editor.shapesPanel_.visible() && !editor.eraseMode_)
        return editorStampPlane(editor);
    return constructionPlane(editor.editableVoxelSet_);
}
// Which cell a left-click gesture edits, given the face it picked.
//
// Erase acts on the hit voxel itself. Place normally lands in FRONT of the hit
// face (`voxelPos_ + faceNormal_`); with I held the normal inverts, so the
// voxel lands on the FAR side of the picked face instead. That inversion is the
// only gesture that reaches a cell *below* standing geometry: the picker exposes
// a voxel's -x, -y and -z faces only, so every un-inverted placement grows
// toward smaller x, y or z, and +z is unreachable at any camera yaw
// (docs/design/editor-authoring-friction.md §2g F-2g-1).
//
// `invert` is ignored in erase mode — the hit cell has no far side.
ivec3 editTargetCell(const IRPrefab::Picking::RayHit &hit, bool erase, bool invert) {
    if (erase)
        return hit.voxelPos_;
    return invert ? hit.voxelPos_ - hit.faceNormal_ : hit.voxelPos_ + hit.faceNormal_;
}

// Fill all voxels in the AABB [worldA, worldB] (inclusive) inside `set`.
void applyFillAABB(
    EditorState &editor,
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId
) {
    const ivec3 lo{
        IRMath::min(worldA.x, worldB.x),
        IRMath::min(worldA.y, worldB.y),
        IRMath::min(worldA.z, worldB.z)
    };
    const ivec3 hi{
        IRMath::max(worldA.x, worldB.x),
        IRMath::max(worldA.y, worldB.y),
        IRMath::max(worldA.z, worldB.z)
    };
    IRMath::iterateAABB(lo, hi, [&](int x, int y, int z) {
        ivec3 local{};
        std::size_t flat = 0;
        if (worldVoxelToLocal(set, gpos, {x, y, z}, local, flat))
            applyEdit(editor, entity, set, local, flat, place, color, boneId);
    });
}

// Fill voxels along the dominant axis between worldA and worldB.
void applyFillLine(
    EditorState &editor,
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId
) {
    const ivec3 delta = worldB - worldA;
    const int dx = IRMath::abs(delta.x);
    const int dy = IRMath::abs(delta.y);
    const int dz = IRMath::abs(delta.z);
    int axis = 0;
    int steps = dx;
    if (dy > steps) {
        axis = 1;
        steps = dy;
    }
    if (dz > steps) {
        axis = 2;
        steps = dz;
    }
    const int dirX = delta.x > 0 ? 1 : -1;
    const int dirY = delta.y > 0 ? 1 : -1;
    const int dirZ = delta.z > 0 ? 1 : -1;
    for (int i = 0; i <= steps; ++i) {
        ivec3 pos = worldA;
        if (axis == 0)
            pos.x += dirX * i;
        else if (axis == 1)
            pos.y += dirY * i;
        else
            pos.z += dirZ * i;
        ivec3 local{};
        std::size_t flat = 0;
        if (worldVoxelToLocal(set, gpos, pos, local, flat))
            applyEdit(editor, entity, set, local, flat, place, color, boneId);
    }
}

// Flood-fill all cells in the axis-plane of `faceNormal` starting from `worldHit`.
// 4-connected BFS restricted to the plane (fixedAxis = the normal's non-zero axis).
void applyFillFace(
    EditorState &editor,
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldHit,
    ivec3 faceNormal,
    bool place,
    Color color,
    std::uint8_t boneId
) {
    int fixedAxis = -1;
    if (faceNormal.x != 0)
        fixedAxis = 0;
    else if (faceNormal.y != 0)
        fixedAxis = 1;
    else if (faceNormal.z != 0)
        fixedAxis = 2;
    if (fixedAxis < 0)
        return;

    const ivec3 startLocal = worldHit - voxelSetCellOrigin(set, gpos);
    if (startLocal.x < 0 || startLocal.x >= set.size_.x || startLocal.y < 0 ||
        startLocal.y >= set.size_.y || startLocal.z < 0 || startLocal.z >= set.size_.z)
        return;

    const int totalCells = set.size_.x * set.size_.y * set.size_.z;
    std::vector<bool> visited(static_cast<std::size_t>(totalCells), false);

    // 4-connected neighbor offsets in the plane perpendicular to fixedAxis
    auto [dim0, dim1] = IRMath::perpendicularAxes(fixedAxis);
    ivec3 step0{0, 0, 0};
    ivec3 step1{0, 0, 0};
    step0[dim0] = 1;
    step1[dim1] = 1;
    const ivec3 neighborSteps[4] = {step0, -step0, step1, -step1};

    const int startFlat = IRMath::index3DtoIndex1D(startLocal, set.size_);
    if (startFlat < 0 || static_cast<std::size_t>(startFlat) >= set.voxels().size())
        return;
    visited[static_cast<std::size_t>(startFlat)] = true;

    std::queue<ivec3> q;
    q.push(startLocal);
    while (!q.empty()) {
        const ivec3 cur = q.front();
        q.pop();
        const int flat = IRMath::index3DtoIndex1D(cur, set.size_);
        if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels().size())
            continue;
        applyEdit(editor, entity, set, cur, static_cast<std::size_t>(flat), place, color, boneId);
        for (const auto &step : neighborSteps) {
            const ivec3 nb = cur + step;
            if (nb.x < 0 || nb.x >= set.size_.x || nb.y < 0 || nb.y >= set.size_.y || nb.z < 0 ||
                nb.z >= set.size_.z)
                continue;
            const int nbFlat = IRMath::index3DtoIndex1D(nb, set.size_);
            if (nbFlat < 0 || static_cast<std::size_t>(nbFlat) >= visited.size())
                continue;
            if (visited[static_cast<std::size_t>(nbFlat)])
                continue;
            visited[static_cast<std::size_t>(nbFlat)] = true;
            q.push(nb);
        }
    }
}

// Shows the fill preview on the cells a release would fill or carve: the box
// between the two drag cells, or in line mode the run along the drag's
// dominant axis.
void updateGhostShape(EditorState &editor, ivec3 worldA, ivec3 worldB, bool lineMode) {
    editor.fillTool_.ghostVisible_ = true;

    ivec3 end = worldB;
    if (lineMode) {
        const ivec3 delta = worldB - worldA;
        const int dx = IRMath::abs(delta.x);
        const int dy = IRMath::abs(delta.y);
        const int dz = IRMath::abs(delta.z);
        end = worldA;
        if (dx >= dy && dx >= dz)
            end.x = worldB.x;
        else if (dy >= dz)
            end.y = worldB.y;
        else
            end.z = worldB.z;
    }
    const FillGhostBox box = fillGhostBox(IRMath::min(worldA, end), IRMath::max(worldA, end));
    editor.fillTool_.ghostBox_ = box;
}

void hideSculptGhost(EditorState &editor) {
    editor.fillTool_.ghostVisible_ = false;
}

void refreshPendingSculptSets(EditorState &editor) {
    std::vector<IREntity::EntityId> touched;
    for (const UndoEdit &edit : editor.pendingStroke_) {
        if (std::find(touched.begin(), touched.end(), edit.voxelSet_) == touched.end()) {
            touched.push_back(edit.voxelSet_);
            IREntity::getComponent<C_VoxelSetNew>(edit.voxelSet_).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit(editor);
}

void cancelSculptStroke(EditorState &editor) {
    if (!editor.sculpt_.dragging_)
        return;
    for (auto edit = editor.pendingStroke_.rbegin(); edit != editor.pendingStroke_.rend(); ++edit) {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(edit->voxelSet_);
        const auto flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(edit->localIdx_, set.size_));
        set.mutableAuthoredRecords()[flat] = edit->before_;
    }
    refreshPendingSculptSets(editor);
    editor.pendingStroke_.clear();
    editor.sculpt_.dragging_ = false;
    hideSculptGhost(editor);
}

void finishSculptStroke(EditorState &editor) {
    if (!editor.sculpt_.dragging_)
        return;
    editor.sculpt_.dragging_ = false;
    commitStroke(editor, true);
    hideSculptGhost(editor);
}

// Camera controls run in RENDER, after sculpt INPUT. Claim the chord from raw
// input before either consumer runs, and retain it through the left release.
bool updateCameraGestureOwnership(EditorState &editor) {
    const auto active = [](IRInput::KeyMouseButtons button) {
        return IRInput::checkKeyMouseButton(button, IRInput::PRESSED) ||
               IRInput::checkKeyMouseButton(button, IRInput::HELD) ||
               IRInput::checkKeyMouseButton(button, IRInput::RELEASED);
    };
    const bool customCameraInput = editor.sculpt_.viewportScrolled_ ||
                                   active(IRInput::kMouseButtonRight) ||
                                   active(IRInput::kKeyButtonQ) || active(IRInput::kKeyButtonE);
    IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(editor.gizmoDragSystem_)
        ->queueCameraInput(customCameraInput);
    editor.sculpt_.cameraInputBlocked_ = editor.sculpt_.cameraGesture_.poll(customCameraInput);
    if (editor.sculpt_.cameraInputBlocked_) {
        // Live brush cells remain one completed stroke. Deferred tools have
        // authored nothing yet, so orbit cancels their pending release commit.
        finishSculptStroke(editor);
        editor.fillTool_.dragging_ = false;
        hideSculptGhost(editor);
    }
    return editor.sculpt_.cameraInputBlocked_;
}

bool farSidePlacementHeld() {
    return IRInput::checkKeyMouseButton(IRInput::kKeyButtonI, IRInput::HELD);
}

std::optional<SculptTarget>
sculptTarget(EditorState &editor, bool erase, bool paint, bool inverted) {
    const auto entity = editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity || !isEditable(entity))
        return std::nullopt;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
    const auto &world = IREntity::getComponent<C_WorldTransform>(entity);
    if (const auto hit = pickEditable(); hit && hit->entity_ == entity) {
        const ivec3 target = editTargetCell(*hit, erase || paint, inverted);
        ivec3 local;
        std::size_t flat = 0;
        if (!worldVoxelToLocal(set, world, target, local, flat))
            return std::nullopt;
        const int axis = hit->faceNormal_.x != 0 ? 0 : (hit->faceNormal_.y != 0 ? 1 : 2);
        const float planeOffset = static_cast<float>(hit->voxelPos_[axis] - target[axis]) +
                                  0.5f * static_cast<float>(hit->faceNormal_[axis]);
        return SculptTarget{local, target, axis, planeOffset};
    }
    if (!erase && !paint) {
        if (const auto local = pickEditablePlane(entity, 2, set.size_.z - 1, 0.5f))
            return SculptTarget{*local, voxelSetCellOrigin(set, world) + *local, 2, 0.5f, true};
    }
    return std::nullopt;
}

// A floating or upright outline can have empty space behind the click. Walk the
// intersected slices front to back, stopping at the first enclosed region.
void fillOutlinedPlane(EditorState &editor, Color color) {
    const auto entity = editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity || !isEditable(entity)) {
        editor.sculpt_.feedback_ = "Select an editable voxel part";
        return;
    }
    const auto canonical = editor.localEdit_.canonical(editor.entityScene_, entity);
    if (canonical == IREntity::kNullEntity)
        return;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(canonical);
    const auto &displaySet = IREntity::getComponent<C_VoxelSetNew>(entity);
    const auto origin =
        vec3(voxelSetCellOrigin(displaySet, IREntity::getComponent<C_WorldTransform>(entity)));
    const auto ray = IRRender::mouseWorldPos3DAtIsoDepthExact(0.0f);
    const auto direction = IRRender::mouseWorldPos3DAtIsoDepthExact(3.0f) - ray;
    const auto hit = pickEditable();
    const float maxDepth =
        hit ? IRMath::dot(hit->worldHitPos_ - ray, direction) / IRMath::dot(direction, direction)
            : std::numeric_limits<float>::infinity();
    struct Candidate {
        ivec3 cell_;
        int axis_;
        float depth_;
    };
    std::vector<Candidate> candidates;
    for (int axis = 0; axis < 3; ++axis) {
        if (IRMath::abs(direction[axis]) < 1e-6f)
            continue;
        for (int slice = 0; slice < set.size_[axis]; ++slice) {
            // The ground slice uses the same support plane as the drawing brush.
            const float offset = axis == 2 && slice == set.size_.z - 1 ? 0.5f : 0.0f;
            const float depth = (origin[axis] + slice + offset - ray[axis]) / direction[axis];
            if (depth > maxDepth)
                continue;
            if (const auto cell =
                    pickSculptPlane(ray - origin, direction, set.size_, axis, slice, offset))
                candidates.push_back({*cell, axis, depth});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return a.depth_ < b.depth_;
    });
    const auto records = set.authoredRecords();
    bool touchesHiddenLayer = false;
    const auto occupied = [&](ivec3 cell) {
        const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
        if (!editor.layerManager_.isVisible(voxel.layer_id_)) {
            touchesHiddenLayer = true;
            return true;
        }
        return voxel.color_.alpha_ != 0;
    };
    for (const auto &candidate : candidates) {
        touchesHiddenLayer = false;
        const auto cells =
            enclosedPlaneCells(candidate.cell_, set.size_, candidate.axis_, occupied);
        if (cells.empty() || touchesHiddenLayer)
            continue;
        editor.anim_.playing_ = false;
        for (const auto cell : cells) {
            const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
            // An outline bounds the whole operation, including when symmetry is enabled.
            applyEditRaw(editor, canonical, set, cell, flat, true, color, 0);
        }
        commitStroke(editor);
        editor.sculpt_.feedback_ = "Filled " + std::to_string(cells.size()) + " cells";
        return;
    }
    editor.sculpt_.feedback_ = "Click inside a closed outline";
}

void applySculptCell(EditorState &editor, ivec3 local) {
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sculpt_.target_);
    if (!cellInBounds(local, set.size_))
        return;
    const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(local, set.size_));
    if (editor.sculpt_.visited_[flat])
        return;
    editor.sculpt_.visited_[flat] = true;
    const bool occupied = set.voxels()[flat].color_.alpha_ != 0;
    if ((editor.sculpt_.erase_ || editor.sculpt_.paint_) ? !occupied : occupied)
        return;
    applyEdit(
        editor,
        editor.sculpt_.target_,
        set,
        local,
        flat,
        !editor.sculpt_.erase_,
        editor.sculpt_.color_,
        editor.sculpt_.bone_,
        editor.sculpt_.paint_
    );
}

void drawAuthoringPrimitives(EditorState &editor) {
    if (editor.bonePaint_.active_ || editor.classPaintMode_ || editor.loftTool_.active_ ||
        authoringInteractionBlocked(editor) || editor.sculpt_.cameraInputBlocked_ ||
        editor.profileFrames_ > 0)
        hideSculptGhost(editor);
    auto &lines = editor.authoringLines_;
    auto &triangles = editor.authoringTriangles_;
    lines.clear();
    triangles.clear();
    if (!editor.lodPreview_.active() && editor.sculpt_.showGrid_) {
        if (const auto plane = editorConstructionPlane(editor))
            appendConstructionGridLines(plane->origin_, plane->size_, lines);
    }
    // Camera controls run after INPUT; refresh an idle hover against the view
    // that this render pass presents, without applying another edit.
    if (editor.fillTool_.ghostVisible_ && !editor.fillTool_.dragging_ &&
        !editor.sculpt_.dragging_) {
        const auto target = sculptTarget(
            editor,
            editor.eraseMode_,
            editor.sculpt_.tool_ == SculptTool::PAINT,
            farSidePlacementHeld()
        );
        if (target)
            updateGhostShape(editor, target->world_, target->world_, false);
        else
            hideSculptGhost(editor);
    }
    if (editor.sessionId_ == Session::Id::SCREEN_ALIGNMENT && editor.alignmentShot_ >= 0) {
        const auto phase = screenAlignmentPhase(editor.alignmentShot_);
        if (phase == ScreenAlignmentPhase::COMMIT || phase == ScreenAlignmentPhase::FLOOR_COMMIT)
            hideSculptGhost(editor);
        if (phase == ScreenAlignmentPhase::OCCLUDED_GHOST ||
            phase == ScreenAlignmentPhase::GHOST_ONLY) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
            const auto &world = IREntity::getComponent<C_WorldTransform>(editor.editableVoxelSet_);
            editor.fillTool_.ghostVisible_ = true;
            editor.fillTool_.ghostBox_ =
                fillGhostBox(screenAlignmentSourceCell(editor), screenAlignmentSourceCell(editor));
            editor.fillTool_.ghostBox_.center_ +=
                vec3(voxelSetCellOrigin(set, world)) + vec3(0, 0, 1.0f);
        }
    }
    if (editor.fillTool_.ghostVisible_) {
        const Color color = editor.palette_.color(editor.activeSwatchIdx_);
        const vec4 fill = vec4(color.red_, color.green_, color.blue_, 255) / 255.0f;
        IRPrefab::appendVisibleBox(
            editor.fillTool_.ghostBox_.center_,
            vec3(editor.fillTool_.ghostBox_.params_) * 0.5f,
            vec4(vec3(fill), 0.35f),
            vec4(0.9f, 0.95f, 1.0f, 0.8f),
            IRPrefab::Camera::getViewRotation(),
            triangles,
            lines
        );
    }
    if (editor.shapesPanel_.visible() && !authoringInteractionBlocked(editor) &&
        !editor.sculpt_.cameraInputBlocked_) {
        const bool erase = editor.shapesPanel_.eraseMode();
        const auto entity = editor.editableVoxelSet_;
        const auto plane = erase ? constructionPlane(entity) : std::nullopt;
        const auto origin = plane ? plane->origin_ : vec3(0);
        const auto ray = IRRender::unprojectView(vec2(0), 3.0f);
        editor.shapePlacement_.append(
            ray,
            erase ? Color{255, 45, 25, 255} : editor.palette_.color(editor.activeSwatchIdx_),
            triangles,
            lines,
            origin,
            erase
        );
        if (erase && plane && isEditable(entity)) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
            const auto records = set.authoredRecords();
            editor.shapePlacement_.appendAffectedCells(
                ray,
                origin,
                set.size_,
                [&](ivec3 cell) {
                    const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
                    return voxel.color_.alpha_ != 0 &&
                           editor.layerManager_.isVisible(voxel.layer_id_);
                },
                triangles,
                lines
            );
        }
    }
    if (editor.arrayPreviewEnabled_ && !authoringInteractionBlocked(editor) &&
        (editor.workspace_ == Workspace::ASSEMBLE || editor.workspace_ == Workspace::ALL))
        editor.arrayPreview_.append(IRRender::unprojectView(vec2(0), 3.0f), triangles, lines);
    editor.authoringPrimitives_.draw(lines, triangles);
}

} // namespace IRVoxelEditor
