#include "common/allocation_counter.hpp"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/common/components/entity_anchor.hpp>
#include <irreden/job/dispatch_order.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/render/components/component_canvas_local_rotation.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/voxel_pool_upload.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/systems/system_rebuild_detached_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
#include <irreden/voxel/voxel_pool_api.hpp>

// `C_VoxelPool`'s derived cull caches depend on the allocated prefix,
// per-voxel alpha, and per-voxel global position. Every producer that rewrites
// one of those inputs invalidates the affected chunks.
//
// The cardinal and world-AABB consumers have independent pending state. A
// pending range is admitted conservatively until its owning cache rebuilds;
// clean chunks remain cached. These tests assert derived bounds and visibility;
// static-pool and locality cases also reject unconditional full recomputes.

namespace {

using IRComponents::C_CanvasLocalRotation;
using IRComponents::C_Voxel;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IRComponents::EntityAnchor;
using IRMath::CardinalIndex;
using IRMath::Color;
using IRMath::IsoBounds2D;
using IRMath::ivec3;
using IRMath::vec2;
using IRMath::vec3;

constexpr int kChunk = IRRender::kVoxelChunkSize; // 256 slots
// The partial-chunk case below allocates 300 slots expecting a full chunk
// plus a 44-slot tail; that shape is only interesting at this granularity.
static_assert(kChunk == 256, "these fixtures are sized against a 256-slot chunk");

void notifyPositionsRewritten(C_VoxelPool &pool, std::size_t start, std::size_t count) {
    pool.markCullBoundsDirty(start, count);
}

void seedSlot(C_VoxelPool &pool, std::size_t slot, vec3 worldPos, bool live) {
    pool.getPositionGlobals()[slot].pos_ = worldPos;
    pool.getColors()[slot].color_ = live ? Color{200, 120, 60, 255} : Color{0, 0, 0, 0};
}

IsoBounds2D viewportAround(vec3 worldPos, float halfExtent = 0.25f) {
    const vec2 iso = IRMath::pos3DtoPos2DIso(worldPos);
    return IsoBounds2D{iso - vec2(halfExtent), iso + vec2(halfExtent)};
}

// The from-scratch oracle deliberately bypasses incremental invalidation and
// includes `minDepth_`, so a merely shifted but otherwise stale bound cannot pass.
IRComponents::ChunkBounds oracleChunkBounds(const C_VoxelPool &pool, int chunk, CardinalIndex ci) {
    IRComponents::ChunkBounds bounds;
    const int begin = chunk * kChunk;
    const int end = IRMath::min(begin + kChunk, pool.getLiveVoxelCount());
    for (int i = begin; i < end; ++i) {
        if (pool.getColors()[i].color_.alpha_ == 0) {
            continue;
        }
        const vec3 rawPos = pool.getPositionGlobals()[i].pos_;
        vec3 pos = rawPos;
        if (ci != CardinalIndex::k0) {
            pos = IRMath::rotateCardinalZ(pos, ci);
        }
        bounds.expand(IRMath::pos3DtoPos2DIso(pos));
        const ivec3 rasterCell = IRMath::rotateCardinalZ(IRMath::roundVec3HalfUp(rawPos), ci);
        bounds.minDepth_ =
            IRMath::min(bounds.minDepth_, static_cast<float>(IRMath::pos3DtoDistance(rasterCell)));
    }
    return bounds;
}

void expectBoundsMatchOracle(C_VoxelPool &pool, int chunk, CardinalIndex ci) {
    const IRComponents::ChunkBounds want = oracleChunkBounds(pool, chunk, ci);
    const IRComponents::ChunkBounds &got = pool.getChunkBounds()[static_cast<std::size_t>(chunk)];
    EXPECT_FLOAT_EQ(got.isoMin_.x, want.isoMin_.x) << "chunk " << chunk << " isoMin_.x";
    EXPECT_FLOAT_EQ(got.isoMin_.y, want.isoMin_.y) << "chunk " << chunk << " isoMin_.y";
    EXPECT_FLOAT_EQ(got.isoMax_.x, want.isoMax_.x) << "chunk " << chunk << " isoMax_.x";
    EXPECT_FLOAT_EQ(got.isoMax_.y, want.isoMax_.y) << "chunk " << chunk << " isoMax_.y";
    EXPECT_FLOAT_EQ(got.minDepth_, want.minDepth_) << "chunk " << chunk << " minDepth_";
}

C_VoxelPool makeTwoChunkPool(
    vec3 nearPose = vec3(2, 2, 2),
    vec3 farPose = vec3(80, 80, 0),
    ivec3 capacity = ivec3(16, 16, 4) // 1024 slots = 4 chunks of capacity
) {
    C_VoxelPool pool(capacity);
    pool.allocateVoxels(2 * kChunk);
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), nearPose, true);
        seedSlot(pool, static_cast<std::size_t>(kChunk + i), farPose, true);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(2 * kChunk));
    return pool;
}

class ChunkBoundsEvictionTest : public ::testing::Test {
  protected:
    IREntity::EntityManager m_entityManager;
};

TEST_F(ChunkBoundsEvictionTest, ContinuousYawViewportHasNoDepthCutoff) {
    C_VoxelPool pool = makeTwoChunkPool();
    const IsoBounds2D viewport{vec2(-4.0f), vec2(4.0f)};
    for (int degrees = 0; degrees < 360; degrees += 5) {
        const float yaw = IRMath::kTwoPi * static_cast<float>(degrees) / 360.0f;
        const auto viewToWorld = IRMath::rotate(IRMath::mat4(1.0f), yaw, vec3(0, 0, 1));
        for (float depth : {-10000.0f, -100.0f, 0.0f, 100.0f, 10000.0f}) {
            SCOPED_TRACE(::testing::Message() << "yaw=" << degrees << " depth=" << depth);
            const vec3 onRay = vec3(viewToWorld * IRMath::vec4(vec3(depth), 1.0f));
            const vec3 offRay =
                vec3(viewToWorld * IRMath::vec4(vec3(depth) + vec3(40, 0, 0), 1.0f));
            for (int i = 0; i < kChunk; ++i) {
                // Continuous rasterization uses the cell center minus half a cell.
                seedSlot(pool, i, onRay + vec3(0.5f), true);
                seedSlot(pool, kChunk + i, offRay + vec3(0.5f), true);
            }
            pool.markCullBoundsDirty(0, 2 * kChunk);
            const auto &mask =
                IRSystem::buildChunkVisibilityMask(pool, viewport, CardinalIndex::k0, true, yaw);
            ASSERT_EQ(mask.size(), 2u);
            EXPECT_EQ(mask[0], 1u);
            EXPECT_EQ(mask[1], 0u);
        }
    }
}

TEST_F(ChunkBoundsEvictionTest, GpuTransformEligibilityTracksEachChunk) {
    C_VoxelPool pool = makeTwoChunkPool();
    EXPECT_FALSE(pool.chunkHasGpuTransforms(0));
    EXPECT_FALSE(pool.chunkHasGpuTransforms(1));

    pool.setTransformIndexForRange(static_cast<std::size_t>(kChunk - 1), 2, 0u);
    EXPECT_TRUE(pool.chunkHasGpuTransforms(0));
    EXPECT_TRUE(pool.chunkHasGpuTransforms(1));

    pool.setTransformIndexForRange(
        static_cast<std::size_t>(kChunk - 1),
        1,
        IRRender::kVoxelTransformStatic
    );
    EXPECT_FALSE(pool.chunkHasGpuTransforms(0));
    EXPECT_TRUE(pool.chunkHasGpuTransforms(1));

    const std::array<std::uint32_t, 2> replacement{
        1u,
        IRRender::kVoxelTransformStatic,
    };
    pool.setTransformIndicesForRange(static_cast<std::size_t>(kChunk), replacement);
    EXPECT_TRUE(pool.chunkHasGpuTransforms(1));
    pool.setTransformIndexForRange(
        static_cast<std::size_t>(kChunk),
        2,
        IRRender::kVoxelTransformStatic
    );
    EXPECT_FALSE(pool.chunkHasGpuTransforms(1));
}

