#include "session_checks.hpp"

#include "../editor_operations.hpp"
#include "../panels/panels.hpp"

#include <irreden/render/depth_tested_owner.hpp>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor::Session {

namespace {

// How far, in subdivided depth units, a picked face may sit from the drawn one
// and still be the same voxel's. The next voxel along any axis is a whole
// subdivision (>= 1) away.
constexpr float kPickDepthAgreement = 0.75f;

// How far, in raw composite depth units, a spatial pick may sit from the drawn
// depth. The scatter floors its depth onto the cell-tie band lattice and a
// receding edge yields one more band, so the drawn value trails the face plane
// by at most two bands. The next voxel along the view is a whole
// kDepthEncodeShift-scaled unit away.
constexpr float kSpatialPickDepthAgreement =
    2.0f * static_cast<float>(IRRender::kScatterCellTieBandSteps) /
    static_cast<float>(1 << IRRender::kScatterCellTieStepShift) *
    static_cast<float>(
        IRConstants::kTrixelDistanceMaxDistance - IRConstants::kTrixelDistanceMinDistance
    );

// Calls visit(texel, flat index) for every texel of @p canvas whose entity id
// @p accepts: the texels such an entity is the nearest surface on.
template <typename Accepts, typename Visit>
void forEachTexelWhere(const C_TriangleCanvasTextures &canvas, Accepts &&accepts, Visit &&visit) {
    std::vector<IRMath::uvec2> ids;
    canvas.readEntityIdCarriers(ids);
    for (int y = 0; y < canvas.size_.y; ++y) {
        for (int x = 0; x < canvas.size_.x; ++x) {
            const std::size_t texel = static_cast<std::size_t>(y) * canvas.size_.x + x;
            if (accepts(
                    static_cast<IREntity::EntityId>(IRRender::decodeCarrierEntityId(ids[texel]))
                )) {
                visit(IRMath::ivec2(x, y), texel);
            }
        }
    }
}

// The texels @p entity is the nearest surface on.
template <typename Visit>
void forEachTexelOwnedBy(
    const C_TriangleCanvasTextures &canvas, IREntity::EntityId entity, Visit &&visit
) {
    forEachTexelWhere(
        canvas,
        [entity](IREntity::EntityId id) { return id == entity; },
        std::forward<Visit>(visit)
    );
}

// The whole-frame form of the picking contract on the yaw-only camera: every
// main-canvas texel that shows the editable set must pick the face it shows, at
// the depth it shows it. The canvas's own distance readback is the oracle — it
// records which face slot won each texel — so this fails on a pick that is
// self-consistent with the session's aims yet offset from what is actually
// drawn. Cardinal camera only: a slot names its axis directly there.
bool evaluateCardinalPickMatchesRender(
    const C_VoxelSetNew &set, IREntity::EntityId owner, std::string &actual
) {
    const auto &canvas =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    std::vector<int> distances;
    canvas.readDistances(distances);

    const IRMath::vec3 origin = set.globalPositions()[0].pos_;
    const float subdivisions = static_cast<float>(IRRender::getVoxelRenderEffectiveSubdivisions());
    // A drawn face cell is stamped with the depth of the corner-anchored
    // micro-voxel it bounds, which sits this far behind the point the ray
    // enters the face at, in subdivided depth units.
    const float drawnDepthLead = 1.5f * subdivisions - 1.0f;
    int shown = 0;
    int agree = 0;
    float worstDepthError = 0.0f;
    forEachTexelOwnedBy(canvas, owner, [&](IRMath::ivec2 texel, std::size_t flat) {
        ++shown;
        const IRRender::DecodedCompositeDepth drawn =
            IRRender::decodeCompositeDepth(static_cast<float>(distances[flat]));
        const std::optional<IRPrefab::Picking::GridRayHit> hit = IRPrefab::Picking::castGridRay(
            IRRender::mainCanvasTexelWorldPos3DAtIsoDepth(texel, 0.0f) - origin,
            kSessionRayDirection,
            set.size_,
            [&set](IRMath::ivec3 local) {
                return set.voxels()[IRMath::index3DtoIndex1D(local, set.size_)].color_.alpha_ != 0;
            }
        );
        if (!hit || hit->faceNormal_[drawn.face_ % 3] == 0)
            return;
        const float depthError = IRMath::abs(
            hit->rayT_ * 3.0f * subdivisions + drawnDepthLead - static_cast<float>(drawn.iso_)
        );
        worstDepthError = IRMath::max(worstDepthError, depthError);
        if (depthError < kPickDepthAgreement)
            ++agree;
    });
    actual = "texels=" + std::to_string(shown) + " agree=" + std::to_string(agree) +
             " worstDepthError=" + std::to_string(worstDepthError);
    return shown > 0 && agree == shown;
}

// The same contract on the spatial view, where the per-axis scatter presents
// the voxels straight into the main framebuffer and the cardinal canvas is
// dormant. The tested set is every pixel whose depth-tested scatter owner is
// the editable set; a pixel later content covered keeps the set's id but not
// its depth, and is counted as covered, not tested. Each tested pixel replays
// the cursor ray of its centre, and the pick must enter the set at the depth
// drawn there. The ray enters a voxel at exactly one point, so a pick on the
// wrong face or the wrong voxel lands off the drawn depth; no face slot is
// needed, and the spatial composite key carries none. `castGridRay` cells are
// centred on the authored lattice, so its entry point takes no cell anchor
// before `viewDepth`.
bool evaluateSpatialPickMatchesRender(
    const C_VoxelSetNew &set,
    IREntity::EntityId owner,
    IRMath::vec2 rayOffsetPx,
    std::string &actual
) {
    std::vector<IRPrefab::DepthTestedOwner::Pixel> pixels;
    IRMath::ivec2 size;
    const IRPrefab::DepthTestedOwner::ReadStatus status =
        IRPrefab::DepthTestedOwner::read(pixels, size);
    if (status != IRPrefab::DepthTestedOwner::ReadStatus::OK) {
        actual =
            std::string("readback-failed=") + IRPrefab::DepthTestedOwner::readStatusName(status);
        return false;
    }

    const IRMath::vec3 origin = set.globalPositions()[0].pos_;
    const float depthScale = static_cast<float>(IRRender::kDepthEncodeShift) *
                             static_cast<float>(IRRender::getVoxelRenderEffectiveSubdivisions());
    const auto active = [&set](IRMath::ivec3 local) {
        return set.voxels()[IRMath::index3DtoIndex1D(local, set.size_)].color_.alpha_ != 0;
    };
    int shown = 0;
    int agree = 0;
    int covered = 0;
    std::array<int, 3> shownByAxis{};
    std::array<int, 3> agreeByAxis{};
    float worstDepthError = 0.0f;
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const IRPrefab::DepthTestedOwner::Pixel &pixel = pixels
                [static_cast<std::size_t>(y) * static_cast<std::size_t>(size.x) +
                 static_cast<std::size_t>(x)];
            if (pixel.coveredOwner_ == owner)
                ++covered;
            if (pixel.owner_ != owner)
                continue;
            ++shown;
            const IRMath::vec2 window = IRRender::mainFramebufferPixelToWindowPoints(
                IRMath::vec2(x, y) + IRMath::vec2(0.5f) + rayOffsetPx
            );
            const IRMath::vec3 rayOrigin =
                IRRender::windowPointsToDisplayedWorldPos3DAtViewDepth(window, 0.0f);
            const IRMath::vec3 rayStep =
                IRRender::windowPointsToDisplayedWorldPos3DAtViewDepth(window, 1.0f) - rayOrigin;
            const std::optional<IRPrefab::Picking::GridRayHit> hit =
                IRPrefab::Picking::castGridRay(rayOrigin - origin, rayStep, set.size_, active);
            if (!hit)
                continue;
            const int axis = hit->faceNormal_.x != 0 ? 0 : (hit->faceNormal_.y != 0 ? 1 : 2);
            ++shownByAxis[axis];
            const IRMath::vec3 entry = rayOrigin + rayStep * hit->rayT_;
            const float depthError = IRMath::abs(
                IRRender::viewDepth(entry) * depthScale -
                IRRender::compositeRawDepthFromNormalized(pixel.depth_)
            );
            worstDepthError = IRMath::max(worstDepthError, depthError);
            if (depthError < kSpatialPickDepthAgreement) {
                ++agree;
                ++agreeByAxis[axis];
            }
        }
    }
    actual = "texels=" + std::to_string(shown) + " agree=" + std::to_string(agree) +
             " worstDepthError=" + std::to_string(worstDepthError) + " xyzFaces=";
    for (int axis = 0; axis < 3; ++axis) {
        actual += std::to_string(agreeByAxis[axis]) + "/" + std::to_string(shownByAxis[axis]) +
                  (axis < 2 ? "," : "");
    }
    actual += " covered=" + std::to_string(covered);
    // Covers hide most of the set in a furnished scene, so a later cover could
    // take a whole face class out of the tested set unnoticed; each axis must
    // keep at least one shown pixel.
    const bool everyAxisShown = shownByAxis[0] > 0 && shownByAxis[1] > 0 && shownByAxis[2] > 0;
    return shown > 0 && agree == shown && everyAxisShown;
}

} // namespace

