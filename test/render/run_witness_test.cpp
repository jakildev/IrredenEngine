#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/voxel_pool_upload.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using IRRender::RenderRunWitness;

constexpr float kDegree = IRMath::kPi / 180.0f;

TEST(RenderRunWitness, StaticPoseTravelsNothing) {
    RenderRunWitness witness;
    for (int frame = 0; frame < 300; ++frame) {
        witness.recordPose(45.0f * kDegree, 4.0f, true);
    }
    EXPECT_EQ(witness.poseSamples_, 300u);
    EXPECT_FLOAT_EQ(witness.yawFirst_, 45.0f * kDegree);
    EXPECT_FLOAT_EQ(witness.yawLast_, 45.0f * kDegree);
    EXPECT_EQ(witness.yawTravel_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomFirst_, 4.0f);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 4.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 4.0f);
}

TEST(RenderRunWitness, FirstPoseInitializesTheZoomRange) {
    RenderRunWitness witness;
    EXPECT_EQ(witness.poseSamples_, 0u);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 0.0f);

    witness.recordPose(0.0f, 2.0f, true);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 2.0f);
}

TEST(RenderRunWitness, ZoomRangeRetainsExcursionBelowMatchingEndpoints) {
    RenderRunWitness witness;
    for (float zoom : {2.0f, 1.0f, 2.0f}) {
        witness.recordPose(0.0f, zoom, true);
    }
    EXPECT_EQ(witness.poseSamples_, 3u);
    EXPECT_FLOAT_EQ(witness.zoomFirst_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomLast_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 1.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 2.0f);
}

TEST(RenderRunWitness, ZoomRangeRetainsExcursionAboveMatchingEndpoints) {
    RenderRunWitness witness;
    for (float zoom : {2.0f, 32.0f, 2.0f}) {
        witness.recordPose(0.0f, zoom, true);
    }
    EXPECT_EQ(witness.poseSamples_, 3u);
    EXPECT_FLOAT_EQ(witness.zoomFirst_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomLast_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 2.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 32.0f);
}

TEST(RenderRunWitness, TravelSumsTheArcAcrossTheSeam) {
    RenderRunWitness witness;
    // 170° to -170° is a 20° step through ±180°, never a 340° one.
    for (float degrees : {150.0f, 170.0f, -170.0f, -150.0f}) {
        witness.recordPose(degrees * kDegree, 4.0f, true);
    }
    EXPECT_NEAR(witness.yawTravel_ / kDegree, 60.0f, 1e-3f);
    EXPECT_NEAR(witness.yawFirst_ / kDegree, 150.0f, 1e-3f);
    EXPECT_NEAR(witness.yawLast_ / kDegree, -150.0f, 1e-3f);
}

TEST(RenderRunWitness, TravelCountsAReturnToTheStartingPose) {
    RenderRunWitness witness;
    for (float degrees : {0.0f, 30.0f, 0.0f}) {
        witness.recordPose(degrees * kDegree, 4.0f, true);
    }
    EXPECT_FLOAT_EQ(witness.yawFirst_, witness.yawLast_);
    EXPECT_NEAR(witness.yawTravel_ / kDegree, 60.0f, 1e-3f);
}

TEST(RenderRunWitness, CountsTheFramesRenderedWithAnExplicitPivot) {
    RenderRunWitness witness;
    witness.recordPose(0.0f, 4.0f, false);
    witness.recordPose(0.1f, 4.0f, true);
    witness.recordPose(0.2f, 4.0f, true);
    EXPECT_EQ(witness.poseSamples_, 3u);
    EXPECT_EQ(witness.explicitPivotSamples_, 2u);
}

