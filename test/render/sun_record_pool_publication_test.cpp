// The bake system's frame opening on a headless context: a completed demand
// sample grows the record pool or empties it, and the clear that follows
// addresses the new storage through the word count the same opening publishes.
// OpenGL only: the Metal kernels read the capacity from the pool's own header
// word.

#include <gtest/gtest.h>

#include "test_paths.hpp"

#if defined(IR_GRAPHICS_OPENGL)

#include "common/headless_gpu.hpp"
#include "common/sun_pool_clear.hpp"

#include <irreden/render/buffer.hpp>
#include <irreden/render/gpu_frame_data.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/sun_face_query_layout.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace Shadow = IRPrefab::SunShadow;

using SunRecordPoolPublicationTest = IRTest::HeadlessGlTest;

// A bake system wired to a stale default-capacity pool and a frame buffer
// that carries no word count: only the system's own frame opening publishes
// one.
struct RecordPoolRig {
    static constexpr Shadow::SourceFaceLayout kInitial{};

    IRRender::ShaderProgram clearProgram_{std::vector{IRRender::ShaderStage{
        (std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_clear_sun_shadow_map.glsl").c_str(),
        IRRender::ShaderType::COMPUTE
    }}};
    IRRender::Buffer pool_{
        std::vector<std::uint32_t>(kInitial.bufferWords(), IRTest::kSunPoolStaleWord).data(),
        kInitial.bufferBytes(),
        IRRender::BUFFER_STORAGE_DYNAMIC
    };
    IRRender::FrameDataSun unpublished_{};
    IRRender::Buffer frameData_{
        &unpublished_, sizeof(unpublished_), IRRender::BUFFER_STORAGE_DYNAMIC
    };
    IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP> bake_{};

    RecordPoolRig() {
        bake_.clearProgram_ = &clearProgram_;
        bake_.sunShadowDepthMap_ = &pool_;
        bake_.sunShadowFrameDataBuf_ = &frameData_;
        bake_.frameData_.shadowsEnabled_ = 1;
        bake_.writeRecordCapacityWord();
    }

    // One frame whose producers asked for @p requested records, sampled and
    // completed: finish() completes the open submission that encoded the copy.
    void completeFrameRequesting(std::uint32_t requested) {
        pool_.subData(
            std::size_t(Shadow::kSourceFaceHeaderOffset) * sizeof(std::uint32_t),
            sizeof(requested),
            &requested
        );
        bake_.sampleRecordDemand();
        IRRender::device()->finish();
    }

    void openFrame() {
        bake_.openRecordPoolFrame();
        IRRender::device()->finish();
    }

    std::uint32_t publishedWords() const {
        std::uint32_t words = 0;
        frameData_.getSubData(
            offsetof(IRRender::FrameDataSun, sunRecordBufferWords_),
            sizeof(words),
            &words
        );
        return words;
    }

    std::vector<std::uint32_t> poolWords() const {
        return IRTest::readWords(pool_, bake_.recordLayout_.bufferWords());
    }
};

TEST_F(SunRecordPoolPublicationTest, FrameOpeningPublishesTheLayoutItsClearAddresses) {
    RecordPoolRig rig;

    rig.openFrame();

    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, RecordPoolRig::kInitial.capacity_);
    EXPECT_EQ(rig.publishedWords(), RecordPoolRig::kInitial.bufferWords());
    const std::vector<std::uint32_t> words = rig.poolWords();
    IRTest::expectSunPoolCleared(words, RecordPoolRig::kInitial);
    IRTest::expectSunPoolRetainedOutsideTheClear(words, RecordPoolRig::kInitial);
}

// The grown storage starts undefined, so these check only the words the clear
// and the allocator author.
TEST_F(SunRecordPoolPublicationTest, GrowthBeforeTheFirstClearIsPublishedToThatClear) {
    RecordPoolRig rig;
    rig.completeFrameRequesting(RecordPoolRig::kInitial.capacity_ + 1u);

    rig.openFrame();

    const Shadow::SourceFaceLayout grown{2u * RecordPoolRig::kInitial.capacity_};
    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, grown.capacity_);
    EXPECT_EQ(rig.bake_.recordExhaustedSamples_, 1u);
    EXPECT_EQ(rig.publishedWords(), grown.bufferWords());
    IRTest::expectSunPoolCleared(rig.poolWords(), grown);
}

