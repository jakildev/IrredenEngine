#include "gui_shot_tests.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace IRShapeDebug {
namespace {

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::predicate;

// Cull-invalidation fixture: one allocation, a fixed cardinal camera, and
// two poses in disjoint pool chunks. Reallocation or yaw-driven invalidation
// would hide a missing in-place alpha notification. Edits use the public
// editVoxels path, with no manual cache eviction.
//
// GUI-ASSERT checks pool-derived bounds and visibility: correct voxel alpha
// alone cannot prove that the new pose reaches the rasterizer.

constexpr IRMath::ivec3 kCullEvictSize = IRMath::ivec3(16, 16, 8);        // 2048 slots = 8 chunks
constexpr int kCullEvictLayerSlots = kCullEvictSize.x * kCullEvictSize.y; // 256 == one chunk
// Both pose predicates read "one z-layer IS one pool chunk". That holds only
// while the layer's slot count equals the pool's chunk granularity — pin it,
// or a chunk-size change silently turns the fixture into a weaker test.
static_assert(
    kCullEvictLayerSlots == IRRender::kVoxelChunkSize,
    "cull-evict fixture: one z-layer must be exactly one pool chunk"
);
constexpr int kCullEvictLiveLayers = 2;
constexpr Color kCullEvictColor = Color{80, 220, 160, 255};

// Pose 0 lights the bottom two z-layers, pose 1 the top two. `index3DtoIndex1D`
// is x-fastest with z slowest, so one z-layer is exactly one 256-slot chunk and
// the two poses never share one.
int cullEvictFirstLiveLayer(int pose) {
    return pose == 0 ? 0 : kCullEvictSize.z - kCullEvictLiveLayers;
}

// One shot's expected pose, read by both the pose driver and the predicates.
struct CullEvictShotSpec {
    int pose_;
    const char *label_;
};
constexpr CullEvictShotSpec kCullEvictSpecs[] = {
    {0, "cull_evict_pose_a"},
    {1, "cull_evict_pose_b"},
    // Back to pose A: a fixture that only ever grows its bounds would pass the
    // first two shots on a conservative superset. This one must SHRINK again.
    {0, "cull_evict_pose_a_again"},
};
constexpr int kNumCullEvictShots =
    static_cast<int>(sizeof(kCullEvictSpecs) / sizeof(kCullEvictSpecs[0]));

constexpr IRVideo::GuiTestShot kCullEvictShots[] = {
    {IRVideo::AutoScreenshotShot{4.0f, vec2(0, 0), 0.0f, kCullEvictSpecs[0].label_}, nullptr, 0},
    {IRVideo::AutoScreenshotShot{4.0f, vec2(0, 0), 0.0f, kCullEvictSpecs[1].label_}, nullptr, 0},
    {IRVideo::AutoScreenshotShot{4.0f, vec2(0, 0), 0.0f, kCullEvictSpecs[2].label_}, nullptr, 0},
};
static_assert(
    sizeof(kCullEvictShots) / sizeof(kCullEvictShots[0]) ==
        static_cast<std::size_t>(kNumCullEvictShots),
    "kCullEvictShots and kCullEvictSpecs must stay paired"
);

// Swap which cells of the ALREADY-ALLOCATED span are live. Routes through the
// encapsulated raw-edit API — no allocation, no position write, and no cache
// eviction of any kind.
void applyCullEvictPose(ShapeDebugState &state, int pose) {
    if (state.cullEvict_.setEntity_ == IREntity::kNullEntity) {
        return;
    }
    C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(state.cullEvict_.setEntity_);
    const int firstLive = cullEvictFirstLiveLayer(pose);
    voxelSet.editVoxels([firstLive](int index, C_Voxel &voxel, vec3) {
        const int layer = index / kCullEvictLayerSlots;
        if (layer >= firstLive && layer < firstLive + kCullEvictLiveLayers) {
            voxel.color_ = kCullEvictColor;
        } else {
            voxel.deactivate();
        }
    });
    state.cullEvict_.pose_ = pose;
}

// The bounds a from-scratch recompute would produce for a chunk's CURRENT
// occupancy. The predicates compare the pool's cached entry against this,
// so a stale bound fails on its values rather than on a coarse "did it move".
ChunkBounds cullEvictOracle(const C_VoxelPool &pool, int chunk) {
    ChunkBounds bounds;
    const int begin = chunk * IRRender::kVoxelChunkSize;
    const int end = IRMath::min(begin + IRRender::kVoxelChunkSize, pool.getLiveVoxelCount());
    for (int i = begin; i < end; ++i) {
        if (pool.getColors()[i].color_.alpha_ == 0) {
            continue;
        }
        const vec3 pos = pool.getPositionGlobals()[i].pos_;
        bounds.expand(IRMath::pos3DtoPos2DIso(pos));
        bounds.minDepth_ = IRMath::min(
            bounds.minDepth_,
            static_cast<float>(IRMath::pos3DtoDistance(IRMath::roundVec3HalfUp(pos)))
        );
    }
    return bounds;
}

C_VoxelPool *cullEvictPool(const ShapeDebugState &state) {
    if (state.cullEvict_.canvasEntity_ == IREntity::kNullEntity) {
        return nullptr;
    }
    auto poolOpt = IREntity::getComponentOptional<C_VoxelPool>(state.cullEvict_.canvasEntity_);
    return poolOpt.has_value() ? poolOpt.value() : nullptr;
}

// Predicate 1 — every chunk's CACHED bounds equal its current occupancy's
// bounds. This is the assertion the defect fails: a frozen chunk keeps the
// previous pose's extent while the oracle follows the alpha.
bool cullEvictBoundsMatchOccupancy(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    C_VoxelPool *pool = cullEvictPool(state);
    if (pool == nullptr) {
        actual = "no-pool";
        return false;
    }
    const int chunkCount = pool->getChunkCount();
    const std::vector<ChunkBounds> &cached = pool->getChunkBounds();
    if (static_cast<int>(cached.size()) < chunkCount) {
        actual = "bounds-not-built";
        return false;
    }
    for (int c = 0; c < chunkCount; ++c) {
        const ChunkBounds want = cullEvictOracle(*pool, c);
        const ChunkBounds &got = cached[static_cast<std::size_t>(c)];
        if (got.isoMin_ != want.isoMin_ || got.isoMax_ != want.isoMax_) {
            actual = "chunk=" + std::to_string(c) + " cached=[" + std::to_string(got.isoMin_.x) +
                     "," + std::to_string(got.isoMin_.y) + ".." + std::to_string(got.isoMax_.x) +
                     "," + std::to_string(got.isoMax_.y) + "] want=[" +
                     std::to_string(want.isoMin_.x) + "," + std::to_string(want.isoMin_.y) + ".." +
                     std::to_string(want.isoMax_.x) + "," + std::to_string(want.isoMax_.y) + "]";
            return false;
        }
    }
    actual = "all " + std::to_string(chunkCount) + " chunks match occupancy";
    return true;
}

// Predicate 2 — the chunks with a non-empty bound are EXACTLY the ones this
// shot's pose lights. Pins the pose rather than merely "something changed", so
// the fixture cannot pass by holding a conservative superset of both poses.
bool cullEvictLiveChunksMatchPose(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const int pose = state.cullEvict_.pose_;
    C_VoxelPool *pool = cullEvictPool(state);
    if (pool == nullptr) {
        actual = "no-pool";
        return false;
    }
    const int firstLive = cullEvictFirstLiveLayer(pose);
    const std::vector<ChunkBounds> &cached = pool->getChunkBounds();
    std::string live;
    bool ok = true;
    for (int c = 0; c < pool->getChunkCount(); ++c) {
        if (static_cast<std::size_t>(c) >= cached.size()) {
            ok = false;
            break;
        }
        // An empty chunk keeps the inverted sentinel, so min > max.
        const bool nonEmpty = cached[static_cast<std::size_t>(c)].isoMin_.x <=
                              cached[static_cast<std::size_t>(c)].isoMax_.x;
        const bool expected = c >= firstLive && c < firstLive + kCullEvictLiveLayers;
        if (nonEmpty) {
            live += (live.empty() ? "" : ",") + std::to_string(c);
        }
        ok = ok && (nonEmpty == expected);
    }
    actual = "pose=" + std::to_string(pose) + " liveChunks=[" + live +
             "] wantFirst=" + std::to_string(firstLive);
    return ok;
}

// Predicate 3 — the cull query the UPDATE movers ask, per chunk range. A
// chunk holding no live voxels keeps the inverted sentinel and must answer
// "not visible" for ANY viewport; a chunk holding the live pose must answer
// "visible" for a viewport around one of its voxels. Under the defect the
// chunks that held the PREVIOUS pose keep its bounds, so the dark half answers
// visible and the movers keep servicing geometry that is no longer there.
//
// Deliberately NOT phrased as "a viewport around the dark pose must miss the
// live chunks": the iso projection collapses x, y and z onto two axes, so a
// 16x16 slab's iso AABB legitimately contains a distant layer's corner. That
// framing failed here against correct bounds — a false alarm, not a finding.
bool cullEvictRangeVisibility(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const int pose = state.cullEvict_.pose_;
    C_VoxelPool *pool = cullEvictPool(state);
    if (pool == nullptr || state.cullEvict_.setEntity_ == IREntity::kNullEntity) {
        actual = "no-pool";
        return false;
    }
    const C_VoxelSetNew &voxelSet =
        IREntity::getComponent<C_VoxelSetNew>(state.cullEvict_.setEntity_);
    const int liveLayer = cullEvictFirstLiveLayer(pose);
    const int darkLayer = cullEvictFirstLiveLayer(pose == 0 ? 1 : 0);
    const auto slotOf = [&](int layer) {
        return voxelSet.voxelStartIdx_ + static_cast<std::size_t>(layer * kCullEvictLayerSlots);
    };
    const std::size_t liveSlot = slotOf(liveLayer);
    const vec2 iso = IRMath::pos3DtoPos2DIso(pool->getPositionGlobals()[liveSlot].pos_);
    const IsoBounds2D atLiveVoxel{iso - vec2(0.25f), iso + vec2(0.25f)};
    const std::size_t halfSpan =
        static_cast<std::size_t>(kCullEvictLiveLayers * kCullEvictLayerSlots);
    const bool liveRange = pool->isRangeVisible(liveSlot, halfSpan, atLiveVoxel);
    const bool darkRange = pool->isRangeVisible(slotOf(darkLayer), halfSpan, atLiveVoxel);
    actual = "liveChunkRange=" + std::string(liveRange ? "visible" : "culled") +
             " darkChunkRange=" + std::string(darkRange ? "visible" : "culled");
    return liveRange && !darkRange;
}

std::span<const Assertion> cullEvictAssertions(ShapeDebugState &state) {
    static const Assertion assertions[] = {
        predicate(&cullEvictBoundsMatchOccupancy, &state, "bounds_match_occupancy"),
        predicate(&cullEvictLiveChunksMatchPose, &state, "live_chunks_match_pose"),
        predicate(&cullEvictRangeVisibility, &state, "range_visible_at_live_pose_only"),
    };
    return assertions;
}

} // namespace

