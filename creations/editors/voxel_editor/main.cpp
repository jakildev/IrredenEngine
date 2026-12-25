#include "panels/panel_dependencies.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

// Per-bone display colors for the bone selector panel.
// Index 0 = identity / unrigged (neutral gray). Indices 1..7 cycle through
// distinct hues so painted bone assignments read clearly against each other.
constexpr int kBoneSwatchCount = 8;
constexpr Color kBoneColors[kBoneSwatchCount] = {
    Color{180, 180, 180, 255}, // identity/unrigged
    Color{220, 80, 80, 255},
    Color{80, 200, 80, 255},
    Color{80, 120, 220, 255},
    Color{220, 200, 60, 255},
    Color{220, 120, 60, 255},
    Color{200, 80, 220, 255},
    Color{60, 200, 220, 255},
};

// Reserve capacity for the per-stroke edits vector at stroke-begin so
// the per-voxel write hot path doesn't allocate. The brush is
// single-voxel; the reserve is a high-water-mark sized for a drag-paint
// stroke.
EditorState g_editor;

// Apply a single placement / erasure edit to one cell, appending the prior
// state to the in-flight stroke buffer. `flat` is the linear pool index so the
// per-voxel mutation reuses the precomputed offset. `boneId` is 0 (identity) for
// normal color-paint; the active bone index in bone-paint mode. Writes
// the authored local records — callers always finish a batch of these
// (single edit, line, AABB, face-fill, or SDF bake) with one `commitStroke()`,
// which resyncs derived state once for the whole batch. Not called directly:
// applyEdit fans an edit out across the enabled mirror planes into this.
void applyEditRaw(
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
        set.mutableAuthoredRecords()[flat].layer_id_ = g_editor.layerManager_.activeLayerId();
        // Keep hidden when placed onto a currently-hidden layer.
        if (g_editor.layerManager_.isVisible(set.mutableAuthoredRecords()[flat].layer_id_))
            set.mutableAuthoredRecords()[flat].activate();
        else
            set.mutableAuthoredRecords()[flat].deactivate();
    } else {
        set.mutableAuthoredRecords()[flat].deactivate();
        set.mutableAuthoredRecords()[flat].layer_id_ = 0;
    }
    edit.after_ = set.mutableAuthoredRecords()[flat];
    g_editor.localEdit_.mirrorCell(g_editor.entityScene_, voxelSetEntity, flat, edit.after_);
    g_editor.pendingStroke_.push_back(std::move(edit));
}

// Scratch buffer for the mirror expansion, retained across edits so a symmetric
// stroke doesn't reallocate per voxel (applyMirrors clears it on entry).