TEST_F(ChunkBoundsEvictionTest, SunFaceMaskAdmitsCasterInsideShadowThrow) {
    const IsoBounds2D rasterViewport{vec2(-4.0f), vec2(4.0f)};
    const vec3 sunDirection(-0.3f, -0.2f, -0.93f);
    IRPrefab::SunShadow::ShadowFeederParams params;
    params.sunDir_ = sunDirection;
    params.sweepDistance_ = IRPrefab::SunShadow::kSunShadowMaxDistance;
    const IsoBounds2D sunFaceViewport = IRPrefab::SunShadow::sunFaceMaskViewport(
        rasterViewport,
        params,
        CardinalIndex::k0,
        false,
        0.0f
    );
    const vec2 casterIso = (sunFaceViewport.min_ + rasterViewport.min_) * 0.5f;
    ASSERT_TRUE(sunFaceViewport.contains(casterIso));
    ASSERT_FALSE(rasterViewport.contains(casterIso));

    C_VoxelPool pool = makeTwoChunkPool(IRMath::isoPixelToPos3D(casterIso, 0.0f));
    const auto rasterMask = IRSystem::buildChunkVisibilityMask(pool, rasterViewport)[0];
    const auto sunFaceMask = IRSystem::buildChunkVisibilityMask(pool, sunFaceViewport)[0];

    EXPECT_EQ(rasterMask, 0u);
    EXPECT_EQ(sunFaceMask, 1u);
}

TEST_F(ChunkBoundsEvictionTest, SunFaceMaskRotatesShadowThrowWithCardinalRasterYaw) {
    const IsoBounds2D rasterViewport{vec2(-4.0f), vec2(4.0f)};
    IRPrefab::SunShadow::ShadowFeederParams params;
    params.sunDir_ = vec3(-0.3f, -0.2f, -0.93f);
    params.sweepDistance_ = IRPrefab::SunShadow::kSunShadowMaxDistance;

    const IsoBounds2D yaw0Viewport = IRPrefab::SunShadow::sunFaceMaskViewport(
        rasterViewport,
        params,
        CardinalIndex::k0,
        false,
        0.0f
    );
    const IsoBounds2D yaw90Viewport = IRPrefab::SunShadow::sunFaceMaskViewport(
        rasterViewport,
        params,
        CardinalIndex::k90,
        false,
        IRMath::kHalfPi
    );
    const vec2 casterIso(0.0f, (yaw0Viewport.min_.y + yaw90Viewport.min_.y) * 0.5f);
    ASSERT_FALSE(yaw0Viewport.contains(casterIso));
    ASSERT_TRUE(yaw90Viewport.contains(casterIso));

    const vec3 casterView = IRMath::isoPixelToPos3D(casterIso, 0.0f);
    const vec3 casterWorld = IRMath::rotateCardinalZInv(casterView, CardinalIndex::k90);
    C_VoxelPool pool = makeTwoChunkPool(casterWorld);
    const auto mask = IRSystem::buildChunkVisibilityMask(pool, yaw90Viewport, CardinalIndex::k90);

    EXPECT_EQ(mask[0], 1u);

    const vec2 beyondThrowIso(0.0f, yaw90Viewport.min_.y - 8.0f);
    const vec3 beyondThrowView = IRMath::isoPixelToPos3D(beyondThrowIso, 0.0f);
    const vec3 beyondThrowWorld = IRMath::rotateCardinalZInv(beyondThrowView, CardinalIndex::k90);
    C_VoxelPool beyondThrowPool = makeTwoChunkPool(beyondThrowWorld);
    const auto beyondThrowMask =
        IRSystem::buildChunkVisibilityMask(beyondThrowPool, yaw90Viewport, CardinalIndex::k90);

    EXPECT_EQ(beyondThrowMask[0], 0u);
}

TEST_F(ChunkBoundsEvictionTest, SunFaceMaskUsesContinuousAndSpatialViewFrames) {
    const IsoBounds2D rasterViewport{vec2(-4.0f), vec2(4.0f)};
    IRPrefab::SunShadow::ShadowFeederParams params;
    params.sunDir_ = vec3(-0.3f, -0.2f, -0.93f);
    params.sweepDistance_ = IRPrefab::SunShadow::kSunShadowMaxDistance;
    const float visualYaw = 0.37f;
    const vec3 yawedSun = IRMath::rotateVectorByQuat(
        params.sunDir_,
        IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), -visualYaw)
    );
    const IsoBounds2D expectedYaw =
        IRMath::shadowFeederIsoBounds(rasterViewport, yawedSun, params.sweepDistance_);
    const IsoBounds2D actualYaw = IRPrefab::SunShadow::sunFaceMaskViewport(
        rasterViewport,
        params,
        CardinalIndex::k0,
        true,
        visualYaw
    );
    EXPECT_EQ(actualYaw.min_, expectedYaw.min_);
    EXPECT_EQ(actualYaw.max_, expectedYaw.max_);

    params.spatialView_ = true;
    params.viewSunDir_ = vec3(0.4f, -0.1f, -0.91f);
    const IsoBounds2D expectedSpatial =
        IRMath::shadowFeederIsoBounds(rasterViewport, params.viewSunDir_, params.sweepDistance_);
    const IsoBounds2D actualSpatial = IRPrefab::SunShadow::sunFaceMaskViewport(
        rasterViewport,
        params,
        CardinalIndex::k180,
        true,
        visualYaw
    );
    EXPECT_EQ(actualSpatial.min_, expectedSpatial.min_);
    EXPECT_EQ(actualSpatial.max_, expectedSpatial.max_);
}

TEST_F(ChunkBoundsEvictionTest, SpatialViewportCullsOffscreenChunksAtEveryDepth) {
    C_VoxelPool pool = makeTwoChunkPool();
    const IsoBounds2D viewport{vec2(-4), vec2(4)};
    for (float azimuth : {0.0f, 0.23f, 0.79f, 1.17f, 3.26f}) {
        for (float elevation : {-1.4f, -0.37f, 0.0f, 0.23f, 0.79f, 1.4f}) {
            for (float roll : {0.0f, 0.31f, 1.57f}) {
                const auto rotation = IRMath::uprightOrbitRotation(azimuth, elevation, roll);
                const auto view = IRMath::orthographicViewBasis(rotation);
                for (float depth : {-10000.0f, 0.0f, 10000.0f}) {
                    SCOPED_TRACE(
                        ::testing::Message() << "azimuth=" << azimuth << " elevation=" << elevation
                                             << " roll=" << roll << " depth=" << depth
                    );
                    const vec3 onRay = IRMath::unprojectOrthographic(vec2(0), depth, view);
                    const vec3 offRay = IRMath::unprojectOrthographic(vec2(40, 0), depth, view);
                    for (int i = 0; i < kChunk; ++i) {
                        seedSlot(pool, i, onRay + vec3(0.5f), true);
                        seedSlot(pool, kChunk + i, offRay + vec3(0.5f), true);
                    }
                    pool.markCullBoundsDirty(0, 2 * kChunk);
                    const auto &mask = IRSystem::buildChunkVisibilityMask(
                        pool,
                        viewport,
                        CardinalIndex::k0,
                        false,
                        0.0f,
                        &view
                    );
                    ASSERT_EQ(mask.size(), 2u);
                    EXPECT_EQ(mask[0], 1u);
                    EXPECT_EQ(mask[1], 0u);
                }
            }
        }
    }
}

TEST_F(ChunkBoundsEvictionTest, SpatialBoundsContainCornersAndReuseWorldCache) {
    C_VoxelPool pool = makeTwoChunkPool();
    const vec3 lo(-11, -5, -9);
    const vec3 hi(7, 13, 3);
    for (int corner = 0; corner < 8; ++corner) {
        seedSlot(
            pool,
            corner,
            vec3(corner & 1 ? hi.x : lo.x, corner & 2 ? hi.y : lo.y, corner & 4 ? hi.z : lo.z),
            true
        );
    }
    pool.markCullBoundsDirty(0, kChunk);
    for (float elevation : {-1.2f, -0.27f, 0.0f, 0.19f, 0.81f, 1.3f}) {
        const auto view =
            IRMath::orthographicViewBasis(IRMath::uprightOrbitRotation(0.37f, elevation, 0.29f));
        pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f, &view);
        const auto counters = pool.consumeCullRebuildCounters();
        EXPECT_EQ(counters.worldChunks_, elevation == -1.2f ? 2u : 0u);
        EXPECT_EQ(counters.worldSlots_, elevation == -1.2f ? 2u * kChunk : 0u);
        const auto &bounds = pool.getChunkBounds()[0];
        for (int corner = 0; corner < 8; ++corner) {
            const vec3 point(
                corner & 1 ? hi.x : lo.x,
                corner & 2 ? hi.y : lo.y,
                corner & 4 ? hi.z : lo.z
            );
            const vec2 projected = IRMath::projectOrthographic(point - vec3(0.5f), view);
            EXPECT_LE(bounds.isoMin_.x, projected.x + 0.0001f);
            EXPECT_LE(bounds.isoMin_.y, projected.y + 0.0001f);
            EXPECT_GE(bounds.isoMax_.x, projected.x - 0.0001f);
            EXPECT_GE(bounds.isoMax_.y, projected.y - 0.0001f);
        }
    }
    const auto view =
        IRMath::orthographicViewBasis(IRMath::uprightOrbitRotation(1.17f, -0.37f, 0.23f));
    seedSlot(pool, 0, vec3(999, -22, -3), true);
    pool.markCullBoundsDirty(0, 1);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f, &view);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.worldChunks_, 1u);
    EXPECT_EQ(counters.worldSlots_, static_cast<std::size_t>(kChunk));

    pool.rebuildChunkBounds(CardinalIndex::k90);
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k90);
    expectBoundsMatchOracle(pool, 1, CardinalIndex::k90);
}

