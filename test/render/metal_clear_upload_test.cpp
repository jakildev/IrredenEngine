// Metal texture clears and uploads: clears keep the queued order and their
// patterns, an R32I clear resets the image-atomic scratch with the texture, the
// clear source is reused and retired, and upload staging stops allocating after
// warmup.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/render/buffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/texture.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace {

using IRTest::snapshotClearTexture;
using MetalGpuComputeDispatchTest = IRTest::HeadlessMetalTest;

// Runs the enclosing scope with no frame command buffer, as startup init does.
struct ScopedNoCommandBuffer {
    MTL::CommandBuffer *saved_ = IRRender::metalCommandBuffer();
    ScopedNoCommandBuffer() {
        if (saved_ != nullptr)
            saved_->retain();
        IRRender::setMetalCommandBuffer(nullptr);
    }
    ~ScopedNoCommandBuffer() {
        IRRender::setMetalCommandBuffer(saved_);
        if (saved_ != nullptr)
            saved_->release();
    }
    ScopedNoCommandBuffer(const ScopedNoCommandBuffer &) = delete;
    ScopedNoCommandBuffer &operator=(const ScopedNoCommandBuffer &) = delete;
};

TEST_F(MetalGpuComputeDispatchTest, TextureClearPreservesQueuedPatterns) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    struct Format {
        TextureFormat texture_;
        PixelDataFormat pixels_;
        PixelDataType type_;
        std::size_t bytes_;
    };
    const Format formats[] = {
        {TextureFormat::RGBA8, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, 4},
        {TextureFormat::RG32UI, PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, 8},
        {TextureFormat::RGBA32F, PixelDataFormat::RGBA, PixelDataType::FLOAT32, 16},
    };
    const std::uint32_t first[] = {0x3F000001u, 0x3E800002u, 0x3E000003u, 0x3F400004u};
    const std::uint32_t second[] = {0x3F600005u, 0x3F200006u, 0x3EC00007u, 0x3E400008u};
    const void *patterns[] = {first, second, nullptr, first};
    for (const auto &format : formats) {
        SCOPED_TRACE(format.bytes_);
        Texture2D texture{TextureKind::TEXTURE_2D, width, height, format.texture_};
        const std::size_t bytes = width * height * format.bytes_;
        const std::vector<std::uint8_t> poison(bytes, 0xCD);
        std::vector<Buffer> snapshots;
        snapshots.reserve(4);
        for (int step = 0; step < 4; ++step) {
            snapshots.emplace_back(poison.data(), bytes, BUFFER_STORAGE_DYNAMIC);
            texture.clear(format.pixels_, format.type_, patterns[step]);
            snapshotClearTexture(texture, snapshots.back(), format.bytes_);
        }
        // Every snapshot precedes subsequent clears on one pending command buffer.
        device_->finish();
        for (int step = 0; step < 4; ++step) {
            SCOPED_TRACE(step);
            std::vector<std::uint8_t> expected(bytes, 0);
            if (patterns[step] != nullptr) {
                for (std::size_t offset = 0; offset < bytes; offset += format.bytes_) {
                    std::memcpy(expected.data() + offset, patterns[step], format.bytes_);
                }
            }
            std::vector<std::uint8_t> actual(bytes);
            snapshots[step].getSubData(0, bytes, actual.data());
            EXPECT_EQ(actual, expected);
        }
    }
}

TEST_F(MetalGpuComputeDispatchTest, ClearSourceReusesValuesAndRetiresChangedPatternsAfterDrain) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 7, TextureFormat::RGBA8};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    const std::uint8_t first[] = {11, 23, 37, 255};
    const std::uint8_t second[] = {41, 53, 67, 191};
    const std::uint8_t zero[] = {0, 0, 0, 0};
    const auto retiredBefore = deferredMetalBufferReleaseCount();
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, first);
    auto *firstSource = metalTextureClearSource(native, 4, first);
    ASSERT_NE(firstSource, nullptr);
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, first);
    EXPECT_EQ(metalTextureClearSource(native, 4, first), firstSource);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore);

    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, second);
    auto *secondSource = metalTextureClearSource(native, 4, second);
    EXPECT_NE(secondSource, firstSource);
    EXPECT_EQ(std::memcmp(firstSource->contents(), first, sizeof(first)), 0);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore + 1);
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, second);
    EXPECT_EQ(metalTextureClearSource(native, 4, second), secondSource);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore + 1);

    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, nullptr);
    auto *zeroSource = metalTextureClearSource(native, 4, nullptr);
    EXPECT_NE(zeroSource, secondSource);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore + 2);
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, zero);
    EXPECT_EQ(metalTextureClearSource(native, 4, zero), zeroSource);
    EXPECT_EQ(metalTextureClearSource(native, 4, nullptr), zeroSource);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore + 2);
    device_->finish();
    EXPECT_EQ(deferredMetalBufferReleaseCount(), 0u);
    EXPECT_EQ(metalTextureClearSource(native, 4, zero), zeroSource);
}