// Apply a placement / erasure at `localIdx`, mirrored across every enabled
// symmetry plane. Every mirror copy lands in the one pending stroke, so a
// single Ctrl+Z restores the whole symmetric edit and the derived-state resync
// still runs once per stroke in commitStroke. With symmetry off this is a thin
// pass-through to applyEditRaw. `flat` is localIdx's precomputed pool index.
void applyEdit(
    IREntity::EntityId voxelSetEntity,
    C_VoxelSetNew &set,
    ivec3 localIdx,
    std::size_t flat,
    bool place,
    Color placeColor,
    std::uint8_t boneId,
    bool paintOnly
) {
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, voxelSetEntity);
    if (canonical != voxelSetEntity) {
        if (canonical != IREntity::kNullEntity)
            applyEdit(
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
    if (g_editor.symmetry_.enableX_ || g_editor.symmetry_.enableY_ || g_editor.symmetry_.enableZ_) {
        applyMirrors(localIdx, g_editor.symmetry_, g_editor.mirrorScratch_);
    } else {
        g_editor.mirrorScratch_.clear();
        g_editor.mirrorScratch_.push_back(localIdx);
    }

    const EditorPart *sourcePart = nullptr;
    g_editor.rotationGroupScratch_.clear();
    g_editor.rotationSetScratch_.clear();
    if (g_editor.symmetry_.rotationalOrder_ > 1) {
        for (const EditorPart &part : g_editor.entityScene_.parts()) {
            if (part.entity_ == voxelSetEntity) {
                sourcePart = &part;
                break;
            }
        }
        if (sourcePart != nullptr && sourcePart->groupId_ != 0) {
            for (const EditorPart &part : g_editor.entityScene_.parts()) {
                if (part.groupId_ == sourcePart->groupId_ &&
                    part.parentId_ == sourcePart->parentId_ &&
                    part.kind_ == EditorPartKind::VOXEL_SET) {
                    g_editor.rotationGroupScratch_.push_back(&part);
                    g_editor.rotationSetScratch_.push_back(
                        &IREntity::getComponent<C_VoxelSetNew>(part.entity_)
                    );
                }
            }
        }
    }

    if (g_editor.rotationGroupScratch_.size() !=
        static_cast<std::size_t>(g_editor.symmetry_.rotationalOrder_)) {
        g_editor.rotationGroupScratch_.clear();
        g_editor.rotationSetScratch_.clear();
    }
    std::size_t sourceGroupIndex = 0;
    for (std::size_t i = 0; i < g_editor.rotationGroupScratch_.size(); ++i) {
        if (g_editor.rotationGroupScratch_[i]->entity_ == voxelSetEntity) {
            sourceGroupIndex = i;
            break;
        }
    }

    for (const ivec3 &mirroredCell : g_editor.mirrorScratch_) {
        if (g_editor.rotationGroupScratch_.empty()) {
            if (mirroredCell.x < 0 || mirroredCell.x >= set.size_.x || mirroredCell.y < 0 ||
                mirroredCell.y >= set.size_.y || mirroredCell.z < 0 ||
                mirroredCell.z >= set.size_.z) {
                continue;
            }
            const std::size_t mirroredFlat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(mirroredCell, set.size_));
            if (mirroredFlat < set.mutableAuthoredRecords().size()) {
                applyEditRaw(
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

        for (std::size_t i = 0; i < g_editor.rotationGroupScratch_.size(); ++i) {
            C_VoxelSetNew &targetSet = *g_editor.rotationSetScratch_[i];
            const int steps = static_cast<int>(i) - static_cast<int>(sourceGroupIndex);
            const ivec3 targetCell = rotateCell(
                mirroredCell,
                targetSet.size_,
                g_editor.symmetry_.rotationalAxis_,
                steps,
                g_editor.symmetry_.rotationalOrder_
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
                    g_editor.rotationGroupScratch_[i]->entity_,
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
    bool derivedStateAlreadySynced, std::optional<RecipeBindingChange> bindingChange
) {
    if (g_editor.pendingStroke_.empty() && !bindingChange) {
        return;
    }
    std::vector<std::pair<IREntity::EntityId, std::string>> editedSets;
    for (const UndoEdit &edit : g_editor.pendingStroke_) {
        const auto existing =
            std::find_if(editedSets.begin(), editedSets.end(), [&](const auto &set) {
                return set.first == edit.voxelSet_;
            });
        if (existing != editedSets.end()) {
            continue;
        }
        std::string partId;
        for (const EditorPart &part : g_editor.entityScene_.parts()) {
            if (part.entity_ == edit.voxelSet_) {
                partId = part.id_;
                break;
            }
        }
        editedSets.emplace_back(edit.voxelSet_, std::move(partId));
    }
    auto edits = std::make_shared<std::vector<UndoEdit>>(std::move(g_editor.pendingStroke_));
    auto applyEdits = [edits, editedSets, bindingChange](bool redo) {
        std::unordered_map<IREntity::EntityId, IREntity::EntityId> liveEntities;
        liveEntities.reserve(editedSets.size());
        for (const auto &[originalEntity, partId] : editedSets) {
            IREntity::EntityId liveEntity = originalEntity;
            if (!partId.empty()) {
                liveEntity = IREntity::kNullEntity;
                for (const EditorPart &part : g_editor.entityScene_.parts()) {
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
        refreshLocalPartEdit();
        if (bindingChange) {
            setPartBinding(
                g_editor,
                bindingChange->partId_,
                redo ? bindingChange->after_ : bindingChange->before_,
                bindingChange->sliderSync_
            );
        }
    };
    IRVoxelEditor::pushDocumentUndo({
        "VOXEL STROKE",
        [applyEdits]() { applyEdits(false); },
        [applyEdits]() { applyEdits(true); },
        {},
    });
    g_editor.pendingStroke_.clear();
    g_editor.pendingStroke_.reserve(kUndoStrokeReserve);
    if (!derivedStateAlreadySynced) {
        for (const auto &editedSet : editedSets) {
            IREntity::getComponent<C_VoxelSetNew>(editedSet.first).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit();
}

// World cell of `set`'s cell (0,0,0). A set's translation is its anchor, not
// its minimum corner, so every world-to-cell conversion goes through here.
ivec3 voxelSetCellOrigin(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform) {
    return IRMath::roundVec3HalfUp(worldTransform.translation_ + voxelSetLocalOrigin(set));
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

ConstructionPlane editorStampPlane() {
    return {
        vec3(IRMath::roundVec3HalfUp(g_editor.editableSceneOrigin_)),
        g_editor.editableSceneSize_
    };
}

std::optional<ConstructionPlane> editorConstructionPlane() {
    if (g_editor.shapesPanel_.visible() && !g_editor.eraseMode_)
        return editorStampPlane();
    return constructionPlane(g_editor.editableVoxelSet_);
}

void resetEditorView() {
    if (authoringInteractionBlocked())
        return;
    const auto center = editorPlaneCenter();
    IRPrefab::Camera::setYawPitch(0.0f, 0.0f);
    IRPrefab::CursorPivot::setFocusPreservingView(center);
    if (g_editor.homeZoom_ > 0.0f)
        IRRender::setCameraZoom(g_editor.homeZoom_);
    const auto area = visibleEditorWorkarea();
    const vec2 target = area ? area->center() : vec2(IRPrefab::Layout::guiCanvasSize()) * 0.5f;
    moveEditorViewBy(
        vec2(IRRender::guiTrixelToScreenPx(target)) -
        vec2(IRRender::worldPos3DToMouseScreenPxExact(center))
    );
}

std::optional<vec3> resolveOrbitFocus(IREntity::EntityId) {
    if (const auto hit = pickEditable())
        return hit->worldHitPos_;
    if (g_editor.shapesPanel_.visible() && !g_editor.eraseMode_)
        return IRPrefab::CursorPivot::resolveFloorWorld(editorStampPlane().center().z);
    const auto entity = g_editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity)
        return std::nullopt;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!set || !world)
        return std::nullopt;
    const float floorHeight =
        static_cast<float>(
            voxelSetCellOrigin(*set.value(), *world.value()).z + set.value()->size_.z
        ) -
        0.5f;
    return IRPrefab::CursorPivot::resolveFloorWorld(floorHeight);
}

// World point of set-local point @p local under the part's whole world
// transform: the point REBUILD_GRID_VOXELS carries cell @p local to, scaled
// and turned about the translation. At identity it is the cell origin plus
// @p local.
vec3 voxelSetLocalToWorld(
    const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 local
) {
    const vec3 fromPivot =
        vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_ + local;
    return worldTransform.translation_ +
           IRMath::rotateVectorByQuat(worldTransform.scale_ * fromPivot, worldTransform.rotation_);
}

// Inverse of voxelSetLocalToWorld; none for a set scaled to zero on an axis.
std::optional<vec3>
voxelSetWorldToLocal(const C_VoxelSetNew &set, const C_WorldTransform &worldTransform, vec3 world) {
    const vec3 scale = worldTransform.scale_;
    if (scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f)
        return std::nullopt;
    const vec3 fromPivot = IRMath::rotateVectorByQuat(
                               world - worldTransform.translation_,
                               IRMath::quatInverse(worldTransform.rotation_)
                           ) /
                           scale;
    return fromPivot -
           (vec3(voxelSetCellOrigin(set, worldTransform)) - worldTransform.translation_);
}

// Computes the local index inside `set` for a world voxel position.
// Returns true and writes `outLocal`/`outFlat` if the target lies in
// the set's bounds; false otherwise.
bool worldVoxelToLocal(
    const C_VoxelSetNew &set,
    const C_WorldTransform &worldTransform,
    ivec3 worldVoxel,
    ivec3 &outLocal,
    std::size_t &outFlat
) {
    if (set.numVoxels_ <= 0 || set.voxels_.empty()) {
        return false;
    }
    outLocal = worldVoxel - voxelSetCellOrigin(set, worldTransform);
    if (outLocal.x < 0 || outLocal.x >= set.size_.x || outLocal.y < 0 ||
        outLocal.y >= set.size_.y || outLocal.z < 0 || outLocal.z >= set.size_.z) {
        return false;
    }
    outFlat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(outLocal, set.size_));
    return outFlat < set.voxels_.size();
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
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId = 0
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
            applyEdit(entity, set, local, flat, place, color, boneId);
    });
}

// Fill voxels along the dominant axis between worldA and worldB.
void applyFillLine(
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldA,
    ivec3 worldB,
    bool place,
    Color color,
    std::uint8_t boneId = 0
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
            applyEdit(entity, set, local, flat, place, color, boneId);
    }
}

// Flood-fill all cells in the axis-plane of `faceNormal` starting from `worldHit`.
// 4-connected BFS restricted to the plane (fixedAxis = the normal's non-zero axis).
void applyFillFace(
    IREntity::EntityId entity,
    C_VoxelSetNew &set,
    const C_WorldTransform &gpos,
    ivec3 worldHit,
    ivec3 faceNormal,
    bool place,
    Color color,
    std::uint8_t boneId = 0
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
    if (startFlat < 0 || static_cast<std::size_t>(startFlat) >= set.voxels_.size())
        return;
    visited[static_cast<std::size_t>(startFlat)] = true;

    std::queue<ivec3> q;
    q.push(startLocal);
    while (!q.empty()) {
        const ivec3 cur = q.front();
        q.pop();
        const int flat = IRMath::index3DtoIndex1D(cur, set.size_);
        if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels_.size())
            continue;
        applyEdit(entity, set, cur, static_cast<std::size_t>(flat), place, color, boneId);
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
void updateGhostShape(ivec3 worldA, ivec3 worldB, bool lineMode) {
    g_editor.fillTool_.ghostVisible_ = true;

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
    g_editor.fillTool_.ghostBox_ = box;
}

void hideSculptGhost() {
    g_editor.fillTool_.ghostVisible_ = false;
}

void refreshPendingSculptSets() {
    std::vector<IREntity::EntityId> touched;
    for (const UndoEdit &edit : g_editor.pendingStroke_) {
        if (std::find(touched.begin(), touched.end(), edit.voxelSet_) == touched.end()) {
            touched.push_back(edit.voxelSet_);
            IREntity::getComponent<C_VoxelSetNew>(edit.voxelSet_).resyncAfterAuthoredEdits();
        }
    }
    refreshLocalPartEdit();
}

void cancelSculptStroke() {
    if (!g_editor.sculpt_.dragging_)
        return;
    for (auto edit = g_editor.pendingStroke_.rbegin(); edit != g_editor.pendingStroke_.rend();
         ++edit) {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(edit->voxelSet_);
        const auto flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(edit->localIdx_, set.size_));
        set.mutableAuthoredRecords()[flat] = edit->before_;
    }
    refreshPendingSculptSets();
    g_editor.pendingStroke_.clear();
    g_editor.sculpt_.dragging_ = false;
    hideSculptGhost();
}

void finishSculptStroke() {
    if (!g_editor.sculpt_.dragging_)
        return;
    g_editor.sculpt_.dragging_ = false;
    commitStroke(true);
    hideSculptGhost();
}

// Camera controls run in RENDER, after sculpt INPUT. Claim the chord from raw
// input before either consumer runs, and retain it through the left release.
bool updateCameraGestureOwnership() {
    const auto active = [](IRInput::KeyMouseButtons button) {
        return IRInput::checkKeyMouseButton(button, IRInput::PRESSED) ||
               IRInput::checkKeyMouseButton(button, IRInput::HELD) ||
               IRInput::checkKeyMouseButton(button, IRInput::RELEASED);
    };
    const bool customCameraInput = g_editor.sculpt_.viewportScrolled_ ||
                                   active(IRInput::kMouseButtonRight) ||
                                   active(IRInput::kKeyButtonQ) || active(IRInput::kKeyButtonE);
    IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(g_editor.gizmoDragSystem_)
        ->queueCameraInput(customCameraInput);
    g_editor.sculpt_.cameraInputBlocked_ = g_editor.sculpt_.cameraGesture_.poll(customCameraInput);
    if (g_editor.sculpt_.cameraInputBlocked_) {
        // Live brush cells remain one completed stroke. Deferred tools have
        // authored nothing yet, so orbit cancels their pending release commit.
        finishSculptStroke();
        g_editor.fillTool_.dragging_ = false;
        hideSculptGhost();
    }
    return g_editor.sculpt_.cameraInputBlocked_;
}

bool farSidePlacementHeld() {
    return IRInput::checkKeyMouseButton(IRInput::kKeyButtonI, IRInput::HELD);
}

struct SculptTarget {
    ivec3 local_{};
    ivec3 world_{};
    int axis_ = 2;
    float planeOffset_ = 0.0f;
    bool floor_ = false;
};

std::optional<SculptTarget> sculptTarget(bool erase, bool paint, bool inverted) {
    const auto entity = g_editor.editableVoxelSet_;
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
void fillOutlinedPlane(Color color) {
    const auto entity = g_editor.editableVoxelSet_;
    if (entity == IREntity::kNullEntity || !isEditable(entity)) {
        g_editor.sculpt_.feedback_ = "Select an editable voxel part";
        return;
    }
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, entity);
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
        if (!g_editor.layerManager_.isVisible(voxel.layer_id_)) {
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
        g_editor.anim_.playing_ = false;
        for (const auto cell : cells) {
            const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
            // An outline bounds the whole operation, including when symmetry is enabled.
            applyEditRaw(canonical, set, cell, flat, true, color, 0);
        }
        commitStroke();
        g_editor.sculpt_.feedback_ = "Filled " + std::to_string(cells.size()) + " cells";
        return;
    }
    g_editor.sculpt_.feedback_ = "Click inside a closed outline";
}

void applySculptCell(ivec3 local) {
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
    if (!cellInBounds(local, set.size_))
        return;
    const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(local, set.size_));
    if (g_editor.sculpt_.visited_[flat])
        return;
    g_editor.sculpt_.visited_[flat] = true;
    const bool occupied = set.voxels_[flat].color_.alpha_ != 0;
    if ((g_editor.sculpt_.erase_ || g_editor.sculpt_.paint_) ? !occupied : occupied)
        return;
    applyEdit(
        g_editor.sculpt_.target_,
        set,
        local,
        flat,
        !g_editor.sculpt_.erase_,
        g_editor.sculpt_.color_,
        g_editor.sculpt_.bone_,
        g_editor.sculpt_.paint_
    );
}

void drawAuthoringPrimitives() {
    if (g_editor.bonePaint_.active_ || g_editor.classPaintMode_ || g_editor.loftTool_.active_ ||
        authoringInteractionBlocked() || g_editor.sculpt_.cameraInputBlocked_ ||
        g_editor.profileFrames_ > 0)
        hideSculptGhost();
    auto &lines = g_editor.authoringLines_;
    auto &triangles = g_editor.authoringTriangles_;
    lines.clear();
    triangles.clear();
    if (!g_editor.lodPreview_.active() && g_editor.sculpt_.showGrid_) {
        if (const auto plane = editorConstructionPlane())
            appendConstructionGridLines(plane->origin_, plane->size_, lines);
    }
    // Camera controls run after INPUT; refresh an idle hover against the view
    // that this render pass presents, without applying another edit.
    if (g_editor.fillTool_.ghostVisible_ && !g_editor.fillTool_.dragging_ &&
        !g_editor.sculpt_.dragging_) {
        const auto target = sculptTarget(
            g_editor.eraseMode_,
            g_editor.sculpt_.tool_ == SculptTool::PAINT,
            farSidePlacementHeld()
        );
        if (target)
            updateGhostShape(target->world_, target->world_, false);
        else
            hideSculptGhost();
    }
    if (g_editor.sessionId_ == Session::Id::SCREEN_ALIGNMENT && g_editor.alignmentShot_ >= 0) {
        const auto phase = screenAlignmentPhase(g_editor.alignmentShot_);
        if (phase == ScreenAlignmentPhase::COMMIT || phase == ScreenAlignmentPhase::FLOOR_COMMIT)
            hideSculptGhost();
        if (phase == ScreenAlignmentPhase::OCCLUDED_GHOST ||
            phase == ScreenAlignmentPhase::GHOST_ONLY) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
            const auto &world =
                IREntity::getComponent<C_WorldTransform>(g_editor.editableVoxelSet_);
            g_editor.fillTool_.ghostVisible_ = true;
            g_editor.fillTool_.ghostBox_ = fillGhostBox(
                screenAlignmentSourceCell(g_editor),
                screenAlignmentSourceCell(g_editor)
            );
            g_editor.fillTool_.ghostBox_.center_ +=
                vec3(voxelSetCellOrigin(set, world)) + vec3(0, 0, 1.0f);
        }
    }
    if (g_editor.fillTool_.ghostVisible_) {
        const Color color = g_editor.palette_.color(g_editor.activeSwatchIdx_);
        const vec4 fill = vec4(color.red_, color.green_, color.blue_, 255) / 255.0f;
        IRPrefab::appendVisibleBox(
            g_editor.fillTool_.ghostBox_.center_,
            vec3(g_editor.fillTool_.ghostBox_.params_) * 0.5f,
            vec4(vec3(fill), 0.35f),
            vec4(0.9f, 0.95f, 1.0f, 0.8f),
            IRPrefab::Camera::getViewRotation(),
            triangles,
            lines
        );
    }
    if (g_editor.shapesPanel_.visible() && !authoringInteractionBlocked() &&
        !g_editor.sculpt_.cameraInputBlocked_) {
        const bool erase = g_editor.shapesPanel_.eraseMode();
        const auto entity = g_editor.editableVoxelSet_;
        const auto plane = erase ? constructionPlane(entity) : std::nullopt;
        const auto origin = plane ? plane->origin_ : vec3(0);
        const auto ray = IRRender::unprojectView(vec2(0), 3.0f);
        g_editor.shapePlacement_.append(
            ray,
            erase ? Color{255, 45, 25, 255} : g_editor.palette_.color(g_editor.activeSwatchIdx_),
            triangles,
            lines,
            origin,
            erase
        );
        if (erase && plane && isEditable(entity)) {
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
            const auto records = set.authoredRecords();
            g_editor.shapePlacement_.appendAffectedCells(
                ray,
                origin,
                set.size_,
                [&](ivec3 cell) {
                    const auto &voxel = records[IRMath::index3DtoIndex1D(cell, set.size_)];
                    return voxel.color_.alpha_ != 0 &&
                           g_editor.layerManager_.isVisible(voxel.layer_id_);
                },
                triangles,
                lines
            );
        }
    }
    if (g_editor.arrayPreviewEnabled_ && !authoringInteractionBlocked() &&
        (g_editor.workspace_ == Workspace::ASSEMBLE || g_editor.workspace_ == Workspace::ALL))
        g_editor.arrayPreview_.append(IRRender::unprojectView(vec2(0), 3.0f), triangles, lines);
    g_editor.authoringPrimitives_.draw(lines, triangles);
}

void updateSculptBrush(bool blocked, Color color, std::uint8_t bone, bool inverted) {
    const bool pressed = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool held = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
    const bool released =
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (g_editor.sculpt_.dragging_ && released) {
        finishSculptStroke();
        return;
    }
    if (blocked) {
        hideSculptGhost();
        return;
    }
    if (g_editor.sculpt_.dragging_) {
        if (!held)
            return;
        const auto local = pickEditablePlane(
            g_editor.sculpt_.target_,
            g_editor.sculpt_.planeAxis_,
            g_editor.sculpt_.planeSlice_,
            g_editor.sculpt_.planeOffset_
        );
        if (!local) {
            hideSculptGhost();
            return;
        }
        forEachStrokeCell(g_editor.sculpt_.lastCell_, *local, applySculptCell);
        g_editor.sculpt_.lastCell_ = *local;
        refreshPendingSculptSets();
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
        const auto &world = IREntity::getComponent<C_WorldTransform>(g_editor.sculpt_.target_);
        const auto cell = voxelSetCellOrigin(set, world) + *local;
        updateGhostShape(cell, cell, false);
        return;
    }
    const auto target =
        sculptTarget(g_editor.eraseMode_, g_editor.sculpt_.tool_ == SculptTool::PAINT, inverted);
    if (!target) {
        hideSculptGhost();
        return;
    }
    updateGhostShape(target->world_, target->world_, false);
    if (!pressed)
        return;
    g_editor.anim_.playing_ = false;
    g_editor.sculpt_.dragging_ = true;
    g_editor.sculpt_.erase_ = g_editor.eraseMode_;
    g_editor.sculpt_.paint_ = g_editor.sculpt_.tool_ == SculptTool::PAINT;
    g_editor.sculpt_.target_ = g_editor.editableVoxelSet_;
    g_editor.sculpt_.planeAxis_ = target->axis_;
    g_editor.sculpt_.planeSlice_ = target->local_[target->axis_];
    g_editor.sculpt_.planeOffset_ = target->planeOffset_;
    g_editor.sculpt_.lastCell_ = target->local_;
    g_editor.sculpt_.color_ = color;
    g_editor.sculpt_.bone_ = bone;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.sculpt_.target_);
    g_editor.sculpt_.visited_.assign(set.voxels_.size(), false);
    applySculptCell(target->local_);
    refreshPendingSculptSets();
}

std::size_t eraseEditorShape(const ShapePlacementProposal &proposal) {
    const auto entity = g_editor.editableVoxelSet_;
    if (authoringInteractionBlocked() || entity == IREntity::kNullEntity || !isEditable(entity))
        return 0;
    const auto canonical = g_editor.localEdit_.canonical(g_editor.entityScene_, entity);
    if (canonical == IREntity::kNullEntity)
        return 0;
    finishSculptStroke();
    auto &set = IREntity::getComponent<C_VoxelSetNew>(canonical);
    const auto low = IRMath::max(proposal.lower_, ivec3(0));
    const auto high =
        IRMath::min(proposal.lower_ + proposal.size_ - ivec3(1), set.size_ - ivec3(1));
    std::size_t changed = 0;
    IRMath::iterateAABB(low, high, [&](int x, int y, int z) {
        const ivec3 cell(x, y, z);
        const auto flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
        const auto &voxel = set.authoredRecords()[flat];
        if (voxel.color_.alpha_ == 0 || !g_editor.layerManager_.isVisible(voxel.layer_id_) ||
            !primitiveShapeCell(proposal.shape_, cell - proposal.lower_, proposal.size_))
            return;
        // The cutter bounds this edit: mirrors and rotational groups must not
        // erase outside its preview or into another selected-part sibling.
        applyEditRaw(canonical, set, cell, flat, false, Color{}, 0);
        ++changed;
    });
    if (changed != 0) {
        g_editor.anim_.playing_ = false;
        commitStroke();
    }
    g_editor.documentStatus_ = "Shape erased " + std::to_string(changed) + " occupied cells.";
    return changed;
}

void updateShapePlacement(bool blocked) {
    auto &draft = g_editor.shapePlacement_;
    auto &panel = g_editor.shapesPanel_;
    hideSculptGhost();
    const bool press = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool release = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
    if (blocked) {
        draft.cancel();
        return;
    }
    const auto request = panel.selection();
    const bool erase = panel.eraseMode();
    const auto entity = g_editor.editableVoxelSet_;
    if (erase && (entity == IREntity::kNullEntity || !isEditable(entity))) {
        draft.cancel();
        panel.showStatus("Select a part / use Local Edit");
        return;
    }
    if (g_editor.shapeEraseTarget_ != entity) {
        draft.cancel();
        g_editor.shapeEraseTarget_ = entity;
    }
    const auto editPlane = erase ? constructionPlane(entity) : std::nullopt;
    if (erase && !editPlane) {
        draft.cancel();
        return;
    }
    const auto plane = editPlane.value_or(editorStampPlane());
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
                g_editor.shapeEraseFootprintPlaneOffset_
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
                           g_editor.layerManager_.isVisible(voxel.layer_id_);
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
            const auto count = eraseEditorShape(proposal);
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
            g_editor.shapeEraseFootprintPlaneOffset_ = footprintPlaneOffset;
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

void activateSculptButton(std::size_t i) {
    finishSculptStroke();
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.sculpt_.feedback_.clear();
    g_editor.shapePlacement_.cancel();
    if (const auto tool = kSculptButtons[i].tool_) {
        g_editor.shapesPanel_.setVisible(false);
        g_editor.sculpt_.tool_ = *tool;
        g_editor.eraseMode_ = i == 1;
        g_editor.classPaintMode_ = false;
        g_editor.bonePaint_.active_ = false;
        g_editor.sculpt_.showGrid_ = true;
        g_editor.loftTool_.active_ = false;
    } else if (i == 5) {
        addEditorVoxelPart();
    } else if (i == 6) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(false);
    } else if (i == 7) {
        finishPartEdits();
        IRVoxelEditor::replayDocumentUndo(true);
    } else if (i == 8) {
        g_editor.sculpt_.showGrid_ = !g_editor.sculpt_.showGrid_;
    } else if (i == 11) {
        if (!g_editor.shapesPanel_.visible() && g_editor.localEdit_.active())
            g_editor.eraseMode_ = true;
        g_editor.shapesPanel_.setEraseMode(g_editor.eraseMode_);
        g_editor.shapesPanel_.setVisible(!g_editor.shapesPanel_.visible());
        g_editor.classPaintMode_ = false;
        g_editor.bonePaint_.active_ = false;
        g_editor.loftTool_.active_ = false;
    }
}

void updateSculptToolbar() {
    for (std::size_t i = 0; i < g_editor.sculpt_.buttons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(g_editor.sculpt_.buttons_[i]))
            IRCommand::invokeAction(kSculptToolbarActions[i].id_);
    }
    auto &panel = g_editor.shapesPanel_;
    panel.setEraseMode(g_editor.eraseMode_);
    const bool previousDrag = panel.dragMode();
    const auto request = panel.update();
    if (panel.eraseMode() != g_editor.eraseMode_ || panel.dragMode() != previousDrag) {
        g_editor.shapePlacement_.cancel();
        g_editor.eraseMode_ = panel.eraseMode();
    }
    if (panel.visible() && !panel.eraseMode() && g_editor.localEdit_.active()) {
        closeLocalPartEdit();
        g_editor.workspace_ = Workspace::SCULPT;
        g_editor.shapePlacement_.cancel();
    }
    if (request) {
        finishSculptStroke();
        if (panel.eraseMode()) {
            const auto entity = g_editor.editableVoxelSet_;
            if (entity != IREntity::kNullEntity && isEditable(entity)) {
                const auto &set = IREntity::getComponent<C_VoxelSetNew>(entity);
                auto lower = (set.size_ - request->size_) / 2;
                lower.z = set.size_.z - request->size_.z - panel.placementHeight();
                const auto count = eraseEditorShape({request->shape_, request->size_, lower});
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
        g_editor.shapePlacement_.cancel();
    }
    int active = -1;
    if (!g_editor.bonePaint_.active_ && !g_editor.classPaintMode_ && !g_editor.loftTool_.active_) {
        for (std::size_t i = 0; i < g_editor.sculpt_.buttons_.size(); ++i) {
            if (kSculptButtons[i].tool_ == g_editor.sculpt_.tool_ &&
                (g_editor.sculpt_.tool_ != SculptTool::BRUSH || (i == 1) == g_editor.eraseMode_)) {
                active = static_cast<int>(i);
                break;
            }
        }
    }
    if (g_editor.shapesPanel_.visible())
        active = 11;
    if (active != g_editor.sculpt_.highlightedButton_) {
        if (g_editor.sculpt_.highlightedButton_ >= 0)
            IRPrefab::Widget::setButtonLabel(
                g_editor.sculpt_.buttons_[g_editor.sculpt_.highlightedButton_],
                kSculptButtons[g_editor.sculpt_.highlightedButton_].label_
            );
        if (active >= 0)
            IRPrefab::Widget::setButtonLabel(
                g_editor.sculpt_.buttons_[active],
                "[" + std::string(kSculptButtons[active].label_) + "]"
            );
        g_editor.sculpt_.highlightedButton_ = active;
    }
}

void updateHierarchyPanel() {
    if (auto edit = g_editor.hierarchy_.update(g_editor.entityScene_)) {
        const auto replay = [edit = *edit](bool redo) {
            const auto result = applyReparentEdit(g_editor.entityScene_, edit, redo);
            if (!result.ok_) {
                g_editor.hierarchy_.showError(result.error_);
                IR_LOG_ERROR("Cannot restore parent: {}", result.error_);
            }
            selectEditorPart(g_editor.entityScene_.selectedIndex());
        };
        IRVoxelEditor::pushDocumentUndo(
            {"REPARENT PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
        );
        selectEditorPart(g_editor.entityScene_.selectedIndex());
    }
}

void finishPartEdits() {
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        const auto after = snapshotPartTransform(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.transformGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartTransform(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                refreshRecipeHandles(g_editor);
            };
            IRVoxelEditor::pushDocumentUndo(
                {"TRANSFORM PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        const auto after = snapshotPartLodBand(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.lodGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartLodBand(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                syncLodBandSliders();
            };
            IRVoxelEditor::pushDocumentUndo(
                {"PART LOD BAND", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
}

bool cancelPartEdits() {
    bool cancelled = false;
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        applyPartTransform(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.transformGesture_.cancel();
        auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
            g_editor.gizmoDragSystem_
        );
        drag->dragHandle_ = IREntity::kNullEntity;
        refreshRecipeHandles(g_editor);
        cancelled = true;
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        applyPartLodBand(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.lodGesture_.cancel();
        syncLodBandSliders();
        cancelled = true;
    }
    g_editor.suppressPartGesture_ = g_editor.suppressPartGesture_ || cancelled;
    g_editor.arrayPreviewRefresh_ = g_editor.arrayPreviewRefresh_ || cancelled;
    return cancelled;
}

void updatePartTransformHistory() {
    const auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
        g_editor.gizmoDragSystem_
    );
    if (drag->dragHandle_ == IREntity::kNullEntity) {
        if (g_editor.transformGesture_.active())
            finishPartEdits();
        return;
    }
    g_editor.arrayPreviewRefresh_ = true;
    if (g_editor.transformGesture_.active())
        return;
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ != drag->dragAnchor_)
            continue;
        auto before = IREntity::getComponent<C_LocalTransform>(part.entity_);
        before.translation_ = drag->dragStartAnchorPos_;
        before.rotation_ = drag->dragStartAnchorRot_;
        g_editor.transformGesture_.begin(part.id_, before);
        break;
    }
}

// Loft mask cell colors. Painted onto the GUI canvas by
// IRRender::drawMaskGridOntoCanvas in the EditorLoftRender system.
constexpr Color kLoftCellOn{180, 220, 180, 230};
constexpr Color kLoftCellOff{35, 38, 48, 220};

// Place voxels in the editable set wherever both loft masks agree (CSG
// intersection). Works entirely in local voxel indices: mask[x + z*sizeX]
// is true when the front (XZ) profile includes column x at height z, and
// mask[y + z*sizeY] when the side (YZ) profile includes column y at z.
// The masks are indexed at the scene size's stride, so a set of any other
// extent is refused: read at that set's stride, a painted cell would land in a
// different column. Returns whether the stamp ran.
bool applyLoft(Color color) {
    if (g_editor.editableVoxelSet_ == IREntity::kNullEntity)
        return false;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
    if (set.size_ != g_editor.editableSceneSize_) {
        IR_LOG_WARN(
            "Loft works on a {}x{}x{} set; the selected part is {}x{}x{}. Nothing stamped.",
            g_editor.editableSceneSize_.x,
            g_editor.editableSceneSize_.y,
            g_editor.editableSceneSize_.z,
            set.size_.x,
            set.size_.y,
            set.size_.z
        );
        return false;
    }
    const int sx = set.size_.x;
    const int sy = set.size_.y;
    const int sz = set.size_.z;
    if (static_cast<int>(g_editor.loftTool_.maskXZ_.size()) < sx * sz)
        return false;
    if (static_cast<int>(g_editor.loftTool_.maskYZ_.size()) < sy * sz)
        return false;
    IRMath::apply3DMaskIntersection(
        g_editor.loftTool_.maskXZ_,
        {sx, sz},
        g_editor.loftTool_.maskYZ_,
        sy,
        [&](int x, int y, int z) {
            const int flat = IRMath::index3DtoIndex1D({x, y, z}, set.size_);
            if (flat < 0 || static_cast<std::size_t>(flat) >= set.voxels_.size())
                return;
            applyEdit(
                g_editor.editableVoxelSet_,
                set,
                {x, y, z},
                static_cast<std::size_t>(flat),
                true,
                color
            );
        }
    );
    commitStroke();
    return true;
}

bool cursorOverModuleUi() {
    const vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (widgetContainsCursor(g_editor.componentsPanel_, cursor) ||
        widgetContainsCursor(g_editor.recipesPanel_, cursor))
        return true;
    for (const DockedModulePanel &docked : g_editor.dockedModulePanels_) {
        if (widgetContainsCursor(docked.panel_, cursor))
            return true;
    }
    return false;
}

bool cursorOverPartSizePanel() {
    return widgetContainsCursor(
        g_editor.partSizePanel_,
        IRPrefab::Layout::mousePositionInGuiTrixels()
    );
}

void panEditorView(vec2 windowDelta) {
    const auto delta =
        IRRender::windowPointsToFramebufferPx(windowDelta) / IRRender::getTriangleStepSizeScreen();
    IRRender::setCameraPosition2DIso(IRRender::getCameraPosition2DIso() + delta);
}

void zoomEditorAt(vec2 windowPoint, float octaves) {
    const auto anchor = IRRender::windowPointsToWorldPos3DAtViewDepth(windowPoint, 0.0f);
    const float zoom = IRMath::pow(
        2.0f,
        IRMath::clamp(
            IRMath::log2(IRRender::getCameraZoom().x) + octaves,
            IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
            IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
        )
    );
    IRRender::setCameraZoom(zoom);
    panEditorView(windowPoint - IRRender::worldPos3DToWindowPointsExact(anchor));
}

void updateSpatialViewportScroll(RotateParams &state) {
    using Phase = IRInput::PointerGesturePhase;
    const auto now = IRTime::Clock::now();
    if (state.scrollOrbit_ && !state.pointerStream_[0] &&
        now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const bool buttonNavigating = state.dragging_ || state.buttonNavigation_.poll();
    for (const auto &event : IRInput::pointerGestures()) {
        const bool magnify = event.kind_ == IRInput::PointerGestureKind::MAGNIFY;
        const std::size_t stream = magnify ? 1 : 0;
        const bool ended = IRWindow::hasGesturePhase(event.phase_, Phase::ENDED) ||
                           IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED);
        const bool began = IRWindow::hasGesturePhase(event.phase_, Phase::BEGAN);
        const bool phased = event.phase_ != Phase::NONE;
        const auto canStart = [&]() {
            const auto point = IRRender::windowPointsToGuiTrixel(vec2(event.windowPoint_));
            if (authoringInteractionBlocked() || g_editor.docks_.contains(point))
                return false;
            bool hit = false;
            IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id,
                                                     const C_Widget &widget) {
                if (!hit && widget.visible_)
                    hit = widgetContainsCursor(id, point);
            });
            return !hit;
        };
        if (began || (phased && !state.pointerStream_[stream] && !ended)) {
            state.pointerStream_[stream] = true;
            state.pointerOwned_[stream] = canStart() && !buttonNavigating;
        }
        const bool owned = state.pointerStream_[stream] ? state.pointerOwned_[stream] : canStart();
        const bool blocked = !owned || buttonNavigating || authoringInteractionBlocked();
        if (blocked) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
        if (ended) {
            state.pointerStream_[stream] = false;
            state.pointerOwned_[stream] = false;
            if (!magnify) {
                state.anchor_.end();
                state.scrollOrbit_ = false;
            }
        }
        // Momentum belongs to the OS scroll animation, not to a held camera gesture.
        if (blocked || event.momentumPhase_ != Phase::NONE ||
            IRWindow::hasGesturePhase(event.phase_, Phase::CANCELLED))
            continue;
        g_editor.sculpt_.viewportScrolled_ = true;
        const auto &preferences = g_editor.navigation_;
        if (event.kind_ == IRInput::PointerGestureKind::MAGNIFY) {
            zoomEditorAt(
                vec2(event.windowPoint_),
                static_cast<float>(event.magnification_) * preferences.pinchZoomRate_
            );
            continue;
        }
        const bool trackpad = preferences.scrollMode_ == NavigationScrollMode::TRACKPAD ||
                              (preferences.scrollMode_ == NavigationScrollMode::AUTO &&
                               event.source_ == IRInput::PointerGestureSource::PRECISE_SCROLL);
        const auto delta = vec2(event.scroll_);
        if (delta == vec2(0))
            continue;
        if (!trackpad) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            zoomEditorAt(vec2(event.windowPoint_), delta.y * g_editor.scrollZoomRate_);
            continue;
        }
        if ((event.modifiers_ & IRInput::kModifierShift) != 0) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
            panEditorView(delta * (10.0f * preferences.panSensitivity_));
            continue;
        }
        if (!state.scrollOrbit_) {
            const auto center = editorPlaneCenter();
            state.anchor_.beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
            state.scrollOrbit_ = true;
        }
        auto orbit = IRPrefab::Camera::getOrbitAngles();
        IRPrefab::Camera::setOrbitAngles(
            orbit.azimuth_ + delta.x * preferences.orbitSensitivity_,
            orbit.elevation_ + delta.y * preferences.orbitSensitivity_,
            orbit.roll_
        );
        state.anchor_.indicatorWindowPoint_ =
            IRRender::worldPos3DToWindowPointsExact(state.anchor_.focusWorld_);
        state.anchor_.updateIndicator();
        state.lastScroll_ = now;
        if (ended) {
            state.anchor_.end();
            state.scrollOrbit_ = false;
        }
    }
}

void updateViewportScroll(RotateParams &state) {
    g_editor.sculpt_.viewportScrolled_ = false;
    if (IRRender::isSpatialViewEnabled()) {
        updateSpatialViewportScroll(state);
        return;
    }
    const bool buttonNavigating = state.buttonNavigation_.poll();
    const vec2 delta = IRInput::scrollOffset();
    if (delta == vec2(0) && !state.scrollOrbit_)
        return;
    const auto now = IRTime::Clock::now();
    const auto mouse = IRPrefab::Layout::mousePositionInGuiTrixels();
    const bool blocked =
        documentInteractionBlocked() || g_editor.docks_.contains(mouse) ||
        g_editor.lodPreview_.active() || state.dragging_ ||
        IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED) ||
        buttonNavigating || IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        (g_editor.documentsEnabled_ && g_editor.documentPanel_.containsCursor(mouse)) ||
        g_editor.hierarchy_.containsCursor(mouse) || cursorOverPartSizePanel() ||
        cursorOverModuleUi() || widgetContainsCursor(g_editor.helpPanel_, mouse);
    // GLFW scroll offsets have no gesture-end phase. Retain a single pivot
    // across samples and retire its marker when the stream goes quiet.
    if (blocked || now - state.lastScroll_ > IRTime::MilliSeconds(180)) {
        if (state.scrollOrbit_)
            state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    if (blocked || delta == vec2(0))
        return;
    state.lastScroll_ = now;
    g_editor.sculpt_.viewportScrolled_ = true;
    if (IRMath::abs(delta.x) > IRMath::abs(delta.y)) {
        if (!state.scrollOrbit_ || !IRRender::hasRotationPivotFocus() ||
            IRRender::getRotationPivotFocus() != state.anchor_.focusWorld_) {
            const vec3 center = editorPlaneCenter();
            state.anchor_
                .beginAt(center, vec2(IRRender::worldPos3DToMouseScreenPxExact(center)), true);
            state.scrollOrbit_ = true;
        }
        constexpr float kRadiansPerScrollUnit = 0.04f;
        IRPrefab::Camera::rotateYaw(delta.x * kRadiansPerScrollUnit);
        state.anchor_.indicatorWindowPoint_ =
            vec2(IRRender::worldPos3DToMouseScreenPxExact(state.anchor_.focusWorld_));
        state.anchor_.updateIndicator();
        return;
    }
    if (state.scrollOrbit_) {
        state.anchor_.end();
        state.scrollOrbit_ = false;
    }
    const float logZoom =
        IRMath::log2(IRRender::getCameraZoom().x) + delta.y * g_editor.scrollZoomRate_;
    IRRender::setCameraZoom(
        IRMath::pow(
            2.0f,
            IRMath::clamp(
                logZoom,
                IRMath::log2(IRConstants::kTrixelCanvasZoomMin.x),
                IRMath::log2(IRConstants::kTrixelCanvasZoomMax.x)
            )
        )
    );
}

bool cursorOverEditorUi() {
    const IRMath::vec2 cursor = IRPrefab::Layout::mousePositionInGuiTrixels();
    if (g_editor.shapesPanel_.containsCursor(cursor) || g_editor.docks_.contains(cursor) ||
        IRPrefab::Widget::hoveredWidget() != IREntity::kNullEntity ||
        g_editor.hierarchy_.containsCursor(cursor) ||
        guiPointInRect(cursor, kSculptToolbarPos, kSculptToolbarSize) ||
        IRPrefab::Widget::isHovered(g_editor.palettePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.layerPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.partsPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.lodPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayPanel_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayTypeList_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayCountSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayDistanceSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayStepYSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayStepZSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayYawSlider_) ||
        IRPrefab::Widget::isHovered(g_editor.arrayApplyButton_) ||
        IRPrefab::Widget::isHovered(g_editor.bakePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.bonePaint_.bonePanel_) ||
        IRPrefab::Widget::isHovered(g_editor.skeletonPanel_) ||
        (g_editor.documentsEnabled_ && g_editor.documentPanel_.containsCursor(cursor)) ||
        cursorOverPartSizePanel() || cursorOverModuleUi()) {
        return true;
    }
    for (IREntity::EntityId swatch : g_editor.paletteSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    for (IREntity::EntityId swatch : g_editor.bonePaint_.boneSwatches_) {
        if (IRPrefab::Widget::isHovered(swatch))
            return true;
    }
    return false;
}

DocumentLocation legacyDocumentLocation() {
    return {std::string(kSceneSaveDir), std::string(kSceneBaseName)};
}

void settleDocumentEdits() {
    endRecipeHandleDrag(g_editor);
    finishSculptStroke();
    finishPartEdits();
    for (const auto &row : g_editor.componentFieldRows_) {
        if (row.input_ != IREntity::kNullEntity && !row.checkbox_)
            IREntity::getComponent<C_WidgetState>(row.input_).focused_ = false;
    }
    updateComponentsPanel(g_editor);
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.anim_.playing_ = false;
}

void clearDocumentRig() {
    if (g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity &&
        IREntity::entityExists(g_editor.jointTool_.rigRoot_))
        IREntity::destroyTree(g_editor.jointTool_.rigRoot_);
    g_editor.jointTool_ = {};
}

void installDocumentRig(const std::optional<IRAsset::Rig> &rig) {
    clearDocumentRig();
    if (!rig)
        return;
    const auto root = ensureRigRoot();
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
        g_editor.jointTool_.parentIdx_.push_back(
            atRoot ? -1 : static_cast<int>(joint.parentIndex_)
        );
    }
    auto &skeleton = IREntity::getComponent<C_Skeleton>(root);
    skeleton.joints_ = std::move(joints);
    skeleton.bindPose_ = IRPrefab::Rig::bindPose(*rig);
}

std::string compositeDocumentError() {
    if (g_editor.anim_.frameCount() != 1 || hasRigForCompositeConversion())
        return "Composite documents cannot save animation frames or rigs yet.";
    const auto &layers = g_editor.layerManager_.layers();
    if (layers.size() != 1 || layers[0].id_ != 0 || layers[0].name_ != "default" ||
        !layers[0].visible_ || g_editor.layerManager_.activeLayerId() != 0 ||
        layers[0].colorTag_.red_ != 180 || layers[0].colorTag_.green_ != 180 ||
        layers[0].colorTag_.blue_ != 200 || layers[0].colorTag_.alpha_ != 255)
        return "Composite documents cannot save layer metadata yet.";
    return {};
}

bool saveDocumentAt(const DocumentLocation &location) {
    settleDocumentEdits();
    if (!location.valid()) {
        g_editor.document_.failed("Enter a directory and a single filename for this document.");
        return false;
    }
    std::string error;
    const auto opposite =
        std::filesystem::path(location.directory_) /
        (g_editor.entitySceneMode_ ? IRAsset::voxelFrameFileName(location.baseName_, 0)
                                   : location.baseName_ + ".prefab.lua");
    std::error_code pathError;
    if (std::filesystem::exists(opposite, pathError) || pathError) {
        g_editor.document_.failed(
            "Target already belongs to another document kind; use a different name."
        );
        return false;
    }
    if (g_editor.entitySceneMode_) {
        error = compositeDocumentError();
        if (error.empty()) {
            const auto saved = g_editor.entityScene_.save(
                location.directory_,
                location.baseName_,
                g_editor.moduleHost_.recipes()
            );
            if (!saved.ok_)
                error = saved.error_;
        }
    } else {
        snapshotLiveToFrame(g_editor.anim_.activeFrame_);
        std::vector<std::vector<C_Voxel>> snapshots;
        for (const auto &frame : g_editor.anim_.frames_)
            snapshots.push_back(frame.voxels_);
        std::optional<IRAsset::Rig> rig;
        if (g_editor.jointTool_.rigRoot_ != IREntity::kNullEntity) {
            rig = skeletonToRig(g_editor.jointTool_.rigRoot_, g_editor.jointTool_.parentIdx_);
            const auto &joints =
                IREntity::getComponent<C_Skeleton>(g_editor.jointTool_.rigRoot_).joints_;
            for (std::size_t index = 0; index < rig->joints_.size(); ++index) {
                const auto name = IREntity::getComponentOptional<C_JointName>(joints[index]);
                if (name)
                    rig->joints_[index].name_ = (*name)->name_;
            }
        }
        const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        const auto saved = saveEditorScene(
            location.directory_,
            location.baseName_,
            snapshots,
            set.size_,
            g_editor.layerManager_,
            g_editor.anim_,
            g_editor.symmetry_,
            rig ? &*rig : nullptr
        );
        if (!saved.ok_)
            error = saved.errorMsg_;
    }
    if (!error.empty()) {
        g_editor.document_.failed(error);
        g_editor.documentStatus_ = "SAVE FAILED: " + error;
        return false;
    }
    g_editor.document_.saved(location);
    g_editor.documentPanel_.setTarget(location);
    g_editor.documentStatus_ = "SAVED " + location.baseName_;
    return true;
}

// The replacement set allocates while the current document remains alive.
// A failed allocation or decode leaves the current selection and history intact.
bool replaceWithSingleDocument(
    LoadResult loaded, const DocumentLocation &location, bool newlyCreated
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
        g_editor.document_.failed(
            "Not enough voxel storage to open this document; current document kept."
        );
        return false;
    }
    closeLocalPartEdit();
    destroyRecipeHandles(g_editor);
    const auto oldSingle =
        g_editor.entitySceneMode_ ? IREntity::kNullEntity : g_editor.editableVoxelSet_;
    g_editor.entityScene_.clear();
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    g_editor.entitySceneMode_ = false;
    g_editor.editableVoxelSet_ = replacement;
    g_editor.sceneVoxelSetEntity_ = replacement;
    g_editor.editableSceneSize_ = loaded.gridSize_;
    g_editor.editableSceneOrigin_ = origin;
    g_editor.anim_ = {};
    g_editor.anim_.frames_.clear();
    for (auto &frame : loaded.frameSnapshots_)
        g_editor.anim_.frames_.push_back(VoxelFrame{std::move(frame)});
    g_editor.anim_.fps_ = loaded.fps_;
    g_editor.anim_.loopMode_ = loaded.loopMode_;
    g_editor.anim_.activeFrame_ = loaded.activeFrame_;
    g_editor.symmetry_ = loaded.symmetry_;
    g_editor.layerManager_.resetAndLoad(loaded.layers_, loaded.activeLayerId_, loaded.nextLayerId_);
    installDocumentRig(loaded.rig_);
    g_editor.loftTool_.maskXZ_.assign(
        static_cast<std::size_t>(g_editor.editableSceneSize_.x) * g_editor.editableSceneSize_.z,
        false
    );
    g_editor.loftTool_.maskYZ_.assign(
        static_cast<std::size_t>(g_editor.editableSceneSize_.y) * g_editor.editableSceneSize_.z,
        false
    );
    if (g_editor.partsList_ != IREntity::kNullEntity)
        IRPrefab::Widget::setListItems(g_editor.partsList_, {});
    clearUndoHistory();
    syncAnimationControls();
    syncPartSizeReadout();
    if (g_editor.fpsSlider_ != IREntity::kNullEntity) {
        auto &slider = IREntity::getComponent<C_WidgetSlider>(g_editor.fpsSlider_);
        slider.minValue_ = IRMath::min(slider.minValue_, g_editor.anim_.fps_);
        slider.maxValue_ = IRMath::max(slider.maxValue_, g_editor.anim_.fps_);
        slider.currentValue_ = g_editor.anim_.fps_;
    }
    for (const auto &layer : g_editor.layerManager_.layers()) {
        if (!layer.visible_)
            applyLayerVisibility(layer.id_, false);
    }
    if (newlyCreated) {
        g_editor.document_.created();
        g_editor.initialFocusDelay_ = 2;
    } else
        g_editor.document_.opened(location);
    g_editor.documentStatus_ =
        newlyCreated ? "NEW UNTITLED DOCUMENT" : "OPENED " + location.baseName_;
    return true;
}

bool openDocumentAt(const DocumentLocation &location) {
    if (!location.valid()) {
        g_editor.document_.failed("Enter a valid document directory and name.");
        return false;
    }
    std::error_code error;
    const auto directory = std::filesystem::path(location.directory_);
    const bool composite =
        std::filesystem::exists(directory / (location.baseName_ + ".prefab.lua"), error);
    if (error) {
        g_editor.document_.failed(error.message());
        return false;
    }
    const bool single = std::filesystem::exists(
        directory / IRAsset::voxelFrameFileName(location.baseName_, 0),
        error
    );
    if (error || composite == single) {
        g_editor.document_.failed(
            composite ? "Ambiguous name: both voxel and composite documents exist."
                      : "No document found at this directory and name."
        );
        return false;
    }
    if (!composite) {
        auto loaded = loadEditorScene(location.directory_, location.baseName_);
        if (!loaded.ok_) {
            g_editor.document_.failed(loaded.errorMsg_);
            return false;
        }
        return replaceWithSingleDocument(std::move(loaded), location, false);
    }
    closeLocalPartEdit();
    const auto oldSingle =
        g_editor.entitySceneMode_ ? IREntity::kNullEntity : g_editor.editableVoxelSet_;
    const auto loaded = g_editor.entityScene_.load(
        g_editor.moduleHost_.script(),
        location.directory_,
        location.baseName_,
        g_editor.moduleHost_.recipes()
    );
    if (!loaded.ok_) {
        g_editor.document_.failed(loaded.error_);
        return false;
    }
    if (oldSingle != IREntity::kNullEntity && IREntity::entityExists(oldSingle))
        IREntity::destroyTree(oldSingle);
    clearDocumentRig();
    g_editor.layerManager_ = {};
    g_editor.anim_ = {};
    g_editor.symmetry_ = {};
    enterEntitySceneMode();
    clearUndoHistory();
    selectEditorPart(g_editor.entityScene_.selectedIndex());
    g_editor.document_.opened(location);
    g_editor.documentStatus_ = "OPENED " + location.baseName_;
    return true;
}

void performPendingDocumentAction() {
    auto &document = g_editor.document_;
    if (!document.pendingReady())
        return;
    const auto action = document.pendingAction();
    const auto target = document.pendingLocation();
    bool success = true;
    if (action == DocumentAction::CLOSE) {
        g_editor.documentCloseApproved_ = true;
        IRWindow::closeWindow();
        return;
    }
    if (action == DocumentAction::NEW_DOCUMENT) {
        LoadResult blank;
        blank.gridSize_ = nextPartSize();
        blank.layers_ = EditorLayerManager{}.layers();
        const std::size_t count =
            static_cast<std::size_t>(blank.gridSize_.x) * blank.gridSize_.y * blank.gridSize_.z;
        blank.frameSnapshots_.push_back(std::vector<C_Voxel>(count, C_Voxel{Color{0, 0, 0, 0}}));
        success = replaceWithSingleDocument(std::move(blank), {}, true);
    } else if (action == DocumentAction::OPEN || action == DocumentAction::RELOAD) {
        success = openDocumentAt(target);
        if (success)
            g_editor.documentPanel_.setTarget(target);
    }
    if (!success) {
        const auto error = document.error();
        document.cancelPending();
        document.failed(error);
    }
}

void requestDocumentAction(DocumentAction action, DocumentLocation target) {
    stopMotionPreview();
    settleDocumentEdits();
    closeLocalPartEdit();
    setTransformMode(false);
    g_editor.loftTool_.active_ = false;
    g_editor.jointTool_.active_ = false;
    g_editor.document_.request(action, std::move(target));
    performPendingDocumentAction();
}

void beginDocumentSave(bool saveAs) {
    settleDocumentEdits();
    const auto target = saveAs || !g_editor.document_.location().valid()
                            ? g_editor.documentPanel_.target()
                            : g_editor.document_.location();
    if (!target.valid()) {
        g_editor.document_.failed("Enter a directory and document name before saving.");
        return;
    }
    const auto path =
        std::filesystem::path(target.directory_) /
        (g_editor.entitySceneMode_ ? target.baseName_ + ".prefab.lua"
                                   : IRAsset::voxelFrameFileName(target.baseName_, 0));
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) {
        g_editor.document_.failed(error.message());
        return;
    }
    if (exists && (saveAs || target != g_editor.document_.location())) {
        g_editor.overwriteTarget_ = target;
        setTransformMode(false);
        g_editor.loftTool_.active_ = false;
        return;
    }
    if (saveDocumentAt(target))
        performPendingDocumentAction();
}