bool evaluatePickMatchesRender(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PickMatchesRenderCheck>(context);
    if (editor.sceneVoxelSetEntity_ == IREntity::kNullEntity) {
        actual = "no-editable-set";
        return false;
    }
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sceneVoxelSetEntity_);
    if (IRRender::isSpatialViewEnabled())
        return evaluateSpatialPickMatchesRender(
            set,
            editor.sceneVoxelSetEntity_,
            check.spatialRayOffsetPx_,
            actual
        );
    return evaluateCardinalPickMatchesRender(set, editor.sceneVoxelSetEntity_, actual);
}

// Reads one recipe pick expectation through the editor's own edit pick, so a
// parked cursor is judged by the ray a click from that spot would cast.
bool evaluatePickCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<PickCheck>(context);
    const std::optional<IRPrefab::Picking::RayHit> hit = pickEditable();
    if (!hit) {
        actual = "no-hit";
        return false;
    }
    actual = "voxel=(" + std::to_string(hit->voxelPos_.x) + "," + std::to_string(hit->voxelPos_.y) +
             "," + std::to_string(hit->voxelPos_.z) + ") normal=(" +
             std::to_string(hit->faceNormal_.x) + "," + std::to_string(hit->faceNormal_.y) + "," +
             std::to_string(hit->faceNormal_.z) + ")";
    return hit->voxelPos_ == check.worldVoxel_;
}