#ifndef IR_RELEASE
TEST_F(MetalGpuComputeDispatchTest, ClearSourceRejectsInvalidTextureAndPixelSizes) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 7, TextureFormat::RGBA8};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    EXPECT_THROW(metalTextureClearSource(nullptr, 4, nullptr), std::runtime_error);
    EXPECT_THROW(metalTextureClearSource(native, 0, nullptr), std::runtime_error);
    EXPECT_THROW(metalTextureClearSource(native, 17, nullptr), std::runtime_error);
    EXPECT_NE(metalTextureClearSource(native, 4, nullptr), nullptr);
}

// The scratch is sized for 4-byte texels, so a wider declared pixel would copy
// past its end.
TEST_F(MetalGpuComputeDispatchTest, R32IClearRejectsAPixelWiderThanItsScratch) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 7, TextureFormat::R32I};
    const float wide[] = {1.0f, 2.0f, 3.0f, 4.0f};
    EXPECT_THROW(
        texture.clear(PixelDataFormat::RGBA, PixelDataType::FLOAT32, wide),
        std::runtime_error
    );
}
#endif

TEST_F(MetalGpuComputeDispatchTest, ClearWorksWithoutCommandBuffer) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA8};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    device_->finish();
    const ScopedNoCommandBuffer noCommandBuffer;
    const std::uint8_t first[] = {13, 29, 43, 251};
    const std::uint8_t second[] = {59, 71, 89, 127};
    const void *patterns[] = {first, second, nullptr};
    for (int step = 0; step < 3; ++step) {
        SCOPED_TRACE(step);
        texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, patterns[step]);
        std::vector<std::uint8_t> actual(width * height * 4);
        native->getBytes(actual.data(), width * 4, MTL::Region(0, 0, width, height), 0);
        std::vector<std::uint8_t> expected(actual.size(), 0);
        if (patterns[step] != nullptr) {
            for (std::size_t offset = 0; offset < expected.size(); offset += 4) {
                std::memcpy(expected.data() + offset, patterns[step], 4);
            }
        }
        EXPECT_EQ(actual, expected);
        EXPECT_EQ(metalCommandBuffer(), nullptr);
        EXPECT_EQ(deferredMetalBufferReleaseCount(), 0u);
    }
}

TEST_F(MetalGpuComputeDispatchTest, R32IClearWithoutCommandBufferResetsAtomicScratch) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    constexpr std::size_t texels = width * height;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::R32I};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    device_->finish();
    const ScopedNoCommandBuffer noCommandBuffer;
    const std::int32_t values[] = {65535, -12345, 0};
    for (int step = 0; step < 3; ++step) {
        SCOPED_TRACE(step);
        texture.clear(
            PixelDataFormat::RED_INTEGER,
            PixelDataType::INT32,
            step == 2 ? nullptr : &values[step]
        );
        const std::vector<std::int32_t> expected(texels, values[step]);
        std::vector<std::int32_t> actual(texels);
        native->getBytes(
            actual.data(),
            width * sizeof(std::int32_t),
            MTL::Region(0, 0, width, height),
            0
        );
        EXPECT_EQ(actual, expected);
        auto *scratch = lookupImageAtomicScratchBuffer(native);
        ASSERT_NE(scratch, nullptr);
        std::memcpy(actual.data(), scratch->contents(), texels * sizeof(std::int32_t));
        EXPECT_EQ(actual, expected);
        EXPECT_EQ(metalCommandBuffer(), nullptr);
    }
}