void restoreDocumentModalWidgets() {
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::DOCUMENT_MODAL);
}

void updateDocumentModalWidgets() {
    const bool blocked = documentInteractionBlocked();
    const auto &documentWidgets = g_editor.documentPanel_.widgets();
    if (!blocked) {
        restoreDocumentModalWidgets();
        return;
    }
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::DOCUMENT_MODAL, true);
        if (auto state = IREntity::getComponentOptional<C_WidgetState>(id))
            **state = {};
    });
    IRCommand::getCommandManager().setKeyboardCaptured(true);
}

void updateDocuments() {
    if (g_editor.helpGuard_.blocked())
        return;
    g_editor.documentEscapeHandled_ = false;
    if (!g_editor.documentsEnabled_)
        return;
    const auto action = g_editor.documentPanel_.poll();
    const bool escape = documentInteractionBlocked() &&
                        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED);
    if (action != DocumentPanelAction::NONE || escape)
        restoreDocumentModalWidgets();
    g_editor.documentEscapeHandled_ = escape;
    if (action == DocumentPanelAction::CANCEL || escape) {
        g_editor.overwriteTarget_.reset();
        g_editor.document_.cancelPending();
    } else if (action == DocumentPanelAction::CONFIRM_OVERWRITE && g_editor.overwriteTarget_) {
        const auto target = *g_editor.overwriteTarget_;
        g_editor.overwriteTarget_.reset();
        if (saveDocumentAt(target))
            performPendingDocumentAction();
    } else if (action == DocumentPanelAction::DISCARD) {
        g_editor.document_.discardPendingChanges();
        performPendingDocumentAction();
    } else if (action == DocumentPanelAction::SAVE_CHANGES || action == DocumentPanelAction::SAVE) {
        beginDocumentSave(false);
    } else if (action == DocumentPanelAction::SAVE_AS) {
        beginDocumentSave(true);
    } else if (action == DocumentPanelAction::OPEN) {
        requestDocumentAction(DocumentAction::OPEN, g_editor.documentPanel_.target());
    } else if (action == DocumentPanelAction::NEW_DOCUMENT) {
        requestDocumentAction(DocumentAction::NEW_DOCUMENT);
    }
    g_editor.documentPanel_.update(g_editor.document_, g_editor.overwriteTarget_.has_value());
    updateDocumentModalWidgets();
}

constexpr unsigned workspaceMask(Workspace workspace) {
    return 1u << static_cast<unsigned>(workspace);
}

unsigned workspaceMembership(ivec2 pos) {
    const auto inside = [pos](ivec2 origin, ivec2 size) {
        return guiPointInRect(vec2(pos), origin, size);
    };
    constexpr unsigned sculpt = workspaceMask(Workspace::SCULPT);
    constexpr unsigned assemble = workspaceMask(Workspace::ASSEMBLE);
    constexpr unsigned generate = workspaceMask(Workspace::GENERATE);
    constexpr unsigned animate = workspaceMask(Workspace::ANIMATE);
    if (inside(kPalettePanelPos, kPalettePanelSize))
        return sculpt | generate;
    if (inside(ivec2(4, 558), ivec2(120, 96)) || inside(kPartSizePanelPos, kPartSizePanelSize))
        return sculpt;
    if (inside(kPartsPanelPos, kPartsPanelSize))
        return sculpt | assemble | generate;
    if (inside(kHierarchyPanelPos, kHierarchyPanelSize) || inside(kLodPanelPos, kLodPanelSize) ||
        inside(kArrayPanelPos, kArrayPanelSize) ||
        inside(kComponentsPanelPos, kComponentsPanelSize))
        return assemble;
    if (inside(kBakePanelPos, kBakePanelSize))
        return generate;
    if (inside(kAnimPanelPos, kAnimPanelSize) || inside(kBonePanelPos, kBonePanelSize) ||
        inside(kSkeletonPanelPos, kSkeletonPanelSize))
        return animate;
    if (inside(kRecipesPanelPos, kRecipesPanelSize))
        return generate;
    for (const auto &panel : g_editor.dockedModulePanels_) {
        if (inside(panel.pos_, kModulePanelSize))
            return generate;
    }
    return 0;
}

void appendEditorFocusBounds(IREntity::EntityId entity, std::vector<vec3> &points) {
    if (entity == IREntity::kNullEntity)
        return;
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!world)
        return;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto shape = IREntity::getComponentOptional<C_ShapeDescriptor>(entity);
    if (!set && !shape)
        return;
    const float radius =
        shape ? IRMath::SDF::boundingRadius((*shape)->shapeType_, (*shape)->params_) : 0.0f;
    for (unsigned corner = 0; corner < 8; ++corner) {
        const vec3 side((corner & 1u) != 0u, (corner & 2u) != 0u, (corner & 4u) != 0u);
        if (set) {
            const vec3 local = side * vec3((*set)->size_) - vec3(0.5f);
            points.push_back(voxelSetLocalToWorld(**set, **world, local));
        } else {
            const vec3 local = (side * 2.0f - vec3(1.0f)) * radius;
            points.push_back(
                (*world)->translation_ +
                IRMath::rotateVectorByQuat((*world)->scale_ * local, (*world)->rotation_)
            );
        }
    }
}

std::vector<vec3> editorFocusPoints() {
    std::vector<vec3> points;
    if (g_editor.motionPreview_.active()) {
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(g_editor.motionPreview_.part(part.id_), points);
    } else if (g_editor.localEdit_.active())
        appendEditorFocusBounds(g_editor.localEdit_.proxy(), points);
    else if (
        const auto *part = g_editor.entityScene_.selectedPart(); g_editor.entitySceneMode_ && part
    )
        appendEditorFocusBounds(part->entity_, points);
    else if (g_editor.entitySceneMode_) {
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(part.entity_, points);
    } else
        appendEditorFocusBounds(g_editor.editableVoxelSet_, points);
    return points;
}

vec3 editorPlaneCenter() {
    if (!g_editor.motionPreview_.active()) {
        if (const auto plane = editorConstructionPlane())
            return plane->center();
    }
    // A shape, detached part or staged preview has no editable grid. Orbit
    // about the base of the volume that Focus frames in that workspace.
    const auto points = editorFocusPoints();
    if (!points.empty()) {
        vec3 low = points.front(), high = low;
        for (const auto point : points) {
            low = IRMath::min(low, point);
            high = IRMath::max(high, point);
        }
        return {(low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, high.z};
    }
    return editorStampPlane().center();
}

void focusEditorWorkarea() {
    finishSculptStroke();
    finishPartEdits();
    g_editor.documentStatus_ = focusEditorPoints(editorFocusPoints())
                                   ? "FOCUSED IN THE CLEAR WORK AREA"
                                   : "FOCUS: SELECT CONTENT AND MAKE ROOM IN THE VIEWPORT";
}

void stopMotionPreview() {
    if (!g_editor.motionPreview_.active())
        return;
    g_editor.motionPreview_.stop();
    g_editor.motionPlaying_ = false;
    g_editor.motionElapsed_ = 0.0f;
    g_editor.motionFocusDelay_ = 0;
    g_editor.motionPanel_.setVisible(false);
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::MOTION_PREVIEW);
    g_editor.motionView_.restore();
    IRPrefab::Widget::setButtonLabel(g_editor.motionButton_, "Preview");
    g_editor.documentStatus_ = "Motion preview closed; authored poses unchanged.";
}

void toggleMotionPreview() {
    if (g_editor.motionPreview_.active()) {
        stopMotionPreview();
        return;
    }
    settleDocumentEdits();
    closeLocalPartEdit();
    setTransformMode(false);
    g_editor.loftTool_.active_ = false;
    g_editor.jointTool_.active_ = false;
    g_editor.bonePaint_.active_ = false;
    g_editor.motionView_.capture();
    ivec3 stageSize(16);
    if (const auto *part = g_editor.entityScene_.selectedPart()) {
        if (const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(part->entity_))
            stageSize = (*set)->size_;
    }
    const vec3 offset = localEditStageOrigin(g_editor.entityScene_, stageSize);
    const auto result = g_editor.motionPreview_.begin(g_editor.entityScene_, offset);
    if (!result.ok_) {
        g_editor.documentStatus_ = result.error_;
        return;
    }
    const auto &documents = g_editor.documentPanel_.widgets();
    const auto &preview = g_editor.motionPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (id == g_editor.motionButton_ || id == g_editor.focusButton_ ||
            std::find(documents.begin(), documents.end(), id) != documents.end() ||
            std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::MOTION_PREVIEW);
    });
    g_editor.motionView_.focus(offset);
    g_editor.motionPanel_.setVisible(true);
    g_editor.motionPanel_.update(0, false);
    // Clone world transforms become available after the next transform pipeline.
    g_editor.motionFocusDelay_ = 2;
    IRPrefab::Widget::setButtonLabel(g_editor.motionButton_, "Done preview");
    g_editor.documentStatus_ = "AUTO SPIN PREVIEW: seek, play, reset; save keeps authored poses.";
}

