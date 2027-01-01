// Metal device error reporting: a failed allocation, library or pipeline build
// names what was asked for, command-buffer errors are counted and kept, and a
// failed resize leaves the buffer as it was.

#include <gtest/gtest.h>

#include "test_paths.hpp"

#if defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/render/buffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/texture.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

class MetalDeviceErrorsTest : public IRTest::HeadlessMetalTest {
  protected:
    void SetUp() override {
        IRTest::HeadlessMetalTest::SetUp();
        if (device_ != nullptr) {
            IRRender::resetMetalDeviceErrorStatsForTesting();
        }
    }
};

TEST_F(MetalDeviceErrorsTest, BufferAllocationFailureNamesKindAndSize) {
    IRRender::failNextMetalAllocationForTesting(IRRender::MetalAllocationKind::BUFFER);
    try {
        IRRender::Buffer buffer{nullptr, 64, IRRender::BUFFER_STORAGE_NONE};
        FAIL() << "the injected Metal buffer allocation succeeded";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("buffer"), std::string::npos);
        EXPECT_NE(std::string(error.what()).find("64 bytes"), std::string::npos);
    }
}

TEST_F(MetalDeviceErrorsTest, TextureAllocationFailuresNameDimensions) {
    IRRender::failNextMetalAllocationForTesting(IRRender::MetalAllocationKind::TEXTURE_2D);
    try {
        IRRender::Texture2D
            texture{IRRender::TextureKind::TEXTURE_2D, 17, 19, IRRender::TextureFormat::RGBA8};
        FAIL() << "the injected Metal 2D texture allocation succeeded";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("2D texture"), std::string::npos);
        EXPECT_NE(std::string(error.what()).find("17x19x1"), std::string::npos);
    }

    IRRender::failNextMetalAllocationForTesting(IRRender::MetalAllocationKind::TEXTURE_3D);
    try {
        IRRender::Texture3D
            texture{IRRender::TextureKind::TEXTURE_3D, 7, 11, 13, IRRender::TextureFormat::RGBA8};
        FAIL() << "the injected Metal 3D texture allocation succeeded";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("3D texture"), std::string::npos);
        EXPECT_NE(std::string(error.what()).find("7x11x13"), std::string::npos);
    }
}

TEST_F(MetalDeviceErrorsTest, ShaderLibraryFailureNamesPathAndCompilerError) {
    const std::string shaderPath =
        std::string(IR_TEST_GPU_SHADER_DIR) + "/invalid_device_error.glsl";
    try {
        IRRender::ShaderProgram program{
            std::vector{IRRender::ShaderStage{shaderPath.c_str(), IRRender::ShaderType::COMPUTE}}
        };
        FAIL() << "the invalid Metal shader compiled";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("invalid_device_error.metal"), std::string::npos);
        EXPECT_NE(std::string(error.what()).find("Metal shader library"), std::string::npos);
    }
}

TEST_F(MetalDeviceErrorsTest, RenderPipelineFailureNamesItsDescription) {
    const std::string vertexPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/v_framebuffer_to_screen.glsl";
    const std::string fragmentPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/f_framebuffer_to_screen.glsl";
    IRRender::failNextMetalRenderPipelineForTesting();
    try {
        IRRender::compileMetalRenderPipelineForTesting(vertexPath.c_str(), fragmentPath.c_str());
        FAIL() << "the invalid Metal render attachment format compiled";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string(error.what()).find("render pipeline"), std::string::npos);
        EXPECT_NE(std::string(error.what()).find("colorFormat"), std::string::npos);
    }
}

TEST_F(MetalDeviceErrorsTest, CommandBufferAndSkippedFrameCountersAreReported) {
    const IRRender::DeviceErrorStats before = IRRender::device()->deviceStats().errors_;
    IRRender::recordMetalCommandBufferCompletion(
        MTL::CommandBufferStatusError,
        777,
        "injected command failure",
        23
    );
    IRRender::recordMetalSkippedFrame();

    const IRRender::DeviceErrorStats after = IRRender::device()->deviceStats().errors_;
    EXPECT_EQ(after.commandBufferErrors_, before.commandBufferErrors_ + 1);
    EXPECT_EQ(after.skippedFrames_, before.skippedFrames_ + 1);
    EXPECT_EQ(after.firstCommandBufferErrorFrame_, 23u);
    EXPECT_EQ(after.firstCommandBufferError_, "injected command failure");
}

TEST_F(MetalDeviceErrorsTest, FirstCommandBufferErrorIsKeptByRecordNotByText) {
    IRRender::recordMetalCommandBufferCompletion(MTL::CommandBufferStatusError, 1, "", 5);
    IRRender::recordMetalCommandBufferCompletion(
        MTL::CommandBufferStatusError,
        2,
        "later failure",
        9
    );

    const IRRender::DeviceErrorStats stats = IRRender::device()->deviceStats().errors_;
    EXPECT_EQ(stats.commandBufferErrors_, 2u);
    EXPECT_EQ(stats.firstCommandBufferErrorFrame_, 5u);
    EXPECT_EQ(stats.firstCommandBufferError_, "");
}

TEST_F(MetalDeviceErrorsTest, FailedResizeLeavesTheBufferUnchanged) {
    constexpr std::size_t kSize = 64;
    std::vector<std::uint8_t> original(kSize);
    for (std::size_t i = 0; i < kSize; ++i) {
        original[i] = static_cast<std::uint8_t>(i + 1);
    }
    IRRender::Buffer buffer{original.data(), kSize, IRRender::BUFFER_STORAGE_NONE};
    void *const backing = buffer.getNativeBuffer();
    const NS::UInteger length = static_cast<MTL::Buffer *>(backing)->length();

    IRRender::failNextMetalAllocationForTesting(IRRender::MetalAllocationKind::BUFFER);
    EXPECT_THROW(buffer.resize(kSize * 2), std::runtime_error);

    EXPECT_EQ(buffer.getNativeBuffer(), backing);
    EXPECT_EQ(static_cast<MTL::Buffer *>(backing)->length(), length);

    std::vector<std::uint8_t> rewritten(kSize, 0x5a);
    buffer.subData(0, kSize, rewritten.data());
    std::vector<std::uint8_t> readBack(kSize, 0);
    buffer.getSubData(0, kSize, readBack.data());
    EXPECT_EQ(readBack, rewritten);

#ifndef IR_RELEASE
    std::vector<std::uint8_t> oversized(kSize * 2, 0);
    EXPECT_THROW(buffer.subData(0, oversized.size(), oversized.data()), std::runtime_error);
#endif
}

} // namespace

#endif // IR_GRAPHICS_METAL