std::span<const IRVideo::GuiTestShot> cullEvictGuiShots() {
    return kCullEvictShots;
}

void initCullEvictScene(ShapeDebugState &state) {
    const EntityId canvas = IRRender::getActiveCanvasEntity();
    state.cullEvict_.canvasEntity_ = canvas;
    const EntityId entity = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
        C_VoxelSetNew{kCullEvictSize, kCullEvictColor, IRComponents::EntityAnchor::CENTER, canvas}
    );
    state.cullEvict_.setEntity_ = entity;
    const C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(entity);
    IR_LOG_INFO(
        "--- #2830 cull-eviction fixture: {} voxels at pool slot {} ({} chunks) ---",
        voxelSet.numVoxels_,
        voxelSet.voxelStartIdx_,
        voxelSet.numVoxels_ / IRRender::kVoxelChunkSize
    );
    // The span must start chunk-aligned, or "one z-layer == one chunk" — the
    // premise both pose predicates read — quietly stops holding.
    IR_ASSERT(
        voxelSet.voxelStartIdx_ % IRRender::kVoxelChunkSize == 0,
        "cull-evict fixture expects a chunk-aligned span, got startIdx={}",
        voxelSet.voxelStartIdx_
    );
    applyCullEvictPose(state, 0);
}

void onCullEvictAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame) {
    // Apply the pose once, on the shot's first live frame; the harness's settle
    // frames then let the render pipeline re-derive bounds before capture.
    if (shotIndex != state.cullEvict_.lastShot_) {
        state.cullEvict_.lastShot_ = shotIndex;
        applyCullEvictPose(state, kCullEvictSpecs[shotIndex].pose_);
    }
    const auto assertions = cullEvictAssertions(state);
    IRPrefab::GuiTest::onFrame(
        state.cullEvictLatch_,
        shotIndex,
        isCaptureFrame,
        kCullEvictSpecs[shotIndex].label_,
        assertions.data(),
        static_cast<int>(assertions.size())
    );
}

} // namespace IRShapeDebug