void updateMotionPreview() {
    if (documentInteractionBlocked())
        return;
    if (IRPrefab::Widget::wasClicked(g_editor.motionButton_))
        toggleMotionPreview();
    if (!g_editor.motionPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            g_editor.motionButton_,
            !g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()
        );
        return;
    }
    if (IRPrefab::Widget::wasClicked(g_editor.focusButton_))
        focusEditorWorkarea();
    if (g_editor.motionFocusDelay_ > 0 && --g_editor.motionFocusDelay_ == 0) {
        std::vector<vec3> points;
        for (const auto &part : g_editor.entityScene_.parts())
            appendEditorFocusBounds(g_editor.motionPreview_.part(part.id_), points);
        if (!focusEditorPoints(points))
            g_editor.motionFocusDelay_ = 1;
    }
    const auto action = g_editor.motionPanel_.poll();
    if (action == MotionPreviewAction::DONE ||
        (!g_editor.documentEscapeHandled_ &&
         IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED))) {
        IRCommand::getCommandManager().setKeyboardCaptured(true);
        stopMotionPreview();
        return;
    }
    if (IRInput::checkKeyMouseButton(IRInput::kKeyButtonS, IRInput::PRESSED) &&
        IRInput::checkKeyMouseModifiers(IRInput::kModifierControl))
        beginDocumentSave(IRInput::checkKeyMouseModifiers(IRInput::kModifierShift));
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    if (action == MotionPreviewAction::PLAY_PAUSE) {
        g_editor.motionPlaying_ = !g_editor.motionPlaying_;
        g_editor.motionElapsed_ = 0.0f;
        if (g_editor.motionPlaying_ && g_editor.motionPreview_.tick() == kMotionPreviewLastTick)
            g_editor.motionPreview_.seek(0);
    } else if (action == MotionPreviewAction::STEP) {
        g_editor.motionPlaying_ = false;
        g_editor.motionPreview_.seek(
            IRMath::min(g_editor.motionPreview_.tick() + 1, kMotionPreviewLastTick)
        );
    } else if (action == MotionPreviewAction::RESET) {
        g_editor.motionPlaying_ = false;
        g_editor.motionElapsed_ = 0.0f;
        g_editor.motionPreview_.seek(0);
    } else if (g_editor.motionPanel_.requestedTick() != g_editor.motionPreview_.tick()) {
        g_editor.motionPlaying_ = false;
        g_editor.motionElapsed_ = 0.0f;
        g_editor.motionPreview_.seek(g_editor.motionPanel_.requestedTick());
    }
    if (g_editor.motionPlaying_ && !g_editor.motionPanel_.scrubbing()) {
        g_editor.motionElapsed_ += static_cast<float>(IRTime::deltaTime(IRTime::Events::UPDATE)) *
                                   kMotionPreviewTicksPerSecond;
        const int elapsedTicks = static_cast<int>(g_editor.motionElapsed_);
        g_editor.motionElapsed_ -= static_cast<float>(elapsedTicks);
        g_editor.motionPreview_.seek(
            IRMath::min(g_editor.motionPreview_.tick() + elapsedTicks, kMotionPreviewLastTick)
        );
        if (g_editor.motionPreview_.tick() == kMotionPreviewLastTick)
            g_editor.motionPlaying_ = false;
    }
    g_editor.motionPanel_.update(g_editor.motionPreview_.tick(), g_editor.motionPlaying_);
}

void closeLodComparison() {
    if (!g_editor.lodPreview_.active())
        return;
    g_editor.lodPreviewPanel_.setVisible(false);
    g_editor.lodPreview_.stop();
    g_editor.widgetHideReasons_.removeEverywhere(HideReason::LOD_COMPARISON);
    g_editor.lodView_.restore();
    g_editor.documentStatus_ = "LOD comparison closed; authored parts unchanged.";
}

void prepareLodCapture() {
    const auto request = g_editor.lodCapture_.request();
    if (!request)
        return;
    g_editor.lodPreview_.setTier(request->tier_);
    IRRender::setCameraZoom(request->zoom_);
    g_editor.lodCaptureSettle_ = 3;
}

void openLodComparison() {
    if (!g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()) {
        g_editor.documentStatus_ = "Create a part before comparing its LODs.";
        return;
    }
    settleDocumentEdits();
    closeLocalPartEdit();
    stopMotionPreview();
    setTransformMode(false);
    hideSculptGhost();
    g_editor.lodView_.capture();
    const auto offset = localEditStageOrigin(g_editor.entityScene_, ivec3(16));
    const auto result = g_editor.lodPreview_.begin(g_editor.entityScene_, offset);
    if (!result.ok_) {
        g_editor.documentStatus_ = result.error_;
        return;
    }
    std::vector<vec3> points;
    for (const auto &part : g_editor.entityScene_.parts())
        appendEditorFocusBounds(part.entity_, points);
    vec3 low = points.empty() ? vec3(0) : points.front();
    vec3 high = low;
    for (const auto point : points) {
        low = IRMath::min(low, point);
        high = IRMath::max(high, point);
    }
    g_editor.lodStageCenter_ = (low + high) * 0.5f + offset;
    g_editor.lodView_.focus(g_editor.lodStageCenter_);
    IRRender::setCameraVisualYaw(IRMath::degrees(g_editor.lodView_.yaw_));
    const auto &preview = g_editor.lodPreviewPanel_.widgets();
    IREntity::forEachComponent<C_Widget>([&](IREntity::EntityId id, C_Widget &widget) {
        if (std::find(preview.begin(), preview.end(), id) != preview.end())
            return;
        g_editor.widgetHideReasons_.add(id, widget, HideReason::LOD_COMPARISON);
    });
    const auto viewport = IRRender::getViewport();
    const int width = IRMath::min(1024, viewport.x / 16 * 16);
    const int height = IRMath::min(768, viewport.y / 16 * 16);
    IRRender::setCameraZoom(16.0f);
    g_editor.lodStageView_.capture();
    bool clipped = false;
    for (const auto point : points) {
        const vec2 pixel = IRRender::windowPointsToFramebufferPx(
            vec2(IRRender::worldPos3DToMouseScreenPxExact(point + offset))
        );
        const vec2 delta = IRMath::abs(pixel - vec2(viewport) * 0.5f);
        clipped = clipped || delta.x >= width * 0.5f || delta.y >= height * 0.5f;
    }
    g_editor.lodCapture_.begin({width, height}, clipped);
    prepareLodCapture();
}

void holdLodComparisonView() {
    if (!g_editor.lodPreview_.active())
        return;
    if (const auto request = g_editor.lodCapture_.request()) {
        g_editor.lodStageView_.restore();
        IRRender::setCameraZoom(request->zoom_);
    } else {
        g_editor.lodView_.restore();
    }
}

void captureLodComparison() {
    if (!g_editor.lodPreview_.active() || !g_editor.lodCapture_.request())
        return;
    if (g_editor.lodCaptureSettle_-- > 0)
        return;
    const auto request = *g_editor.lodCapture_.request();
    const auto origin = (IRRender::getViewport() - request.size_) / 2;
    auto image = IRRender::captureComparisonImage(origin, request.size_);
    if (!image || !g_editor.lodCapture_.accept(std::move(*image))) {
        closeLodComparison();
        g_editor.documentStatus_ = "Could not capture LOD comparison.";
        return;
    }
    if (g_editor.lodCapture_.complete()) {
        const vec2 pixelScale = IRRender::windowPointsToFramebufferPx(
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(128))) -
                                    vec2(IRRender::guiTrixelToScreenPx(vec2(0)))
                                ) /
                                128.0f;
        const int scale = IRMath::roundHalfUp(pixelScale.x);
        if (scale < 1 || IRMath::abs(pixelScale.x - scale) > 0.001f ||
            IRMath::abs(pixelScale.y - scale) > 0.001f ||
            !g_editor.lodPreviewPanel_.setImages(g_editor.lodCapture_, scale)) {
            closeLodComparison();
            g_editor.documentStatus_ =
                "LOD native-size comparison requires uniform integer UI scale.";
            return;
        }
        g_editor.lodPreviewPanel_.setVisible(true);
        g_editor.lodView_.restore();
    } else
        prepareLodCapture();
}

void updateLodComparison() {
    if (documentInteractionBlocked() || g_editor.motionPreview_.active())
        return;
    if (IRPrefab::Widget::wasClicked(g_editor.lodCompareButton_))
        openLodComparison();
    if (!g_editor.lodPreview_.active()) {
        IRPrefab::Widget::setDisabled(
            g_editor.lodCompareButton_,
            !g_editor.entityScene_.active() || g_editor.entityScene_.parts().empty()
        );
        return;
    }
    IRCommand::getCommandManager().setKeyboardCaptured(true);
    g_editor.lodPreviewPanel_.updateSelection();
    const auto action = g_editor.lodPreviewPanel_.poll();
    if (action == LodComparisonAction::DONE ||
        IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED)) {
        closeLodComparison();
    } else if (action == LodComparisonAction::REFRESH) {
        closeLodComparison();
        openLodComparison();
    } else if (action == LodComparisonAction::DERIVE) {
        const auto *source = g_editor.entityScene_.selectedPart();
        const auto derived =
            source ? deriveLodPart(
                         g_editor.entityScene_,
                         source->id_,
                         static_cast<IRRender::LodLevel>(g_editor.lodPreviewPanel_.selectedTier())
                     )
                   : std::nullopt;
        closeLodComparison();
        if (!derived)
            return;
        const auto restored =
            restoreDerivedLodPart(g_editor.entityScene_, g_editor.moduleHost_.script(), *derived);
        if (!restored.ok()) {
            g_editor.documentStatus_ = restored.error_;
            return;
        }
        commitPartCreation({restored.entity_});
        g_editor.documentStatus_ =
            derived->overlapsSourceBand_
                ? "LOD copy created. Source also uses this tier: narrow its band before editing."
                : "LOD copy created at the same size and origin. Edit this tier independently.";
    }
}

void selectWorkspace(std::size_t i) {
    if (static_cast<Workspace>(i) != Workspace::SCULPT)
        closeLocalPartEdit();
    finishSculptStroke();
    finishPartEdits();
    g_editor.fillTool_.dragging_ = false;
    hideSculptGhost();
    g_editor.shapesPanel_.setVisible(false);
    g_editor.workspace_ = static_cast<Workspace>(i);
    g_editor.loftTool_.active_ = false;
    if (g_editor.workspace_ != Workspace::ANIMATE && g_editor.workspace_ != Workspace::ALL) {
        g_editor.bonePaint_.active_ = false;
        g_editor.jointTool_.active_ = false;
        g_editor.anim_.playing_ = false;
    }
}

void updateWorkspaces() {
    if (g_editor.helpGuard_.blocked())
        return;
    if (authoringInteractionBlocked())
        return;
    g_editor.docks_.restoreClipped();
    g_editor.shapesPanel_.setVisible(g_editor.shapesPanel_.visible());
    if (g_editor.localEditButton_ != IREntity::kNullEntity) {
        if (IRPrefab::Widget::wasClicked(g_editor.localEditButton_))
            IRCommand::invokeAction(kLocalEditAction.id_);
        const auto *part = g_editor.entityScene_.selectedPart();
        IRPrefab::Widget::setDisabled(
            g_editor.localEditButton_,
            !g_editor.localEdit_.active() && (!part || part->kind_ != EditorPartKind::VOXEL_SET)
        );
        IRPrefab::Widget::setButtonLabel(
            g_editor.localEditButton_,
            g_editor.localEdit_.active() ? "Done edit" : "Local edit"
        );
    }
    if (g_editor.documentStatusLabel_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setLabelText(
            g_editor.documentStatusLabel_,
            clipToWidth(g_editor.documentStatus_, 450, widgetTextNow(IRRender::TextSize::SMALL))
        );
    }
    for (std::size_t i = 0; i < g_editor.workspaceButtons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(g_editor.workspaceButtons_[i]))
            IRCommand::invokeAction(kWorkspaceActions[i].id_);
        const bool selected = static_cast<std::size_t>(g_editor.workspace_) == i;
        IRPrefab::Widget::setButtonLabel(
            g_editor.workspaceButtons_[i],
            selected ? std::string(kSelectedWorkspaceMark) + kWorkspaceLabels[i]
                     : kWorkspaceLabels[i]
        );
    }
    IREntity::forEachComponent<C_Widget>([](IREntity::EntityId id, C_Widget &widget) {
        const auto &shapeWidgets = g_editor.shapesPanel_.widgets();
        if (std::find(shapeWidgets.begin(), shapeWidgets.end(), id) != shapeWidgets.end())
            return;
        const auto &previewWidgets = g_editor.motionPanel_.widgets();
        if (std::find(previewWidgets.begin(), previewWidgets.end(), id) != previewWidgets.end())
            return;
        const auto &lodWidgets = g_editor.lodPreviewPanel_.widgets();
        if (std::find(lodWidgets.begin(), lodWidgets.end(), id) != lodWidgets.end())
            return;
        const auto &documentWidgets = g_editor.documentPanel_.widgets();
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        auto found = g_editor.workspaceMembers_.find(id);
        if (found == g_editor.workspaceMembers_.end()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (!position)
                return;
            const unsigned mask =
                workspaceMembership(g_editor.docks_.homePosition(id, (*position)->pos_));
            if (mask == 0)
                return;
            found = g_editor.workspaceMembers_.emplace(id, WorkspaceMember{mask}).first;
        }
        auto &member = found->second;
        bool allowed = g_editor.workspace_ == Workspace::ALL ||
                       (member.mask_ & workspaceMask(g_editor.workspace_)) != 0;
        if (g_editor.localEdit_.active()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (position) {
                const auto home = g_editor.docks_.homePosition(id, (*position)->pos_);
                if (home.x >= 4 && home.x < 124 && home.y >= 558 && home.y < 654)
                    allowed = false;
            }
        }
        if (!allowed) {
            g_editor.widgetHideReasons_.add(id, widget, HideReason::WORKSPACE);
        } else if (g_editor.widgetHideReasons_.contains(id, HideReason::WORKSPACE))
            g_editor.widgetHideReasons_.remove(id, HideReason::WORKSPACE);
    });
    if (g_editor.docks_.update(
            !g_editor.sculpt_.cameraInputBlocked_ && !authoringInteractionBlocked()
        )) {
        finishSculptStroke();
        g_editor.fillTool_.dragging_ = false;
        g_editor.shapePlacement_.cancel();
        hideSculptGhost();
    }
    if (!g_editor.docks_.status().empty())
        g_editor.documentStatus_ = g_editor.docks_.status();
    if (g_editor.focusButton_ != IREntity::kNullEntity &&
        IRPrefab::Widget::wasClicked(g_editor.focusButton_))
        IRCommand::invokeAction(kFocusAction.id_);
    if (IRPrefab::Widget::wasClicked(g_editor.resetViewButton_))
        resetEditorView();
    if (IRPrefab::Widget::wasClicked(g_editor.resetLayoutButton_))
        g_editor.docks_.reset();
    if (g_editor.initialFocusDelay_ > 0 && --g_editor.initialFocusDelay_ == 0) {
        if (g_editor.entitySceneMode_) {
            focusEditorWorkarea();
        } else {
            const auto plane = editorStampPlane();
            const vec3 first = plane.origin_ + vec3(-0.5f, -0.5f, plane.size_.z - 0.5f);
            const vec3 x(plane.size_.x, 0, 0), y(0, plane.size_.y, 0);
            focusEditorPoints(std::array{first, first + x, first + y, first + x + y});
        }
    }
}

} // namespace IRVoxelEditor

void initSystems();
void initCommands();
void initEntities();