// Visibility and bounds contract; screen_alignment independently checks the
// final framebuffer silhouette, alpha blending and depth occlusion.
bool evaluateFillGhostCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<FillGhostCheck>(context);
    actual = editor.fillTool_.ghostVisible_ ? "visible" : "hidden";
    if (!check.expectDrawn_)
        return !editor.fillTool_.ghostVisible_;
    const auto expected = fillGhostBox(check.worldLo_, check.worldHi_);
    const bool matches = editor.fillTool_.ghostBox_.center_ == expected.center_ &&
                         editor.fillTool_.ghostBox_.params_ == expected.params_;
    actual += matches ? " bounds=match" : " bounds=mismatch";
    return editor.fillTool_.ghostVisible_ && matches;
}

// Reads one recipe occupancy expectation against the live editable set at a
// segment's capture frame. This is the check that makes a
// session positive-fire: a gesture that was swallowed — click intercepted by a
// widget or a reference shape, aim occluded, drag never committing — leaves the
// cell in its old state and FAILs here, instead of quietly authoring nothing.
bool evaluateOccupancyCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<OccupancyCheck>(context);
    const IRMath::ivec3 cell = check.localCell_;
    const std::string where =
        (check.partIndex_ >= 0 ? "part=" + std::to_string(check.partIndex_) + " " : "") + "cell=(" +
        std::to_string(cell.x) + "," + std::to_string(cell.y) + "," + std::to_string(cell.z) + ")";
    IREntity::EntityId voxelSetEntity = editor.sceneVoxelSetEntity_;
    if (check.partIndex_ >= 0 &&
        check.partIndex_ < static_cast<int>(editor.entityScene_.parts().size())) {
        voxelSetEntity =
            editor.entityScene_.parts()[static_cast<std::size_t>(check.partIndex_)].entity_;
    }
    if (voxelSetEntity == IREntity::kNullEntity) {
        actual = where + " no-editable-set";
        return false;
    }
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(voxelSetEntity);
    if (cell.x < 0 || cell.x >= set.size_.x || cell.y < 0 || cell.y >= set.size_.y || cell.z < 0 ||
        cell.z >= set.size_.z) {
        actual = where + " out-of-bounds";
        return false;
    }
    const std::size_t flat = static_cast<std::size_t>(IRMath::index3DtoIndex1D(cell, set.size_));
    if (flat >= set.voxels().size()) {
        actual = where + " unallocated";
        return false;
    }
    if (check.source_ == Session::CheckSource::POOL_ACTIVE_MASK) {
        // The pool-side mirror of alpha, and what the compact shader actually
        // reads. Read through the same slot arithmetic the pool uses.
        auto poolOpt = IREntity::getComponentOptional<IRComponents::C_VoxelPool>(set.canvasEntity_);
        if (!poolOpt.has_value()) {
            actual = where + " no-pool";
            return false;
        }
        const std::vector<std::uint32_t> &mask = poolOpt.value()->getActiveMask();
        const std::size_t slot = set.voxelStartIdx_ + flat;
        const std::size_t word = slot / IRComponents::kVoxelActiveMaskBits;
        if (word >= mask.size()) {
            actual = where + " slot-out-of-mask";
            return false;
        }
        const bool active = (mask[word] >> (slot % IRComponents::kVoxelActiveMaskBits) & 1u) != 0u;
        actual = where + " poolActive=" + (active ? "yes" : "no") +
                 " want=" + (check.expectOccupied_ ? "yes" : "no");
        return active == check.expectOccupied_;
    }
    // Active = non-zero alpha, the same liveness test the picker and the GPU
    // pipeline use (C_Voxel::activate / deactivate).
    const Color color = set.voxels()[flat].color_;
    const bool occupied = color.alpha_ != 0;
    actual = where + " occupied=" + (occupied ? "yes" : "no") +
             " want=" + (check.expectOccupied_ ? "yes" : "no");
    if (!check.expectColor_)
        return occupied == check.expectOccupied_;
    // Palette check (expectVoxelColor): RGB only — alpha is the occupancy
    // channel, already covered above.
    const Color want = *check.expectColor_;
    const auto rgb = [](Color c) {
        return "rgb(" + std::to_string(c.red_) + "," + std::to_string(c.green_) + "," +
               std::to_string(c.blue_) + ")";
    };
    actual += " color=" + rgb(color) + " wantColor=" + rgb(want);
    return occupied && color.red_ == want.red_ && color.green_ == want.green_ &&
           color.blue_ == want.blue_;
}

