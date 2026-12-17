#include <gtest/gtest.h>

#include <irreden/asset/binary_io.hpp>
#include <irreden/asset/voxel_set_format.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace IRAsset;

class VoxelAnimationFrames : public testing::Test {
  protected:
    void SetUp() override {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_directory =
            std::filesystem::temp_directory_path() / ("ir_vxs_frames_" + std::to_string(stamp));
        ASSERT_TRUE(std::filesystem::create_directory(m_directory));
    }
    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(m_directory, error);
    }

    std::string framePath(int frame) const {
        return voxelFramePath(m_directory.string(), "anim", frame);
    }

    // A frame whose every voxel carries @p red, so frame order is observable.
    static DenseVoxelSet makeFrame(std::uint8_t red, ivec3 boundsMax = ivec3(2, 2, 2)) {
        DenseVoxelSet dense;
        dense.boundsMax_ = boundsMax;
        dense.voxels_.resize(dense.voxelCount());
        for (VoxelRecord &voxel : dense.voxels_)
            voxel.color_ = Color{red, 0, 0, 255};
        return dense;
    }

    // Write a set of @p frameCount frames, frame N coloured `10 * (N + 1)`.
    // @p declaredCount empty omits the `frame_count` META entry.
    void writeSet(int frameCount, const std::string &declaredCount) {
        for (int frame = 0; frame < frameCount; ++frame) {
            DenseVoxelSet dense = makeFrame(static_cast<std::uint8_t>(10 * (frame + 1)));
            if (frame == 0 && !declaredCount.empty())
                dense.meta_.push_back({"frame_count", declaredCount});
            ASSERT_TRUE(saveDenseVoxelSet(framePath(frame), dense).ok());
        }
    }

    static void expectFrameColours(
        const Result<std::vector<DenseVoxelSet>> &loaded, const std::vector<std::uint8_t> &reds
    ) {
        ASSERT_TRUE(loaded.ok()) << loaded.status_.message_;
        ASSERT_EQ(loaded.value_.size(), reds.size());
        for (std::size_t frame = 0; frame < reds.size(); ++frame) {
            ASSERT_FALSE(loaded.value_[frame].voxels_.empty());
            EXPECT_EQ(loaded.value_[frame].voxels_.front().color_.red_, reds[frame])
                << "frame " << frame;
        }
    }

    std::filesystem::path m_directory;
};

TEST_F(VoxelAnimationFrames, FileNameAndPathSpellTheFrameFormat) {
    EXPECT_EQ(voxelFrameFileName("anim", 3), "anim_frame_3.vxs");
    EXPECT_EQ(std::filesystem::path(framePath(3)), m_directory / "anim_frame_3.vxs");
}

TEST_F(VoxelAnimationFrames, DeclaredSetLoadsInOrderFromAnyFramePath) {
    writeSet(3, "3");
    for (int frame = 0; frame < 3; ++frame) {
        SCOPED_TRACE("named frame " + std::to_string(frame));
        const auto loaded = loadDenseVoxelFrames(framePath(frame));
        expectFrameColours(loaded, {10, 20, 30});
        ASSERT_FALSE(loaded.value_.front().meta_.empty());
        EXPECT_EQ(loaded.value_.front().meta_.front().key_, "frame_count");
    }
}

TEST_F(VoxelAnimationFrames, LaterFrameWithDifferentBoundsRefusesTheSet) {
    writeSet(3, "3");
    ASSERT_TRUE(saveDenseVoxelSet(framePath(2), makeFrame(30, ivec3(4, 2, 1))).ok());
    const auto loaded = loadDenseVoxelFrames(framePath(0));
    EXPECT_EQ(loaded.status_.code_, BinaryIOError::InvalidFrameSet);
    EXPECT_TRUE(loaded.value_.empty());
}

TEST_F(VoxelAnimationFrames, StaleFramePastTheDeclaredCountIsNeverOpened) {
    writeSet(2, "2");
    ASSERT_TRUE(saveDenseVoxelSet(framePath(2), makeFrame(99, ivec3(5, 5, 5))).ok());
    expectFrameColours(loadDenseVoxelFrames(framePath(0)), {10, 20});
}

TEST_F(VoxelAnimationFrames, MissingDeclaredFrameRefusesTheSet) {
    writeSet(2, "2");
    ASSERT_TRUE(std::filesystem::remove(framePath(1)));
    const auto loaded = loadDenseVoxelFrames(framePath(0));
    EXPECT_EQ(loaded.status_.code_, BinaryIOError::OpenFailed);
    EXPECT_TRUE(loaded.value_.empty());
}

TEST_F(VoxelAnimationFrames, MalformedFrameCountRefusesTheSet) {
    for (const std::string declared : {"2trailing", "0", "-1"}) {
        SCOPED_TRACE("frame_count=" + declared);
        writeSet(2, declared);
        const auto loaded = loadDenseVoxelFrames(framePath(0));
        EXPECT_EQ(loaded.status_.code_, BinaryIOError::InvalidFrameSet);
        EXPECT_TRUE(loaded.value_.empty());
    }
}

TEST_F(VoxelAnimationFrames, UndeclaredSiblingsAreProbedContiguously) {
    writeSet(2, "");
    expectFrameColours(loadDenseVoxelFrames(framePath(1)), {10, 20});
}

TEST_F(VoxelAnimationFrames, PathWithoutFrameSuffixLoadsAsOneFrame) {
    writeSet(2, "2");
    const std::string single = (m_directory / "anim.vxs").string();
    ASSERT_TRUE(saveDenseVoxelSet(single, makeFrame(70)).ok());
    expectFrameColours(loadDenseVoxelFrames(single), {70});
}

TEST_F(VoxelAnimationFrames, EmptyFrameZeroRefusesTheSet) {
    ASSERT_TRUE(saveDenseVoxelSet(framePath(0), DenseVoxelSet{}).ok());
    const auto loaded = loadDenseVoxelFrames(framePath(0));
    EXPECT_EQ(loaded.status_.code_, BinaryIOError::InvalidFrameSet);
    EXPECT_TRUE(loaded.value_.empty());
}

} // namespace