// Lua host for --module, in EVAL mode (hot reload matters here, per-tick cost
// does not). Must register before IREngine::init, which runs the callbacks; a
// registration after init never runs.
void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.registerTypeFromTraits<C_LocalTransform>();
        script.registerTypeFromTraits<C_AutoSpin>();
        // initSystems places this instance right after WIDGET_INPUT, where a
        // module's IRGui onClick handlers need it.
        IRVoxelEditor::g_editor.widgetLuaDispatchId_ =
            script.registerPrefabSystem<IRSystem::WIDGET_LUA_DISPATCH>();
        script.setEcsDefaultMode(IRScript::EcsMode::EVAL);
        IRVoxelEditor::g_editor.moduleHost_.bind(script);
    });
}

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: voxel_editor");
    registerLuaBindings();
    IR_LOG_INFO("  Left-drag: AABB box-fill between drag-start and drag-end");
    IR_LOG_INFO("  Shift + left-drag: line-fill along dominant axis");
    IR_LOG_INFO("  Ctrl + left-click: face-fill (flood-fill axis-plane of hit face)");
    IR_LOG_INFO("  Left-click (no drag): place single voxel adjacent to hit face");
    IR_LOG_INFO("  I + any place gesture: place on the FAR side of the hit face");
    IR_LOG_INFO("    (on a top face that is BELOW it — the only way to grow downward)");
    IR_LOG_INFO("  Right-drag / Alt+left-drag: rotate; I+left: place inward; ERASE or V: remove");
    IR_LOG_INFO("  V: toggle erase-fill mode (left-click place/box/line/face gestures erase)");
    IR_LOG_INFO("  Escape: cancel active drag without committing");
    IR_LOG_INFO("  Middle-drag: pan camera");
    IR_LOG_INFO("  Two-finger swipe: orbit yaw/pitch; pinch: zoom under pointer; Shift+swipe: pan");
    IR_LOG_INFO("  Q/E: snap-rotate 90 deg CCW/CW");
    IR_LOG_INFO("  Home: reset camera; Space+left: pan");
    if constexpr (IRPlatform::kIsMacOS)
        IR_LOG_INFO("  Mac: Fn+Left (Home) or Cmd+0 resets; Option+drag orbits at the pointer");
    IR_LOG_INFO("  Ctrl+Z: undo  Ctrl+Y / Ctrl+Shift+Z: redo");
    IR_LOG_INFO("  X/Y/Z: toggle X/Y/Z mirror symmetry");
    IR_LOG_INFO("  Left/Right arrow: previous/next frame");
    IR_LOG_INFO("  P: play/pause  Shift+A: add frame  Shift+D: duplicate  Backspace: delete frame");
    IR_LOG_INFO("  L: toggle loop mode (LOOP / PING-PONG)");
    IR_LOG_INFO("  F: toggle loft mode (paint XZ+YZ profiles)  Enter: stamp  C: clear masks");
    IR_LOG_INFO("  J: toggle joint authoring  B: add joint to chain  R: start new chain");
    IR_LOG_INFO("  N: toggle bone-paint mode (click swatch in BONE panel to pick bone)");
    IR_LOG_INFO("  Joint arrows place (re-binds at release); rings FK-pose (live deform)");
    IR_LOG_INFO("  T: set current pose as bind (joint mode)");
    IREngine::args().numbers(
        "--scene-size",
        "editable voxel grid dims: X Y Z (interactive default 32 32 16)",
        3
    );
    // Authoring sessions: replay a recipe of editor gestures
    // through the GUI-test harness instead of the standing shot table. Needs
    // --auto-screenshot as well (that is what wires the harness at all).
    IREngine::args().enumValue(
        "--gui-session",
        "replay an authoring session's scripted gestures",
        IRVoxelEditor::Session::names(),
        "none"
    );
    IREngine::args().string(
        "--module",
        "load a creation module: runs <dir>/init.lua in the editor's Lua VM",
        ""
    );
    IREngine::args()
        .string("--module-files", "bind IRFile in the module VM under an existing directory", "");
    IREngine::args().string("--module-arg", "pass one string to IREditor.moduleArg()", "");
    IREngine::args()
        .string("--module-session", "replay an authoring session registered by --module", "");
    IREngine::args().flag(
        IRPrefab::GuiAudit::kLayoutCheckFlag,
        IRPrefab::GuiAudit::kLayoutCheckFlagHelp
    );
    IREngine::args().flag(
        "--reference-scene",
        "open the seeded diagnostic scene instead of a blank sculpt"
    );
    IREngine::args()
        .integer("--profile-frames", "time a fixed voxel shadow scene for N frames and exit", 0)
        .number(
            "--home-zoom",
            "reset view zoom (0 keeps current zoom)",
            IRVoxelEditor::g_editor.homeZoom_
        )
        .number(
            "--scroll-zoom-rate",
            "zoom octaves per vertical scroll unit",
            IRVoxelEditor::g_editor.scrollZoomRate_
        )
        .number("--profile-yaw", "fixed shadow profile camera yaw in degrees", 30.0f)
        .number("--profile-zoom", "fixed shadow profile camera zoom", 4.0f)
        .flag("--no-stage-timing", "collect wall-frame timing without GPU stage timestamps");
    IREngine::args().flag("--legacy-view", "use the yaw-only camera for compatibility validation");
    IREngine::args().string("--scroll-input", "scroll device: auto, wheel, or trackpad", "auto");
    IREngine::init(argc, argv);
    IRVoxelEditor::g_editor.sculpt_.referenceScene_ = IREngine::args().getFlag("--reference-scene");
    IRVoxelEditor::g_editor.guiAssertLatch_.layoutCheck_ =
        IREngine::args().getFlag(IRPrefab::GuiAudit::kLayoutCheckFlag);
    const auto exitCleanly = [](int code) {
        IRWindow::closeWindow();
        IREngine::gameLoop();
        return code;
    };
    auto &navigation = IRVoxelEditor::g_editor;
    navigation.homeZoom_ = IREngine::args().getFloat("--home-zoom");
    navigation.scrollZoomRate_ = IREngine::args().getFloat("--scroll-zoom-rate");
    if (!IRMath::isFinite(navigation.homeZoom_) ||
        (navigation.homeZoom_ != 0 &&
         (navigation.homeZoom_ < IRConstants::kTrixelCanvasZoomMin.x ||
          navigation.homeZoom_ > IRConstants::kTrixelCanvasZoomMax.x)) ||
        !IRMath::isFinite(navigation.scrollZoomRate_) || navigation.scrollZoomRate_ <= 0) {
        IR_LOG_ERROR(
            "Home zoom must be 0 or within the camera zoom range; scroll rate must be finite and "
            "positive."
        );
        return exitCleanly(2);
    }
    if (IREngine::args().wasProvided("--profile-frames")) {
        auto &editor = IRVoxelEditor::g_editor;
        editor.profileFrames_ = IREngine::args().getInt("--profile-frames");
        editor.profileYawDegrees_ = IREngine::args().getFloat("--profile-yaw");
        editor.profileZoom_ = IREngine::args().getFloat("--profile-zoom");
        if (editor.profileFrames_ <= 0 || !IRMath::isFinite(editor.profileYawDegrees_) ||
            !IRMath::isFinite(editor.profileZoom_) || editor.profileZoom_ <= 0.0f) {
            IR_LOG_ERROR("Profile requires positive frames/zoom and finite yaw/zoom");
            return exitCleanly(2);
        }
        for (const char *flag :
             {"--auto-screenshot",
              "--auto-record",
              "--gui-session",
              "--module",
              "--module-session",
              "--reference-scene",
              "--scene-size"}) {
            if (IREngine::args().wasProvided(flag)) {
                IR_LOG_ERROR("--profile-frames cannot be combined with {}", flag);
                return exitCleanly(2);
            }
        }
        IREngine::enableFrameTiming(true);
        IRRender::gpuStageTiming().enabled_ = !IREngine::args().getFlag("--no-stage-timing");
    } else if (
        IREngine::args().wasProvided("--profile-yaw") ||
        IREngine::args().wasProvided("--profile-zoom") ||
        IREngine::args().wasProvided("--no-stage-timing")
    ) {
        IR_LOG_ERROR("Profile options require --profile-frames");
        return exitCleanly(2);
    }
    {
        const std::vector<float> &dims = IREngine::args().getFloats("--scene-size");
        if (dims.size() == 3 && dims[0] >= 1.0f && dims[1] >= 1.0f && dims[2] >= 1.0f) {
            IRVoxelEditor::g_editor.editableSceneSize_ = ivec3(
                static_cast<int>(dims[0]),
                static_cast<int>(dims[1]),
                static_cast<int>(dims[2])
            );
        } else if (
            IREngine::args().getEnum("--gui-session") == "none" &&
            IREngine::args().getString("--module-session").empty() &&
            !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
            !IREngine::args().wasProvided("--profile-frames") &&
            IREngine::args().autoScreenshotWarmupFrames() == 0
        ) {
            IRVoxelEditor::g_editor.editableSceneSize_ = {32, 32, 16};
        }
        IRVoxelEditor::g_editor.editableSceneOrigin_ =
            IRVoxelEditor::deriveSceneOrigin(IRVoxelEditor::g_editor.editableSceneSize_);
        IR_LOG_INFO(
            "Editor scene size: {}x{}x{} (origin {},{},{})",
            IRVoxelEditor::g_editor.editableSceneSize_.x,
            IRVoxelEditor::g_editor.editableSceneSize_.y,
            IRVoxelEditor::g_editor.editableSceneSize_.z,
            IRVoxelEditor::g_editor.editableSceneOrigin_.x,
            IRVoxelEditor::g_editor.editableSceneOrigin_.y,
            IRVoxelEditor::g_editor.editableSceneOrigin_.z
        );
    }
    // A module loads before the session builds: module_loaded resolves its
    // expectations against what the module registered.
    const std::string moduleDir = IREngine::args().getString("--module");
    const std::string moduleFiles = IREngine::args().getString("--module-files");
    const std::string moduleArg = IREngine::args().getString("--module-arg");
    const std::string moduleSession = IREngine::args().getString("--module-session");
    const std::string guiSession = IREngine::args().getEnum("--gui-session");
    const bool moduleFilesProvided = IREngine::args().wasProvided("--module-files");
    const bool moduleArgProvided = IREngine::args().wasProvided("--module-arg");
    if (moduleFilesProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-files requires --module <dir>");
        return exitCleanly(2);
    }
    if (moduleArgProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-arg requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && moduleDir.empty()) {
        IR_LOG_ERROR("--module-session requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && guiSession != "none") {
        IR_LOG_ERROR("--module-session cannot be combined with --gui-session {}", guiSession);
        return exitCleanly(2);
    }
    if (moduleFilesProvided) {
        std::error_code error;
        if (!std::filesystem::is_directory(moduleFiles, error)) {
            IR_LOG_ERROR("--module-files directory not found: {}", moduleFiles);
            return exitCleanly(2);
        }
        IRVoxelEditor::g_editor.moduleHost_.script().bindLuaFiles(moduleFiles);
    }
    IRVoxelEditor::g_editor.moduleHost_.setModuleArg(moduleArg);
    if (!moduleDir.empty()) {
        std::string error;
        if (!IRVoxelEditor::g_editor.moduleHost_.load(moduleDir, error)) {
            IR_LOG_ERROR("Module load failed: {}", error);
            return exitCleanly(2);
        }
        IR_LOG_INFO(
            "module_loaded dir={} components={} recipes={} panels={} sessions={}",
            moduleDir,
            IRVoxelEditor::g_editor.moduleHost_.componentCount(),
            IRVoxelEditor::g_editor.moduleHost_.recipes().size(),
            IRVoxelEditor::g_editor.moduleHost_.panelNames().size(),
            IRVoxelEditor::g_editor.moduleHost_.sessionNames().size()
        );
    }
    if (!moduleSession.empty()) {
        const std::vector<std::string> &names = IRVoxelEditor::g_editor.moduleHost_.sessionNames();
        if (std::find(names.begin(), names.end(), moduleSession) == names.end()) {
            std::string available;
            for (const std::string &name : names)
                available += (available.empty() ? "" : ", ") + name;
            IR_LOG_ERROR(
                "Unknown --module-session '{}'; registered module sessions: {}",
                moduleSession,
                available.empty() ? "(none)" : available
            );
            return exitCleanly(2);
        }
    }
    // Build the session recipe before the systems are wired — initSystems hands
    // its shot table to the harness. A recipe that cannot aim one of its
    // gestures is a hard error rather than a partial replay: a session that
    // silently drops an op authors the wrong entity and saves it anyway.
    IRVoxelEditor::g_editor.sessionId_ = moduleSession.empty()
                                             ? IRVoxelEditor::Session::idFromName(guiSession)
                                             : IRVoxelEditor::Session::Id::MODULE;
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IREngine::args().autoScreenshotWarmupFrames() > 0)
        IRVoxelEditor::g_editor.sessionId_ = IRVoxelEditor::Session::Id::SCULPT_WORKFLOW;
    if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
        const IRVoxelEditor::Session::ModuleSessionSpec moduleSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE_LOADED
                ? IRVoxelEditor::resolveModuleSessionSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::ModuleSessionSpec{};
        const IRVoxelEditor::Session::ComponentAttachSpec componentSpec =
            IRVoxelEditor::Session::usesComponentSpec(IRVoxelEditor::g_editor.sessionId_)
                ? IRVoxelEditor::resolveComponentAttachSpec(
                      IRVoxelEditor::g_editor,
                      IRVoxelEditor::g_editor.sessionId_
                  )
                : IRVoxelEditor::Session::ComponentAttachSpec{};
        const IRVoxelEditor::Session::CompositeProofSpec proofSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::COMPOSITE_PROOF
                ? IRVoxelEditor::resolveCompositeProofSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::CompositeProofSpec{};
        const std::optional<IRVoxelEditor::ModuleSessionView> moduleView =
            IRVoxelEditor::g_editor.moduleHost_.loaded()
                ? std::optional<IRVoxelEditor::ModuleSessionView>{IRVoxelEditor::g_editor
                                                                      .moduleHost_.sessionView()}
                : std::nullopt;
        IRVoxelEditor::g_editor.session_ =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE
                ? IRVoxelEditor::g_editor.moduleHost_.buildSession(
                      moduleSession,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_
                  )
                : IRVoxelEditor::Session::build(
                      IRVoxelEditor::g_editor.sessionId_,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_,
                      !IREngine::args().getFlag("--legacy-view"),
                      moduleSpec,
                      componentSpec,
                      proofSpec,
                      moduleView ? &*moduleView : nullptr
                  );
        if (!IRVoxelEditor::g_editor.session_.ok()) {
            for (const std::string &error : IRVoxelEditor::g_editor.session_.errors_)
                IR_LOG_ERROR("Session recipe error: {}", error);
            return exitCleanly(1);
        }
        // Resolve the shot table only now that the recipe sits in the storage
        // it keeps for the whole run — the shots point into its segments.
        IRVoxelEditor::Session::resolveShots(IRVoxelEditor::g_editor.session_);
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT) {
            for (int shot = 0;
                 shot < static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ = IRMath::radians(
                    static_cast<float>(IRVoxelEditor::screenAlignmentCase(shot).yawDegrees_)
                );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kViewportScrollShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::viewportScrollYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT) {
            for (int shot = 0; shot < IRVoxelEditor::kClickOrbitShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(static_cast<float>(IRVoxelEditor::clickOrbitYaw(shot)));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kArrayWorkflowShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::arrayWorkflowYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(shot % 2 == 0 ? 30.0f : 67.0f);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::workspaceControlsYaw(
                        IRVoxelEditor::g_editor.sessionId_ ==
                                IRVoxelEditor::Session::Id::WORKSPACE_RESTORE
                            ? 5
                            : static_cast<int>(shot)
                    );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeEraseWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kRegionToolShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::regionToolYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHADOW_ROTATION) {
            for (int shot = 0; shot < IRVoxelEditor::kShadowRotationShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(IRVoxelEditor::shadowRotationYawDegrees(shot));
        }
        IR_LOG_INFO(
            "Authoring session '{}': {} segments, {} checks",
            IRVoxelEditor::g_editor.session_.name_,
            IRVoxelEditor::g_editor.session_.segments_.size(),
            IRVoxelEditor::g_editor.session_.checkStorage_.size()
        );
        IRVoxelEditor::bindSessionChecks(IRVoxelEditor::g_editor);
    }
    IRVoxelEditor::g_editor.documentsEnabled_ =
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0) ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW;
    initSystems();
    const auto surfaceLighting = IRUtility::envValue("IR_PERAXIS_SURFACE_LIGHTING");
    IRPrefab::PerAxisSurfaceLighting::setEnabled(!surfaceLighting || *surfaceLighting != "0");
    initCommands();
    const bool layoutFixture =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS;
    const bool layoutRestore =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE;
    const std::string overridePath = IRUtility::envString("IR_EDITOR_LAYOUT_PATH");
    if (layoutFixture || layoutRestore || !overridePath.empty() ||
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0)) {
        const std::filesystem::path path = (layoutFixture || layoutRestore)
                                               ? "save_files/gui_layout_workflow.cfg"
                                           : !overridePath.empty() ? overridePath
                                                                   : "save_files/editor_layout.cfg";
        if (layoutFixture) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        IRVoxelEditor::g_editor.docks_.configure(path);
    }
    {
        auto &editor = IRVoxelEditor::g_editor;
        auto &preferences = editor.navigation_;
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
            editor.profileFrames_ == 0 && IRPrefab::ActionsWindow::userPreferencesAllowed()) {
            const std::string overridePath = IRUtility::envString("IR_EDITOR_NAVIGATION_PATH");
            const std::filesystem::path path =
                !overridePath.empty() ? overridePath : "save_files/editor_navigation.cfg";
            if (std::filesystem::exists(path)) {
                if (!preferences.load(path))
                    IR_LOG_WARN("Invalid navigation preferences: {}", path.string());
            } else if (!preferences.save(path)) {
                IR_LOG_WARN("Could not save navigation defaults: {}", path.string());
            }
        }
        if (IREngine::args().wasProvided("--home-zoom"))
            preferences.homeZoom_ = editor.homeZoom_;
        if (IREngine::args().wasProvided("--scroll-zoom-rate"))
            preferences.wheelZoomRate_ = editor.scrollZoomRate_;
        if (IREngine::args().wasProvided("--scroll-input")) {
            const auto mode = IREngine::args().getString("--scroll-input");
            if (mode == "wheel")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::WHEEL;
            else if (mode == "trackpad")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::TRACKPAD;
            else if (mode == "auto")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::AUTO;
            else {
                IR_LOG_ERROR("--scroll-input must be auto, wheel, or trackpad");
                return exitCleanly(2);
            }
        }
        editor.homeZoom_ = preferences.homeZoom_;
        editor.scrollZoomRate_ = preferences.wheelZoomRate_;
    }
    initEntities();
    IRRender::setHoveredTrixelVisible(false);
    if (!IRVoxelEditor::initModuleUi(IRVoxelEditor::g_editor))
        return exitCleanly(2);
    IRVoxelEditor::initComponentsUi(IRVoxelEditor::g_editor);
    IRVoxelEditor::updateWorkspaces();
    IRVoxelEditor::g_editor.docks_.load();
    // Let the transform pipeline complete once before framing world-space bounds.
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IRVoxelEditor::g_editor.profileFrames_ == 0)
        IRVoxelEditor::g_editor.initialFocusDelay_ = 2;
    if (IRVoxelEditor::g_editor.profileFrames_ > 0) {
        using namespace IRVoxelEditor;
        auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        if (!seedShadowRotationScene(set))
            return exitCleanly(2);
        g_editor.shadowRotationFingerprint_ = authoredVoxelFingerprint(set);
        g_editor.sculpt_.showGrid_ = false;
        hideSculptGhost();
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
        IRRender::setCameraPosition2DIso(vec2(0.0f));
        IRRender::setCameraZoom(g_editor.profileZoom_);
        IRPrefab::Camera::setYaw(IRMath::radians(g_editor.profileYawDegrees_));
        IRRender::setSunIntensity(1.0f);
        IRRender::setSunAmbient(0.2f);
        IRRender::setSunShadowsEnabled(true);
        IRRender::setAOEnabled(false);
        IR_LOG_INFO(
            "EDITOR-SHADOW-PROFILE frames={} yaw={} zoom={} active={} hash={} surface={}",
            g_editor.profileFrames_,
            g_editor.profileYawDegrees_,
            g_editor.profileZoom_,
            g_editor.shadowRotationFingerprint_.active_,
            g_editor.shadowRotationFingerprint_.hash_,
            IRPrefab::PerAxisSurfaceLighting::isEnabled() ? 1 : 0
        );
    }
    if (IRVoxelEditor::g_editor.documentsEnabled_) {
        IRWindow::setCloseGuard([]() {
            using namespace IRVoxelEditor;
            if (g_editor.documentCloseApproved_)
                return true;
            stopMotionPreview();
            settleDocumentEdits();
            if (!g_editor.document_.dirty())
                return true;
            requestDocumentAction(DocumentAction::CLOSE);
            return false;
        });
    }
    IREngine::gameLoop();
    return IRVoxelEditor::g_editor.profileFailed_ ? 1 : 0;
}

static void updateSwatchSelection(const std::vector<IREntity::EntityId> &swatches, int &activeIdx) {
    const int n = static_cast<int>(swatches.size());
    for (int i = 0; i < n; ++i) {
        if (IRPrefab::Widget::wasClicked(swatches[i])) {
            activeIdx = i;
            break;
        }
    }
    for (int i = 0; i < n; ++i) {
        IRPrefab::Widget::setColorSwatchSelected(swatches[i], i == activeIdx);
    }
}