TEST_F(ChunkBoundsEvictionTest, StaticChunkReentersViewportAcrossFullYawTurn) {
    C_VoxelPool pool = makeTwoChunkPool(vec3(80.5f, 0.5f, 0.5f));
    const vec2 target = IRMath::pos3DtoPos2DIsoYawed(vec3(80, 0, 0), IRMath::kHalfPi);
    const IsoBounds2D viewport{target - vec2(4), target + vec2(4)};
    int visibleCount = 0;
    int hiddenCount = 0;
    for (int degrees = 0; degrees <= 360; ++degrees) {
        const float yaw = IRMath::kTwoPi * static_cast<float>(degrees) / 360.0f;
        const auto &mask =
            IRSystem::buildChunkVisibilityMask(pool, viewport, CardinalIndex::k0, true, yaw);
        const vec2 projected = IRMath::pos3DtoPos2DIsoYawed(vec3(80, 0, 0), yaw);
        const bool expected = viewport.contains(projected);
        EXPECT_EQ(mask[0], expected ? 1u : 0u) << "yaw=" << degrees;
        visibleCount += expected ? 1 : 0;
        hiddenCount += expected ? 0 : 1;
    }
    EXPECT_GT(visibleCount, 0);
    EXPECT_GT(hiddenCount, 0);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.worldChunks_, 2u);
    EXPECT_EQ(counters.worldSlots_, 2u * kChunk);
}

TEST_F(ChunkBoundsEvictionTest, CardinalPositionRewrite) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(140, -60, 7);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const IRComponents::ChunkBounds before = pool.getChunkBounds()[0];
    ASSERT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(nearPose)));

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = movedPose;
    }
    notifyPositionsRewritten(pool, 0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    const IRComponents::ChunkBounds &after = pool.getChunkBounds()[0];
    EXPECT_NE(after.isoMin_.x, before.isoMin_.x);
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(movedPose)))
        << "chunk 0 must be visible at the pose its voxels actually occupy";
    EXPECT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(nearPose)))
        << "chunk 0 must not still report visible at the pose it left";

    expectBoundsMatchOracle(pool, 1, CardinalIndex::k0);
}

TEST_F(ChunkBoundsEvictionTest, CardinalPositionRewriteMovesVisibilityMask) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(140, -60, 7);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);

    const IsoBounds2D atNear = viewportAround(nearPose);
    EXPECT_EQ(IRSystem::buildChunkVisibilityMask(pool, atNear)[0], 1u);

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = movedPose;
    }
    notifyPositionsRewritten(pool, 0, static_cast<std::size_t>(kChunk));

    EXPECT_EQ(IRSystem::buildChunkVisibilityMask(pool, atNear)[0], 0u)
        << "the mask must stop lighting a chunk whose voxels left the viewport";
    EXPECT_EQ(IRSystem::buildChunkVisibilityMask(pool, viewportAround(movedPose))[0], 1u)
        << "the mask must light the chunk at the pose its voxels moved to";
}

TEST_F(ChunkBoundsEvictionTest, AlphaOnlyPoseSwap) {
    const vec3 poseA(2, 2, 2);
    const vec3 poseB(90, 40, 3);
    C_VoxelPool pool(ivec3(16, 16, 4));
    pool.allocateVoxels(kChunk);
    for (int i = 0; i < kChunk / 2; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), poseA, true);
        seedSlot(pool, static_cast<std::size_t>(kChunk / 2 + i), poseB, false);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    ASSERT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(poseA)));
    ASSERT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(poseB)));

    for (int i = 0; i < kChunk / 2; ++i) {
        pool.getColors()[static_cast<std::size_t>(i)].color_ = Color{0, 0, 0, 0};
        pool.getColors()[static_cast<std::size_t>(kChunk / 2 + i)].color_ =
            Color{200, 120, 60, 255};
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(poseB)))
        << "the chunk must cover the pose that just became live";
    EXPECT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(poseA)))
        << "the chunk must shrink off the pose that just went dark";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);

    for (int i = 0; i < kChunk / 2; ++i) {
        pool.getColors()[static_cast<std::size_t>(i)].color_ = Color{200, 120, 60, 255};
        pool.getColors()[static_cast<std::size_t>(kChunk / 2 + i)].color_ = Color{0, 0, 0, 0};
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(poseA)));
    EXPECT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(poseB)));
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

TEST_F(ChunkBoundsEvictionTest, SingleBitActivationGrowsChunkBounds) {
    const vec3 nearPose(2, 2, 2);
    const vec3 outlier(400, 25, 11);
    C_VoxelPool pool(ivec3(16, 16, 4));
    pool.allocateVoxels(kChunk);
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), nearPose, i != 7);
    }
    seedSlot(pool, 7, outlier, false);
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    ASSERT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(outlier)));

    pool.getColors()[7].color_ = Color{200, 120, 60, 255};
    pool.setActiveBit(7);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(outlier)));
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

TEST_F(ChunkBoundsEvictionTest, RecolorAfterIncrementalSpawnsDoesNotAllocate) {
    constexpr std::size_t kSets = 512;
    const auto canvas = IREntity::createEntity(C_VoxelPool{ivec3(64, 64, 32)});
    auto &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    std::vector<C_VoxelSetNew> sets;
    sets.reserve(kSets);
    for (std::size_t i = 0; i < kSets; ++i) {
        sets.emplace_back(ivec3(8, 8, 4), Color{200, 100, 50, 255}, true, canvas);
        pool.clearPendingRecordUploads();
        pool.clearPendingPositionRanges();
        pool.rebuildChunkBounds(CardinalIndex::k0, true, 0.6f);
        pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    }
    ASSERT_EQ(pool.getChunkCount(), kSets);
    const IRTest::AllocationCounter counter;
    for (auto &set : sets) {
        set.changeVoxelColorAll(Color{255, 255, 255, 255});
    }
    EXPECT_EQ(counter.allocations(), 0u);
    const auto debt = pool.pendingCullDebt();
    EXPECT_EQ(debt.cardinalChunks_, kSets);
    EXPECT_EQ(debt.worldChunks_, kSets);
}

TEST_F(ChunkBoundsEvictionTest, RemarkAfterPartialWorldRefreshDoesNotAllocate) {
    C_VoxelPool pool(ivec3(16, 16, 8));
    pool.allocateVoxels(8 * kChunk);
    ASSERT_EQ(pool.refreshOldestChunkWorldBounds(3), 3u);
    ASSERT_EQ(pool.worldBoundsRefreshQueueStorageSize(), 8u);

    const IRTest::AllocationCounter counter;
    pool.markCullBoundsDirty(0, 3 * kChunk);
    EXPECT_EQ(counter.allocations(), 0u);
    EXPECT_EQ(pool.worldBoundsRefreshQueueStorageSize(), 11u);
    EXPECT_EQ(pool.refreshOldestChunkWorldBounds(8), 8u);
}

TEST_F(ChunkBoundsEvictionTest, HiddenEditThenReveal) {
    const IREntity::EntityId canvas = IREntity::createEntity(C_VoxelPool{ivec3(16, 16, 4)});
    const IREntity::EntityId object = IREntity::createEntity(
        C_VoxelSetNew{ivec3(4, 4, 4), Color{200, 100, 50, 255}, true, canvas}
    );
    C_VoxelSetNew &set = IREntity::getComponent<C_VoxelSetNew>(object);
    C_VoxelPool &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    ASSERT_EQ(set.numVoxels_, 64);

    const vec3 hidingPose(3, 3, 1);
    const vec3 revealedPose(220, -14, 5);
    for (int i = 0; i < set.numVoxels_; ++i) {
        pool.getPositionGlobals()[set.voxelStartIdx_ + static_cast<std::size_t>(i)].pos_ =
            hidingPose;
    }
    pool.getPositionGlobals()[set.voxelStartIdx_].pos_ = revealedPose;
    set.deactivateAll();
    set.changeVoxelColor(ivec3(0, 0, 0), Color{10, 250, 10, 255}); // slot 0 only
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    ASSERT_TRUE(pool.isRangeVisible(set.voxelStartIdx_, 64, viewportAround(revealedPose)));

    set.visible_ = false;
    IRPrefab::VoxelPool::markRangeInactive(set.voxelStartIdx_, set.numVoxels_, canvas);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    const vec3 editedPose(-310, 48, 2);
    pool.getPositionGlobals()[set.voxelStartIdx_ + 5].pos_ = editedPose;
    set.editVoxels([](int index, C_Voxel &voxel, vec3) {
        if (index == 0) {
            voxel.deactivate();
        } else if (index == 5) {
            voxel.color_ = Color{10, 250, 10, 255};
        }
    });

    set.visible_ = true;
    IRPrefab::VoxelPool::resyncRangeFromColors(set.voxelStartIdx_, set.numVoxels_, canvas);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(set.voxelStartIdx_, 64, viewportAround(editedPose)))
        << "an edit applied while hidden must reach the cull bounds on reveal";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