TEST(RenderRunWitness, OverflowKeepsTheWorstFrameNotTheLast) {
    RenderRunWitness witness;
    witness.recordOverflow(100u, 0u, 2u, 1024u);
    witness.recordOverflow(1024u, 77u, 9u, 1024u);
    witness.recordOverflow(50u, 0u, 3u, 1024u);
    EXPECT_EQ(witness.overflowSamples_, 3u);
    EXPECT_EQ(witness.maxOverflowEntries_, 1024u);
    EXPECT_EQ(witness.maxOverflowDropped_, 77u);
    EXPECT_EQ(witness.maxStoreDropped_, 9u);
    EXPECT_EQ(witness.overflowCap_, 1024u);
}

TEST(RenderRunWitness, RejectionKeepsTheFrameWithTheMostCandidates) {
    RenderRunWitness witness;
    // entries, dropped, unsampled, hidden
    witness.recordOverflowRejection(10u, 0u, 20u, 70u);
    witness.recordOverflowRejection(40u, 5u, 300u, 655u);
    witness.recordOverflowRejection(900u, 0u, 0u, 0u);
    EXPECT_EQ(witness.rejectionCandidates_, 1000u);
    EXPECT_EQ(witness.rejectionUnsampled_, 300u);
    EXPECT_EQ(witness.rejectionHidden_, 655u);
    // A dropped entry is a candidate that was neither rejected nor kept.
    EXPECT_EQ(witness.rejectionSurviving_, 40u);
}

TEST(RenderRunWitness, CensusKeepsTheFrameWithTheMostOwners) {
    RenderRunWitness witness;
    EXPECT_EQ(witness.censusSamples_, 0u);
    // records, owners, interior, unsampled
    witness.recordOverflowCensus(500u, 0u, 0u, 9u);
    witness.recordOverflowCensus(400u, 30u, 28u, 7u);
    witness.recordOverflowCensus(450u, 12u, 12u, 8u);
    EXPECT_EQ(witness.censusSamples_, 3u);
    EXPECT_EQ(witness.censusRecords_, 400u);
    EXPECT_EQ(witness.censusOwners_, 30u);
    EXPECT_EQ(witness.censusInterior_, 28u);
    EXPECT_EQ(witness.censusUnsampled_, 7u);
}

TEST(RenderRunWitness, ChunkGateSumsCanvasesWithinAFrameAndFramesWithinTheRun) {
    RenderRunWitness witness;
    // admitted, tested, total
    witness.openPoolFrame();
    witness.recordChunkGate(3u, 8u, 10u);
    witness.recordChunkGate(2u, 4u, 5u);
    witness.recordSunFaceChunkGate(7u);
    witness.openPoolFrame();
    witness.recordChunkGate(4u, 9u, 20u);
    witness.closePoolFrame();
    EXPECT_EQ(witness.chunkGate_.admitted_, 9u);
    EXPECT_EQ(witness.chunkGate_.tested_, 21u);
    EXPECT_EQ(witness.chunkGate_.total_, 35u);
    EXPECT_EQ(witness.chunkGate_.maxFrameAdmitted_, 5u);
    EXPECT_EQ(witness.chunkGate_.maxFrameTotal_, 20u);
    EXPECT_EQ(witness.chunkGate_.frames_, 2u);
    EXPECT_EQ(witness.chunkGate_.sunFaceAdmitted_, 7u);
    EXPECT_EQ(witness.chunkGate_.sunFaceFrames_, 1u);
}

TEST(RenderRunWitness, ChunkGateFramesCountQueriesNotRenderedFrames) {
    RenderRunWitness witness;
    witness.openPoolFrame();
    witness.recordChunkGate(0u, 6u, 6u);
    witness.recordSunFaceChunkGate(0u);
    witness.openPoolFrame();
    witness.closePoolFrame();
    EXPECT_EQ(witness.poolFrames_, 2u);
    // A frame whose query admitted nothing still queried.
    EXPECT_EQ(witness.chunkGate_.frames_, 1u);
    EXPECT_EQ(witness.chunkGate_.sunFaceFrames_, 1u);
}

class ChunkGateWitnessTest : public ::testing::Test {
  protected:
    IREntity::EntityManager m_entityManager;
};