void initSystems() {
    IRVoxelEditor::g_editor.authoringPrimitives_.create();
    IRVoxelEditor::g_editor.authoringLines_.reserve(256);
    IRVoxelEditor::g_editor.authoringTriangles_.reserve(18);
    using IRVoxelEditor::RotateParams;

    IRVoxelEditor::g_editor.rotationGroupScratch_.reserve(IRVoxelEditor::kArrayMaxCount);
    IRVoxelEditor::g_editor.rotationSetScratch_.reserve(IRVoxelEditor::kArrayMaxCount);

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
        [lrp]() {
            if (!IRVoxelEditor::g_editor.loftTool_.active_ || !lrp->canvas_)
                return;
            auto &loft = IRVoxelEditor::g_editor.loftTool_;
            const int sx = IRVoxelEditor::g_editor.editableSceneSize_.x;
            const int sy = IRVoxelEditor::g_editor.editableSceneSize_.y;
            const int sz = IRVoxelEditor::g_editor.editableSceneSize_.z;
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
                "LOFT  Shift=sym  C=clear  Enter=stamp  F=exit",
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

    // Hover-help render: draws the most-specific hovered widget's help text into
    // the HELP panel. Registered last among the GUI renders so the text lands
    // over the HELP panel background; reuses the batched GUI-text path.
    struct HelpRenderParams {
        C_TriangleCanvasTextures *canvas_ = nullptr;
        IRPrefab::Text::TextSpec text_;
        std::vector<IRRender::GlyphDrawCommand> textCmds_;
        // The text metrics `lines_` was measured under.
        ivec2 measuredCell_{0};
        int lines_ = 1;
        ivec2 textPos_{0};
    };
    auto dockRenderSystem = IRSystem::createFrameSystem(
        "EditorDockBackdrop",
        []() {},
        []() {
            auto &canvas =
                IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
            const auto &theme = IRPrefab::Widget::defaultTheme();
            const auto themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
            IRVoxelEditor::fitToolbar(themeText);
            IRVoxelEditor::g_editor.docks_.fitTitleBars(themeText, theme);
            IRVoxelEditor::g_editor.docks_.draw(canvas);
        }
    );
    auto helpRenderData = std::make_unique<HelpRenderParams>();
    auto *hrp = helpRenderData.get();
    auto helpRenderSystem = IRSystem::createFrameSystem(
        "EditorHelpRender",
        [hrp]() {
            hrp->text_ = IRPrefab::Text::resolve(IRVoxelEditor::helpTextSpec());
            const ivec2 cell(
                IRPrefab::Text::advance(hrp->text_),
                IRPrefab::Text::lineHeight(hrp->text_)
            );
            if (cell != hrp->measuredCell_) {
                hrp->measuredCell_ = cell;
                hrp->lines_ = IRVoxelEditor::helpTextLines(hrp->text_);
            }
            const auto helpPanel = IRVoxelEditor::g_editor.helpPanel_;
            const auto &theme = IRPrefab::Widget::defaultTheme();
            const int titleBar = IRPrefab::WidgetText::panelTitleBarHeight(
                IREntity::getComponent<IRComponents::C_WidgetPanel>(helpPanel),
                theme,
                IRPrefab::Widget::detail::resolveThemeText(theme)
            );
            IREntity::getComponent<C_Widget>(helpPanel).size_ =
                IRVoxelEditor::helpPanelSize(titleBar, hrp->lines_, hrp->text_);
            hrp->textPos_ =
                IRVoxelEditor::kHelpPanelPos + ivec2(IRVoxelEditor::kHelpTextInsetX, titleBar);
            hrp->canvas_ =
                &IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
        },
        [hrp]() {
            if (hrp->canvas_)
                IRVoxelEditor::g_editor.shortcutHints_.draw(
                    *hrp->canvas_,
                    IRPrefab::HelpOverlay::isVisible() ||
                        IRVoxelEditor::documentInteractionBlocked()
                );
            if (hrp->canvas_ == nullptr ||
                !IRPrefab::Widget::isVisible(IRVoxelEditor::g_editor.helpPanel_))
                return;
            const char *help = nullptr;
            int bestArea = 0;
            for (const auto &entry : IRVoxelEditor::g_editor.helpEntries_) {
                if (!IRPrefab::Widget::isVisible(entry.widget_))
                    continue;
                auto hitbox = IREntity::getComponentOptional<C_HitBox2DGui>(entry.widget_);
                if (!hitbox.has_value() || !(*hitbox)->hovered_)
                    continue;
                const int area = (*hitbox)->size_.x * (*hitbox)->size_.y;
                if (help == nullptr || area < bestArea) {
                    bestArea = area;
                    help = entry.text_;
                }
            }
            const char *shown =
                help != nullptr
                    ? help
                    : IRVoxelEditor::kWorkspaceGuides[static_cast<int>(IRVoxelEditor::g_editor
                                                                           .workspace_)];
            if (IRVoxelEditor::g_editor.shortcutHints_.lastBadgeCount() > 0)
                shown = IRVoxelEditor::kShortcutBadgeHelp;
            IRPrefab::WidgetText::queue(
                hrp->textCmds_,
                {.text_ = shown, .pos_ = hrp->textPos_, .spec_ = &hrp->text_},
                hrp->canvas_->size_,
                Color{187, 211, 233, 255}
            );
            IRPrefab::GuiText::dispatchGuiText(hrp->textCmds_);
        }
    );
    IRSystem::setSystemParams(helpRenderSystem, std::move(helpRenderData));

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
        [lip]() {
            if (IRVoxelEditor::authoringInteractionBlocked() ||
                !IRVoxelEditor::g_editor.loftTool_.active_)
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
            const bool shiftHeld =
                IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
            const int sx = IRVoxelEditor::g_editor.editableSceneSize_.x;
            const int sy = IRVoxelEditor::g_editor.editableSceneSize_.y;
            const int sz = IRVoxelEditor::g_editor.editableSceneSize_.z;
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
                paintCell(IRVoxelEditor::g_editor.loftTool_.maskXZ_, *hit, sx);
                return;
            }
            if (auto hit = IRRender::hitTestGridCell(
                    mouseGui,
                    IRVoxelEditor::kLoftGridYZPos,
                    cell,
                    ivec2(sy, sz)
                )) {
                paintCell(IRVoxelEditor::g_editor.loftTool_.maskYZ_, *hit, sy);
                return;
            }

            // Click outside both grids — do not start a paint stroke.
            if (leftPressed)
                lip->painting_ = false;
        }
    );
    IRSystem::setSystemParams(loftInputSystem, std::move(loftInputData));

    // Palette swatch poller: detect which swatch fired this frame,
    // update the active index, and mirror the selection bit onto every
    // swatch so the render system can highlight the active one. Runs
    // in INPUT, AFTER WIDGET_INPUT so `fireAction_` is already set for
    // this frame's clicks.
    auto paletteUpdateSystem =
        IRSystem::createFrameSystem("EditorPaletteUpdate", []() {
            if (!IRVoxelEditor::authoringInteractionBlocked())
                IRVoxelEditor::g_editor.paletteUi_.update(
                    IRVoxelEditor::g_editor.palette_,
                    IRVoxelEditor::g_editor.activeSwatchIdx_
                );
        });

    // Bone-paint selector. Clicking a swatch sets activeBoneIdx_
    // and reconciles the selected-bit so the renderer highlights the active bone.
    auto bonePaintUpdateSystem =
        IRSystem::createFrameSystem("EditorBonePaintUpdate", []() {
            updateSwatchSelection(
                IRVoxelEditor::g_editor.bonePaint_.boneSwatches_,
                IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_
            );
        });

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
        []() {
            IRVoxelEditor::updateWorkspaces();
            const bool cameraOwnsGesture = IRVoxelEditor::updateCameraGestureOwnership();
            if (cameraOwnsGesture || IRVoxelEditor::authoringInteractionBlocked()) {
                IRVoxelEditor::g_editor.shapePlacement_.cancel();
                return;
            }
            IRVoxelEditor::updateSculptToolbar();
            // All 3D editing is suppressed in loft mode — the loft input system
            // handles mouse events over the mask panels instead.
            if (IRVoxelEditor::g_editor.loftTool_.active_)
                return;

            IRVoxelEditor::updateHierarchyPanel();
            if (IRVoxelEditor::g_editor.fillModeLabel_ != IREntity::kNullEntity) {
                std::string status;
                const bool shiftNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                const bool ctrlNow = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
                if (IRVoxelEditor::g_editor.eraseMode_) {
                    // Erase mode takes precedence over bone-paint — erasing uses
                    // no color, so the active bone is irrelevant while it is on.
                    status = ctrlNow ? "ERASE FACE" : (shiftNow ? "ERASE LINE" : "ERASE BOX");
                } else if (IRVoxelEditor::g_editor.bonePaint_.active_) {
                    status = "BONE";
                } else if (IRVoxelEditor::g_editor.classPaintMode_) {
                    const IRVoxelEditor::EditorPart *part =
                        IRVoxelEditor::g_editor.entityScene_.selectedPart();
                    std::size_t recipeIndex = 0;
                    const IRVoxelEditor::ModuleRecipe *recipe = part != nullptr
                                                                    ? IRVoxelEditor::boundRecipe(
                                                                          IRVoxelEditor::g_editor,
                                                                          *part,
                                                                          recipeIndex
                                                                      )
                                                                    : nullptr;
                    status =
                        recipe != nullptr && IRVoxelEditor::g_editor.activeSwatchIdx_ >= 0 &&
                                IRVoxelEditor::g_editor.activeSwatchIdx_ <
                                    static_cast<int>(recipe->classes_.size())
                            ? "CLASS " +
                                  recipe->classes_[static_cast<std::size_t>(IRVoxelEditor::g_editor
                                                                                .activeSwatchIdx_)]
                            : "CLASS";
                } else {
                    status = ctrlNow ? "FACE" : (shiftNow ? "LINE" : "BOX");
                }
                if (!IRVoxelEditor::g_editor.bonePaint_.active_ &&
                    !IRVoxelEditor::g_editor.classPaintMode_ && !ctrlNow) {
                    if (IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH)
                        status = IRVoxelEditor::g_editor.eraseMode_ ? "ERASE BRUSH" : "ADD BRUSH";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT
                    )
                        status = "RECOLOR";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE
                    )
                        status = shiftNow ? "VERTICAL LINE" : "LINE   SHIFT+DRAG VERTICAL";
                }
                if (!IRVoxelEditor::g_editor.bonePaint_.active_ &&
                    !IRVoxelEditor::g_editor.classPaintMode_) {
                    if (IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BUCKET)
                        status = "BUCKET";
                    else if (
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PICKER
                    )
                        status = "PICKER";
                }
                if (IRVoxelEditor::g_editor.editableVoxelSet_ != IREntity::kNullEntity &&
                    !IRVoxelEditor::isEditable(IRVoxelEditor::g_editor.editableVoxelSet_))
                    status += " | PART NEEDS LOCAL EDIT VIEW";
                // I inverts the hit-face normal on every place gesture, so the
                // edit lands on the far side of the clicked face (below it, for
                // the -z face). Erase has no far side to invert onto.
                if (!IRVoxelEditor::g_editor.eraseMode_ && IRVoxelEditor::farSidePlacementHeld()) {
                    status += " BELOW";
                }
                const auto &sym = IRVoxelEditor::g_editor.symmetry_;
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
                if (IRVoxelEditor::g_editor.transformMode_) {
                    status = "TRANSFORM | " + status;
                }
                if (IRVoxelEditor::g_editor.shapesPanel_.visible())
                    status =
                        std::string(
                            IRVoxelEditor::g_editor.shapesPanel_.eraseMode() ? "ERASE " : "DRAW "
                        ) +
                        (IRVoxelEditor::g_editor.shapesPanel_.dragMode() ? "DRAG SHAPE"
                                                                         : "STAMP SHAPE");
                else if (!IRVoxelEditor::g_editor.sculpt_.feedback_.empty())
                    status += " | " + IRVoxelEditor::g_editor.sculpt_.feedback_;
                IRPrefab::Widget::setLabelText(
                    IRVoxelEditor::g_editor.fillModeLabel_,
                    std::move(status)
                );
            }

            bool overWidget = IRVoxelEditor::cursorOverEditorUi();

            // In transform mode a gizmo handle under the cursor owns the click,
            // the same way a widget does: GIZMO_DRAG starts its drag on this
            // press. Outside it the click passes through to the scene.
            overWidget = overWidget || (IRVoxelEditor::g_editor.transformMode_ &&
                                        IRVoxelEditor::cursorOnGizmoHandle());

            if (IRVoxelEditor::g_editor.shapesPanel_.visible()) {
                IRVoxelEditor::updateShapePlacement(overWidget);
                return;
            }
            IRVoxelEditor::g_editor.shapePlacement_.cancel();
            const bool inBoneMode = IRVoxelEditor::g_editor.bonePaint_.active_;
            const std::uint8_t placeBoneId =
                inBoneMode
                    ? static_cast<std::uint8_t>(IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_)
                    : std::uint8_t{0};
            const Color placeColor =
                inBoneMode
                    ? IRVoxelEditor::kBoneColors[IRVoxelEditor::g_editor.bonePaint_.activeBoneIdx_]
                    : IRVoxelEditor::g_editor.palette_.color(
                          IRVoxelEditor::g_editor.activeSwatchIdx_
                      );

            // Ctrl + left-click: face-fill (immediate, no drag).
            const bool ctrlDown = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl, 0u);
            // I: place on the far side of the hit face (editTargetCell). Read
            // live here; the drag path latches it at PRESS instead.
            const bool farSideDown = IRVoxelEditor::farSidePlacementHeld();
            const bool leftPressedNow =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
            const auto tool = IRVoxelEditor::g_editor.sculpt_.tool_;
            if ((tool == IRVoxelEditor::SculptTool::BUCKET ||
                 tool == IRVoxelEditor::SculptTool::PICKER) &&
                !IRVoxelEditor::g_editor.classPaintMode_ && !inBoneMode) {
                IRVoxelEditor::hideSculptGhost();
                if (overWidget || !leftPressedNow || ctrlDown)
                    return;
                if (tool == IRVoxelEditor::SculptTool::BUCKET) {
                    IRVoxelEditor::fillOutlinedPlane(placeColor);
                } else if (const auto color = IRVoxelEditor::pickSceneVoxelColor()) {
                    auto &editor = IRVoxelEditor::g_editor;
                    editor.paletteUi_
                        .selectSample(editor.palette_, editor.activeSwatchIdx_, *color);
                    IRVoxelEditor::g_editor.sculpt_.tool_ = IRVoxelEditor::SculptTool::PAINT;
                    IRVoxelEditor::g_editor.eraseMode_ = false;
                    IRVoxelEditor::g_editor.sculpt_.feedback_.clear();
                } else {
                    IRVoxelEditor::g_editor.sculpt_.feedback_ = "Click a visible voxel";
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
                    const bool erase = IRVoxelEditor::g_editor.eraseMode_;
                    const ivec3 faceStart = IRVoxelEditor::editTargetCell(*hit, erase, farSideDown);
                    IRVoxelEditor::applyFillFace(
                        hit->entity_,
                        set,
                        gpos,
                        faceStart,
                        hit->faceNormal_,
                        !erase,
                        placeColor,
                        placeBoneId
                    );
                    IRVoxelEditor::commitStroke();
                }
                return;
            }

            if ((IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::BRUSH ||
                 IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::PAINT) &&
                !IRVoxelEditor::g_editor.classPaintMode_ &&
                !IRVoxelEditor::g_editor.bonePaint_.active_) {
                IRVoxelEditor::updateSculptBrush(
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

            const bool ordinaryRegion = !IRVoxelEditor::g_editor.classPaintMode_ &&
                                        !IRVoxelEditor::g_editor.bonePaint_.active_;
            if (noCtrl && !overWidget && !IRVoxelEditor::g_editor.fillTool_.dragging_ &&
                ordinaryRegion) {
                const auto target = IRVoxelEditor::sculptTarget(
                    IRVoxelEditor::g_editor.eraseMode_,
                    false,
                    farSideDown
                );
                if (target)
                    IRVoxelEditor::updateGhostShape(target->world_, target->world_, false);
                else
                    IRVoxelEditor::hideSculptGhost();
            } else if (overWidget && !IRVoxelEditor::g_editor.fillTool_.dragging_) {
                IRVoxelEditor::hideSculptGhost();
            }

            if (noCtrl && !overWidget && leftPressedNow) {
                const auto hit = IRVoxelEditor::pickEditable();
                const auto target = ordinaryRegion ? IRVoxelEditor::sculptTarget(
                                                         IRVoxelEditor::g_editor.eraseMode_,
                                                         false,
                                                         farSideDown
                                                     )
                                                   : std::nullopt;
                if (target || (!ordinaryRegion && hit && hit->faceNormal_ != ivec3(0))) {
                    auto &drag = IRVoxelEditor::g_editor.fillTool_;
                    drag.dragInverted_ = farSideDown;
                    const ivec3 startPos = target ? target->world_
                                                  : (IRVoxelEditor::classPaintAppliesTo(
                                                         IRVoxelEditor::g_editor,
                                                         hit->entity_
                                                     )
                                                         ? hit->voxelPos_
                                                         : IRVoxelEditor::editTargetCell(
                                                               *hit,
                                                               IRVoxelEditor::g_editor.eraseMode_,
                                                               farSideDown
                                                           ));
                    drag.dragging_ = true;
                    drag.dragStartWorld_ = startPos;
                    drag.dragStartEntity_ =
                        target ? IRVoxelEditor::g_editor.editableVoxelSet_ : hit->entity_;
                    drag.lastEndWorld_ = startPos;
                    drag.floorPlane_ = target && target->floor_;
                    drag.verticalLine_ =
                        ordinaryRegion &&
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE &&
                        IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    drag.startPointer_ = IRInput::getMousePosition();
                    if (target) {
                        drag.planeAxis_ = target->axis_;
                        drag.planeSlice_ = target->local_[target->axis_];
                        drag.planeOffset_ = target->planeOffset_;
                    }
                    IRVoxelEditor::updateGhostShape(startPos, startPos, false);
                }
            }

            if (noCtrl && IRVoxelEditor::g_editor.fillTool_.dragging_ &&
                (IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD) ||
                 leftReleasedNow)) {
                auto &drag = IRVoxelEditor::g_editor.fillTool_;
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
                    endPos =
                        IRVoxelEditor::classPaintAppliesTo(IRVoxelEditor::g_editor, hit->entity_)
                            ? hit->voxelPos_
                            : IRVoxelEditor::editTargetCell(
                                  *hit,
                                  IRVoxelEditor::g_editor.eraseMode_,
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
                    const bool line =
                        IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                        IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                    IRVoxelEditor::updateGhostShape(drag.dragStartWorld_, *endPos, line);
                }
            }

            if (leftReleasedNow && IRVoxelEditor::g_editor.fillTool_.dragging_) {
                IRVoxelEditor::g_editor.fillTool_.dragging_ = false;
                IRVoxelEditor::hideSculptGhost();
                const IREntity::EntityId targetEntity =
                    IRVoxelEditor::g_editor.fillTool_.dragStartEntity_;
                if (targetEntity == IREntity::kNullEntity)
                    return;
                auto &set = IREntity::getComponent<C_VoxelSetNew>(targetEntity);
                auto &gpos = IREntity::getComponent<C_WorldTransform>(targetEntity);
                const ivec3 startPos = IRVoxelEditor::g_editor.fillTool_.dragStartWorld_;
                const ivec3 endPos = IRVoxelEditor::g_editor.fillTool_.lastEndWorld_;
                const bool shiftHeld =
                    IRVoxelEditor::g_editor.sculpt_.tool_ == IRVoxelEditor::SculptTool::LINE ||
                    IRInput::checkKeyMouseModifiers(IRInput::kModifierShift, 0u);
                // Erase mode flips the whole drag to removal; startPos / endPos
                // were already captured in the hit-cell frame at PRESS / HELD.
                const bool place = !IRVoxelEditor::g_editor.eraseMode_;

                const bool classPaint =
                    IRVoxelEditor::classPaintAppliesTo(IRVoxelEditor::g_editor, targetEntity);
                if (classPaint && startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::paintSelectedRecipeClass(IRVoxelEditor::g_editor, local);
                } else if (classPaint) {
                    return;
                } else if (startPos == endPos) {
                    ivec3 local{};
                    std::size_t flat = 0;
                    if (IRVoxelEditor::worldVoxelToLocal(set, gpos, startPos, local, flat))
                        IRVoxelEditor::applyEdit(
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
                IRVoxelEditor::commitStroke();
            }
        }
    );

    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.with_ = {IRPrefab::Pipeline::stage<IRSystem::GATE_VOXEL_SETS_BY_LOD>()}}
    );
    IRSystem::insertBefore(
        updatePipeline,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<IRSystem::GIZMO_SCREEN_SPACE_SIZE>()
    );
    updatePipeline.insert(
        updatePipeline.end(),
        {IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>(),
         IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>(),
         IRSystem::createSystem<IRSystem::LIFETIME>()}
    );
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    // INPUT pipeline. WIDGET_INPUT writes per-widget hover/press/fire
    // state; the palette poller reads that state to set the active
    // swatch; the place/erase system reads `isHovered` to suppress
    // scene clicks under the palette. Gizmo input lands after the
    // widget chain so an over-gizmo click doesn't trip the scene-
    // edit path either.
    auto rotState = std::make_shared<RotateParams>();
    rotState->focusOptions_.resolveSurface_ = &IRVoxelEditor::resolveOrbitFocus;
    const auto scrollSystem = IRSystem::createFrameSystem("EditorViewportScroll", [rotState]() {
        IRVoxelEditor::updateViewportScroll(*rotState);
    });
    auto rotateSystem =
        IRSystem::createFrameSystem("EditorViewportRotate", [rotState]() {
            if (IRVoxelEditor::g_editor.lodPreview_.active()) {
                rotState->anchor_.end();
                rotState->dragging_ = false;
                return;
            }
            if (IRRender::isSpatialViewEnabled()) {
                const auto pressed = [](IRInput::KeyMouseButtons button) {
                    return IRInput::checkKeyMouseButton(button, IRInput::PRESSED);
                };
                const bool alt = IRInput::checkKeyMouseModifiers(IRInput::kModifierAlt);
                const bool control = IRInput::checkKeyMouseModifiers(IRInput::kModifierControl);
                const bool cursorOrbit = (alt && pressed(IRInput::kMouseButtonLeft)) ||
                                         (control && pressed(IRInput::kMouseButtonMiddle));
                if (!rotState->dragging_ && (pressed(IRInput::kMouseButtonRight) || cursorOrbit) &&
                    IRVoxelEditor::canStartEditorCameraGesture()) {
                    rotState->dragging_ = true;
                    rotState->dragButton_ =
                        pressed(IRInput::kMouseButtonRight)  ? IRInput::kMouseButtonRight
                        : pressed(IRInput::kMouseButtonLeft) ? IRInput::kMouseButtonLeft
                                                             : IRInput::kMouseButtonMiddle;
                    rotState->startMouse_ = IRInput::getMousePosition();
                    rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                    if (cursorOrbit)
                        rotState->anchor_.begin(true, rotState->focusOptions_);
                    else {
                        const auto center = IRVoxelEditor::editorPlaneCenter();
                        rotState->anchor_
                            .beginAt(center, IRRender::worldPos3DToWindowPointsExact(center), true);
                    }
                }
                if (rotState->dragging_) {
                    const bool rolling = rotState->dragButton_ == IRInput::kMouseButtonLeft &&
                                         IRInput::checkKeyMouseModifiers(IRInput::kModifierShift);
                    const auto delta = (IRInput::getMousePosition() - rotState->startMouse_) *
                                       IRVoxelEditor::g_editor.navigation_.dragSensitivity_;
                    const auto start = rotState->startOrbit_;
                    IRPrefab::Camera::setOrbitAngles(
                        start.azimuth_ + (rolling ? 0.0f : delta.x),
                        start.elevation_ + (rolling ? 0.0f : delta.y),
                        start.roll_ + (rolling ? delta.x : 0.0f)
                    );
                    rotState->startMouse_ = IRInput::getMousePosition();
                    rotState->startOrbit_ = IRPrefab::Camera::getOrbitAngles();
                    rotState->anchor_.updateIndicator();
                    if (IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::RELEASED) ||
                        (!pressed(rotState->dragButton_) &&
                         !IRInput::checkKeyMouseButton(rotState->dragButton_, IRInput::HELD))) {
                        rotState->anchor_.end();
                        rotState->dragging_ = false;
                    }
                }
                return;
            }
            bool rightPressed =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::PRESSED);
            bool rightHeld =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::HELD);
            bool rightReleased =
                IRInput::checkKeyMouseButton(IRInput::kMouseButtonRight, IRInput::RELEASED);

            if (rightPressed && !rotState->dragging_ &&
                IRVoxelEditor::canStartEditorCameraGesture()) {
                rotState->dragging_ = true;
                rotState->startMouseX_ = IRInput::getMousePositionScreen().x;
                rotState->startYaw_ = IRPrefab::Camera::getYaw();
                rotState->anchor_.begin(
                    IRInput::checkKeyMouseModifiers(IRInput::kModifierShift) !=
                        IRPrefab::Camera::cursorPivotByDefault(),
                    rotState->focusOptions_
                );
            }

            if (rotState->dragging_ && rightHeld) {
                const float deltaX = IRInput::getMousePositionScreen().x - rotState->startMouseX_;
                IRPrefab::Camera::setYaw(
                    rotState->startYaw_ + deltaX * IRVoxelEditor::kRotationSensitivity
                );
                rotState->anchor_.updateIndicator();
            }
            if (rotState->dragging_ && (rightReleased || (!rightPressed && !rightHeld))) {
                rotState->anchor_.end();
                rotState->dragging_ = false;
            }
        });
    IRPrefab::CursorPivot::installOrbitAnchorPreDestroyHook(
        rotState,
        [](const auto &owner) -> IRPrefab::CursorPivot::OrbitAnchor & { return owner->anchor_; },
        [](const auto &owner) {
            owner->dragging_ = false;
            owner->scrollOrbit_ = false;
        }
    );

    // Scrubber + FPS sync. Runs in INPUT, after WIDGET_APPLY_SLIDER
    // so the drag value is already committed to C_WidgetSlider::currentValue_.
    // When the slider is pressed (user dragging), drives switchToFrame.
    // When not pressed, mirrors g_editor.anim_.activeFrame_ back onto the slider so
    // keyboard nav and playback keep the thumb in sync. Also pulls the FPS
    // slider value into g_editor.anim_.fps_ each tick.
    auto scrubberSystem = IRVoxelEditor::createScrubberSystem(IRVoxelEditor::g_editor);

    // Frame-based animation playback runs before the voxel-to-trixel stages
    // read C_VoxelSetNew::voxels_.
    // tickPlayback returns the next frame index via out-param without
    // touching g_editor.anim_.activeFrame_ — that lets switchToFrame snapshot
    // the old active frame's voxels before swapping in the new one.
    auto animPlaybackSystem = IRVoxelEditor::createAnimationPlaybackSystem(IRVoxelEditor::g_editor);

    // LOD panel sync. Runs in INPUT after WIDGET_APPLY_SLIDER and
    // WIDGET_APPLY_CHECKBOX so this frame's drag or click is committed. A slider
    // acts while pressed and on its release frame; the band sliders keep
    // fine <= coarse by moving the slider not being dragged. The tier pin is
    // staged and flushes at this system's group boundary, before the UPDATE
    // LOD gate reads it.
    auto lodPanelSyncSystem = IRVoxelEditor::createLodPanelSyncSystem(IRVoxelEditor::g_editor);

    auto partSizePanelSyncSystem =
        IRVoxelEditor::createPartSizePanelSyncSystem(IRVoxelEditor::g_editor);

    // Layer panel sync. Runs in INPUT after WIDGET_APPLY_LIST and
    // WIDGET_APPLY_CHECKBOX so click state is already committed. Syncs
    // g_editor.layerManager_ ↔ the LAYERS panel widgets in both directions:
    //   - list click → setActiveLayer; keyboard nav mirrors back to selection
    //   - checkbox click → toggleLayerVisibility + applyLayerVisibility
    //   - add/delete buttons → addLayer / deleteLayer with voxel migration
    //   - layer manager state always mirrored to list items and checkbox
    auto layerSyncSystem = IRVoxelEditor::createLayerSyncSystem(IRVoxelEditor::g_editor);

    // Shape bake system: runs in INPUT after WIDGET_APPLY_LIST so the
    // list selection is committed, and after WIDGET_APPLY_SLIDER so slider
    // values are committed. Reads the BAKE button and fires applyFillSDF.
    auto bakeSystem = IRVoxelEditor::createBakeSystem(IRVoxelEditor::g_editor);

    auto arraySystem = IRVoxelEditor::createArraySystem(IRVoxelEditor::g_editor);

    auto recipesSystem = IRVoxelEditor::createRecipesSystem(IRVoxelEditor::g_editor);

    // Joint-authoring bind-pose sync (placement-vs-posing split). A
    // TRANSLATE_ARROW drag on a rig joint is authoring: recapture
    // the bind pose once at gesture end so bindPose_ tracks the authored
    // rest. A ROTATE_RING drag is FK posing and must NOT recapture — the
    // pose deforms the skinned voxels away from the bind by design (T
    // captures explicitly). Release is edge-detected against GIZMO_DRAG's
    // own state (handle → kNullEntity) so a plain scene click — or a drag
    // of a non-rig showcase gizmo — never touches the rig.
    const IRSystem::SystemId gizmoDragId = IRSystem::createSystem<IRSystem::GIZMO_DRAG>();
    const IRSystem::SystemId gizmoHoverId = IRSystem::createSystem<IRSystem::GIZMO_HOVER>();
    IRVoxelEditor::g_editor.gizmoHoverSystem_ = gizmoHoverId;
    IRVoxelEditor::g_editor.gizmoDragSystem_ = gizmoDragId;
    IRVoxelEditor::setTransformMode(false);
    auto recipeHandleSystem = IRVoxelEditor::createRecipeHandleSystem(IRVoxelEditor::g_editor);
    auto partTransformHistorySystem =
        IRVoxelEditor::createPartTransformHistorySystem(IRVoxelEditor::g_editor);
    auto jointBindSyncSystem =
        IRVoxelEditor::createJointBindSyncSystem(IRVoxelEditor::g_editor, gizmoDragId);

    // Skeleton tree panel sync. Runs after WIDGET_APPLY_LIST so
    // list.selectedIndex_ already reflects any click from this frame.
    // Rebuilds list items from C_Skeleton.joints_ (names from C_JointName or
    // "bone_N" default), mirrors activeJointIdx_ <-> list selection, handles
    // rename button (writes C_JointName), and reparent button (rewrites
    // CHILD_OF + updates parentIdx_ + refreshes bindPose_).
    auto jointTreeSyncSystem = IRVoxelEditor::createJointTreeSyncSystem(IRVoxelEditor::g_editor);

    const auto documentSystem = IRSystem::createFrameSystem(
        "EditorDocuments",
        []() {},
        []() { IRVoxelEditor::updateDocuments(); }
    );

    const auto motionPreviewSystem = IRSystem::createFrameSystem(
        "EditorMotionPreview",
        []() {},
        []() {
            IRVoxelEditor::updateLodComparison();
            IRVoxelEditor::updateMotionPreview();
        }
    );
    const auto helpPrepareSystem =
        IRSystem::createFrameSystem("EditorHelpPrepare", []() {
            const bool helpOpened = IRVoxelEditor::g_editor.helpGuard_.prepare(
                IRVoxelEditor::g_editor.widgetHideReasons_
            );
            const bool actionsOpened = IRVoxelEditor::g_editor.actionsGuard_.prepare(
                IRVoxelEditor::g_editor.widgetHideReasons_
            );
            if (helpOpened || actionsOpened) {
                IRVoxelEditor::settleDocumentEdits();
                IRVoxelEditor::setTransformMode(false);
            }
        });
    const auto helpCaptureSystem = IRSystem::createFrameSystem("EditorHelpCapture", []() {
        IRVoxelEditor::g_editor.helpGuard_.capture();
        IRVoxelEditor::g_editor.actionsGuard_.capture(IRVoxelEditor::g_editor.widgetHideReasons_);
    });
    std::list<IRSystem::SystemId> inputPipeline = {
        helpPrepareSystem,
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    auto widgetInputSystems = IRPrefab::Widget::inputSystems(
        {IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::DROPDOWN,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::COLOR_SWATCH}
    );
    widgetInputSystems.insert(
        std::next(widgetInputSystems.begin()),
        {IRVoxelEditor::g_editor.widgetLuaDispatchId_, helpCaptureSystem}
    );
    inputPipeline.splice(inputPipeline.end(), widgetInputSystems);
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_SYNC_ACTION_HINTS>::create(),
         IRSystem::System<IRSystem::ACTIONS_WINDOW>::create(),
         documentSystem,
         motionPreviewSystem,
         scrollSystem,
         scrubberSystem,
         layerSyncSystem,
         lodPanelSyncSystem,
         partSizePanelSyncSystem,
         loftInputSystem,
         bakeSystem,
         arraySystem,
         recipesSystem,
         paletteUpdateSystem,
         bonePaintUpdateSystem,
         placeEraseSystem,
         gizmoHoverId,
         gizmoDragId,
         partTransformHistorySystem,
         recipeHandleSystem,
         jointBindSyncSystem,
         jointTreeSyncSystem}
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    IRPrefab::Camera::setGestureStartPredicate(IRVoxelEditor::canStartEditorCameraGesture);
    IRPrefab::Camera::setCursorPivotByDefault(true);
    IRPrefab::Camera::setCursorPivotOptions(rotState->focusOptions_);
    const auto legacyRotateStart = []() {
        return !IRRender::isSpatialViewEnabled() && IRVoxelEditor::canStartEditorCameraGesture();
    };
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_MOUSE_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_MOUSE_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_KEY_DRAG_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_KEY_DRAG_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    renderPipeline.push_front(animPlaybackSystem);
    renderPipeline.push_front(rotateSystem);
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    std::list<IRSystem::SystemId> worldPipeline = IRPrefab::Pipeline::worldRender(
        {IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>(),
         IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
         IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}
    );
    IRSystem::insertBefore(
        worldPipeline,
        IRSystem::BUILD_LIGHT_OCCLUSION_GRID,
        IRSystem::createFrameSystem("EditorLodStableView", []() {
            IRVoxelEditor::holdLodComparisonView();
        })
    );
    renderPipeline.splice(renderPipeline.end(), worldPipeline);
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {IRComponents::WidgetKind::PANEL,
         IRComponents::WidgetKind::IMAGE,
         IRComponents::WidgetKind::LABEL,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::COLOR_SWATCH,
         IRComponents::WidgetKind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::next(widgetRenderSystems.begin()),
        {loftRenderSystem, dockRenderSystem}
    );
    widgetRenderSystems.insert(std::prev(widgetRenderSystems.end()), helpRenderSystem);
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    // Registry-driven command help overlay: draws every named PRESSED
    // binding, including the ad-hoc lambdas above now that they pass
    // name/description. Must land after TEXT_TO_TRIXEL (already registered
    // above) and before the composite.
    renderPipeline.splice(renderPipeline.end(), IRPrefab::PerfHud::systems());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::HelpOverlay::systems());
    std::list<IRSystem::SystemId> presentPipeline = IRPrefab::Pipeline::present(
        {.with_ = {
             IRPrefab::Pipeline::stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>(),
             IRPrefab::Pipeline::stage<IRSystem::DEBUG_OVERLAY>(),
             IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>(),
             IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()
         }}
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER,
        IRSystem::createFrameSystem("EditorAuthoringPrimitives", []() {
            IRVoxelEditor::drawAuthoringPrimitives();
        })
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::FRAMEBUFFER_TO_SCREEN,
        IRSystem::createFrameSystem("EditorLodCapture", []() {
            IRVoxelEditor::captureLodComparison();
        })
    );
    renderPipeline.splice(renderPipeline.end(), presentPipeline);

    if (IREngine::args().autoScreenshotWarmupFrames() > 0) {
        IRVideo::GuiTestConfig cfg{};
        cfg.warmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
        cfg.settleFrames_ = 3;
        // An authoring session replaces the standing table with
        // its own segments; the Recipe owns that storage for the whole run.
        if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
            cfg.shots_ = IRVoxelEditor::g_editor.session_.shots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
        } else {
            IRVoxelEditor::buildStandingShots(IRVoxelEditor::g_editor);
            cfg.shots_ = IRVoxelEditor::g_editor.standingShots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.standingShots_.size());
        }
        // Evaluate GUI assertions at each shot's capture frame. The
        // assertion tables themselves are populated later in initEntities (once
        // the widget entities exist), before the game loop fires this callback.
        cfg.onAssertFrame_ = [](int shotIndex, bool isCaptureFrame) {
            IRVoxelEditor::onGuiAssertFrame(IRVoxelEditor::g_editor, shotIndex, isCaptureFrame);
        };
        renderPipeline.push_back(IRVideo::createGuiTestSystem(cfg));
    }

    if (IRVoxelEditor::g_editor.profileFrames_ > 0) {
        renderPipeline
            .push_back(
                IRSystem::createFrameSystem("EditorShadowProfile", []() {
                    using namespace IRVoxelEditor;
                    if (++g_editor.profileFramesSeen_ < g_editor.profileFrames_)
                        return;
                    const auto &set =
                        IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
                    const auto fingerprint = authoredVoxelFingerprint(set);
                    const float yawError = IRMath::abs(
                        IRMath::wrapAnglePi(
                            IRPrefab::Camera::getYaw() -
                            IRMath::radians(g_editor.profileYawDegrees_)
                        )
                    );
                    g_editor.profileFailed_ =
                        fingerprint != g_editor.shadowRotationFingerprint_ ||
                        fingerprint.active_ != 219 || yawError > 0.0002f ||
                        IRRender::getCameraZoom() != vec2(g_editor.profileZoom_) ||
                        IRRender::getCameraPosition2DIso() != vec2(0.0f) ||
                        !IRRender::getSunShadowsEnabled() || IRRender::getAOEnabled();
                    IR_LOG_INFO(
                        "EDITOR-SHADOW-PROFILE complete frames={} unchanged={}",
                        g_editor.profileFramesSeen_,
                        g_editor.profileFailed_ ? 0 : 1
                    );
                    IRWindow::closeWindow();
                })
            );
    }
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    using namespace IRVoxelEditor;
    registerHistoryCommands(g_editor);
    registerViewCommands(g_editor);
    registerSculptCommands(g_editor);
    registerFrameCommands(g_editor);
    registerModeCommands(g_editor);
    registerPartCommands(g_editor);
    registerDocumentCommands(g_editor);
    registerEditorActions(g_editor);
}