bool evaluateSceneUiPressCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<Session::SceneUiPressCheck>(context);
    actual.clear();
    bool pass = true;
    for (const Session::SceneUiPress &press : check.presses_) {
        if (press.sampled_ && !press.landedOnUi_)
            continue;
        if (!actual.empty())
            actual += "; ";
        actual += press.operation_;
        if (press.localCell_) {
            const IRMath::ivec3 cell = *press.localCell_;
            actual += " cell=(" + std::to_string(cell.x) + "," + std::to_string(cell.y) + "," +
                      std::to_string(cell.z) + ")";
        } else {
            actual += " world=(" + std::to_string(press.worldPoint_.x) + "," +
                      std::to_string(press.worldPoint_.y) + "," +
                      std::to_string(press.worldPoint_.z) + ")";
        }
        if (press.sampled_) {
            actual += " gui=(" + std::to_string(press.guiPoint_.x) + "," +
                      std::to_string(press.guiPoint_.y) + ") landed on editor UI";
        } else {
            actual += " was not sampled";
        }
        pass = false;
    }
    if (pass)
        actual = std::to_string(check.presses_.size()) + " scene press(es) clear of editor UI";
    return pass;
}

// Reads one gizmo handle census from the main canvas's entity ids. The texels
// are recorded on the check itself, so a later check can name it as baseline.
bool evaluateGizmoTexelCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<GizmoTexelCheck>(context);
    const auto &canvas =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    std::unordered_map<IREntity::EntityId, bool> isHandle;
    check.texels_.clear();
    forEachTexelWhere(
        canvas,
        [&isHandle](IREntity::EntityId id) {
            if (id == IREntity::kNullEntity)
                return false;
            const auto [it, inserted] = isHandle.try_emplace(id, false);
            if (inserted)
                it->second =
                    IREntity::getComponentOptional<IRComponents::C_GizmoHandle>(id).has_value() &&
                    !IREntity::getComponentOptional<C_EditorRecipeHandle>(id).has_value();
            return it->second;
        },
        [&check](IRMath::ivec2, std::size_t flat) { check.texels_.push_back(flat); }
    );
    actual = "texels=" + std::to_string(check.texels_.size());
    if (check.baseline_ == nullptr)
        return !check.texels_.empty();
    actual += " baseline=" + std::to_string(check.baseline_->texels_.size());
    return !check.texels_.empty() && check.texels_ == check.baseline_->texels_;
}

bool evaluateRecipeHandleTexelCheck(const void *context, std::string &actual) {
    const auto [editor, check] = boundCheck<RecipeHandleTexelCheck>(context);
    IREntity::EntityId handle = IREntity::kNullEntity;
    std::size_t recipeIndex = 0;
    const EditorPart *part = recipeHandlePart(editor);
    if (const ModuleRecipe *recipe =
            part != nullptr ? boundRecipe(editor, *part, recipeIndex) : nullptr) {
        for (std::size_t i = 0; i < recipe->handles_.size(); ++i) {
            if (recipe->handles_[i].name_ == check.handle_ &&
                i < editor.recipeHandles_.entities_.size())
                handle = editor.recipeHandles_.entities_[i];
        }
    }
    int texels = 0;
    if (handle != IREntity::kNullEntity) {
        forEachTexelOwnedBy(
            IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity()),
            handle,
            [&texels](IRMath::ivec2, std::size_t) { ++texels; }
        );
    }
    actual =
        "texels=" + std::to_string(texels) + " want=" + (check.expectDrawn_ ? "drawn" : "none");
    return check.expectDrawn_ ? texels > 0 : texels == 0;
}

} // namespace IRVoxelEditor::Session