TEST_F(MetalGpuComputeDispatchTest, ClearSnapshotsMatchR32IAtomicScratch) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    constexpr std::size_t bytes = width * height * sizeof(std::int32_t);
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::R32I};
    const std::int32_t values[] = {65535, -12345, 0};
    const std::vector<std::int32_t> poison(width * height, 0x12345678);
    std::vector<Buffer> textures;
    std::vector<Buffer> scratches;
    textures.reserve(3);
    scratches.reserve(3);
    for (int step = 0; step < 3; ++step) {
        textures.emplace_back(poison.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        scratches.emplace_back(poison.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        texture.clear(
            PixelDataFormat::RED_INTEGER,
            PixelDataType::INT32,
            step == 2 ? nullptr : &values[step]
        );
        snapshotClearTexture(texture, textures.back(), sizeof(std::int32_t));
        auto *scratch =
            lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(texture.getNativeTexture()));
        ASSERT_NE(scratch, nullptr);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            scratch,
            0,
            static_cast<MTL::Buffer *>(scratches.back().getNativeBuffer()),
            0,
            bytes
        );
        blit->endEncoding();
    }
    device_->finish();
    for (int step = 0; step < 3; ++step) {
        SCOPED_TRACE(step);
        const std::vector<std::int32_t> expected(width * height, values[step]);
        std::vector<std::int32_t> actual(width * height);
        textures[step].getSubData(0, bytes, actual.data());
        EXPECT_EQ(actual, expected);
        scratches[step].getSubData(0, bytes, actual.data());
        EXPECT_EQ(actual, expected);
    }
}

TEST_F(MetalGpuComputeDispatchTest, UploadsAndClearsPreserveQueuedOrder) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    constexpr std::size_t bytes = width * height * 4;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA8};
    const std::vector<std::uint8_t> poison(bytes, 0xCD);
    std::vector<Buffer> snapshots;
    snapshots.reserve(5);
    std::vector<std::vector<std::uint8_t>> expected;
    std::vector<std::uint8_t> upload(bytes);
    for (std::size_t i = 0; i < bytes; ++i) {
        upload[i] = static_cast<std::uint8_t>(i * 13 + 17);
    }
    auto snapshot = [&] {
        snapshots.emplace_back(poison.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        snapshotClearTexture(texture, snapshots.back(), 4);
    };
    texture.subImage2D(
        0,
        0,
        width,
        height,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        upload.data()
    );
    expected.push_back(upload);
    snapshot();
    const std::uint8_t clearPixel[] = {7, 23, 91, 255};
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, clearPixel);
    expected.emplace_back(bytes);
    for (std::size_t i = 0; i < bytes; i += 4) {
        std::memcpy(expected.back().data() + i, clearPixel, 4);
    }
    snapshot();
    const std::uint8_t patch[] = {51, 52, 53, 54, 61, 62, 63, 64};
    texture.subImage2D(3, 2, 2, 1, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, patch);
    auto patched = expected.back();
    std::memcpy(patched.data() + (2 * width + 3) * 4, patch, sizeof(patch));
    expected.push_back(std::move(patched));
    snapshot();
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, nullptr);
    expected.emplace_back(bytes, 0);
    snapshot();
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, upload.data());
    expected.emplace_back(bytes);
    for (std::size_t i = 0; i < bytes; i += 4) {
        std::memcpy(expected.back().data() + i, upload.data(), 4);
    }
    snapshot();
    device_->finish();
    for (std::size_t step = 0; step < snapshots.size(); ++step) {
        SCOPED_TRACE(step);
        std::vector<std::uint8_t> actual(bytes);
        snapshots[step].getSubData(0, bytes, actual.data());
        EXPECT_EQ(actual, expected[step]);
    }
}