void initEntities() {
    using IRVoxelEditor::g_editor;

    // Pre-size the in-flight stroke buffer so a click's append doesn't
    // pay a first-time allocation cost.
    g_editor.pendingStroke_.reserve(IRVoxelEditor::kUndoStrokeReserve);
    IRVoxelEditor::clearUndoHistory();

    // An entity-authoring session builds on a bare stage — nothing but the
    // editable set — so its captures show the entity alone and no gizmo handle
    // is drawn over a cell the recipe clicks. The edit pick passes through the
    // reference furniture below (floor slab, axis bars, centre cube, perimeter
    // gizmos, starter rig, satellite sets) either way; a session that proves
    // exactly that asks for it with referenceFurniture_.
    const bool ordinaryWorkspace =
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         !IRVoxelEditor::g_editor.sculpt_.referenceScene_) ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCULPT_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CAMERA_GESTURES ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::LOD_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SPATIAL_NAVIGATION ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_RESTART;
    IRVoxelEditor::g_editor.sculpt_.tool_ =
        ordinaryWorkspace ? IRVoxelEditor::SculptTool::BRUSH : IRVoxelEditor::SculptTool::BOX;
    IRVoxelEditor::g_editor.sculpt_.showGrid_ = ordinaryWorkspace;
    g_editor.workspace_ =
        ordinaryWorkspace ? IRVoxelEditor::Workspace::SCULPT : IRVoxelEditor::Workspace::ALL;
    const bool sessionScene =
        ordinaryWorkspace ||
        (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE &&
         !IRVoxelEditor::g_editor.session_.referenceFurniture_);
    const bool legacyView =
        IREngine::args().getFlag("--legacy-view") ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL;
    IRPrefab::Camera::setSpatialViewEnabled(!legacyView);
    IRPrefab::Camera::setZoomContinuous(true);
    if (ordinaryWorkspace)
        IRRender::setCameraZoom(4.0f);

    constexpr float kFloorZ = 2.0f;

    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(40.0f, 40.0f, 1.0f, 0.0f),
                Color{55, 60, 75, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(16.0f, 0.5f, 0.5f, 0.0f),
                Color{180, 60, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(0.5f, 16.0f, 0.5f, 0.0f),
                Color{60, 180, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(1.5f, 1.5f, 1.5f, 0.0f),
                Color{220, 220, 240, 255}
            }
        );
    }

    // Gizmo primitives around the perimeter: visual references for the
    // gizmo render pass.
    if (!sessionScene) {
        IREntity::EntityId translateGizmo = IRPrefab::Gizmo::createTranslateGizmo();
        IREntity::getComponent<C_LocalTransform>(translateGizmo).translation_ =
            vec3(-12.0f, 12.0f, -3.0f);

        IREntity::EntityId rotateGizmo = IRPrefab::Gizmo::createRotateGizmo();
        IREntity::getComponent<C_LocalTransform>(rotateGizmo).translation_ =
            vec3(12.0f, 12.0f, -3.0f);

        IREntity::EntityId scaleGizmo = IRPrefab::Gizmo::createScaleGizmo();
        IREntity::getComponent<C_LocalTransform>(scaleGizmo).translation_ =
            vec3(-12.0f, -12.0f, -3.0f);

        IREntity::EntityId jointMarker = IRPrefab::Gizmo::createJointMarker();
        IREntity::getComponent<C_LocalTransform>(jointMarker).translation_ =
            vec3(8.0f, -12.0f, -3.0f);

        IREntity::EntityId bindPointMarker = IRPrefab::Gizmo::createBindPointMarker();
        IREntity::getComponent<C_LocalTransform>(bindPointMarker).translation_ =
            vec3(12.0f, -12.0f, -3.0f);

        IREntity::EntityId ikMarker = IRPrefab::Gizmo::createIKMarker();
        IREntity::getComponent<C_LocalTransform>(ikMarker).translation_ =
            vec3(16.0f, -12.0f, -3.0f);
    }

    // Joint-authoring starter rig — a short bone chain so the
    // feature is visible on launch and in auto-screenshots (same spirit as the
    // perimeter gizmo references above). Author more with J (toggle mode) + B
    // (add joint); R starts a new chain off the rig root.
    if (!sessionScene)
        IRVoxelEditor::seedDemoSkeleton();

    // Editable voxel set — the place/erase target. Allocated empty
    // (default color, alpha=255 so cells are active at start) then
    // every voxel is deactivated so the user starts from an empty
    // scene. A single floor row stays activated as a "ground" for the
    // first click to land on. The size is a named constant on the
    // editor side, not hardcoded inline.
    g_editor.editableVoxelSet_ = IREntity::createEntity(
        C_LocalTransform{IRVoxelEditor::g_editor.editableSceneOrigin_},
        C_VoxelSetNew{IRVoxelEditor::g_editor.editableSceneSize_, Color{200, 200, 210, 255}}
    );
    IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = g_editor.editableVoxelSet_;
    {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        const int sx = set.size_.x;
        const int sy = set.size_.y;
        const int sz = set.size_.z;
        IRVoxelEditor::g_editor.loftTool_.maskXZ_.assign(static_cast<std::size_t>(sx * sz), false);
        IRVoxelEditor::g_editor.loftTool_.maskYZ_.assign(static_cast<std::size_t>(sy * sz), false);
        set.deactivateAll();
        // Ground plane at z == size_.z - 1: flat gray, gives the user
        // something to click before placing any voxels themselves.
        if (!ordinaryWorkspace)
            set.fillPlane(2, set.size_.z - 1, Color{120, 120, 130, 255});
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS)
            IRVoxelEditor::Session::seedMaterialTools(set);
    }

    // Smaller satellite voxel sets — reference furniture a click passes
    // through, with fixed colors so they read as distinct from the editable
    // set.
    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(-16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{120, 180, 240, 255}},
            C_EditorReference{}
        );
        IREntity::createEntity(
            C_LocalTransform{vec3(16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{240, 180, 120, 255}},
            C_EditorReference{}
        );
    }

    // Render the GUI at native framebuffer resolution so panels/text are
    // small and crisp instead of the coarse iso-canvas default. The editor
    // lays its widgets out relative to the resulting GUI canvas size below.
    IRRender::setGuiCanvasFullResolution();
    auto &theme = IRPrefab::Widget::defaultTheme();
    theme.borderThickness_ = 1;
    theme.backgroundIdle_ = Color{36, 52, 69, 255};
    theme.backgroundHover_ = Color{41, 85, 98, 255};
    theme.backgroundPressed_ = Color{25, 101, 104, 255};
    theme.panelBackground_ = Color{18, 25, 35, 248};
    theme.panelTitleBackground_ = Color{32, 47, 62, 255};
    theme.borderIdle_ = Color{69, 87, 105, 255};
    theme.borderHover_ = Color{108, 218, 207, 255};
    theme.borderFocused_ = theme.borderHover_;
    theme.focusRing_ = theme.borderFocused_;
    theme.textIdle_ = Color{231, 239, 247, 255};
    theme.textDisabled_ = Color{148, 166, 185, 255};
    theme.listRowSelected_ = Color{28, 94, 101, 255};
    theme.listRowHover_ = theme.backgroundHover_;
    const IRComponents::WidgetFont toolbarFont{theme.font_, 16};
    g_editor.toolbarFont_ = toolbarFont;
    const IRRender::FontId panelTitleFont =
        IRPrefab::Text::loadFont("data/fonts/irreden_mono/irreden_mono_10x16b.bdf");
    IR_ASSERT(
        panelTitleFont != IRRender::kInvalidFontId,
        "Voxel editor panel titles require Irreden Mono Bold"
    );
    g_editor.panelTitleFont_ = {panelTitleFont, IRVoxelEditor::kPanelTitleSizePx};

    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));

    g_editor.paletteUi_.create(
        IRVoxelEditor::kPalettePanelPos,
        IRVoxelEditor::kPalettePanelSize,
        g_editor.panelTitleFont_
    );
    g_editor.palettePanel_ = g_editor.paletteUi_.panel();
    g_editor.paletteSwatches_.assign(
        g_editor.paletteUi_.swatches().begin(),
        g_editor.paletteUi_.swatches().end()
    );

    g_editor.docks_.add(
        "palette",
        g_editor.palettePanel_,
        IRVoxelEditor::DockSide::LEFT,
        g_editor.paletteUi_.widgets()
    );
    auto dockBefore = g_editor.docks_.before();

    // panel. Frame scrubber: drag to navigate frames smoothly. FPS slider:
    // drag to adjust playback speed (1–30 FPS). Both update in real time;
    // keyboard nav (Left/Right) and playback keep the scrubber thumb in sync.
    g_editor.animationPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kAnimPanelPos,
        IRVoxelEditor::kAnimPanelSize,
        "ANIM",
        g_editor.panelTitleFont_
    );
    IRVoxelEditor::g_editor.scrubberSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kScrubberSliderGeometry.pos_,
        IRVoxelEditor::kScrubberSliderGeometry.size_,
        "FRAME",
        IRVoxelEditor::kScrubberSliderMinValue,
        static_cast<float>(IRVoxelEditor::g_editor.anim_.frameCount() - 1),
        0.0f
    );
    IRVoxelEditor::g_editor.fpsSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kFpsSliderGeometry.pos_,
        IRVoxelEditor::kFpsSliderGeometry.size_,
        "FPS",
        IRVoxelEditor::kFpsSliderMinValue,
        IRVoxelEditor::kFpsSliderMaxValue,
        IRVoxelEditor::g_editor.anim_.fps_
    );

    g_editor.addFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kAddFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "ADD"
    );
    g_editor.duplicateFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kDuplicateFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "DUP"
    );
    IRVoxelEditor::syncAnimationControls();

    g_editor.docks_
        .collect("animation", g_editor.animationPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = g_editor.docks_.before();
    // Layer panel — second column alongside the PALETTE panel.
    // The list shows all layers with a "[H]" suffix on hidden ones. The
    // visibility checkbox and add/delete buttons are below the list. Keyboard
    // shortcuts K/[/]/H still work; the panel just makes the state visible.
    constexpr ivec2 kLayerPanelPos{4, 558};
    constexpr ivec2 kLayerPanelSize{120, 96};
    IRVoxelEditor::g_editor.layerPanel_ = IRVoxelEditor::makeEditorPanel(
        kLayerPanelPos,
        kLayerPanelSize,
        "LAYERS",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.layerPanel_,
        IRComponents::C_HitBox2DGui{kLayerPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.layerPanel_).zOrder_ =
        -1;

    IRVoxelEditor::g_editor.layerList_ = IRPrefab::Widget::makeList(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 18),
        ivec2(112, 52),
        {"default"},
        0,
        13
    );
    // The checkbox is wide enough for its box, the gap and "visible"; the two
    // narrow buttons take the rest of the row.
    IRVoxelEditor::g_editor.layerVisCheckbox_ = IRPrefab::Widget::makeCheckbox(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 74),
        ivec2(80, 14),
        "visible",
        true
    );
    IRVoxelEditor::g_editor.layerAddBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 86, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "+"
    );
    IRVoxelEditor::g_editor.layerDelBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 102, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "-"
    );

    g_editor.docks_.collect(
        "layers",
        IRVoxelEditor::g_editor.layerPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.partsPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartsPanelPos,
        IRVoxelEditor::kPartsPanelSize,
        "PARTS",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.partsPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartsPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.partsPanel_).zOrder_ =
        -1;
    IRVoxelEditor::g_editor.partsList_ = IRPrefab::Widget::makeList(
        IRVoxelEditor::kPartsListPos,
        IRVoxelEditor::kPartsListSize,
        {},
        -1,
        IRVoxelEditor::kPartsListItemHeight
    );
    IRVoxelEditor::g_editor.partModeDropdown_ = IRPrefab::Widget::makeDropdown(
        IRVoxelEditor::kPartModeDropdownPos,
        IRVoxelEditor::kPartModeDropdownSize,
        IRVoxelEditor::partModeItems(),
        0,
        IRVoxelEditor::kPartModeDropdownItemHeight,
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::g_editor.partRemoveButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartRemoveButtonPos,
        IRVoxelEditor::kPartRemoveButtonSize,
        "REMOVE"
    );
    IRPrefab::Widget::setDisabled(IRVoxelEditor::g_editor.partRemoveButton_, true);

    g_editor.docks_.collect(
        "parts",
        IRVoxelEditor::g_editor.partsPanel_,
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.lodPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kLodPanelPos,
        IRVoxelEditor::kLodPanelSize,
        "LOD",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.lodPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kLodPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.lodPanel_).zOrder_ = -1;
    const auto makeLodSlider = [](const IRVoxelEditor::SliderGeometry &geom,
                                  std::string label,
                                  IRRender::LodLevel initial) {
        return IRPrefab::Widget::makeSlider(
            geom.pos_,
            geom.size_,
            std::move(label),
            IRVoxelEditor::kLodTierSliderMin,
            IRVoxelEditor::kLodTierSliderMax,
            static_cast<float>(initial)
        );
    };
    IRVoxelEditor::g_editor.lodFineSlider_ =
        makeLodSlider(IRVoxelEditor::kLodFineSliderGeometry, "FINE", IRRender::LodLevel::LOD_0);
    IRVoxelEditor::g_editor.lodCoarseSlider_ =
        makeLodSlider(IRVoxelEditor::kLodCoarseSliderGeometry, "COARSE", IRRender::LodLevel::LOD_4);
    IRVoxelEditor::g_editor.lodTierSlider_ =
        makeLodSlider(IRVoxelEditor::kLodTierSliderGeometry, "TIER", IRRender::LodLevel::LOD_4);
    IRVoxelEditor::g_editor.lodFollowCheckbox_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kLodFollowCheckboxPos,
        IRVoxelEditor::kLodFollowCheckboxSize,
        "FOLLOW ZOOM",
        true
    );
    IRVoxelEditor::syncLodBandSliders();
    g_editor.lodCompareButton_ = IRPrefab::Widget::makeButton(
        {872, 322},
        {170, 20},
        "COMPARE LODS",
        IRRender::TextSize::SMALL
    );
    g_editor.workspaceMembers_.emplace(
        g_editor.lodCompareButton_,
        IRVoxelEditor::WorkspaceMember{
            IRVoxelEditor::workspaceMask(IRVoxelEditor::Workspace::ASSEMBLE)
        }
    );
    if (!g_editor.docks_.path().empty()) {
        const ivec2 panelSize = IRVoxelEditor::kLodPanelSize + ivec2(0, 28);
        IREntity::getComponent<C_Widget>(IRVoxelEditor::g_editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_HitBox2DGui>(IRVoxelEditor::g_editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_GuiPosition>(g_editor.lodCompareButton_).pos_ =
            IRVoxelEditor::kLodPanelPos + ivec2(4, 100);
        IREntity::getComponent<C_Widget>(g_editor.lodCompareButton_).size_ = {112, 20};
        IREntity::getComponent<C_HitBox2DGui>(g_editor.lodCompareButton_).size_ = {112, 20};
    }
    g_editor.docks_.collect(
        "lod",
        IRVoxelEditor::g_editor.lodPanel_,
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    g_editor.lodPreviewPanel_.create({220, 180}, {128, 96}, g_editor.panelTitleFont_);

    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.arrayPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kArrayPanelPos,
        IRVoxelEditor::kArrayPanelSize,
        "ARRAY",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.arrayPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kArrayPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.arrayPanel_).zOrder_ =
        -1;
    IRVoxelEditor::g_editor.arrayTypeList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 18),
        ivec2(122, 28),
        {"RADIAL", "LINEAR"},
        0,
        13
    );
    IRVoxelEditor::g_editor.arrayCountSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayCountSliderGeometry.pos_,
        IRVoxelEditor::kArrayCountSliderGeometry.size_,
        "COUNT",
        2.0f,
        static_cast<float>(IRVoxelEditor::kArrayMaxCount),
        6.0f
    );
    IRVoxelEditor::g_editor.arrayDistanceSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayRadiusSliderGeometry.pos_,
        IRVoxelEditor::kArrayRadiusSliderGeometry.size_,
        "RADIUS/X",
        IRVoxelEditor::kArrayRadiusSliderMin,
        IRVoxelEditor::kArrayRadiusSliderMax,
        static_cast<float>(IRVoxelEditor::kArrayDefaultRadius)
    );
    IRVoxelEditor::g_editor.arrayStepYSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 86),
        ivec2(121, 14),
        "STEP Y",
        -12.0f,
        12.0f,
        0.0f
    );
    IRVoxelEditor::g_editor.arrayStepZSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 104),
        ivec2(121, 14),
        "STEP Z",
        -12.0f,
        12.0f,
        0.0f
    );
    IRVoxelEditor::g_editor.arrayYawSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayYawSliderGeometry.pos_,
        IRVoxelEditor::kArrayYawSliderGeometry.size_,
        "TURN DEG",
        IRVoxelEditor::kArrayYawSliderMin,
        IRVoxelEditor::kArrayYawSliderMax,
        0.0f
    );
    g_editor.arrayPreviewToggle_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 142),
        ivec2(122, 16),
        "PREVIEW",
        false,
        IRRender::TextSize::SMALL
    );
    g_editor.arrayPreviewStatus_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 188),
        "SELECT A PART",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 206),
        "SOURCE IS KEPT",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 222),
        "ONE APPLY = ONE UNDO",
        {},
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::g_editor.arrayApplyButton_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 164),
        ivec2(122, 14),
        "APPLY COPIES",
        IRRender::TextSize::SMALL
    );

    g_editor.docks_.collect(
        "array",
        IRVoxelEditor::g_editor.arrayPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.partSizePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartSizePanelPos,
        IRVoxelEditor::kPartSizePanelSize,
        "NEW GRID SIZE",
        g_editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.partSizePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartSizePanelSize}
    );
    constexpr const char *axisLabels[] = {"Length (X)", "Width (Y)", "Height (Z)"};
    for (int axis = 0; axis < IRVoxelEditor::kPartSizeAxisCount; ++axis) {
        const auto row = IRVoxelEditor::partSizeRowPos(axis);
        IRPrefab::Widget::makeLabel(
            {IRVoxelEditor::kPartSizePanelPos.x + 8, row.y + 1},
            axisLabels[axis],
            Color{173, 203, 230, 255},
            IRRender::TextSize::SMALL,
            toolbarFont
        );
        IRVoxelEditor::g_editor.partDimensions_[axis].create(
            row,
            IRVoxelEditor::g_editor.editableSceneSize_[axis],
            1,
            IRVoxelEditor::partSizeMax(IRVoxelEditor::g_editor.editableSceneSize_[axis])
        );
    }
    IRVoxelEditor::g_editor.createSizedPart_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartSizeCreatePos,
        IRVoxelEditor::kPartSizeCreateSize,
        "Create part",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    IRVoxelEditor::g_editor.partSizeReadout_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kPartSizeReadoutPos,
        "",
        {},
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::syncPartSizeReadout();

    g_editor.docks_.collect(
        "grid",
        IRVoxelEditor::g_editor.partSizePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Shape list selects the SDF primitive; P1/P2 sliders set the primary and
    // secondary params; BAKE writes DENSE voxels into the active entity.
    // List itemHeight is one glyph row + 2-trixel gap so the 6 shape rows
    // don't touch (itemHeight == glyph height made adjacent rows overlap). The
    // sub-controls sit below the now-taller 6-row list (18 + 6*13 = 96).
    using IRVoxelEditor::kBakePanelPos;
    using IRVoxelEditor::kBakePanelSize;
    IRVoxelEditor::g_editor.bakePanel_ = IRVoxelEditor::makeEditorPanel(
        kBakePanelPos,
        kBakePanelSize,
        "BAKE",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.bakePanel_,
        IRComponents::C_HitBox2DGui{kBakePanelSize}
    );
    IRVoxelEditor::g_editor.bakeShapeList_ = IRPrefab::Widget::makeList(
        ivec2(kBakePanelPos.x + 4, kBakePanelPos.y + 18),
        ivec2(112, 78),
        {"BOX", "SPHERE", "CYLINDER", "TORUS", "CONE", "ELLIPSOID"},
        IRVoxelEditor::kBakeDefaultShapeRow,
        13
    );
    IRVoxelEditor::g_editor.bakeParam1Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam1SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam1SliderGeometry.size_,
        "P1",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam1Default
    );
    IRVoxelEditor::g_editor.bakeParam2Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam2SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam2SliderGeometry.size_,
        "P2",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam2Default
    );
    IRVoxelEditor::g_editor.bakeButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kBakeButtonPos,
        IRVoxelEditor::kBakeButtonSize,
        "BAKE"
    );

    // Bone selector panel. kBoneSwatchCount swatches in a 2×4
    // grid; index 0 = identity (gray), indices 1..7 cycle through distinct hues.
    g_editor.docks_.collect(
        "bake",
        IRVoxelEditor::g_editor.bakePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Clicking a swatch sets g_editor.bonePaint_.activeBoneIdx_; N enables bone-paint mode.
    // BONE occupies the x=378 column above SKELETON.
    constexpr int kBoneSwatchSize = 20;
    constexpr int kBoneSwatchGap = 4;
    constexpr int kBoneSwatchOriginX = IRVoxelEditor::kBonePanelPos.x + 8;
    constexpr int kBoneSwatchOriginY = IRVoxelEditor::kBonePanelPos.y + 36;
    constexpr int kBoneGridCols = 4;

    IRVoxelEditor::g_editor.bonePaint_.bonePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kBonePanelPos,
        IRVoxelEditor::kBonePanelSize,
        "BONE",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kBonePanelSize}
    );
    IRPrefab::Widget::makeLabel(
        ivec2(IRVoxelEditor::kBonePanelPos.x + 8, IRVoxelEditor::kBonePanelPos.y + 22),
        "N:ON/OFF"
    );

    IRVoxelEditor::g_editor.bonePaint_.boneSwatches_.reserve(IRVoxelEditor::kBoneSwatchCount);
    for (int i = 0; i < IRVoxelEditor::kBoneSwatchCount; ++i) {
        const int row = i / kBoneGridCols;
        const int col = i % kBoneGridCols;
        const ivec2 pos(
            kBoneSwatchOriginX + col * (kBoneSwatchSize + kBoneSwatchGap),
            kBoneSwatchOriginY + row * (kBoneSwatchSize + kBoneSwatchGap)
        );
        IRVoxelEditor::g_editor.bonePaint_.boneSwatches_.push_back(
            IRPrefab::Widget::makeColorSwatch(
                pos,
                ivec2(kBoneSwatchSize, kBoneSwatchSize),
                IRVoxelEditor::kBoneColors[i],
                i == 0
            )
        );
    }

    // Shows the live joint list from C_Skeleton.joints_; clicking a row
    // selects that joint as the active bone (for B-chaining). The rename
    // row writes C_JointName; the reparent row rewrites the CHILD_OF
    // relation and updates parentIdx_ + bindPose_.
    g_editor.docks_.collect(
        "bones",
        IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    IRVoxelEditor::g_editor.skeletonPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kSkeletonPanelPos,
        IRVoxelEditor::kSkeletonPanelSize,
        "SKELETON",
        g_editor.panelTitleFont_
    );
    IREntity::setComponent(
        IRVoxelEditor::g_editor.skeletonPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kSkeletonPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(IRVoxelEditor::g_editor.skeletonPanel_).zOrder_ =
        -1;

    IRVoxelEditor::g_editor.skeletonList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 18),
        ivec2(112, 52),
        {},
        -1,
        13
    );
    IRVoxelEditor::g_editor.jointRenameInput_ = IRPrefab::Widget::makeTextInput(
        IRVoxelEditor::Session::kJointRenameInputPos,
        IRVoxelEditor::Session::kJointRenameInputSize,
        "",
        24
    );
    IRVoxelEditor::g_editor.jointRenameBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 74),
        ivec2(26, 14),
        "REN"
    );
    IRVoxelEditor::g_editor.jointReparentInput_ = IRPrefab::Widget::makeTextInput(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(82, 14),
        "-1",
        4
    );
    IRVoxelEditor::g_editor.jointReparentBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(26, 14),
        "PAR"
    );

    g_editor.docks_.collect(
        "skeleton",
        IRVoxelEditor::g_editor.skeletonPanel_,
        IRVoxelEditor::DockSide::LEFT,
        dockBefore
    );
    dockBefore = g_editor.docks_.before();
    // Hover-help panel shows the help text of
    // whatever panel/control is hovered (drawn by the EditorHelpRender system).
    g_editor.helpPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kHelpPanelPos,
        {IRVoxelEditor::kHelpPanelWidth, 0},
        "Quick help",
        g_editor.panelTitleFont_
    );
    IRVoxelEditor::g_editor.helpEntries_ = {
        {g_editor.palettePanel_,
         "Palette starts with 16 named colors. Edit/Add use hex RGB; Load/Save use .gpl. Existing "
         "voxels keep their colors."},
        {g_editor.animationPanel_, "ANIM: single voxel assets only; entity parts are static."},
        {g_editor.addFrameButton_, "ADD: blank frame (Shift+A). Single voxel assets only."},
        {g_editor.duplicateFrameButton_, "DUP: copy frame (Shift+D). Single voxel assets only."},
        {IRVoxelEditor::g_editor.scrubberSlider_, "FRAME: scrub single-asset frames (Left/Right)."},
        {IRVoxelEditor::g_editor.fpsSlider_, "FPS: animation playback speed (1-30)."},
        {IRVoxelEditor::g_editor.layerPanel_, "LAYERS: edit-layer stack. Keys K [ ] H also work."},
        {IRVoxelEditor::g_editor.layerList_, "LAYERS: click a layer row to make it active."},
        {IRVoxelEditor::g_editor.layerVisCheckbox_,
         "VISIBLE: toggle the active layer's visibility (H)."},
        {IRVoxelEditor::g_editor.layerAddBtn_, "ADD: create a new edit layer."},
        {IRVoxelEditor::g_editor.layerDelBtn_, "DEL: remove the active edit layer."},
        {IRVoxelEditor::g_editor.partsPanel_,
         "PARTS: Ctrl+P adds voxels; Ctrl+Shift+P adds an SDF; Tab selects."},
        {IRVoxelEditor::g_editor.partsList_,
         "PARTS: select the voxel set or shape edited in place."},
        {IRVoxelEditor::g_editor.lodPanel_,
         "LOD: the selected part's tier band and the tier preview."},
        {IRVoxelEditor::g_editor.lodFineSlider_,
         "FINE: finest tier (0..4) the selected part exists at."},
        {IRVoxelEditor::g_editor.lodCoarseSlider_,
         "COARSE: coarsest tier the selected part exists at."},
        {IRVoxelEditor::g_editor.lodTierSlider_,
         "TIER: preview the parts at a tier (, and . step it)."},
        {IRVoxelEditor::g_editor.lodFollowCheckbox_,
         "FOLLOW ZOOM: preview the camera zoom's own tier."},
        {IRVoxelEditor::g_editor.arrayPanel_,
         "Copy the selected part (not its children). Preview shows the new copies; Apply keeps the "
         "source. Undo removes the copies."},
        {IRVoxelEditor::g_editor.arrayApplyButton_,
         "APPLY: create the configured part array as one undo."},
        {IRVoxelEditor::g_editor.partModeDropdown_,
         "MODE: preview GRID, DETACHED, or DETACHED REVOXELIZE (M cycles)."},
        {IRVoxelEditor::g_editor.partSizePanel_,
         "Set whole-cell dimensions for File > New or Create Part."},
        {IRVoxelEditor::g_editor.createSizedPart_,
         "Create an empty voxel part at these grid dimensions."},
        {IRVoxelEditor::g_editor.bakePanel_,
         "BAKE: pick a shape, set P1/P2, then BAKE the active entity."},
        {IRVoxelEditor::g_editor.bakeShapeList_, "SHAPE: choose the SDF primitive to voxelize."},
        {IRVoxelEditor::g_editor.bakeParam1Slider_, "P1: primary shape parameter (size / radius)."},
        {IRVoxelEditor::g_editor.bakeParam2Slider_, "P2: secondary shape parameter."},
        {IRVoxelEditor::g_editor.bakeButton_,
         "BAKE: voxelize the selected shape into the active entity."},
        {IRVoxelEditor::g_editor.bonePaint_.bonePanel_,
         "BONE: click a swatch to pick a bone; N toggles paint."},
        {IRVoxelEditor::g_editor.skeletonPanel_,
         "SKELETON: click a joint to select it; REN/PAR edit it."},
        {IRVoxelEditor::g_editor.skeletonList_,
         "JOINTS: click a row to select that joint as active bone."},
        {IRVoxelEditor::g_editor.jointRenameBtn_,
         "REN: rename the selected joint to the text at left."},
        {IRVoxelEditor::g_editor.jointReparentBtn_,
         "PAR: reparent selected joint to the index at left."},
    };

    // Fill-mode status label. Updated each frame
    // by placeEraseSystem to show the active mode (BOX / LINE / FACE) and which
    // symmetry axes are active so the user can see modifier state at a glance.
    IRVoxelEditor::g_editor.fillModeLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(650, 34),
        "Box",
        theme.borderFocused_,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &tool = IRVoxelEditor::kSculptButtons[i];
        const auto button = IRPrefab::Widget::makeButton(
            IRVoxelEditor::sculptButtonPos(static_cast<int>(i)),
            IRVoxelEditor::sculptButtonSize(static_cast<int>(i)),
            tool.label_,
            IRRender::TextSize::SMALL,
            i == 3 ? IRComponents::WidgetFont{} : toolbarFont
        );
        IRVoxelEditor::g_editor.sculpt_.buttons_.push_back(button);
        IRVoxelEditor::g_editor.helpEntries_.push_back({button, tool.help_});
    }

    g_editor.helpGuard_.create();
    g_editor.shapesPanel_.create(
        IRVoxelEditor::g_editor.sculpt_.buttons_[3],
        g_editor.panelTitleFont_
    );
    g_editor.docks_.add(
        "shapes",
        g_editor.shapesPanel_.widgets().front(),
        IRVoxelEditor::DockSide::RIGHT,
        g_editor.shapesPanel_.widgets()
    );
    for (int i = 0; i < static_cast<int>(IRVoxelEditor::kWorkspaceLabels.size()); ++i) {
        g_editor.workspaceButtons_.push_back(
            IRPrefab::Widget::makeButton(
                ivec2(0),
                ivec2(0),
                IRVoxelEditor::kWorkspaceLabels[i],
                IRRender::TextSize::SMALL,
                toolbarFont
            )
        );
    }
    g_editor.localEditButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kLocalEditButtonPos,
        IRVoxelEditor::kLocalEditButtonSize,
        "Local edit",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.motionButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kMotionPreviewButtonPos,
        IRVoxelEditor::kMotionPreviewButtonSize,
        "Preview",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.motionPanel_.create(g_editor.panelTitleFont_);
    g_editor.focusButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kFocusButtonPos,
        IRVoxelEditor::kFocusButtonSize,
        "Focus",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.resetViewButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetViewLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    g_editor.resetLayoutButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetLayoutLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    IRVoxelEditor::fitToolbar(IRPrefab::WidgetText::latticeThemeText());
    IRVoxelEditor::g_editor.helpEntries_.push_back(
        {g_editor.resetLayoutButton_, "Restore the default panel slots and save the layout."}
    );
    IRVoxelEditor::bindEditorActionWidgets(IRVoxelEditor::g_editor);
    g_editor.documentStatusLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(4, 88),
        "",
        theme.borderFocused_,
        IRRender::TextSize::SMALL
    );
    if (g_editor.documentsEnabled_) {
        const bool fixture =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW;
        const IRVoxelEditor::DocumentLocation location =
            fixture ? IRVoxelEditor::DocumentLocation{"data/gui_document_workflow", "draft"}
                    : IRVoxelEditor::legacyDocumentLocation();
        g_editor.documentPanel_.create(location, g_editor.panelTitleFont_);
        if (fixture) {
            IRVoxelEditor::AnimationState animation;
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
            const std::vector<std::vector<C_Voxel>> empty{
                std::vector<C_Voxel>(set.recordCount(), C_Voxel{Color{0, 0, 0, 0}})
            };
            const auto saved = IRVoxelEditor::saveEditorScene(
                location.directory_,
                location.baseName_,
                empty,
                set.size_,
                IRVoxelEditor::EditorLayerManager{},
                animation,
                IRVoxelEditor::SymmetryState{}
            );
            IR_ASSERT(saved.ok_, "Could not prepare named-document GUI fixture");
        }
    }
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &button = IRVoxelEditor::kSculptButtons[i];
        if (button.shortcutNumber_ || i == 6 || i == 7)
            g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.sculpt_.buttons_[i], button.label_);
    }
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.sculpt_.buttons_[5], "ADD PART");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.createSizedPart_, "ADD PART");
    g_editor.shortcutHints_.add(g_editor.resetViewButton_, "RESET CAMERA");
    g_editor.shortcutHints_.add(g_editor.addFrameButton_, "ADD FRAME");
    g_editor.shortcutHints_.add(g_editor.duplicateFrameButton_, "DUPLICATE FRAME");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.layerAddBtn_, "ADD LAYER");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.layerVisCheckbox_, "TOGGLE LAYER VIS");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.partRemoveButton_, "REMOVE PART");
    g_editor.shortcutHints_.add(IRVoxelEditor::g_editor.partModeDropdown_, "CYCLE PART MODE");
    if (g_editor.documentsEnabled_) {
        const auto &fileButtons = g_editor.documentPanel_.commandButtons();
        constexpr std::array<const char *, 4> actions =
            IRPlatform::kIsMacOS ? std::array{"SAVE", "SAVE AS", "OPEN", "NEW"}
                                 : std::array{
                                       "SAVE SCENE",
                                       "SAVE AS / LEGACY RIG SAVE",
                                       "LOAD SCENE",
                                       "CLEAR ENTITY SCENE"
                                   };
        for (std::size_t i = 0; i < fileButtons.size(); ++i)
            g_editor.shortcutHints_.add(fileButtons[i], actions[i]);
    }
    dockBefore = g_editor.docks_.before();
    g_editor.hierarchy_.create(g_editor.panelTitleFont_);
    g_editor.docks_.collect(
        "hierarchy",
        g_editor.hierarchy_.panel(),
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    IRVoxelEditor::g_editor.helpEntries_.push_back(
        {g_editor.hierarchy_.panel(),
         "PARENT: attach parts while preserving world pose; ROOT detaches."}
    );

    const bool modePreviewSession =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW_SHOTS;
    if (modePreviewSession) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        constexpr ivec3 kPreviewSize{6, 6, 6};
        const IREntity::EntityId part = IRVoxelEditor::g_editor.entityScene_.addVoxelPart(
            kPreviewSize,
            vec3(0.0f),
            EntityAnchor::CENTER,
            Color{150, 205, 235, 255}
        );
        auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
        set.carve([](vec3 local) {
            return local.x >= 1.5f && local.y <= -0.5f && local.z <= 0.5f;
        });
        IREntity::getComponent<C_LocalTransform>(part).rotation_ =
            IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 6.0f);
        IRVoxelEditor::selectEditorPart(0, false);
        g_editor.editableVoxelSet_ = part;
        IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = part;
        IRVoxelEditor::g_editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }
    // No GUI gesture makes a corner-anchored part, so this session's is built
    // here.
    if (IRVoxelEditor::g_editor.sessionId_ ==
        IRVoxelEditor::Session::Id::CORNER_PART_REVOX_REFUSED) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        constexpr ivec3 kCornerPartSize{6, 6, 6};
        IRVoxelEditor::g_editor.entityScene_.addVoxelPart(
            kCornerPartSize,
            IRVoxelEditor::deriveSceneOrigin(kCornerPartSize),
            EntityAnchor::CORNER
        );
        IRVoxelEditor::selectEditorPart(0, false);
        IRVoxelEditor::g_editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }

    // Composite-only recipes declare an empty document fixture. Conversion
    // recipes keep the single-set fixture and exercise the production adoption path.
    if (IRVoxelEditor::g_editor.session_.startWithEmptyComposite_) {
        if (g_editor.editableVoxelSet_ != IREntity::kNullEntity)
            IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        IRVoxelEditor::g_editor.entityScene_.begin();
        g_editor.editableVoxelSet_ = IREntity::kNullEntity;
        IRVoxelEditor::g_editor.sceneVoxelSetEntity_ = IREntity::kNullEntity;
    }

    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::LOCAL_CANVAS ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        auto &scene = IRVoxelEditor::g_editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::getComponent<C_VoxelSetNew>(child).deactivateAll();
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        IRVoxelEditor::selectEditorPart(1, false);
        IRVoxelEditor::setSelectedPartRotationMode(RotationMode::DETACHED_REVOXELIZE);
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
            auto &set = IREntity::getComponent<C_VoxelSetNew>(child);
            const auto center =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(ivec3(2), set.size_));
            set.mutableAuthoredRecords()[center].color_ = Color{48, 184, 212, 255};
            set.resyncAfterAuthoredEdits();
        }
    }

    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW) {
        IREntity::destroyEntity(g_editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode();
        auto &scene = IRVoxelEditor::g_editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        for (auto &part : scene.parts()) {
            auto spin = IRVoxelEditor::makeComponentRecord(
                IRVoxelEditor::g_editor.moduleHost_.script(),
                "C_AutoSpin"
            );
            spin.overrides_ = "{ axis = { 0, 0, 1 }, radiansPerFrame = 0.02 }";
            const auto error = IRVoxelEditor::applyComponentRecord(
                IRVoxelEditor::g_editor.moduleHost_.script(),
                part.entity_,
                spin
            );
            IR_ASSERT(!error, "Could not prepare motion-preview component fixture");
            part.components_.push_back(std::move(spin));
        }
        IRVoxelEditor::selectEditorPart(1, false);
        IRVoxelEditor::setSelectedPartRotationMode(RotationMode::DETACHED_REVOXELIZE);
        g_editor.documentPanel_.setTarget({"data/editor_motion_workflow", "motion"});
        IRVoxelEditor::markDocumentEdited();
    }

    // HOVERS reads the topmost hovered widget from this singleton, one per world.
    IRPrefab::Widget::makeGuiHoverState();
    // A session replays its own per-segment assertion tables instead.
    if (!sessionScene)
        IRVoxelEditor::buildStandingAssertions(IRVoxelEditor::g_editor);
}