TEST_F(ChunkBoundsEvictionTest, StaticPoolStillCachesCardinalBounds) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const IRComponents::ChunkBounds before = pool.getChunkBounds()[0];

    // Rewrites without notification must not bypass the cache contract.
    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = vec3(999, 999, 9);
    }
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    const IRComponents::ChunkBounds &after = pool.getChunkBounds()[0];
    EXPECT_FLOAT_EQ(after.isoMin_.x, before.isoMin_.x);
    EXPECT_FLOAT_EQ(after.isoMax_.y, before.isoMax_.y);
    EXPECT_FLOAT_EQ(after.minDepth_, before.minDepth_);
}

TEST_F(ChunkBoundsEvictionTest, CacheLocalityOneNotifiedChunkVisitsOneChunk) {
    C_VoxelPool pool(ivec3(64, 64, 64)); // 262,144 slots
    pool.allocateVoxels(1024 * kChunk);
    for (int i = 0; i < 1024 * kChunk; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), vec3(i % 64, (i / 64) % 64, i / 4096), true);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(1024 * kChunk));

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1024u) << "the seeding rebuild covers every chunk";

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 0u);
    EXPECT_EQ(counters.cardinalSlots_, 0u);

    pool.markCullBoundsDirty(0, 1);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1u);
    EXPECT_EQ(counters.cardinalSlots_, static_cast<std::size_t>(kChunk));

    // Duplicate and overlapping notifications coalesce into one chunk visit.
    pool.markCullBoundsDirty(0, 1);
    pool.markCullBoundsDirty(0, 1);
    pool.markCullBoundsDirty(0, static_cast<std::size_t>(kChunk));
    pool.markCullBoundsDirty(3, 17);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1u);
    EXPECT_EQ(counters.cardinalSlots_, static_cast<std::size_t>(kChunk));

    pool.markCullBoundsDirty(500, 0);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 0u);

    // This range crosses both a mask word and a chunk boundary.
    pool.markCullBoundsDirty(kChunk - 3, 70); // spans chunks 0 and 1
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 2u);
    EXPECT_EQ(counters.cardinalSlots_, static_cast<std::size_t>(2 * kChunk));

    // Bounds are projected under the cardinal index, so an index change
    // invalidates every chunk.
    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1024u);
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k90);
    expectBoundsMatchOracle(pool, 1023, CardinalIndex::k90);
}

// The counters name the cause of a rebuild: a whole-cache sweep (first build,
// a cardinal change, a cardinal frame after a continuous-yaw one) or a write
// that invalidated a chunk.
TEST_F(ChunkBoundsEvictionTest, RebuildCountersSeparateWholeCacheSweepsFromInvalidation) {
    C_VoxelPool pool = makeTwoChunkPool(vec3(2, 2, 2));
    const std::size_t all = 2u * static_cast<std::size_t>(kChunk);

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalSlots_, all);
    EXPECT_EQ(counters.wholeCacheSlots_, all) << "the first build sweeps the cache";

    pool.markCullBoundsDirty(0, 1);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalSlots_, static_cast<std::size_t>(kChunk));
    EXPECT_EQ(counters.wholeCacheSlots_, 0u) << "an invalidated chunk is not a sweep";

    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalSlots_, all);
    EXPECT_EQ(counters.wholeCacheSlots_, all) << "a cardinal change";

    // A continuous-yaw frame reads the world cache, built whole on first use.
    pool.rebuildChunkBounds(CardinalIndex::k90, true, 0.3f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalSlots_, 0u);
    EXPECT_EQ(counters.worldSlots_, all);
    EXPECT_EQ(counters.wholeCacheSlots_, all);

    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalSlots_, all);
    EXPECT_EQ(counters.wholeCacheSlots_, all) << "a cardinal frame after a continuous-yaw one";

    pool.markCullBoundsDirty(static_cast<std::size_t>(kChunk), 1);
    pool.rebuildChunkBounds(CardinalIndex::k90, true, 0.3f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.worldSlots_, static_cast<std::size_t>(kChunk));
    EXPECT_EQ(counters.wholeCacheSlots_, 0u);
}

TEST_F(ChunkBoundsEvictionTest, PartialAndEmptyChunksVisitOnlyAllocatedSlots) {
    C_VoxelPool pool(ivec3(16, 16, 4)); // 1,024 slots of capacity
    pool.allocateVoxels(300);           // chunk 0 full, chunk 1 holds 44 slots
    for (int i = 0; i < 300; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), vec3(i % 8, 1, 2), true);
    }
    pool.resyncActiveMaskFromColors(0, 300);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 2u);
    EXPECT_EQ(counters.cardinalSlots_, 300u) << "the partial tail chunk stops at the prefix";

    for (int i = kChunk; i < 300; ++i) {
        pool.getColors()[static_cast<std::size_t>(i)].color_ = Color{0, 0, 0, 0};
    }
    pool.resyncActiveMaskFromColors(kChunk, 44);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const IRComponents::ChunkBounds &tail = pool.getChunkBounds()[1];
    EXPECT_GT(tail.isoMin_.x, tail.isoMax_.x) << "an empty chunk keeps the inverted sentinel";
    EXPECT_EQ(IRSystem::buildChunkVisibilityMask(pool, viewportAround(vec3(3, 1, 2)))[1], 0u);
}

TEST_F(ChunkBoundsEvictionTest, AllocationReuseAndDeallocationInvalidate) {
    C_VoxelPool pool(ivec3(16, 16, 4));
    const auto first = pool.allocateVoxels(kChunk);
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, first.startIndex_ + static_cast<std::size_t>(i), vec3(2, 2, 2), true);
    }
    pool.resyncActiveMaskFromColors(first.startIndex_, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    ASSERT_TRUE(pool.isRangeVisible(first.startIndex_, kChunk, viewportAround(vec3(2, 2, 2))));

    const auto second = pool.allocateVoxels(kChunk);
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, second.startIndex_ + static_cast<std::size_t>(i), vec3(60, 12, 4), true);
    }
    pool.resyncActiveMaskFromColors(second.startIndex_, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_TRUE(pool.isRangeVisible(second.startIndex_, kChunk, viewportAround(vec3(60, 12, 4))));

    pool.deallocateVoxels(second.startIndex_, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_FALSE(pool.isRangeVisible(second.startIndex_, kChunk, viewportAround(vec3(60, 12, 4))));

    const auto reused = pool.allocateVoxels(kChunk);
    EXPECT_EQ(reused.startIndex_, second.startIndex_) << "the free span is reused, not grown past";
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, reused.startIndex_ + static_cast<std::size_t>(i), vec3(-40, 33, 6), true);
    }
    pool.resyncActiveMaskFromColors(reused.startIndex_, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_TRUE(pool.isRangeVisible(reused.startIndex_, kChunk, viewportAround(vec3(-40, 33, 6))));
}

TEST_F(ChunkBoundsEvictionTest, SharedChunkRecomputesFromEverySlot) {
    C_VoxelPool pool(ivec3(16, 16, 4));
    pool.allocateVoxels(kChunk);
    const vec3 setAPose(2, 2, 2);
    const vec3 setBPose(70, 9, 1);
    for (int i = 0; i < kChunk / 2; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), setAPose, true);
        seedSlot(pool, static_cast<std::size_t>(kChunk / 2 + i), setBPose, true);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    const vec3 setAMoved(-120, 55, 8);
    for (int i = 0; i < kChunk / 2; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = setAMoved;
    }
    notifyPositionsRewritten(pool, 0, static_cast<std::size_t>(kChunk / 2));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(setAMoved)));
    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(setBPose)))
        << "the untouched set sharing this chunk must survive its neighbour's move";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

TEST_F(ChunkBoundsEvictionTest, CardinalAndWorldConsumersArePendingIndependently) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k0, true, 0.35f); // yaw branch → world cache
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f); // cardinal cache
    (void)pool.consumeCullRebuildCounters();

    pool.markCullBoundsDirty(0, 1);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1u);
    EXPECT_EQ(counters.worldChunks_, 0u) << "the cardinal pass must not touch the world cache";

    pool.rebuildChunkBounds(CardinalIndex::k0, true, 0.35f);
    counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.worldChunks_, 1u)
        << "the cardinal consumer must not have cleared the world cache's pending work";
}