TEST_F(SunRecordPoolPublicationTest, GrowthBetweenFramesReplacesThePublishedWordCount) {
    RecordPoolRig rig;
    rig.openFrame();
    ASSERT_EQ(rig.publishedWords(), RecordPoolRig::kInitial.bufferWords());
    rig.completeFrameRequesting(RecordPoolRig::kInitial.capacity_ + 1u);

    rig.openFrame();

    const Shadow::SourceFaceLayout grown{2u * RecordPoolRig::kInitial.capacity_};
    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, grown.capacity_);
    EXPECT_EQ(rig.bake_.recordCapacityChanges_, 1u);
    EXPECT_EQ(rig.publishedWords(), grown.bufferWords());
    IRTest::expectSunPoolCleared(rig.poolWords(), grown);
}

TEST_F(SunRecordPoolPublicationTest, DemandFarPastTheCeilingEmptiesThePoolUntilItStaysLow) {
    RecordPoolRig rig;
    const std::uint32_t ceiling = rig.bake_.recordCapacityCeiling_;
    rig.completeFrameRequesting(Shadow::kExactStandDownEnterCeilings * ceiling);

    rig.openFrame();

    constexpr Shadow::SourceFaceLayout kStoodDown{Shadow::kExactStandDownCapacity};
    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, kStoodDown.capacity_);
    EXPECT_EQ(rig.publishedWords(), kStoodDown.bufferWords());
    IRTest::expectSunPoolCleared(rig.poolWords(), kStoodDown);

    for (std::uint32_t calm = 1; calm < Shadow::kExactStandDownCalmSamples; ++calm) {
        rig.completeFrameRequesting(1u);
        rig.openFrame();
        ASSERT_EQ(rig.bake_.recordLayout_.capacity_, kStoodDown.capacity_) << calm;
    }
    rig.completeFrameRequesting(1u);
    rig.openFrame();

    // The entering sample asked growth for the ceiling, so leaving returns there.
    const Shadow::SourceFaceLayout grown{ceiling};
    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, grown.capacity_);
    EXPECT_EQ(rig.publishedWords(), grown.bufferWords());
    IRTest::expectSunPoolCleared(rig.poolWords(), grown);
}

TEST_F(SunRecordPoolPublicationTest, StoodDownFrameSamplesDemandWithoutAHierarchyBuild) {
    RecordPoolRig rig;
    rig.completeFrameRequesting(
        Shadow::kExactStandDownEnterCeilings * rig.bake_.recordCapacityCeiling_
    );
    rig.openFrame();
    ASSERT_TRUE(rig.bake_.exactStandDown_.active_);
    const std::uint64_t sampled = rig.bake_.recordDemandRing_.frames();

    // The rig has no hierarchy program, so a build would dereference null.
    ASSERT_EQ(rig.bake_.hierarchyProgram_, nullptr);
    rig.bake_.frameUsesFiniteCoverage_ = true;
    rig.bake_.endTick();

    EXPECT_EQ(rig.bake_.recordDemandRing_.frames(), sampled + 1u);
}

TEST_F(SunRecordPoolPublicationTest, RestartingThePoolEndsAStandDown) {
    RecordPoolRig rig;
    const std::uint32_t ceiling = rig.bake_.recordCapacityCeiling_;
    rig.completeFrameRequesting(Shadow::kExactStandDownEnterCeilings * ceiling);
    rig.openFrame();
    ASSERT_TRUE(rig.bake_.exactStandDown_.active_);

    rig.bake_.restartRecordPool(RecordPoolRig::kInitial.capacity_, ceiling);
    rig.openFrame();

    EXPECT_FALSE(rig.bake_.exactStandDown_.active_);
    ASSERT_EQ(rig.bake_.recordLayout_.capacity_, RecordPoolRig::kInitial.capacity_);
    EXPECT_EQ(rig.publishedWords(), RecordPoolRig::kInitial.bufferWords());
    IRTest::expectSunPoolCleared(rig.poolWords(), RecordPoolRig::kInitial);
}

} // namespace

#endif // IR_GRAPHICS_OPENGL