TEST_F(MetalGpuComputeDispatchTest, TextureUploadStagingAllocationsStopAfterWarmup) {
    using namespace IRRender;
    constexpr int width = 256;
    constexpr int height = 512;
    constexpr int uploadsPerDrain = 8;
    constexpr int drainCount = 5;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA32F};
    const std::vector<float> pixels(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u,
        0.25f
    );

    const std::size_t allocationsBefore = metalStagingBufferAllocationCount();
    std::size_t allocationsAfterWarmup = allocationsBefore;
    for (int drain = 0; drain < drainCount; ++drain) {
        for (int upload = 0; upload < uploadsPerDrain; ++upload) {
            texture.subImage2D(
                0,
                0,
                width,
                height,
                PixelDataFormat::RGBA,
                PixelDataType::FLOAT32,
                pixels.data()
            );
        }
        device_->finish();
        if (drain == 0) {
            allocationsAfterWarmup = metalStagingBufferAllocationCount();
            EXPECT_GT(allocationsAfterWarmup, allocationsBefore);
        } else {
            EXPECT_EQ(metalStagingBufferAllocationCount(), allocationsAfterWarmup)
                << "drain " << drain;
        }
    }
}

TEST_F(MetalGpuComputeDispatchTest, OversizedTextureUploadReusesItsStagingAfterDrain) {
    using namespace IRRender;
    constexpr int width = 320;
    constexpr int height = 1024;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA32F};
    const std::vector<float> pixels(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u,
        0.5f
    );
    const std::size_t allocationsBefore = metalStagingBufferAllocationCount();
    const std::size_t deferredBefore = deferredMetalBufferReleaseCount();

    for (int drain = 0; drain < 3; ++drain) {
        texture.subImage2D(
            0,
            0,
            width,
            height,
            PixelDataFormat::RGBA,
            PixelDataType::FLOAT32,
            pixels.data()
        );
        EXPECT_EQ(metalStagingBufferAllocationCount(), allocationsBefore + 1) << "drain " << drain;
        EXPECT_EQ(deferredMetalBufferReleaseCount(), drain == 0 ? deferredBefore : 0u);
        device_->finish();
    }
    std::vector<float> readback(pixels.size());
    texture.getSubImage2D(
        0,
        0,
        width,
        height,
        PixelDataFormat::RGBA,
        PixelDataType::FLOAT32,
        readback.data()
    );
    EXPECT_EQ(readback, pixels);
}

TEST_F(MetalGpuComputeDispatchTest, TextureUploadStagingPreservesEverySliceUntilDrain) {
    using namespace IRRender;
    constexpr int textureSize = 16;
    constexpr int rectSize = 2;
    constexpr int uploadCount = 8;
    Texture2D texture{TextureKind::TEXTURE_2D, textureSize, textureSize, TextureFormat::RGBA8};
    const std::uint8_t clearPixel[4] = {7, 11, 13, 17};
    texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, clearPixel);
    std::vector<std::uint8_t> expected(
        static_cast<std::size_t>(textureSize) * static_cast<std::size_t>(textureSize) * 4u
    );
    for (std::size_t byte = 0; byte < expected.size(); byte += 4) {
        std::memcpy(expected.data() + byte, clearPixel, 4);
    }
    std::vector<std::uint8_t> rect(static_cast<std::size_t>(rectSize * rectSize * 4));

    for (int upload = 0; upload < uploadCount; ++upload) {
        const int x = (upload % 4) * 3;
        const int y = (upload / 4) * 3;
        const std::uint8_t pixel[4] = {
            static_cast<std::uint8_t>(20 + upload),
            static_cast<std::uint8_t>(40 + upload),
            static_cast<std::uint8_t>(60 + upload),
            255,
        };
        for (std::size_t byte = 0; byte < rect.size(); byte += 4) {
            std::memcpy(rect.data() + byte, pixel, 4);
        }
        texture.subImage2D(
            x,
            y,
            rectSize,
            rectSize,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            rect.data()
        );
        for (int row = 0; row < rectSize; ++row) {
            for (int column = 0; column < rectSize; ++column) {
                const std::size_t destination =
                    static_cast<std::size_t>(((y + row) * textureSize + x + column) * 4);
                std::memcpy(expected.data() + destination, pixel, 4);
            }
        }
    }

    device_->finish();
    std::vector<std::uint8_t> actual(expected.size());
    texture.getSubImage2D(
        0,
        0,
        textureSize,
        textureSize,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        actual.data()
    );
    EXPECT_EQ(actual, expected);
}

} // namespace

#endif // IR_GRAPHICS_METAL