TEST_F(ChunkBoundsEvictionTest, CardinalYawCardinalRoundTripAndAllCardinals) {
    C_VoxelPool pool = makeTwoChunkPool();
    for (const CardinalIndex ci :
         {CardinalIndex::k0, CardinalIndex::k90, CardinalIndex::k180, CardinalIndex::k270}) {
        pool.rebuildChunkBounds(ci, false, 0.0f);
        expectBoundsMatchOracle(pool, 0, ci);
        expectBoundsMatchOracle(pool, 1, ci);
    }

    pool.rebuildChunkBounds(CardinalIndex::k270, true, 0.4f); // a yawing frame
    (void)pool.consumeCullRebuildCounters();
    pool.rebuildChunkBounds(CardinalIndex::k270, false, 0.0f);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 2u)
        << "returning from continuous yaw must re-derive every cardinal chunk";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k270);
}

TEST_F(ChunkBoundsEvictionTest, CardinalDepthRoundsBeforeRotationAtNegativeHalfTie) {
    C_VoxelPool pool(ivec3(1));
    pool.allocateVoxels(1);
    seedSlot(pool, 0, vec3(0.5f, 0.0f, 0.0f), true);
    pool.resyncActiveMaskFromColors(0, 1);

    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);

    ASSERT_EQ(pool.getChunkBounds().size(), 1u);
    EXPECT_FLOAT_EQ(pool.getChunkBounds()[0].minDepth_, -1.0f);
}

TEST_F(ChunkBoundsEvictionTest, EditsAfterUploadQueueSaturationStillInvalidate) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(150, -70, 9);
    // Repeats coalesce, so only disjoint ranges saturate the queue: every
    // other slot from the second chunk on, in a pool wide enough for them.
    constexpr std::size_t kSaturatingSlots = 2 * (C_VoxelPool::kMaxPendingPositionRanges + 1);
    C_VoxelPool pool = makeTwoChunkPool(
        nearPose,
        vec3(80, 80, 0),
        ivec3(static_cast<int>(kChunk + kSaturatingSlots), 1, 1)
    );
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    for (std::size_t i = kChunk; !pool.positionRangesSaturated(); i += 2) {
        pool.queuePositionRange(i, 1);
    }
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = movedPose;
    }
    pool.queuePositionRange(0, static_cast<std::size_t>(kChunk));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(movedPose)))
        << "a saturated upload queue must not swallow the cull invalidation";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

// Cull invalidation and binding-5 upload are independent channels. A
// GPU-transform-indirected set can owe a cull-cache recompute while the GPU
// prepass owns its position upload, and grid identity frames need invalidation
// even when no restore upload is required.
TEST_F(ChunkBoundsEvictionTest, BoundsInvalidationIsIndependentOfUploadQueue) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(210, -30, 4);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    pool.clearPendingPositionRanges();
    (void)pool.consumeCullRebuildCounters();

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = movedPose;
    }
    pool.markCullBoundsDirty(0, static_cast<std::size_t>(kChunk));
    EXPECT_TRUE(pool.getPendingPositionRanges().empty())
        << "invalidation must not enqueue a binding-5 upload";

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.cardinalChunks_, 1u) << "the bounds must still re-derive";
    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(movedPose)));
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
}

// UPDATE movers query visibility before the render pipeline rebuilds bounds, so
// a pending range must be admitted conservatively rather than answered from a
// stale cache.
TEST_F(ChunkBoundsEvictionTest, PendingInvalidationAdmitsUpdateWork) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(170, -80, 10);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    const IsoBounds2D atMoved = viewportAround(movedPose);
    ASSERT_FALSE(pool.isRangeVisible(0, kChunk, atMoved));

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(i)].pos_ = movedPose;
    }
    notifyPositionsRewritten(pool, 0, static_cast<std::size_t>(kChunk));

    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, atMoved));
    EXPECT_FALSE(pool.isRangeVisible(kChunk, kChunk, atMoved));

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, atMoved));
    EXPECT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(nearPose)))
        << "once rebuilt the query is the ordinary overlap answer again";
}

// The yaw branch rebuilds every chunk's bounds from current world bounds, so
// it owns the cardinal pending state just as the full cardinal rebuild does:
// after it, the gate is the overlap answer against the yawed bounds.
constexpr float kGateYaw = 0.6f;

IsoBounds2D yawedViewportAround(vec3 worldPos, float yaw, float halfExtent = 4.0f) {
    // The yaw branch projects a chunk's world AABB shifted half a cell.
    const vec2 iso = IRMath::pos3DtoPos2DIsoYawed(worldPos - vec3(0.5f), yaw);
    return IsoBounds2D{iso - vec2(halfExtent), iso + vec2(halfExtent)};
}

TEST_F(ChunkBoundsEvictionTest, YawRebuildAnswersTheGateFromItsBounds) {
    const vec3 nearPose(2, 2, 2);
    C_VoxelPool pool = makeTwoChunkPool(nearPose); // allocation arms every chunk
    pool.rebuildChunkBounds(CardinalIndex::k0, true, kGateYaw);

    const IsoBounds2D atNear = yawedViewportAround(nearPose, kGateYaw);
    EXPECT_FALSE(pool.isRangeVisible(kChunk, kChunk, atNear))
        << "a chunk the yaw rebuild placed outside the viewport must be rejected";
    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, atNear));
}

TEST_F(ChunkBoundsEvictionTest, YawWriteAdmitsUntilTheNextYawRebuild) {
    const vec3 nearPose(2, 2, 2);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);
    pool.rebuildChunkBounds(CardinalIndex::k0, true, kGateYaw);
    (void)pool.consumeCullRebuildCounters();
    const IsoBounds2D atNear = yawedViewportAround(nearPose, kGateYaw);
    ASSERT_FALSE(pool.isRangeVisible(kChunk, kChunk, atNear));

    notifyPositionsRewritten(pool, static_cast<std::size_t>(kChunk), 1);
    EXPECT_TRUE(pool.isRangeVisible(kChunk, kChunk, atNear))
        << "a write after the rebuild is admitted until bounds catch up";

    pool.rebuildChunkBounds(CardinalIndex::k0, true, kGateYaw + 0.1f);
    EXPECT_EQ(pool.consumeCullRebuildCounters().worldChunks_, 1u);
    EXPECT_FALSE(
        pool.isRangeVisible(kChunk, kChunk, yawedViewportAround(nearPose, kGateYaw + 0.1f))
    ) << "the next yaw rebuild returns the range to the overlap answer";
}

TEST_F(ChunkBoundsEvictionTest, CardinalRebuildAfterYawWritesRederivesEveryChunk) {
    const vec3 nearPose(2, 2, 2);
    const vec3 movedPose(-60, 90, 3);
    C_VoxelPool pool = makeTwoChunkPool(nearPose);
    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    pool.rebuildChunkBounds(CardinalIndex::k90, true, kGateYaw);

    for (int i = 0; i < kChunk; ++i) {
        pool.getPositionGlobals()[static_cast<std::size_t>(kChunk + i)].pos_ = movedPose;
    }
    notifyPositionsRewritten(pool, static_cast<std::size_t>(kChunk), kChunk);
    pool.rebuildChunkBounds(CardinalIndex::k90, true, kGateYaw);
    (void)pool.consumeCullRebuildCounters();

    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    EXPECT_EQ(pool.consumeCullRebuildCounters().cardinalChunks_, 2u)
        << "a write the yaw branch consumed must still reach the cardinal cache";
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k90);
    expectBoundsMatchOracle(pool, 1, CardinalIndex::k90);
}

// `isWorldBoundsVisible` projects a world box the pool has not stored yet in
// the convention of the branch that built the stored bounds. A viewport fitted
// tightly to a stored chunk bound therefore admits a box at that chunk's
// position and rejects one elsewhere; a half-cell shift or a missing cardinal
// rotation lands the box off the tight viewport.
IsoBounds2D tightViewportOverChunk(C_VoxelPool &pool, std::size_t chunk) {
    const IRComponents::ChunkBounds &cb = pool.getChunkBounds()[chunk];
    return IsoBounds2D{cb.isoMin_ - vec2(0.01f), cb.isoMax_ + vec2(0.01f)};
}

void expectWorldBoundsMatchStoredProjection(C_VoxelPool &pool) {
    const IsoBounds2D atNear = tightViewportOverChunk(pool, 0);
    const vec3 nearPose(2, 2, 2);
    const vec3 farPose(80, 80, 0);
    EXPECT_TRUE(pool.isWorldBoundsVisible(nearPose, nearPose, atNear));
    EXPECT_TRUE(pool.isWorldBoundsVisible(nearPose - vec3(1), nearPose + vec3(1), atNear));
    EXPECT_FALSE(pool.isWorldBoundsVisible(farPose, farPose, atNear));
    EXPECT_FALSE(
        pool.isWorldBoundsVisible(nearPose + vec3(3, 0, 0), nearPose + vec3(4, 0, 0), atNear)
    );
}

