// Metal partial buffer writes: a patch lands between the encoders around it,
// stages without a wait when aligned, waits exactly once when it cannot, and
// stops allocating staging after its first frame.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/render/buffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using IRTest::readWords;
using MetalBufferPatchTest = IRTest::HeadlessMetalTest;

// A blit stands in for any encoder reading the buffer at its point in the frame.
void copyBufferOnGpu(
    const IRRender::Buffer &source, IRRender::Buffer &destination, std::size_t bytes
) {
    auto *blit = IRRender::metalCommandBuffer()->blitCommandEncoder();
    blit->copyFromBuffer(
        static_cast<MTL::Buffer *>(source.getNativeBuffer()),
        0,
        static_cast<MTL::Buffer *>(destination.getNativeBuffer()),
        0,
        bytes
    );
    blit->endEncoding();
}

TEST_F(MetalBufferPatchTest, EncodersBeforeTheWriteReadOldBytesAndAfterReadNew) {
    using namespace IRRender;
    constexpr std::size_t kWords = 8;
    constexpr std::size_t kBytes = kWords * sizeof(std::uint32_t);
    const std::vector<std::uint32_t> seed(kWords, 0u);
    Buffer buffer(seed.data(), kBytes, BUFFER_STORAGE_DYNAMIC);
    Buffer before(seed.data(), kBytes, BUFFER_STORAGE_DYNAMIC);
    Buffer after(seed.data(), kBytes, BUFFER_STORAGE_DYNAMIC);
    const std::array<std::uint32_t, 2> patch{0xA1A1A1A1u, 0xB2B2B2B2u};
    std::vector<std::uint32_t> expected(kWords, 0x11111111u);
    expected[2] = patch[0];
    expected[3] = patch[1];
    void *const backing = buffer.getNativeBuffer();

    // The second frame proves the steady state: the staging chunk the first
    // frame allocated is reused and nothing else is allocated.
    for (int frame = 0; frame < 2; ++frame) {
        SCOPED_TRACE(frame);
        device_->fillBuffer(&buffer, kBytes, 0x11);
        copyBufferOnGpu(buffer, before, kBytes);
        const BufferWriteStats stats = metalBufferWriteStats();
        const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
        buffer.subData(2 * sizeof(std::uint32_t), sizeof(patch), patch.data());
        copyBufferOnGpu(buffer, after, kBytes);

        const BufferWriteStats &now = metalBufferWriteStats();
        EXPECT_EQ(now.stagedPatches_ - stats.stagedPatches_, 1u);
        EXPECT_EQ(now.stagedBytes_ - stats.stagedBytes_, sizeof(patch));
        EXPECT_EQ(now.fullReplacements_, stats.fullReplacements_);
        EXPECT_EQ(now.midFrameWaits_, stats.midFrameWaits_);
        EXPECT_EQ(
            now.partialWriteAllocations_ - stats.partialWriteAllocations_,
            frame == 0 ? 1u : 0u
        );
        EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore);
        EXPECT_EQ(buffer.getNativeBuffer(), backing);
        device_->finish();

        EXPECT_EQ(readWords(before, kWords), std::vector<std::uint32_t>(kWords, 0x11111111u));
        EXPECT_EQ(readWords(after, kWords), expected);
        EXPECT_EQ(readWords(buffer, kWords), expected);
    }
}

TEST_F(MetalBufferPatchTest, OverlappingPatchesInOneFrameLeaveTheSecondsBytes) {
    using namespace IRRender;
    constexpr std::size_t kWords = 8;
    const std::vector<std::uint32_t> seed(kWords, 0x55555555u);
    Buffer buffer(seed.data(), kWords * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&buffer, kWords * sizeof(std::uint32_t), 0x11);
    const std::array<std::uint32_t, 4> first{1u, 2u, 3u, 4u};
    const std::array<std::uint32_t, 3> second{7u, 8u, 9u};
    buffer.subData(1 * sizeof(std::uint32_t), sizeof(first), first.data());
    buffer.subData(3 * sizeof(std::uint32_t), sizeof(second), second.data());
    device_->finish();
    EXPECT_EQ(
        readWords(buffer, kWords),
        (std::vector<std::uint32_t>{0x11111111u, 1u, 2u, 7u, 8u, 9u, 0x11111111u, 0x11111111u})
    );
}