TEST_F(ChunkGateWitnessTest, APoolHalfOffTheViewportAdmitsFewerThanItHolds) {
    constexpr std::size_t kChunkSlots = IRRender::kVoxelChunkSize;
    constexpr std::size_t kChunks = 4;
    IRComponents::C_VoxelPool pool(IRMath::ivec3(16, 16, 4));
    pool.allocateVoxels(static_cast<unsigned int>(kChunks * kChunkSlots));
    for (std::size_t slot = 0; slot < kChunks * kChunkSlots; ++slot) {
        const bool onViewport = (slot / kChunkSlots) % 2 == 0;
        pool.getPositionGlobals()[slot].pos_ =
            onViewport ? IRMath::vec3(0.0f) : IRMath::vec3(80.0f, -80.0f, 0.0f);
        pool.getColors()[slot].color_ = IRMath::Color{200, 120, 60, 255};
    }
    pool.resyncActiveMaskFromColors(0, kChunks * kChunkSlots);
    pool.markCullBoundsDirty(0, kChunks * kChunkSlots);

    const IRMath::IsoBounds2D viewport{IRMath::vec2(-8.0f), IRMath::vec2(8.0f)};
    std::vector<std::uint32_t> mask;
    RenderRunWitness witness;
    // Cardinal, then continuous yaw: the two bound caches the gate reads.
    for (const bool rotating : {false, true}) {
        SCOPED_TRACE(rotating);
        const IRSystem::ChunkGateCounts counts = IRSystem::buildChunkVisibilityMask(
            pool,
            viewport,
            IRMath::CardinalIndex::k0,
            rotating,
            rotating ? 0.3f : 0.0f,
            nullptr,
            mask
        );
        EXPECT_EQ(mask, (std::vector<std::uint32_t>{1u, 0u, 1u, 0u}));
        witness.openPoolFrame();
        witness.recordChunkGate(counts.admitted_, counts.tested_, counts.total_);
    }
    witness.closePoolFrame();
    EXPECT_LT(witness.chunkGate_.admitted_, witness.chunkGate_.total_);
    EXPECT_EQ(witness.chunkGate_.admitted_, 4u);
    EXPECT_EQ(witness.chunkGate_.tested_, 8u);
    EXPECT_EQ(witness.chunkGate_.total_, 8u);
    EXPECT_EQ(witness.chunkGate_.frames_, 2u);
}

TEST(RenderRunWitness, ResetForgetsThePreviousRun) {
    RenderRunWitness witness;
    witness.openPoolFrame();
    witness.recordChunkGate(1u, 2u, 3u);
    witness.recordSunFaceChunkGate(1u);
    witness.recordPose(1.0f, 2.0f, true);
    witness.recordPose(2.0f, 32.0f, true);
    witness.recordOverflow(9u, 9u, 9u, 9u);
    witness.perAxisAllocate_.record(1.5);
    witness.perAxisRelease_.record(1.5);
    witness.reset();
    EXPECT_EQ(witness.perAxisAllocate_.sampleCount_, 0u);
    EXPECT_EQ(witness.perAxisRelease_.sampleCount_, 0u);
    EXPECT_EQ(witness.poseSamples_, 0u);
    EXPECT_FLOAT_EQ(witness.zoomFirst_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomLast_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 0.0f);
    EXPECT_EQ(witness.overflowSamples_, 0u);
    EXPECT_EQ(witness.maxOverflowDropped_, 0u);
    witness.closePoolFrame();
    EXPECT_EQ(witness.chunkGate_.frames_, 0u);
    EXPECT_EQ(witness.chunkGate_.total_, 0u);
    EXPECT_EQ(witness.chunkGate_.sunFaceFrames_, 0u);
    witness.recordPose(0.5f, 1.0f, true);
    EXPECT_FLOAT_EQ(witness.yawFirst_, 0.5f);
    EXPECT_EQ(witness.yawTravel_, 0.0f);
    EXPECT_FLOAT_EQ(witness.zoomMin_, 1.0f);
    EXPECT_FLOAT_EQ(witness.zoomMax_, 1.0f);
}

} // namespace