TEST_F(ChunkBoundsEvictionTest, WorldBoundsQueryAdmitsBeforeTheFirstRebuild) {
    const C_VoxelPool pool = makeTwoChunkPool();
    EXPECT_TRUE(pool.isWorldBoundsVisible(vec3(500), vec3(501), viewportAround(vec3(0))));
}

TEST_F(ChunkBoundsEvictionTest, WorldBoundsQueryMatchesCardinalK0Projection) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    expectWorldBoundsMatchStoredProjection(pool);
}

TEST_F(ChunkBoundsEvictionTest, WorldBoundsQueryMatchesCardinalK90Projection) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
    expectWorldBoundsMatchStoredProjection(pool);
    pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f); // nothing pending: early return
    expectWorldBoundsMatchStoredProjection(pool);
}

TEST_F(ChunkBoundsEvictionTest, WorldBoundsQueryMatchesYawProjection) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k0, true, kGateYaw);
    expectWorldBoundsMatchStoredProjection(pool);
}

TEST_F(ChunkBoundsEvictionTest, WorldBoundsQueryMatchesSpatialProjection) {
    C_VoxelPool pool = makeTwoChunkPool();
    const auto view =
        IRMath::orthographicViewBasis(IRMath::uprightOrbitRotation(0.79f, 0.37f, 0.31f));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f, &view);
    expectWorldBoundsMatchStoredProjection(pool);
}

// A static re-voxelize bound owns every chunk's rotation-independent cardinal
// answer. Its early-return rebuild must consume the cardinal pending bits;
// otherwise conservative admission makes every detached range remain visible.

TEST_F(ChunkBoundsEvictionTest, StaticBoundPoolCullsAfterAllocationArmedThePendingBits) {
    C_VoxelPool pool(ivec3(16, 16, 4));
    pool.allocateVoxels(kChunk); // arms kCullPendingCardinal for chunk 0
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), vec3(0, 0, 0), true);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.setStaticReVoxelizeBound(vec3(2, 2, 2));

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_FALSE(pool.isRangeVisible(0, kChunk, viewportAround(vec3(500, 500, 0))))
        << "allocation's pending bits must not outlive the static bound's rebuild";
    EXPECT_TRUE(pool.isRangeVisible(0, kChunk, viewportAround(vec3(0, 0, 0))));
}

TEST_F(ChunkBoundsEvictionTest, StaticBoundPoolWorldBoundsQueryDefersToTheStoredBound) {
    C_VoxelPool pool(ivec3(16, 16, 4));
    pool.allocateVoxels(kChunk);
    for (int i = 0; i < kChunk; ++i) {
        seedSlot(pool, static_cast<std::size_t>(i), vec3(0, 0, 0), true);
    }
    pool.resyncActiveMaskFromColors(0, static_cast<std::size_t>(kChunk));
    pool.setStaticReVoxelizeBound(vec3(2, 2, 2));
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_FALSE(pool.isWorldBoundsVisible(vec3(0), vec3(0), viewportAround(vec3(0), 4.0f)))
        << "the rotation-independent stored bound answers for every pose";
}

class DetachedCullBoundTest : public ::testing::Test {
  protected:
    // System registration reaches the EntityManager, so it must outlive the
    // SystemManager.
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;

    DetachedCullBoundTest()
        : m_entityManager{}
        , m_systemManager{} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>()}
        );
    }

    IREntity::EntityId makeDetachedCanvas(ivec3 size = ivec3(4, 4, 4)) {
        const IREntity::EntityId canvas =
            IREntity::createEntity(C_VoxelPool{ivec3(16, 16, 16)}, C_CanvasLocalRotation{});
        auto &rotation = IREntity::getComponent<C_CanvasLocalRotation>(canvas);
        rotation.rotation_ = IRMath::vec4{0.0f, 0.0f, 0.0f, 1.0f}; // identity, not the sentinel
        rotation.reVoxelize_ = true;
        IREntity::createEntity(
            C_VoxelSetNew{size, Color{200, 120, 60, 255}, EntityAnchor::CENTER, canvas}
        );
        m_systemManager.executePipeline(IRTime::Events::UPDATE); // seeds the bound
        return canvas;
    }
};

TEST_F(DetachedCullBoundTest, OffViewportDetachedRangeIsCulledAfterStaticRebuild) {
    const IREntity::EntityId canvas = makeDetachedCanvas();
    C_VoxelPool &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    ASSERT_TRUE(pool.hasStaticReVoxelizeBound()) << "the tick must have reached the seed";
    const std::size_t count = static_cast<std::size_t>(pool.getLiveVoxelCount());
    ASSERT_GT(count, 0u);

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);

    EXPECT_FALSE(pool.isRangeVisible(0, count, viewportAround(vec3(400, -400, 0))))
        << "a detached pool whose bound was just rebuilt must answer the ordinary "
           "overlap question, not admit unconditionally";
    EXPECT_TRUE(pool.isRangeVisible(0, count, viewportAround(vec3(0, 0, 0))))
        << "the conservative origin-centered bound must still cover the solid";
}

TEST_F(DetachedCullBoundTest, DetachedEditAdmitsOnceThenReturnsToTheOverlapAnswer) {
    const IREntity::EntityId canvas = makeDetachedCanvas();
    C_VoxelPool &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    const std::size_t count = static_cast<std::size_t>(pool.getLiveVoxelCount());
    const IsoBounds2D offViewport = viewportAround(vec3(400, -400, 0));

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    ASSERT_FALSE(pool.isRangeVisible(0, count, offViewport));

    pool.markCullBoundsDirty(0, count);
    EXPECT_TRUE(pool.isRangeVisible(0, count, offViewport))
        << "a chunk that owes a recompute is admitted, on this branch too";

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_FALSE(pool.isRangeVisible(0, count, offViewport))
        << "the static rebuild must consume what the edit armed";
}

} // namespace

TEST(VoxelUpdateSpans, CoalescesOnlyContiguousRangesWithIdenticalOwnership) {
    using Update = IRSystem::System<IRSystem::UPDATE_VOXEL_SET_CHILDREN>;
    C_VoxelPool first(ivec3(16, 1, 1));
    C_VoxelPool second(ivec3(16, 1, 1));
    std::vector<Update::PendingRange> ranges;
    Update::appendPendingRange(ranges, {&first, 0, 2, true});
    Update::appendPendingRange(ranges, {&first, 2, 3, true});
    Update::appendPendingRange(ranges, {&first, 6, 1, true});
    Update::appendPendingRange(ranges, {&first, 7, 1, false});
    Update::appendPendingRange(ranges, {&second, 8, 1, false});
    Update::appendPendingRange(ranges, {&second, 9, 2, false});
    ASSERT_EQ(ranges.size(), 4u);
    EXPECT_EQ(ranges[0].pool_, &first);
    EXPECT_EQ(ranges[0].startIdx_, 0u);
    EXPECT_EQ(ranges[0].count_, 5u);
    EXPECT_TRUE(ranges[0].upload_);
    EXPECT_EQ(ranges[1].startIdx_, 6u);
    EXPECT_EQ(ranges[1].count_, 1u);
    EXPECT_TRUE(ranges[1].upload_);
    EXPECT_EQ(ranges[2].pool_, &first);
    EXPECT_EQ(ranges[2].startIdx_, 7u);
    EXPECT_EQ(ranges[2].count_, 1u);
    EXPECT_FALSE(ranges[2].upload_);
    EXPECT_EQ(ranges[3].pool_, &second);
    EXPECT_EQ(ranges[3].startIdx_, 8u);
    EXPECT_EQ(ranges[3].count_, 3u);
    EXPECT_FALSE(ranges[3].upload_);
}

TEST(PerAxisOverflowCapacity, CoversEveryVoxelFaceBeforeVisibilityIsKnown) {
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    for (int voxels : {0, 1, 64 * 64 * 64, 1000000, 128 * 128 * 128}) {
        const int capacity = Axes::overflowCapacityFor(1024 * 2048, voxels);
        EXPECT_GE(static_cast<std::uint64_t>(capacity), std::uint64_t{3} * voxels);
        EXPECT_GE(capacity, 524288);
        EXPECT_EQ(capacity & (capacity - 1), 0);
    }
    EXPECT_EQ(Axes::overflowCapacityFor(1024 * 2048, 128 * 128 * 128), 8388608);
    EXPECT_EQ(Axes::overflowCapacityFor(1, 0), 65536);
}