TEST_F(MetalBufferPatchTest, AFullReplacementSwapsTheBackingOnce) {
    using namespace IRRender;
    constexpr std::size_t kWords = 4;
    constexpr std::size_t kBytes = kWords * sizeof(std::uint32_t);
    const std::vector<std::uint32_t> seed(kWords, 0u);
    Buffer buffer(seed.data(), kBytes, BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(seed.data(), kBytes, BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&buffer, kBytes, 0x11);
    copyBufferOnGpu(buffer, snapshot, kBytes);
    void *const oldBacking = buffer.getNativeBuffer();
    const BufferWriteStats stats = metalBufferWriteStats();
    const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
    const std::vector<std::uint32_t> replacement{5u, 6u, 7u, 8u};
    buffer.subData(0, kBytes, replacement.data());

    EXPECT_NE(buffer.getNativeBuffer(), oldBacking);
    EXPECT_EQ(deferredMetalBufferReleaseCount() - retiredBefore, 1u);
    EXPECT_EQ(metalBufferWriteStats().fullReplacements_ - stats.fullReplacements_, 1u);
    EXPECT_EQ(metalBufferWriteStats().stagedPatches_, stats.stagedPatches_);
    device_->finish();
    EXPECT_EQ(readWords(buffer, kWords), replacement);
    EXPECT_EQ(readWords(snapshot, kWords), std::vector<std::uint32_t>(kWords, 0x11111111u));
}

TEST_F(MetalBufferPatchTest, AnAlignedPartialWriteToANineByteBufferIsStagedWithoutAWait) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(9, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 8, 0x11);
    const BufferWriteStats stats = metalBufferWriteStats();
    const std::array<std::uint8_t, 4> patch{0x21, 0x22, 0x23, 0x24};
    bytes.subData(4, patch.size(), patch.data());

    EXPECT_EQ(metalBufferWriteStats().midFrameWaits_, stats.midFrameWaits_);
    EXPECT_EQ(metalBufferWriteStats().stagedPatches_ - stats.stagedPatches_, 1u);
    device_->finish();
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin(), expected.begin() + 4, 0x11);
    std::copy(patch.begin(), patch.end(), expected.begin() + 4);
    EXPECT_EQ(result, expected);
}

TEST_F(MetalBufferPatchTest, AnUnalignedWriteWaitsExactlyOnceAndLandsItsBytes) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(16, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 16, 0x11);
    const BufferWriteStats stats = metalBufferWriteStats();
    const std::array<std::uint8_t, 4> patch{0x31, 0x32, 0x33, 0x34};
    bytes.subData(5, patch.size(), patch.data());

    EXPECT_EQ(metalBufferWriteStats().midFrameWaits_ - stats.midFrameWaits_, 1u);
    EXPECT_EQ(metalBufferWriteStats().stagedPatches_, stats.stagedPatches_);
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin(), expected.end(), 0x11);
    std::copy(patch.begin(), patch.end(), expected.begin() + 5);
    EXPECT_EQ(result, expected);
}

TEST_F(MetalBufferPatchTest, APatchLargerThanAStagingChunkAllocatesOnlyOnItsFirstFrame) {
    using namespace IRRender;
    constexpr std::size_t kWords = 3u * 1024u * 1024u;
    constexpr std::size_t kPatchWords = 5u * 256u * 1024u + 3u;
    std::vector<std::uint32_t> values(kWords, 0u);
    Buffer buffer(values.data(), kWords * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    for (std::size_t word = 0; word < kPatchWords; ++word) {
        values[word] = static_cast<std::uint32_t>(word);
    }
    for (int frame = 0; frame < 3; ++frame) {
        SCOPED_TRACE(frame);
        device_->fillBuffer(&buffer, kWords * sizeof(std::uint32_t), 0x11);
        const BufferWriteStats stats = metalBufferWriteStats();
        buffer.subData(sizeof(std::uint32_t), kPatchWords * sizeof(std::uint32_t), values.data());
        EXPECT_EQ(
            metalBufferWriteStats().partialWriteAllocations_ - stats.partialWriteAllocations_,
            frame == 0 ? 1u : 0u
        );
        device_->finish();
        const std::vector<std::uint32_t> result = readWords(buffer, kWords);
        EXPECT_EQ(result[0], 0x11111111u);
        EXPECT_EQ(result[1], 0u);
        EXPECT_EQ(result[kPatchWords], kPatchWords - 1u);
        EXPECT_EQ(result[kPatchWords + 1], 0x11111111u);
        EXPECT_EQ(result.back(), 0x11111111u);
    }
}

} // namespace

#endif // IR_GRAPHICS_METAL