#ifndef IR_RELEASE
TEST(PerAxisOverflowCapacity, RejectsInvalidOrUnrepresentableDemand) {
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    EXPECT_THROW(Axes::overflowCapacityFor(-1, 1), std::runtime_error);
    EXPECT_THROW(Axes::overflowCapacityFor(1, -1), std::runtime_error);
    EXPECT_THROW(Axes::overflowCapacityFor(1, 1 << 30), std::runtime_error);
}
#endif

TEST(VoxelUpdateSpans, EndTickInvalidatesGpuSpansWithoutUploadingThem) {
    using Update = IRSystem::System<IRSystem::UPDATE_VOXEL_SET_CHILDREN>;
    C_VoxelPool pool(ivec3(kChunk * 2, 1, 1));
    pool.allocateVoxels(kChunk * 2);
    seedSlot(pool, 0, vec3(0), true);
    seedSlot(pool, kChunk, vec3(10), true);
    pool.rebuildChunkBounds(CardinalIndex::k0);
    pool.clearPendingPositionRanges();
    seedSlot(pool, 0, vec3(30), true);
    seedSlot(pool, kChunk, vec3(40), true);
    Update update;
    update.pendingByWorker_.resize(2);
    Update::appendPendingRange(update.pendingByWorker_[0], {&pool, 0, 1, true});
    Update::appendPendingRange(update.pendingByWorker_[1], {&pool, kChunk, 1, false});
    update.endTick();
    ASSERT_EQ(pool.getPendingPositionRanges().size(), 1u);
    EXPECT_EQ(pool.getPendingPositionRanges()[0].first, 0u);
    EXPECT_EQ(pool.getPendingPositionRanges()[0].second, 1u);
    pool.rebuildChunkBounds(CardinalIndex::k0);
    expectBoundsMatchOracle(pool, 0, CardinalIndex::k0);
    expectBoundsMatchOracle(pool, 1, CardinalIndex::k0);
}

namespace {

// ---- The write witness ----------------------------------------------------
//
// Gate 3 of docs/design/static-residents.md reads the position and alpha
// write notifications the cull caches received, counted where they are
// produced. A camera-driven rebuild of the whole cache must not hide one,
// and must not pass for one.

C_VoxelPool::CullRebuildCounters settledCounters(C_VoxelPool &pool) {
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    return pool.consumeCullRebuildCounters();
}

TEST_F(ChunkBoundsEvictionTest, APositionWriteGivesANonzeroWriteWitness) {
    C_VoxelPool pool = makeTwoChunkPool();
    (void)settledCounters(pool);

    seedSlot(pool, 3, vec3(40, 40, 0), true);
    pool.queuePositionRange(3, 1);
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.writeNotifications_, 1u);
    EXPECT_EQ(counters.wholeCacheSlots_, 0u);
}

TEST_F(ChunkBoundsEvictionTest, AnAlphaOnlyWriteGivesANonzeroWriteWitness) {
    C_VoxelPool pool = makeTwoChunkPool();
    (void)settledCounters(pool);

    pool.getColors()[kChunk + 5].color_.alpha_ = 0;
    pool.resyncActiveMaskFromColors(kChunk + 5, 1);
    EXPECT_TRUE(pool.getPendingPositionRanges().empty()) << "no position was written";
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_EQ(counters.writeNotifications_, 1u);
}

// The full cardinal rebuild absorbs and drops the chunks the writes left
// pending; the witness still records each write.
TEST_F(ChunkBoundsEvictionTest, WritesKeepTheirWitnessOnAFrameThatTakesTheFullCardinalRebuild) {
    for (const bool alphaOnly : {false, true}) {
        SCOPED_TRACE(alphaOnly);
        C_VoxelPool pool = makeTwoChunkPool();
        (void)settledCounters(pool);

        if (alphaOnly) {
            pool.getColors()[7].color_.alpha_ = 0;
            pool.resyncActiveMaskFromColors(7, 1);
        } else {
            seedSlot(pool, 7, vec3(40, 40, 0), true);
            pool.queuePositionRange(7, 1);
        }
        pool.rebuildChunkBounds(CardinalIndex::k90, false, 0.0f);
        const auto counters = pool.consumeCullRebuildCounters();
        EXPECT_EQ(counters.wholeCacheSlots_, static_cast<std::size_t>(2 * kChunk))
            << "a cardinal change rebuilds the whole cache";
        EXPECT_EQ(counters.writeNotifications_, 1u);
        expectBoundsMatchOracle(pool, 0, CardinalIndex::k90);
    }
}

TEST_F(ChunkBoundsEvictionTest, ACameraOnlyRebuildLeavesTheWriteWitnessAtZero) {
    C_VoxelPool pool = makeTwoChunkPool();
    (void)settledCounters(pool);

    pool.rebuildChunkBounds(CardinalIndex::k270, true, 0.4f); // a yawing frame
    pool.rebuildChunkBounds(CardinalIndex::k180, false, 0.0f);
    const auto counters = pool.consumeCullRebuildCounters();
    EXPECT_GT(counters.cardinalSlots_ + counters.worldSlots_, 0u)
        << "the camera alone makes the cache rebuild";
    EXPECT_GT(counters.wholeCacheSlots_, 0u);
    EXPECT_EQ(counters.writeNotifications_, 0u);
}

} // namespace

namespace {

TEST_F(ChunkBoundsEvictionTest, CullDebtCountsWriteDebtUntilEachCacheConsumerPaysIt) {
    C_VoxelPool pool = makeTwoChunkPool();
    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    (void)pool.refreshOldestChunkWorldBounds(4);
    ASSERT_EQ(pool.pendingCullDebt().cardinalChunks_, 0u);
    ASSERT_EQ(pool.pendingCullDebt().worldChunks_, 0u);

    seedSlot(pool, kChunk + 2, vec3(60, 60, 0), true);
    pool.queuePositionRange(kChunk + 2, 1);
    EXPECT_EQ(pool.pendingCullDebt().cardinalChunks_, 1u);
    EXPECT_EQ(pool.pendingCullDebt().worldChunks_, 1u);

    pool.rebuildChunkBounds(CardinalIndex::k0, false, 0.0f);
    EXPECT_EQ(pool.pendingCullDebt().cardinalChunks_, 0u);
    EXPECT_EQ(pool.pendingCullDebt().worldChunks_, 1u) << "the world cache has its own consumer";
    (void)pool.refreshOldestChunkWorldBounds(4);
    EXPECT_EQ(pool.pendingCullDebt().worldChunks_, 0u);

    // A yawing frame owes the next cardinal call a whole-cache rebuild, which
    // covers any chunk a write leaves pending for it.
    pool.rebuildChunkBounds(CardinalIndex::k0, true, 0.4f);
    seedSlot(pool, 1, vec3(61, 60, 0), true);
    pool.queuePositionRange(1, 1);
    EXPECT_EQ(pool.pendingCullDebt().cardinalChunks_, 0u);
}

} // namespace

namespace {

// ---- Batched rebuilds on the job workers ----------------------------------
//
// A large batch of chunks rebuilds on the job workers. Every value a caller
// can read must match a pool that never had a worker.

using BoundsBits = std::array<std::uint32_t, 5>;
using WorldBoundsBits = std::array<std::uint32_t, 6>;

constexpr std::size_t kFirstSpanSlots = 100 * kChunk + 100;
constexpr std::size_t kSecondSpanSlots = 40 * kChunk;
constexpr std::size_t kBatchSlots = kFirstSpanSlots + kSecondSpanSlots;
constexpr std::size_t kBatchChunks = 141;
constexpr std::size_t kEmptyChunk = 7;
static_assert(kBatchSlots % kChunk != 0 && (kBatchSlots + kChunk - 1) / kChunk == kBatchChunks);

struct RebuildReading {
    std::vector<BoundsBits> bounds_;
    std::vector<std::optional<WorldBoundsBits>> worldBounds_;
    std::vector<std::uint32_t> mask_;
    std::array<std::size_t, 6> counters_{};
    std::size_t cardinalDebt_ = 0;
    std::size_t worldDebt_ = 0;
    std::size_t queueSize_ = 0;
    std::size_t refreshed_ = 0;
};

RebuildReading readPool(C_VoxelPool &pool) {
    RebuildReading reading;
    for (const auto &bounds : pool.getChunkBounds()) {
        reading.bounds_.push_back(std::bit_cast<BoundsBits>(bounds));
    }
    for (std::size_t chunk = 0; chunk < static_cast<std::size_t>(pool.getChunkCount()); ++chunk) {
        reading.worldBounds_.push_back(
            pool.isChunkWorldBoundsCurrent(chunk)
                ? std::optional(std::bit_cast<WorldBoundsBits>(pool.chunkWorldBounds(chunk)))
                : std::nullopt
        );
    }
    const auto counters = pool.consumeCullRebuildCounters();
    reading.counters_ = {
        counters.cardinalChunks_,
        counters.cardinalSlots_,
        counters.worldChunks_,
        counters.worldSlots_,
        counters.wholeCacheSlots_,
        counters.writeNotifications_,
    };
    const auto debt = pool.pendingCullDebt();
    reading.cardinalDebt_ = debt.cardinalChunks_;
    reading.worldDebt_ = debt.worldChunks_;
    reading.queueSize_ = pool.worldBoundsRefreshQueueStorageSize();
    return reading;
}

// Moves every slot of the chunks [firstChunk, endChunk) that `stride` selects.
void moveChunks(
    C_VoxelPool &pool, int pose, std::size_t firstChunk, std::size_t endChunk, std::size_t stride
) {
    for (std::size_t chunk = firstChunk; chunk < endChunk; chunk += stride) {
        const std::size_t begin = chunk * kChunk;
        const std::size_t end = IRMath::min(begin + kChunk, kBatchSlots);
        for (std::size_t slot = begin; slot < end; ++slot) {
            const float along = static_cast<float>((slot * 37 + 11 * pose) % 509);
            pool.getPositionGlobals()[slot].pos_ = vec3(
                along * 0.37f - 90.0f,
                static_cast<float>(chunk) - 0.5f * pose,
                along * -0.11f
            );
        }
        pool.markCullBoundsDirty(begin, end - begin);
    }
}

C_VoxelPool makeBatchPool() {
    C_VoxelPool pool(ivec3(32, 32, 64));
    pool.allocateVoxels(kFirstSpanSlots);
    pool.allocateVoxels(kSecondSpanSlots);
    for (std::size_t slot = 0; slot < kBatchSlots; ++slot) {
        seedSlot(pool, slot, vec3(0), slot / kChunk != kEmptyChunk && slot % 5 != 0);
    }
    pool.resyncActiveMaskFromColors(0, kBatchSlots);
    moveChunks(pool, 0, 0, kBatchChunks, 1);
    return pool;
}

std::vector<RebuildReading> runRebuildScript() {
    C_VoxelPool pool = makeBatchPool();
    const IsoBounds2D viewport{vec2(-60.0f), vec2(60.0f)};
    std::vector<RebuildReading> readings;
    int pose = 0;

    const auto rebuild = [&](CardinalIndex ci, bool continuousYaw, float yaw) {
        const auto &mask =
            IRSystem::buildChunkVisibilityMask(pool, viewport, ci, continuousYaw, yaw);
        readings.push_back(readPool(pool));
        readings.back().mask_.assign(mask.begin(), mask.end());
        if (!continuousYaw) {
            for (std::size_t chunk = 0; chunk < kBatchChunks; ++chunk) {
                expectBoundsMatchOracle(pool, static_cast<int>(chunk), ci);
            }
        }
    };
    const auto rebuildFullSparseAndDense = [&](CardinalIndex ci, bool continuousYaw, float yaw) {
        rebuild(ci, continuousYaw, yaw);
        moveChunks(pool, ++pose, 2, kBatchChunks, 31);
        rebuild(ci, continuousYaw, yaw);
        moveChunks(pool, ++pose, 0, kBatchChunks, 1);
        rebuild(ci, continuousYaw, yaw);
    };
    const auto refresh = [&](std::size_t budget) {
        const std::size_t refreshed = pool.refreshOldestChunkWorldBounds(budget);
        readings.push_back(readPool(pool));
        readings.back().refreshed_ = refreshed;
    };

    for (const CardinalIndex ci :
         {CardinalIndex::k0, CardinalIndex::k90, CardinalIndex::k180, CardinalIndex::k270}) {
        rebuildFullSparseAndDense(ci, false, 0.0f);
    }
    rebuildFullSparseAndDense(CardinalIndex::k0, true, 0.4f);

    // The budget stops inside the debt, a paid chunk is written again, and the
    // rest is paid by the other world consumer and then by the refresh itself.
    moveChunks(pool, ++pose, 0, kBatchChunks, 1);
    refresh(80);
    moveChunks(pool, ++pose, 3, 5, 1);
    refresh(5);
    rebuild(CardinalIndex::k0, true, 0.9f);
    moveChunks(pool, ++pose, 0, kBatchChunks, 1);
    refresh(50);
    refresh(2 * kBatchChunks);
    refresh(1);
    return readings;
}

void expectSameReadings(
    const std::vector<RebuildReading> &got, const std::vector<RebuildReading> &want
) {
    ASSERT_EQ(got.size(), want.size());
    for (std::size_t step = 0; step < want.size(); ++step) {
        SCOPED_TRACE(::testing::Message() << "step " << step);
        ASSERT_EQ(got[step].bounds_.size(), want[step].bounds_.size());
        ASSERT_EQ(got[step].worldBounds_.size(), want[step].worldBounds_.size());
        for (std::size_t chunk = 0; chunk < want[step].bounds_.size(); ++chunk) {
            EXPECT_EQ(got[step].bounds_[chunk], want[step].bounds_[chunk]) << "chunk " << chunk;
        }
        for (std::size_t chunk = 0; chunk < want[step].worldBounds_.size(); ++chunk) {
            EXPECT_EQ(got[step].worldBounds_[chunk], want[step].worldBounds_[chunk])
                << "world chunk " << chunk;
        }
        EXPECT_EQ(got[step].mask_, want[step].mask_);
        EXPECT_EQ(got[step].counters_, want[step].counters_);
        EXPECT_EQ(got[step].cardinalDebt_, want[step].cardinalDebt_);
        EXPECT_EQ(got[step].worldDebt_, want[step].worldDebt_);
        EXPECT_EQ(got[step].queueSize_, want[step].queueSize_);
        EXPECT_EQ(got[step].refreshed_, want[step].refreshed_);
    }
}

TEST_F(ChunkBoundsEvictionTest, BatchRebuildScriptCoversPartialBudgetsAndDebt) {
    ASSERT_EQ(g_jobManager, nullptr);
    const std::vector<RebuildReading> readings = runRebuildScript();
    ASSERT_EQ(readings.size(), 21u);
    EXPECT_EQ(readings[0].counters_[0], kBatchChunks);
    EXPECT_EQ(readings[0].counters_[1], kBatchSlots) << "the tail chunk stops at the prefix";
    EXPECT_EQ(readings[1].counters_[0], 5u) << "a sparse write rebuilds its own chunks";
    EXPECT_EQ(readings[2].counters_[0], kBatchChunks);
    EXPECT_EQ(readings[2].counters_[4], 0u) << "a dense write is not a whole-cache sweep";
    EXPECT_EQ(readings[15].refreshed_, 80u);
    EXPECT_EQ(readings[15].worldDebt_, kBatchChunks - 80);
    EXPECT_EQ(readings[16].refreshed_, 5u);
    EXPECT_EQ(readings[16].worldDebt_, kBatchChunks - 80 + 2 - 5);
    EXPECT_EQ(readings[17].worldDebt_, 0u);
    EXPECT_EQ(readings[19].refreshed_, kBatchChunks - 50);
    EXPECT_EQ(readings[20].refreshed_, 0u);
}

TEST_F(ChunkBoundsEvictionTest, InlineSerialBatchRebuildsMatchNoJobManager) {
    const std::vector<RebuildReading> want = runRebuildScript();
    const IRJob::JobManager jobs(0);
    expectSameReadings(runRebuildScript(), want);
}

TEST_F(ChunkBoundsEvictionTest, WorkerBatchRebuildsMatchNoJobManager) {
    const std::vector<RebuildReading> want = runRebuildScript();
    const IRJob::JobManager jobs(2);
    expectSameReadings(runRebuildScript(), want);
}

TEST_F(ChunkBoundsEvictionTest, BatchRebuildOnAWorkerRunsInPlace) {
    const std::vector<RebuildReading> want = runRebuildScript();
    const IRJob::JobManager jobs(2);
    std::vector<RebuildReading> got;
    bool onMainThread = true;
    IRJob::pinTo(1, [&] {
        onMainThread = IRJob::isMainThread();
        got = runRebuildScript();
    });
    EXPECT_FALSE(onMainThread);
    expectSameReadings(got, want);
}

TEST_F(ChunkBoundsEvictionTest, BatchRebuildInsideAMainThreadDispatchBodyRunsInPlace) {
    const std::vector<RebuildReading> want = runRebuildScript();
    const IRJob::JobManager jobs(2);
    std::vector<RebuildReading> got;
    bool onMainThread = false;
    bool insideDispatch = false;
    // One item is under the fan-out threshold, so the body runs on this thread.
    IRJob::parallelForAutoGrain(1, [&](int, int) {
        onMainThread = IRJob::isMainThread();
        insideDispatch = IRJob::detail::isInsideDispatch();
        got = runRebuildScript();
    });
    EXPECT_TRUE(onMainThread);
    EXPECT_TRUE(insideDispatch);
    expectSameReadings(got, want);
}

} // namespace
