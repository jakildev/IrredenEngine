// Headless GPU dispatch coverage. Unlike the pure CPU math and layout tests,
// this
// stands up a hidden OpenGL 4.5 core context, compiles a real engine compute
// shader, dispatches it, reads the output SSBO back to the CPU, and asserts a
// shader-level invariant directly — no full-frame screenshot, no pixel diff.
//
// Invariant under test: the sun-shadow CLEAR kernel
// (engine/render/src/shaders/c_clear_sun_shadow_map.glsl) fills its depth SSBO
// with the lit-sentinel 0xFFFFFFFF. That is the documented precondition for the
// BAKE pass — a stale texel reads back as a false shadow — so asserting it here
// is the structural property that defines correct clear behaviour: robust to FP
// jitter and backend-agnostic in intent. Seeding the buffer with zeros first
// means a dispatch that never runs fails the assertion, so the test proves the
// GPU actually wrote.
//
// The fixture GTEST_SKIPs when a GL 4.5 context cannot be created (headless CI
// with no display / no GPU), so the always-run CPU suite stays green there.

#include <gtest/gtest.h>
#include <algorithm>
#include <stdexcept>

#if defined(IR_GRAPHICS_OPENGL)

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <irreden/ir_math.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/framebuffer.hpp>
#include <irreden/render/ir_gl_api.hpp>
#include <irreden/render/opengl/opengl_render_impl.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/shader.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

// Mirror the compile-time constants baked into c_clear_sun_shadow_map.glsl. A
// divergence here would surface as uncleared tail texels in the assertion.
constexpr int kSunShadowMapDim = 1024;
constexpr int kSunShadowCascadeCount = 2;
constexpr int kTotalTexels = kSunShadowMapDim * kSunShadowMapDim * kSunShadowCascadeCount;
constexpr std::uint32_t kBindingSunShadowDepthMap = 28; // std430 binding in the shader
constexpr std::uint32_t kLitSentinel = 0xFFFFFFFFu;
constexpr int kLocalSize = 16; // local_size_x / local_size_y in the shader

// Brings up a hidden OpenGL 4.5 core context for one test, mirroring the
// engine's own window hints (ir_glfw_window.hpp). Skips cleanly when no context
// is obtainable so this suite is a no-op on display-less hosts.
class GpuComputeDispatchTest : public ::testing::Test {
  protected:
    void SetUp() override {
        if (!glfwInit()) {
            GTEST_SKIP() << "glfwInit failed — no display / headless host without a GPU.";
        }
        glfwInitialized_ = true;
        glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); // headless: never shown
        window_ = glfwCreateWindow(16, 16, "ir-gpu-compute-test", nullptr, nullptr);
        if (window_ == nullptr) {
            GTEST_SKIP() << "OpenGL 4.5 core context unavailable on this host.";
        }
        glfwMakeContextCurrent(window_);
        ASSERT_NE(IRRender::bootstrapHeadlessRenderDevice(), nullptr);
    }

    void TearDown() override {
        IRRender::setDevice(nullptr);
        if (window_ != nullptr) {
            glfwDestroyWindow(window_);
            window_ = nullptr;
        }
        if (glfwInitialized_) {
            glfwTerminate();
            glfwInitialized_ = false;
        }
    }

    GLFWwindow *window_ = nullptr;
    bool glfwInitialized_ = false;
};

TEST_F(GpuComputeDispatchTest, ClearSunShadowKernelFillsBufferWithLitSentinel) {
    using namespace IRRender;

    const std::string shaderPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_clear_sun_shadow_map.glsl";
    ShaderProgram clearProgram{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};

    // Seed with the non-sentinel value so the assertion can only pass if the
    // GPU wrote every texel — a silently-skipped dispatch leaves zeros behind.
    const std::vector<std::uint32_t> seed(kTotalTexels, 0u);
    Buffer depthMap{
        seed.data(),
        seed.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kBindingSunShadowDepthMap
    };

    clearProgram.use();
    depthMap.bindBase(BufferTarget::SHADER_STORAGE, kBindingSunShadowDepthMap);

    // The shader linear-indexes as gid.y * kSunShadowMapDim + gid.x, so cover
    // gid.x in [0, dim) and gid.y in [0, dim * cascades). divCeil mirrors the
    // production clear dispatch in system_bake_sun_shadow_map.hpp.
    const int groupsX = IRMath::divCeil(kSunShadowMapDim, kLocalSize);
    const int groupsY = IRMath::divCeil(kSunShadowMapDim * kSunShadowCascadeCount, kLocalSize);
    ENG_API->glDispatchCompute(groupsX, groupsY, 1);

    // Make the shader's SSBO writes visible to the client-side readback, then
    // block until the dispatch has completed (this is a test, not a hot path).
    ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
    ENG_API->glFinish();

    std::vector<std::uint32_t> readback(kTotalTexels, 0u);
    depthMap.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());

    std::size_t mismatches = 0;
    for (std::uint32_t texel : readback) {
        if (texel != kLitSentinel) {
            ++mismatches;
        }
    }
    EXPECT_EQ(mismatches, 0u) << mismatches << " / " << kTotalTexels
                              << " texels were not cleared to the lit-sentinel 0xFFFFFFFF.";
    // Explicit boundary checks: first and last texel of the covered range.
    EXPECT_EQ(readback.front(), kLitSentinel);
    EXPECT_EQ(readback.back(), kLitSentinel);
}

// glCopyNamedBufferSubData's size is GLsizeiptr, and on Win64 it is the
// stack-passed 5th argument: a caller declaring it GLsizei writes only 4 of
// the 8 bytes the driver reads, and the call fails with GL_INVALID_VALUE.
TEST_F(GpuComputeDispatchTest, CopyNamedBufferSubDataMatchesSourceBytes) {
    using namespace IRRender;

    constexpr std::size_t kSrcBytes = 4096;
    constexpr std::size_t kCopyBytes = 336;
    constexpr GLintptr kSrcOffset = 288;
    constexpr GLintptr kDstOffset = 0;

    std::vector<std::uint8_t> srcSeed(kSrcBytes);
    for (std::size_t i = 0; i < srcSeed.size(); ++i) {
        srcSeed[i] = static_cast<std::uint8_t>(i);
    }
    const std::vector<std::uint8_t> dstSeed(kCopyBytes, 0xCD);

    Buffer src{srcSeed.data(), srcSeed.size(), BUFFER_STORAGE_NONE};
    Buffer dst{dstSeed.data(), dstSeed.size(), BUFFER_STORAGE_NONE};

    ENG_API->glCopyNamedBufferSubData(
        src.getHandle(),
        dst.getHandle(),
        kSrcOffset,
        kDstOffset,
        static_cast<GLsizeiptr>(kCopyBytes)
    );
    ASSERT_EQ(ENG_API->glGetError(), static_cast<GLenum>(GL_NO_ERROR));

    std::vector<std::uint8_t> readback(kCopyBytes, 0);
    dst.getSubData(0, readback.size(), readback.data());

    const auto copyBytes = static_cast<std::ptrdiff_t>(kCopyBytes);
    const std::vector<std::uint8_t> expected(
        srcSeed.begin() + kSrcOffset,
        srcSeed.begin() + kSrcOffset + copyBytes
    );
    EXPECT_EQ(readback, expected);
}

TEST_F(GpuComputeDispatchTest, DeviceUnbindClearsIndexedStorageBinding) {
    using namespace IRRender;

    constexpr std::uint32_t kBorrowedSlot = 27;
    constexpr std::uint32_t seed = 0;
    Buffer buffer{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    buffer.bindBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    const auto getIndexedInteger =
        reinterpret_cast<PFNGLGETINTEGERI_VPROC>(glfwGetProcAddress("glGetIntegeri_v"));
    ASSERT_NE(getIndexedInteger, nullptr);
    GLint binding = 0;
    getIndexedInteger(GL_SHADER_STORAGE_BUFFER_BINDING, kBorrowedSlot, &binding);
    ASSERT_EQ(binding, static_cast<GLint>(buffer.getHandle()));

    device()->unbindBufferBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);
    getIndexedInteger(GL_SHADER_STORAGE_BUFFER_BINDING, kBorrowedSlot, &binding);
    EXPECT_EQ(binding, 0);
}

} // namespace

#elif defined(IR_GRAPHICS_METAL)

// The Metal fixture covers a backend-specific path. OpenGL has no analogous
// bug — GL writes real image atomics straight to the texture — so this fixture
// exists to reproduce the *Metal-only* gap headlessly: a non-main canvas's R32I
// distance texture, written by one in-tick compute dispatch, reads back as the
// clear value from a SECOND in-tick dispatch (engine/render/CLAUDE.md
// §"GPU resource contracts", the "Metal R32I image atomics land in scratch
// storage" bullet: a foreign canvas's atomic depth must be resolved into a
// main-canvas-layout texture before a later compute dispatch reads it). Metal
// has no windowless RenderDevice bring-up in the normal engine boot (the
// CAMetalLayer is window-bound), so the fixture uses
// bootstrapHeadlessRenderDevice() — device + command queue, no swapchain — then
// drives the real ShaderProgram / Texture2D / dispatchCompute path.

#include <irreden/ir_constants.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/framebuffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/light_volume_dispatch.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/sun_face_query_layout.hpp>
#include <irreden/render/sun_record_demand.hpp>
#include <irreden/render/texture.hpp>
#include <irreden/render/vao.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

// 1024 texels: every linear index stays below the clear sentinel 65535, so a
// missed write is unambiguously distinguishable from a correct one.
constexpr int kTexDim = 32;
constexpr int kTexelCount = kTexDim * kTexDim;
constexpr std::int32_t kEmptyDistanceEncoded = 65535; // kTrixelDistanceMaxDistance.
constexpr std::uint32_t kOutputBinding = 0;           // matches [[buffer(0)]] in c_r32i_read.

// Brings up a windowless Metal device for one test and skips cleanly when none
// is available (headless host without a GPU), mirroring the GL fixture's skip.
class MetalGpuComputeDispatchTest : public ::testing::Test {
  protected:
    void SetUp() override {
        device_ = IRRender::bootstrapHeadlessRenderDevice();
        if (device_ == nullptr) {
            GTEST_SKIP() << "No Metal device available — headless host without a GPU.";
        }
    }

    // Mirrors the GL fixture's per-test cleanup: without this, each SetUp's
    // initializeMetalRuntime reassigns the command queue + depth-stencil
    // states without releasing the previous test's, leaking them (and the
    // raw MTL::Device, which shutdownMetalRuntime does not own) every test
    // after the first.
    void TearDown() override {
        if (device_ == nullptr) {
            return;
        }
        MTL::Device *rawDevice = IRRender::metalDevice();
        IRRender::shutdownMetalRuntime();
        if (rawDevice != nullptr) {
            rawDevice->release();
        }
        device_ = nullptr;
    }

    IRRender::RenderDevice *device_ = nullptr;
};

class MetalDeviceErrorsTest : public MetalGpuComputeDispatchTest {
  protected:
    void SetUp() override {
        MetalGpuComputeDispatchTest::SetUp();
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

void snapshotClearTexture(
    const IRRender::Texture2D &texture, IRRender::Buffer &snapshot, std::size_t pixelBytes
) {
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    auto *blit = IRRender::metalCommandBuffer()->blitCommandEncoder();
    blit->copyFromTexture(
        native,
        0,
        0,
        MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(native->width(), native->height(), 1),
        static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
        0,
        native->width() * pixelBytes,
        native->width() * native->height() * pixelBytes
    );
    blit->endEncoding();
}

TEST_F(MetalGpuComputeDispatchTest, DeviceUnbindClearsOnlyTheSelectedBufferTable) {
    using namespace IRRender;

    constexpr std::uint32_t kBorrowedSlot = 27;
    constexpr std::uint32_t seed = 0;
    Buffer uniform{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    Buffer storage{&seed, sizeof(seed), BUFFER_STORAGE_NONE};
    uniform.bindBase(BufferTarget::UNIFORM, kBorrowedSlot);
    storage.bindBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    ASSERT_EQ(
        boundMetalBuffer(BufferTarget::UNIFORM, kBorrowedSlot).buffer_,
        uniform.getNativeBuffer()
    );
    ASSERT_EQ(
        boundMetalBuffer(BufferTarget::SHADER_STORAGE, kBorrowedSlot).buffer_,
        storage.getNativeBuffer()
    );

    device_->unbindBufferBase(BufferTarget::SHADER_STORAGE, kBorrowedSlot);

    EXPECT_EQ(boundMetalBuffer(BufferTarget::SHADER_STORAGE, kBorrowedSlot).buffer_, nullptr);
    EXPECT_EQ(
        boundMetalBuffer(BufferTarget::UNIFORM, kBorrowedSlot).buffer_,
        uniform.getNativeBuffer()
    );
}

enum class ClearSequenceApi { DEVICE, TEXTURE, ALTERNATING };

void checkQueuedClearSnapshots(IRRender::RenderDevice &device, ClearSequenceApi api) {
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
            if (api == ClearSequenceApi::DEVICE ||
                (api == ClearSequenceApi::ALTERNATING && step % 2 == 0)) {
                device.clearTexImage(&texture, 0, patterns[step]);
            } else {
                texture.clear(format.pixels_, format.type_, patterns[step]);
            }
            snapshotClearTexture(texture, snapshots.back(), format.bytes_);
        }
        // Every snapshot precedes subsequent clears on one pending command buffer.
        device.finish();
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

TEST_F(MetalGpuComputeDispatchTest, DeviceClearPreservesQueuedPatterns) {
    checkQueuedClearSnapshots(*device_, ClearSequenceApi::DEVICE);
}

TEST_F(MetalGpuComputeDispatchTest, TextureClearPreservesQueuedPatterns) {
    checkQueuedClearSnapshots(*device_, ClearSequenceApi::TEXTURE);
}

TEST_F(MetalGpuComputeDispatchTest, AlternatingClearApisPreserveQueuedPatterns) {
    checkQueuedClearSnapshots(*device_, ClearSequenceApi::ALTERNATING);
}

TEST_F(MetalGpuComputeDispatchTest, ClearSourceReusesValuesAndRetiresChangedPatternsAfterDrain) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 7, TextureFormat::RGBA8};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    const std::uint8_t first[] = {11, 23, 37, 255};
    const std::uint8_t second[] = {41, 53, 67, 191};
    const std::uint8_t zero[] = {0, 0, 0, 0};
    const auto retiredBefore = deferredMetalBufferReleaseCount();
    device_->clearTexImage(&texture, 0, first);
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
    device_->clearTexImage(&texture, 0, second);
    EXPECT_EQ(metalTextureClearSource(native, 4, second), secondSource);
    EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore + 1);

    device_->clearTexImage(&texture, 0, nullptr);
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
#endif

TEST_F(MetalGpuComputeDispatchTest, BothClearApisWorkWithoutCommandBuffer) {
    using namespace IRRender;
    constexpr int width = 64;
    constexpr int height = 7;
    Texture2D texture{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA8};
    auto *native = static_cast<MTL::Texture *>(texture.getNativeTexture());
    device_->finish();
    struct RestoreCommandBuffer {
        MTL::CommandBuffer *saved_ = metalCommandBuffer();
        RestoreCommandBuffer() {
            if (saved_ != nullptr)
                saved_->retain();
            setMetalCommandBuffer(nullptr);
        }
        ~RestoreCommandBuffer() {
            setMetalCommandBuffer(saved_);
            if (saved_ != nullptr)
                saved_->release();
        }
    } restore;
    const std::uint8_t first[] = {13, 29, 43, 251};
    const std::uint8_t second[] = {59, 71, 89, 127};
    const void *patterns[] = {first, second, nullptr};
    for (const bool deviceApi : {false, true}) {
        SCOPED_TRACE(deviceApi);
        for (int step = 0; step < 3; ++step) {
            SCOPED_TRACE(step);
            if (deviceApi) {
                device_->clearTexImage(&texture, 0, patterns[step]);
            } else {
                texture.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, patterns[step]);
            }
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
}

TEST_F(MetalGpuComputeDispatchTest, DeviceClearSnapshotsMatchR32IAtomicScratch) {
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
        device_->clearTexImage(&texture, 0, step == 2 ? nullptr : &values[step]);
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

TEST_F(MetalGpuComputeDispatchTest, UploadsAndBothClearApisPreserveQueuedOrder) {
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
    device_->clearTexImage(&texture, 0, clearPixel);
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
    device_->clearTexImage(&texture, 0, upload.data());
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

TEST_F(MetalGpuComputeDispatchTest, BoundedLightVolumeMatchesFullVolumeAfterEveryIteration) {
    using namespace IRRender;
    using namespace IRMath;

    constexpr int size = 128;
    constexpr int halfExtent = size / 2;
    constexpr std::size_t byteCount = std::size_t(size) * size * size * 4;
    constexpr int occlusionSize = 256;
    constexpr std::size_t bitfieldWords =
        std::size_t(occlusionSize) * occlusionSize * occlusionSize / 32;
    const auto program = [](const char *filename) {
        const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + filename;
        return ShaderProgram{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    };
    auto clear = program("c_clear_light_volume.glsl");
    auto seed = program("c_seed_light_volume.glsl");
    auto propagate = program("c_propagate_light_volume.glsl");

    // Each arm owns color read/write followed by ID read/write. Keep these
    // resources across frames so shrinking, moving and absent sources exercise
    // the same ping-pong lifetime as a persistent canvas.
    std::vector<Texture3D> textures;
    textures.reserve(8);
    for (int i = 0; i < 8; ++i) {
        textures.emplace_back(TextureKind::TEXTURE_3D, size, size, size, TextureFormat::RGBA8);
    }
    Buffer parameters{nullptr, sizeof(LightVolumeParams), BUFFER_STORAGE_DYNAMIC};
    Buffer sources{nullptr, 8 * sizeof(GPULightSource), BUFFER_STORAGE_DYNAMIC};
    Buffer occlusion{
        nullptr,
        (4 + 2 * bitfieldWords) * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    const std::vector<std::uint8_t> poison(byteCount, 0xA5);
    const std::vector<std::uint8_t> zero(byteCount, 0);
    auto read = [&](int index) {
        textures[index].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        auto *native = boundMetalImageTexture(0);
        std::vector<std::uint8_t> bytes(byteCount);
        native->getBytes(
            bytes.data(),
            size * 4,
            size * size * 4,
            MTL::Region(0, 0, 0, size, size, size),
            0,
            0
        );
        return bytes;
    };
    const auto byteOffset = [](ivec3 cell) {
        return ((std::size_t(cell.z) * size + cell.y) * size + cell.x) * 4;
    };
    struct Seed {
        ivec3 cell_;
        vec3 color_;
        float alpha_;
        float radius_ = 32.0f;
    };
    struct Frame {
        const char *name_;
        ivec3 origin_;
        ivec3 occlusionOrigin_;
        int iterations_;
        bool carryId_;
        bool walls_;
        std::vector<Seed> seeds_;
    };
    const std::vector<Frame> frames{
        {"interior ties and quantized residual",
         ivec3(0),
         ivec3(0),
         3,
         true,
         false,
         {{ivec3(33, 39, 43), vec3(1, 0, 0), 1.0f},
          {ivec3(37, 39, 43), vec3(0, 1, 0), 1.0f},
          {ivec3(89, 41, 42), vec3(0), 1.0f},
          {ivec3(39, 37, 73), vec3(0, 0, 1), 0.001f}}},
        {"discounted boundary",
         ivec3(-97, 11, 23),
         ivec3(-97, 11, 23),
         4,
         true,
         false,
         {{ivec3(0, 1, 126), vec3(1, 0.5f, 0), 0.61f}}},
        {"voxel and blocker walls with shifted anchor",
         ivec3(300, -200, 17),
         ivec3(305, -197, 19),
         7,
         true,
         true,
         {{ivec3(54, 49, 46), vec3(1, 0, 1), 1.0f}}},
        {"maximum radius without IDs",
         ivec3(15, -61, 6),
         ivec3(15, -61, 6),
         32,
         false,
         false,
         {{ivec3(65, 61, 63), vec3(0.25f, 0.75f, 1), 1.0f}}},
        {"one iteration at upper corner",
         ivec3(-300, 6, 22),
         ivec3(-300, 6, 22),
         1,
         true,
         false,
         {{ivec3(127, 126, 125), vec3(0, 1, 1), 1.0f}}},
        {"all sources disappear", ivec3(600, -30, 80), ivec3(600, -30, 80), 32, false, false, {}},
    };

    for (const Frame &frame : frames) {
        SCOPED_TRACE(frame.name_);
        device_->finish();
        for (auto &texture : textures) {
            texture.subImage3D(
                size,
                size,
                size,
                PixelDataFormat::RGBA,
                PixelDataType::UNSIGNED_BYTE,
                poison.data()
            );
        }
        clear.use();
        for (int arm : {0, 4}) {
            for (int ping = 0; ping < (frame.seeds_.empty() ? 1 : 2); ++ping) {
                textures[arm + ping]
                    .bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[arm + 2 + ping]
                    .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
        }
        device_->finish();
        for (int index = 0; index < 8; ++index) {
            const auto &expected = frame.seeds_.empty() && index % 2 != 0 ? poison : zero;
            ASSERT_EQ(read(index), expected) << "unexpected clear state in texture " << index;
        }

        std::vector<GPULightSource> lights;
        for (const Seed &input : frame.seeds_) {
            GPULightSource light{};
            const ivec3 world = input.cell_ - ivec3(halfExtent) + frame.origin_;
            light.originAndType_ = vec4(vec3(world), 0.0f);
            light.trueOriginVoxel_ = vec4(vec3(world), 0.0f);
            light.colorAndIntensity_ = vec4(input.color_, 1.0f);
            light.coneAndSeedAlpha_ = vec4(0, input.alpha_, 0, 0);
            light.directionAndRadius_.w = input.radius_;
            lights.push_back(light);
        }
        LightVolumeParams params{};
        params.lightCount_ = static_cast<int>(lights.size());
        const int flags = frame.carryId_ ? kLightVolumeFlagHasSpot : 0;
        params.worldOriginVoxel_ = ivec4(frame.origin_, flags);
        params.stepFalloff_ = frame.iterations_ > 0 ? 1.0f / frame.iterations_ : 1.0f;
        params.propagationOrigin_ = ivec4(0);
        parameters.subData(0, sizeof(params), &params);
        parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
        if (!lights.empty()) {
            sources.subData(0, lights.size() * sizeof(GPULightSource), lights.data());
            sources.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightSourceBuffer);
            textures[0].bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            textures[2].bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            seed.use();
            device_->dispatchCompute(1, 1, 1);
        }
        device_->finish();
        const auto seedColors = read(0);
        const auto seedIds = read(2);
        for (std::size_t i = 0; i < frame.seeds_.size(); ++i) {
            const auto offset = byteOffset(frame.seeds_[i].cell_);
            for (int channel = 0; channel < 3; ++channel) {
                EXPECT_EQ(
                    seedColors[offset + channel],
                    static_cast<std::uint8_t>(frame.seeds_[i].color_[channel] * 255.0f + 0.5f)
                );
            }
            EXPECT_EQ(
                seedColors[offset + 3],
                static_cast<std::uint8_t>(frame.seeds_[i].alpha_ * 255.0f + 0.5f)
            );
            if (frame.carryId_)
                EXPECT_EQ(seedIds[offset], i + 1);
        }
        // Seed only once: separate seed dispatches could choose different
        // winners for coincident sources, which is unrelated to dispatch bounds.
        textures[4].subImage3D(
            size,
            size,
            size,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            seedColors.data()
        );
        textures[6].subImage3D(
            size,
            size,
            size,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            seedIds.data()
        );

        std::vector<std::uint32_t> occlusionWords(4 + 2 * bitfieldWords, 0u);
        const ivec4 occlusionOrigin(frame.occlusionOrigin_, 0);
        std::memcpy(occlusionWords.data(), &occlusionOrigin, sizeof(occlusionOrigin));
        if (frame.walls_) {
            const auto setBit = [&](ivec3 cell, bool blocker) {
                const ivec3 grid = cell - ivec3(halfExtent) + frame.origin_ -
                                   frame.occlusionOrigin_ + ivec3(occlusionSize / 2);
                const auto flat =
                    (std::size_t(grid.z) * occlusionSize + grid.y) * occlusionSize + grid.x;
                occlusionWords[4 + (blocker ? bitfieldWords : 0) + flat / 32] |= 1u << (flat % 32);
            };
            for (int a = 0; a < size; ++a) {
                for (int b = 0; b < size; ++b) {
                    setBit(ivec3(55, a, b), false);
                    setBit(ivec3(a, 51, b), true);
                }
            }
        }
        occlusion.subData(0, occlusionWords.size() * sizeof(std::uint32_t), occlusionWords.data());
        occlusion.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightOcclusionGrid);
        const auto bounded = IRRender::detail::lightVolumePropagationDispatch(
            lights,
            frame.origin_,
            frame.iterations_
        );
        const auto dispatchArm = [&](int arm, int readPing) {
            params.propagationOrigin_ = arm == 0 ? ivec4(0) : ivec4(bounded.origin_, 0);
            parameters.subData(0, sizeof(params), &params);
            parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
            textures[arm + readPing].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            textures[arm + 1 - readPing]
                .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            textures[arm + 2 + readPing]
                .bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
            textures[arm + 3 - readPing]
                .bindAsImage(3, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
            propagate.use();
            const ivec3 groups = arm == 0 ? ivec3(size / 8, size / 8, size / 4) : bounded.groups_;
            device_->dispatchCompute(groups.x, groups.y, groups.z);
        };
        int readPing = 0;
        for (int iteration = 0; !lights.empty() && iteration < frame.iterations_; ++iteration) {
            SCOPED_TRACE(iteration);
            dispatchArm(0, readPing);
            if (&frame == &frames.front() && iteration == 0) {
                // Omit the destination clear deliberately. Cropped dispatches
                // cannot overwrite its poisoned exterior, unlike a full sweep.
                device_->finish();
                for (int index : {5, 7}) {
                    textures[index].subImage3D(
                        size,
                        size,
                        size,
                        PixelDataFormat::RGBA,
                        PixelDataType::UNSIGNED_BYTE,
                        poison.data()
                    );
                }
                dispatchArm(4, readPing);
                device_->finish();
                EXPECT_NE(read(5), read(1));
                EXPECT_NE(read(7), read(3));
                clear.use();
                textures[5].bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[7].bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
            dispatchArm(4, readPing);
            readPing = 1 - readPing;
            device_->finish();
            const auto fullColors = read(readPing);
            EXPECT_EQ(read(4 + readPing), fullColors);
            EXPECT_EQ(read(6 + readPing), read(2 + readPing));
            if (!frame.carryId_)
                EXPECT_EQ(read(6 + readPing), zero);
            if (frame.walls_) {
                EXPECT_GT(fullColors[byteOffset(ivec3(55, 49, 46)) + 3], 0u);
                EXPECT_EQ(fullColors[byteOffset(ivec3(56, 49, 46)) + 3], 0u);
                if (iteration >= 1)
                    EXPECT_GT(fullColors[byteOffset(ivec3(54, 51, 46)) + 3], 0u);
                EXPECT_EQ(fullColors[byteOffset(ivec3(54, 52, 46)) + 3], 0u);
            }
        }
        if (lights.empty()) {
            EXPECT_EQ(read(0), zero);
            EXPECT_EQ(read(4), zero);
            EXPECT_EQ(bounded.groups_, ivec3(0));
        }
    }
    setActiveMetalPipeline(nullptr);
}

TEST_F(
    MetalGpuComputeDispatchTest,
    BoundedLightVolumeMixedRadiusSchedulePreservesOverlapAfterEveryIteration
) {
    using namespace IRRender;
    using namespace IRMath;

    constexpr int size = 128;
    constexpr int halfExtent = size / 2;
    constexpr std::size_t byteCount = std::size_t(size) * size * size * 4;
    constexpr int occlusionSize = 256;
    constexpr std::size_t bitfieldWords =
        std::size_t(occlusionSize) * occlusionSize * occlusionSize / 32;
    const auto program = [](const char *filename) {
        const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + filename;
        return ShaderProgram{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    };
    auto clear = program("c_clear_light_volume.glsl");
    auto seed = program("c_seed_light_volume.glsl");
    auto propagate = program("c_propagate_light_volume.glsl");

    std::vector<Texture3D> textures;
    textures.reserve(8);
    for (int i = 0; i < 8; ++i) {
        textures.emplace_back(TextureKind::TEXTURE_3D, size, size, size, TextureFormat::RGBA8);
    }
    Buffer parameters{nullptr, sizeof(LightVolumeParams), BUFFER_STORAGE_DYNAMIC};
    Buffer sources{nullptr, 4 * sizeof(GPULightSource), BUFFER_STORAGE_DYNAMIC};
    Buffer occlusion{
        nullptr,
        (4 + 2 * bitfieldWords) * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    const std::vector<std::uint8_t> zero(byteCount, 0);
    const auto read = [&](int index) {
        textures[index].bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
        auto *native = boundMetalImageTexture(0);
        std::vector<std::uint8_t> bytes(byteCount);
        native->getBytes(
            bytes.data(),
            size * 4,
            size * size * 4,
            MTL::Region(0, 0, 0, size, size, size),
            0,
            0
        );
        return bytes;
    };
    const auto makeLight = [&](ivec3 cell, int radius, vec3 color) {
        GPULightSource light{};
        const ivec3 world = cell - ivec3(halfExtent);
        light.originAndType_ = vec4(vec3(world), 0.0f);
        light.trueOriginVoxel_ = light.originAndType_;
        light.colorAndIntensity_ = vec4(color, 1.0f);
        light.directionAndRadius_.w = static_cast<float>(radius);
        light.coneAndSeedAlpha_.y = 1.0f;
        return light;
    };
    const auto clearTextures = [&]() {
        clear.use();
        for (int arm : {0, 4}) {
            for (int ping = 0; ping < 2; ++ping) {
                textures[arm + ping]
                    .bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                textures[arm + 2 + ping]
                    .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                device_->dispatchCompute(size / 8, size / 8, size / 8);
            }
        }
        device_->finish();
        for (int index = 0; index < 8; ++index) {
            ASSERT_EQ(read(index), zero);
        }
    };
    const auto uploadOcclusion = [&](bool wall) {
        std::vector<std::uint32_t> words(4 + 2 * bitfieldWords, 0u);
        if (wall) {
            for (int z = 48; z <= 80; ++z) {
                for (int y = 48; y <= 80; ++y) {
                    const ivec3 cell(58, y, z);
                    const ivec3 grid = cell - ivec3(halfExtent) + ivec3(occlusionSize / 2);
                    const std::size_t flat =
                        (std::size_t(grid.z) * occlusionSize + grid.y) * occlusionSize + grid.x;
                    words[4 + flat / 32] |= 1u << (flat % 32);
                }
            }
        }
        occlusion.subData(0, words.size() * sizeof(std::uint32_t), words.data());
        occlusion.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightOcclusionGrid);
    };

    const auto run = [&](std::vector<GPULightSource> lights,
                         bool wall,
                         bool narrowestFirst,
                         bool compareEveryIteration) {
        clearTextures();
        uploadOcclusion(wall);
        std::vector<GPULightSource> scratch;
        std::vector<IRRender::detail::LightVolumePropagationPass> passes;
        IRRender::detail::lightVolumePropagationSchedule(lights, ivec3(0), scratch, passes);
        if (narrowestFirst) {
            std::reverse(passes.begin(), passes.end());
        }
        sources.subData(0, lights.size() * sizeof(GPULightSource), lights.data());
        sources.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_LightSourceBuffer);
        int readPing = 0;
        for (const auto &pass : passes) {
            LightVolumeParams params{};
            params.lightCount_ = static_cast<int>(pass.lightCount_);
            params.stepFalloff_ = pass.stepFalloff_;
            params.worldOriginVoxel_ = ivec4(0);
            params.propagationOrigin_ =
                ivec4(pass.dispatch_.origin_, static_cast<int>(pass.lightOffset_));
            parameters.subData(0, sizeof(params), &params);
            parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
            seed.use();
            for (int arm : {0, 4}) {
                textures[arm + readPing]
                    .bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                textures[arm + 2 + readPing]
                    .bindAsImage(1, TextureAccess::READ_WRITE, TextureFormat::RGBA8);
                device_->dispatchCompute(IRMath::divCeil(pass.lightCount_, 64u), 1, 1);
            }
            device_->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);

            for (int iteration = 0; iteration < pass.iterations_; ++iteration) {
                for (int arm : {0, 4}) {
                    params.propagationOrigin_ =
                        arm == 0
                            ? ivec4(0, 0, 0, static_cast<int>(pass.lightOffset_))
                            : ivec4(pass.dispatch_.origin_, static_cast<int>(pass.lightOffset_));
                    parameters.subData(0, sizeof(params), &params);
                    parameters.bindBase(BufferTarget::UNIFORM, kBufferIndex_LightVolumeParams);
                    textures[arm + readPing]
                        .bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                    textures[arm + 1 - readPing]
                        .bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                    textures[arm + 2 + readPing]
                        .bindAsImage(2, TextureAccess::READ_ONLY, TextureFormat::RGBA8);
                    textures[arm + 3 - readPing]
                        .bindAsImage(3, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
                    propagate.use();
                    const ivec3 groups =
                        arm == 0 ? ivec3(size / 8, size / 8, size / 4) : pass.dispatch_.groups_;
                    device_->dispatchCompute(groups.x, groups.y, groups.z);
                    device_->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
                }
                readPing = 1 - readPing;
                if (compareEveryIteration) {
                    device_->finish();
                    EXPECT_EQ(read(readPing), read(4 + readPing));
                }
            }
        }
        device_->finish();
        const auto full = read(readPing);
        const auto bounded = read(4 + readPing);
        EXPECT_EQ(full, bounded);
        return bounded;
    };

    const auto checkMaxField = [&](const std::vector<std::uint8_t> &wide,
                                   const std::vector<std::uint8_t> &narrow,
                                   const std::vector<std::uint8_t> &both,
                                   int brighterTolerance) {
        int mismatches = 0;
        for (std::size_t offset = 0; offset < byteCount; offset += 4) {
            const std::uint8_t expectedAlpha = IRMath::max(wide[offset + 3], narrow[offset + 3]);
            if (both[offset + 3] < expectedAlpha ||
                both[offset + 3] > expectedAlpha + brighterTolerance) {
                ++mismatches;
                continue;
            }
            if (wide[offset + 3] == narrow[offset + 3] || both[offset + 3] != expectedAlpha) {
                continue;
            }
            const auto &winner = wide[offset + 3] > narrow[offset + 3] ? wide : narrow;
            for (int channel = 0; channel < 3; ++channel) {
                mismatches += both[offset + channel] != winner[offset + channel] ? 1 : 0;
            }
        }
        EXPECT_EQ(mismatches, 0);
    };

    const GPULightSource wide = makeLight(ivec3(48, 64, 64), 32, vec3(1, 0, 0));
    const GPULightSource lamp = makeLight(ivec3(64, 64, 64), 8, vec3(0, 1, 0));
    std::vector<std::uint8_t> overlapReference;
    for (bool wall : {false, true}) {
        SCOPED_TRACE(wall ? "wall" : "open");
        const auto wideOnly = run({wide}, wall, false, false);
        const auto lampOnly = run({lamp}, wall, false, false);
        const auto both = run({wide, lamp}, wall, false, false);
        checkMaxField(wideOnly, lampOnly, both, 0);
        if (!wall) {
            overlapReference = both;
        }
    }
    const auto narrowestFirst = run({wide, lamp}, false, true, false);
    int narrowestFirstDifferences = 0;
    for (std::size_t offset = 0; offset < byteCount; offset += 4) {
        narrowestFirstDifferences +=
            std::memcmp(narrowestFirst.data() + offset, overlapReference.data() + offset, 4) != 0
                ? 1
                : 0;
    }
    EXPECT_GT(narrowestFirstDifferences, 0);
    RecordProperty("narrowest_first_differing_cells", narrowestFirstDifferences);

    const GPULightSource radius30 = makeLight(ivec3(62, 64, 64), 30, vec3(1, 0, 0));
    const GPULightSource radius29 = makeLight(ivec3(65, 64, 64), 29, vec3(0, 0, 1));
    const auto radius30Only = run({radius30}, false, false, false);
    const auto radius29Only = run({radius29}, false, false, false);
    const auto residualPair = run({radius30, radius29}, false, false, true);
    checkMaxField(radius30Only, radius29Only, residualPair, 6);
    setActiveMetalPipeline(nullptr);
}

TEST_F(MetalGpuComputeDispatchTest, VoxelStagesFitCompiledThreadgroupLimits) {
    using namespace IRRender;
    for (const char *functionName : {
             "c_voxel_to_trixel_stage_1",
             "c_voxel_to_trixel_stage_1_feeder",
             "c_voxel_to_trixel_stage_1_winner_resolve",
             "c_voxel_to_trixel_stage_2",
             "c_voxel_to_trixel_stage_2_winner",
         }) {
        SCOPED_TRACE(functionName);
        const std::string shaderPath =
            std::string(IR_TEST_RENDER_SHADER_DIR) + "/" + functionName + ".glsl";
        ShaderProgram shader{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};
        shader.use();
        auto *provider = activeMetalPipeline();
        ASSERT_NE(provider, nullptr);
        auto *state = provider->getComputePipelineState();
        ASSERT_NE(state, nullptr);
        const auto threads = provider->getThreadsPerThreadgroup();
        const auto threadCount = threads.width * threads.height * threads.depth;
        EXPECT_LE(threadCount, state->maxTotalThreadsPerThreadgroup());
        RecordProperty(
            functionName,
            std::to_string(threadCount) + "/" +
                std::to_string(state->maxTotalThreadsPerThreadgroup())
        );
        setActiveMetalPipeline(nullptr);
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

// Positive control / oracle validation: with NO write dispatch, a read of the
// cleared texture must report exactly the clear sentinel. This proves the
// harness can distinguish a missed write from a correct one: a real
// second-dispatch read gap would fail the expectation, while
// that clearTexImage lands on the command buffer before the read encoder.
TEST_F(MetalGpuComputeDispatchTest, ClearedTextureReadsBackAsClearSentinel) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    device_->clearTexImage(&distances, 0, &clearValue);

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};

    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t nonSentinel = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] != kEmptyDistanceEncoded) {
            ++nonSentinel;
        }
    }
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels did not read back the clear sentinel — clearTexImage or the "
           "access::read path is not behaving as the oracle assumes.";
}

TEST_F(MetalGpuComputeDispatchTest, SecondDispatchSeesFirstDispatchDistanceWrites) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Clear to the empty sentinel first, so a read that misses the write reports
    // exactly 65535 (the documented symptom) rather than undefined memory.
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    device_->clearTexImage(&distances, 0, &clearValue);

    // Seed with -1 (never a valid texel value) so a read dispatch that fails to
    // run at all is distinguishable from one that reads the clear sentinel.
    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string writePath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_write.glsl";
    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram writeProgram{std::vector{ShaderStage{writePath.c_str(), ShaderType::COMPUTE}}};
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};

    // Dispatch 1 — populate the distance texture (mirrors c_voxel_to_trixel_stage_2's
    // access::write store, the step at which a canvas's distances become canonical).
    writeProgram.use();
    distances.bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    device_->dispatchCompute(kTexDim, kTexDim, 1);

    // Dispatch 2 — a fresh compute encoder on the SAME command buffer reads the
    // texture back through the exact access::read path c_bake_sun_shadow_map uses.
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);

    device_->finish(); // commit + wait so the SSBO readback observes GPU results.

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t emptyReads = 0; // read back the clear sentinel — the gap.
    std::size_t wrongReads = 0; // neither the written index nor the sentinel.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            ++emptyReads;
        } else if (readback[i] != i) {
            ++wrongReads;
        }
    }
    EXPECT_EQ(emptyReads, 0u)
        << emptyReads << " / " << kTexelCount
        << " texels read back the clear sentinel (65535): the second in-tick "
           "dispatch did not see the first dispatch's distance writes (#1640).";
    EXPECT_EQ(wrongReads, 0u) << wrongReads
                              << " texels read back neither their written linear index "
                                 "nor the clear sentinel.";
}

TEST_F(MetalGpuComputeDispatchTest, VoxelWinnerCountDeduplicatesAcrossWorkgroupsAndMaskWords) {
    using namespace IRRender;
    constexpr int width = 35;
    constexpr int height = 19;
    Texture2D distances{TextureKind::TEXTURE_2D, width, height, TextureFormat::R32I};
    std::vector<std::uint32_t> winners(width * height, 0xFFFFFFFFu);
    for (std::size_t i = 0; i < winners.size(); i += 2) {
        constexpr std::uint32_t ids[] = {0, 31, 32, 63, 95};
        winners[i] = ids[i % 5];
    }
    Buffer winnerBuffer{
        winners.data(),
        winners.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    };
    std::uint32_t seen[3]{};
    Buffer seenBuffer{seen, sizeof(seen), BUFFER_STORAGE_DYNAMIC};
    VoxelIndirectDispatchParams params{};
    params.visibleCount = 100;
    Buffer counts{&params, sizeof(params), BUFFER_STORAGE_DYNAMIC};
    const std::string path = std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_voxel_winner_count.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    program.use();
    distances.bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
    winnerBuffer.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisResolveScratch);
    seenBuffer.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
    counts.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
    device_->dispatchCompute(3, 2, 1);
    device_->finish();
    counts.getSubData(0, sizeof(params), &params);
    EXPECT_EQ(params.winningVoxelCount, 5u);
    EXPECT_EQ(params.visibleCount, 100u);
    seenBuffer.getSubData(0, sizeof(seen), seen);
    EXPECT_EQ(seen[0], 0x80000001u);
    EXPECT_EQ(seen[1], 0x80000001u);
    EXPECT_EQ(seen[2], 0x80000000u);

    device_->fillBuffer(&seenBuffer, sizeof(seen), 0);
    device_->fillBuffer(&winnerBuffer, winners.size() * sizeof(std::uint32_t), 0xFF);
    params.winningVoxelCount = 0;
    counts.subData(0, sizeof(params), &params);
    device_->dispatchCompute(3, 2, 1);
    device_->finish();
    counts.getSubData(0, sizeof(params), &params);
    EXPECT_EQ(params.winningVoxelCount, 0u);
}

// c_per_axis_cell_clear resets a per-axis store at exactly the listed cells:
// colour, entity id, the R32I distance texture AND its image-atomic scratch,
// which the next frame's store taps atomic-min into. Unlisted cells keep their
// seeded values, so a kernel that cleared too much fails as surely as one that
// missed the scratch.
TEST_F(MetalGpuComputeDispatchTest, PerAxisCellClearResetsListedCellsAndTheirScratch) {
    using namespace IRRender;

    constexpr std::int32_t kPerAxisEmpty = IRConstants::kPerAxisTrixelDistanceEmpty;
    constexpr std::uint32_t kCompactedBinding = 25;
    constexpr std::uint32_t kCellArgsBinding = 26;
    constexpr std::size_t kVisibleCountWord = 8 + 3;

    Texture2D colors{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::RGBA8};
    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};
    Texture2D entityIds{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::RG32UI};

    // Pair the scratch, seed every plane, and drain so the CPU scratch seed
    // below is not overwritten by the queued clear mirror.
    distances.bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    const std::int32_t seededDistance = 1234;
    device_->clearTexImage(&distances, 0, &seededDistance);
    const std::uint8_t seededColor[4] = {10, 20, 30, 40};
    colors.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, seededColor);
    const std::uint32_t seededId[2] = {7u, 9u};
    entityIds.clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, seededId);
    device_->finish();
    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr);
    auto *scratchWords = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchWords[i] = i;
    }

    // Every third cell is listed — more than one 256-cell group, out of order.
    std::vector<std::uint32_t> listed;
    for (int i = kTexelCount - 1; i >= 0; i -= 3) {
        listed.push_back(static_cast<std::uint32_t>(i));
    }
    std::vector<std::uint32_t> cellArgs(64, 0u);
    cellArgs[kVisibleCountWord] = static_cast<std::uint32_t>(listed.size());
    Buffer compacted{
        listed.data(),
        listed.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kCompactedBinding
    };
    Buffer args{
        cellArgs.data(),
        cellArgs.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kCellArgsBinding
    };

    const std::string clearPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_cell_clear.glsl";
    ShaderProgram clearProgram{std::vector{ShaderStage{clearPath.c_str(), ShaderType::COMPUTE}}};
    clearProgram.use();
    colors.bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
    entityIds.bindAsImage(2, TextureAccess::WRITE_ONLY, TextureFormat::RG32UI);
    distances.bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    compacted.bindBase(BufferTarget::SHADER_STORAGE, kCompactedBinding);
    args.bindBase(BufferTarget::SHADER_STORAGE, kCellArgsBinding);
    device_->dispatchCompute(static_cast<int>((listed.size() + 255) / 256), 1, 1);

    const std::vector<std::uint8_t> poison(kTexelCount * 8, 0xEE);
    Buffer colorSnap{poison.data(), kTexelCount * 4, BUFFER_STORAGE_DYNAMIC};
    Buffer distanceSnap{poison.data(), kTexelCount * 4, BUFFER_STORAGE_DYNAMIC};
    Buffer idSnap{poison.data(), kTexelCount * 8, BUFFER_STORAGE_DYNAMIC};
    snapshotClearTexture(colors, colorSnap, 4);
    snapshotClearTexture(distances, distanceSnap, 4);
    snapshotClearTexture(entityIds, idSnap, 8);
    device_->finish();

    std::vector<std::uint8_t> colorTexels(kTexelCount * 4);
    std::vector<std::int32_t> distanceTexels(kTexelCount);
    std::vector<std::uint32_t> idTexels(kTexelCount * 2);
    colorSnap.getSubData(0, colorTexels.size(), colorTexels.data());
    distanceSnap.getSubData(0, distanceTexels.size() * sizeof(std::int32_t), distanceTexels.data());
    idSnap.getSubData(0, idTexels.size() * sizeof(std::uint32_t), idTexels.data());

    std::vector<bool> isListed(kTexelCount, false);
    for (const std::uint32_t cell : listed) {
        isListed[cell] = true;
    }
    int wrong = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        const bool reset = isListed[static_cast<std::size_t>(i)];
        const std::uint8_t *rgba = &colorTexels[static_cast<std::size_t>(i) * 4];
        const bool colorOk = reset
                                 ? (rgba[0] | rgba[1] | rgba[2] | rgba[3]) == 0
                                 : rgba[0] == 10 && rgba[1] == 20 && rgba[2] == 30 && rgba[3] == 40;
        const std::uint32_t *id = &idTexels[static_cast<std::size_t>(i) * 2];
        const bool idOk = reset ? id[0] == 0u && id[1] == 0u : id[0] == 7u && id[1] == 9u;
        const bool distanceOk = distanceTexels[i] == (reset ? kPerAxisEmpty : seededDistance);
        const bool scratchOk = scratchWords[i] == (reset ? kPerAxisEmpty : i);
        if (!(colorOk && idOk && distanceOk && scratchOk)) {
            if (++wrong <= 4) {
                ADD_FAILURE() << "cell " << i << (reset ? " (listed)" : " (unlisted)")
                              << ": colour " << colorOk << " id " << idOk << " distance "
                              << distanceTexels[i] << " scratch " << scratchWords[i];
            }
        }
    }
    EXPECT_EQ(wrong, 0) << wrong << " / " << kTexelCount << " cells hold the wrong state.";
}

// RenderDevice::resolveImageAtomicScratch materializes the R32I
// image-atomic scratch buffer into the texture it mirrors, so a later
// sampler / access::read pass sees depth the atomic passes wrote. In the
// pipeline that is what carries the shadow-feeder ring into trixelDistances
// on Metal; here it is exercised directly against the scratch.
//
// An R32I texture pairs its scratch at whichever comes first, bindAsImage
// (MetalTexture2DImpl::bindImage) or clearTexImage — both route through
// ensureImageAtomicScratchBuffer. Binding FIRST is a precondition of this test,
// not incidental setup: it fixes the order so the clear's mirror seeds the
// sentinel baseline the CPU seed below then overwrites. The seed pattern is
// written straight into the scratch's shared-storage contents, standing in for
// the atomic-min writes the stage-1 dispatches perform.
TEST_F(MetalGpuComputeDispatchTest, ResolveImageAtomicScratchLandsScratchInTexture) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Pair the scratch, then clear the TEXTURE to the empty sentinel.
    //
    // The finish() is load-bearing, not tidiness. clearTexImage ENQUEUES two
    // blits — one into the texture, one mirroring the clear into the scratch —
    // and the CPU seed below writes shared-storage memory immediately. Without a
    // sync the GPU runs the mirror after the seed and overwrites the pattern
    // with sentinels, so the resolve faithfully copies sentinels back and the
    // assertion fails for a reason that has nothing to do with the resolve.
    // (Production never has this hazard: there the scratch is written by the
    // stage-1 atomics, so producer and consumer are both on the command buffer
    // in encoder order.)
    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    device_->clearTexImage(&distances, 0, &clearValue);
    device_->finish();

    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr) << "bindAsImage on an R32I texture must pair a scratch buffer.";

    // Distinguishable from both the clear sentinel (65535) and the -1/-2
    // readback seeds, and distinct per texel so a partial blit is visible.
    auto *scratchTexels = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchTexels[i] = i;
    }

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    device_->resolveImageAtomicScratch(&distances);

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t sentinelReads = 0; // the resolve never reached this texel.
    std::size_t wrongReads = 0;    // neither the seeded value nor the sentinel.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            ++sentinelReads;
        } else if (readback[i] != i) {
            ++wrongReads;
        }
    }
    EXPECT_EQ(sentinelReads, 0u)
        << sentinelReads << " / " << kTexelCount
        << " texels still read the clear sentinel — resolveImageAtomicScratch did not "
           "materialize the scratch into the texture (#2488).";
    EXPECT_EQ(wrongReads, 0u) << wrongReads
                              << " texels read back neither their seeded "
                                 "scratch value nor the clear sentinel.";
}

// Negative control for the test above, differing from it in exactly one line:
// no resolveImageAtomicScratch call. The texture must still read back as the
// clear sentinel despite the scratch holding the same pattern — i.e. the
// assertion above CAN fail, and it is the resolve that makes it pass rather
// than any incidental coupling between the scratch and the texture.
//
// It carries the same clear/seed finish() as its sibling for a specific reason:
// without it the clear's mirror blit wipes the seed, and this control passes
// because the scratch holds sentinels rather than because the resolve is
// absent — a green control that is blind to the property it exists to pin.
TEST_F(MetalGpuComputeDispatchTest, SeededScratchAloneDoesNotReachTheTexture) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    device_->clearTexImage(&distances, 0, &clearValue);
    device_->finish();

    auto *scratch =
        lookupImageAtomicScratchBuffer(static_cast<MTL::Texture *>(distances.getNativeTexture()));
    ASSERT_NE(scratch, nullptr) << "bindAsImage on an R32I texture must pair a scratch buffer.";

    auto *scratchTexels = static_cast<std::int32_t *>(scratch->contents());
    for (int i = 0; i < kTexelCount; ++i) {
        scratchTexels[i] = i;
    }

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    // No resolveImageAtomicScratch here — that is the whole control.

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t nonSentinel = 0;
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] != kEmptyDistanceEncoded) {
            ++nonSentinel;
        }
    }
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels read back a non-sentinel value with no resolve call — the sibling "
           "test's assertion would pass without resolveImageAtomicScratch doing anything.";
}

// First-tick arm: replays the PRODUCTION order (clear -> bind -> resolve),
// which is the reverse of the two tests above. They bind first, which pairs the
// scratch before clearTexImage runs, so the clear's mirror establishes the
// sentinel baseline they then assume — structurally unable to observe a canvas's
// very first tick. The tick orders it the other way round: the per-frame clear
// (clearCanvasAndDistances -> clearTexImage, system_voxel_to_trixel.hpp) runs
// well before stage 1's first bindAsImage on the distance texture.
//
// This differs from ClearedTextureReadsBackAsClearSentinel by exactly one line —
// the resolve call — so a failure here is attributable to the resolve reading a
// scratch the clear never seeded, and nothing else. A freshly created scratch is
// zero-filled (metal_runtime.cpp), and 0 encodes the NEAREST depth rather than
// "empty", so an unseeded resolve would stamp a solid surface across the whole
// canvas for that tick. What keeps it seeded is clearTexImage ensuring (not
// merely looking up) the scratch, which is what makes the "mirrors the clear
// unconditionally" claim at sun_shadow_constants.hpp hold on the first tick.
TEST_F(MetalGpuComputeDispatchTest, ResolveOnFirstTickLeavesTheClearSentinel) {
    using namespace IRRender;

    Texture2D distances{TextureKind::TEXTURE_2D, kTexDim, kTexDim, TextureFormat::R32I};

    // Production order: clear BEFORE any bindAsImage pairs a scratch.
    const std::int32_t clearValue = kEmptyDistanceEncoded;
    device_->clearTexImage(&distances, 0, &clearValue);

    // Stage 1's first image bind on this texture. No dispatch follows it here —
    // an atomic-min pass would only lower texels further, so the empty-canvas
    // case is the one that isolates the clear's own baseline.
    distances.bindAsImage(0, TextureAccess::READ_WRITE, TextureFormat::R32I);

    // No finish() anywhere in this test, deliberately: unlike its two siblings
    // there is no CPU seed to race, so every write is on the command buffer in
    // encoder order exactly as production has it.
    device_->resolveImageAtomicScratch(&distances);

    const std::vector<std::int32_t> outSeed(kTexelCount, -1);
    Buffer output{
        outSeed.data(),
        outSeed.size() * sizeof(std::int32_t),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        kOutputBinding
    };

    const std::string readPath = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_r32i_read.glsl";
    ShaderProgram readProgram{std::vector{ShaderStage{readPath.c_str(), ShaderType::COMPUTE}}};
    readProgram.use();
    distances.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
    output.bindBase(BufferTarget::SHADER_STORAGE, kOutputBinding);
    device_->dispatchCompute(kTexDim, kTexDim, 1);
    device_->finish();

    std::vector<std::int32_t> readback(kTexelCount, -2);
    output.getSubData(0, readback.size() * sizeof(std::int32_t), readback.data());

    std::size_t zeroReads = 0;   // the unseeded-scratch symptom: nearest depth.
    std::size_t nonSentinel = 0; // any other departure from the clear value.
    for (int i = 0; i < kTexelCount; ++i) {
        if (readback[i] == kEmptyDistanceEncoded) {
            continue;
        }
        ++nonSentinel;
        if (readback[i] == 0) {
            ++zeroReads;
        }
    }
    EXPECT_EQ(zeroReads, 0u)
        << zeroReads << " / " << kTexelCount
        << " texels read back 0 (nearest depth) after a first-tick resolve — the clear "
           "did not seed the scratch, so the resolve blitted a zero-filled buffer over "
           "the 65535 sentinel (#2488).";
    EXPECT_EQ(nonSentinel, 0u)
        << nonSentinel << " / " << kTexelCount
        << " texels departed from the clear sentinel after a resolve with no atomic "
           "pass in between.";
}

// Blend-state parity with GL: a draw honours enableBlending() /
// disableBlending() the way GL_BLEND does. Blending starts off, enabling it
// applies SourceAlpha / OneMinusSourceAlpha to RGB and alpha alike, and the
// matching disable turns it off again. The fractional-alpha source is the
// discriminator: an unblended draw writes it verbatim, a blended one mixes it
// into the seeded target. Blend state is baked into the Metal pipeline state,
// so this also proves the off and on variants are cached separately.
TEST_F(MetalGpuComputeDispatchTest, DrawBlendingFollowsDeviceToggle) {
    using namespace IRRender;
    constexpr int kTargetDim = 4;
    constexpr std::uint8_t kSource[4] = {255, 0, 0, 128};
    constexpr std::uint8_t kDestination[4] = {0, 0, 255, 255};
    // a = 128/255: rgb = src * a + dst * (1 - a), alpha = a * a + 1 * (1 - a).
    constexpr std::uint8_t kBlended[4] = {128, 0, 127, 191};

    Framebuffer target{
        IRMath::ivec2(kTargetDim),
        IRMath::ivec2(0),
        TextureFormat::RGBA8,
        TextureFormat::DEPTH24_STENCIL8
    };
    Texture2D source{TextureKind::TEXTURE_2D, kTargetDim, kTargetDim, TextureFormat::RGBA8};
    source.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, kSource);

    // The textured quad spans [-0.5, 0.5]; doubling it covers the whole target.
    FrameDataFramebuffer frameData{};
    frameData.mvpMatrix = IRMath::scale(IRMath::mat4(1.0f), IRMath::vec3(2.0f, 2.0f, 1.0f));
    Buffer frameDataBuffer{
        &frameData,
        sizeof(frameData),
        BUFFER_STORAGE_DYNAMIC,
        BufferTarget::UNIFORM,
        kBufferIndex_FramebufferFrameDataUniform
    };
    Buffer quadVertices{IRShapes2D::k2DQuadTextured, sizeof(IRShapes2D::k2DQuadTextured), 0};
    VertexLayout quad{&quadVertices, nullptr, 2, kAttrList2Float2};

    const std::string vertPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/v_framebuffer_to_screen.glsl";
    const std::string fragPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/f_framebuffer_to_screen.glsl";
    ShaderProgram program{std::vector{
        ShaderStage{vertPath.c_str(), ShaderType::VERTEX},
        ShaderStage{fragPath.c_str(), ShaderType::FRAGMENT}
    }};

    target.bind();
    program.use();
    quad.bind();
    source.bind(0);
    device_->setDepthTest(false);
    device_->setDepthWrite(false);

    const auto drawOverDestination = [&]() {
        device_->clearTexImage(&target.getTextureColor(), 0, kDestination);
        device_->drawArrays(DrawMode::TRIANGLES, 0, 6);
        device_->finish();
        std::vector<std::uint8_t> pixels(kTargetDim * kTargetDim * 4);
        target.getTextureColor().getSubImage2D(
            0,
            0,
            kTargetDim,
            kTargetDim,
            PixelDataFormat::RGBA,
            PixelDataType::UNSIGNED_BYTE,
            pixels.data()
        );
        return pixels;
    };
    // One unit of slack per channel absorbs blend-unit rounding.
    const auto expectEveryTexel = [](const std::vector<std::uint8_t> &pixels,
                                     const std::uint8_t (&expected)[4],
                                     const char *phase) {
        for (std::size_t byte = 0; byte < pixels.size(); ++byte) {
            ASSERT_LE(IRMath::abs(int(pixels[byte]) - int(expected[byte % 4])), 1)
                << phase << ": texel " << byte / 4 << " channel " << byte % 4 << " = "
                << int(pixels[byte]) << ", expected " << int(expected[byte % 4]);
        }
    };

    expectEveryTexel(drawOverDestination(), kSource, "default (blending off)");
    device_->enableBlending();
    expectEveryTexel(drawOverDestination(), kBlended, "after enableBlending");
    device_->disableBlending();
    expectEveryTexel(drawOverDestination(), kSource, "after disableBlending");

    device_->setDepthTest(true);
    device_->setDepthWrite(true);
    setActiveMetalPipeline(nullptr);
}

// The sun record pool's demand readback across a pool resize. A sample is
// handed back only once its submission completes, reads the storage generation
// its copy was encoded against, and is judged against that generation's
// capacity. Each property has an arm that breaks it and must read wrong.
TEST_F(MetalGpuComputeDispatchTest, SunRecordDemandReadsCompletedSamplesAcrossAPoolResize) {
    using namespace IRRender;
    using namespace IRPrefab::SunShadow;
    constexpr std::uint32_t kExhaustingDemand = 71470;
    constexpr std::uint32_t kGrownDemand = 90000;
    constexpr std::size_t kWord = sizeof(std::uint32_t);
    constexpr std::size_t kHeaderByte = std::size_t(kSourceFaceHeaderOffset) * kWord;
    const SourceFaceLayout grown{
        grownSourceFaceCapacity(kExhaustingDemand, kSourceFaceCapacity, kSourceFaceCapacityCeiling)
    };
    ASSERT_EQ(grown.capacity_, 131072u);
    Buffer exhaustingDemand{&kExhaustingDemand, kWord, BUFFER_STORAGE_NONE};
    Buffer grownDemand{&kGrownDemand, kWord, BUFFER_STORAGE_NONE};

    // Two frames in one uncommitted command buffer with the resize between
    // them, as applyRecordDemand grows the pool before the next frame's clear.
    // GPU-timeline copies stand in for each frame's producers.
    const auto recordTwoGenerations =
        [&](Buffer &pool, SourceFaceDemandRing &ring, bool sampleFirstFrameAfterResize) {
            device_->copyBufferSubData(&exhaustingDemand, 0, &pool, kHeaderByte, kWord);
            if (!sampleFirstFrameAfterResize) {
                ring.sample(&pool, kSourceFaceCapacity);
            }
            pool.resize(grown.bufferBytes());
            const std::uint32_t capacityWord = grown.capacity_;
            pool.subData(std::size_t(kSourceFaceCapacityOffset) * kWord, kWord, &capacityWord);
            if (sampleFirstFrameAfterResize) {
                ring.sample(&pool, kSourceFaceCapacity);
            }
            device_->copyBufferSubData(&grownDemand, 0, &pool, kHeaderByte, kWord);
            ring.sample(&pool, grown.capacity_);
        };
    const auto drain = [&](SourceFaceDemandRing &ring, std::uint64_t completed) {
        std::vector<SourceFaceDemandSample> samples;
        ring.drainCompleted(completed, [&](const SourceFaceDemandSample &sample) {
            samples.push_back(sample);
        });
        return samples;
    };

    {
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, false);
        EXPECT_TRUE(drain(ring, device_->completedSubmissionSerial()).empty())
            << "samples of the recording submission stay pending";
        device_->finish();
        const auto samples = drain(ring, device_->completedSubmissionSerial());
        ASSERT_EQ(samples.size(), 2u);
        EXPECT_EQ(samples[0].frame_, 1u);
        EXPECT_EQ(samples[0].requested_, kExhaustingDemand)
            << "the copy queued before the resize reads the old storage";
        EXPECT_EQ(samples[0].capacity_, kSourceFaceCapacity);
        EXPECT_TRUE(samples[0].exhausted());
        EXPECT_EQ(samples[1].frame_, 2u);
        EXPECT_EQ(samples[1].requested_, kGrownDemand);
        EXPECT_EQ(samples[1].capacity_, grown.capacity_);
        EXPECT_FALSE(samples[1].exhausted());
        // Judged against the live pool instead of its own generation, the
        // exhausted frame would read as served.
        EXPECT_LE(samples[0].requested_, grown.capacity_);
        std::uint32_t capacityWord = 0;
        pool.getSubData(std::size_t(kSourceFaceCapacityOffset) * kWord, kWord, &capacityWord);
        EXPECT_EQ(capacityWord, grown.capacity_);
        EXPECT_EQ(
            static_cast<MTL::Buffer *>(pool.getNativeBuffer())->length(),
            grown.bufferBytes()
        );
    }
    {
        // Early read: treating the recording submission as complete hands the
        // slots over before the GPU has written them.
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, false);
        const auto early = drain(ring, device_->submissionSerial());
        ASSERT_EQ(early.size(), 2u);
        EXPECT_NE(early[0].requested_, kExhaustingDemand);
        EXPECT_NE(early[1].requested_, kGrownDemand);
        device_->finish();
    }
    {
        // Wrong storage generation: the first frame's copy encoded against the
        // replacement storage misses the demand its producers wrote.
        Buffer pool{nullptr, kSourceFaceDefaultLayout.bufferBytes(), BUFFER_STORAGE_DYNAMIC};
        SourceFaceDemandRing ring;
        recordTwoGenerations(pool, ring, true);
        device_->finish();
        const auto samples = drain(ring, device_->completedSubmissionSerial());
        ASSERT_EQ(samples.size(), 2u);
        EXPECT_NE(samples[0].requested_, kExhaustingDemand);
        EXPECT_EQ(samples[1].requested_, kGrownDemand);
    }
}

} // namespace

#else // other backend (e.g. Vulkan)

// Keep a registered placeholder so the suite still appears (as skipped) rather
// than silently vanishing from the cross-backend test inventory.
TEST(GpuComputeDispatchTest, SkippedOnUnsupportedBackend) {
    GTEST_SKIP() << "Headless GPU compute test targets the OpenGL and Metal backends.";
}

#endif // IR_GRAPHICS_OPENGL / IR_GRAPHICS_METAL

#if defined(IR_GRAPHICS_OPENGL) || defined(IR_GRAPHICS_METAL)
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <array>
#include <cstring>
#include <memory>
#include <optional>

namespace {
#if defined(IR_GRAPHICS_METAL)
using PositionUploadTest = MetalGpuComputeDispatchTest;
#else
using PositionUploadTest = GpuComputeDispatchTest;
#endif

using CanvasBackingResizeTest = PositionUploadTest;

TEST_F(PositionUploadTest, CardinalOcclusionKeepsTiesPartialCoverageAndSubdivisionExtents) {
    using namespace IRRender;
    using namespace IRMath;
    constexpr int size = 512;
    constexpr int stride =
        IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>::kPerAxisSsboAlignBytes;
    Texture2D hiZ{TextureKind::TEXTURE_2D, size, size, TextureFormat::R32I};
    Texture2D fog{TextureKind::TEXTURE_2D, 1, 1, TextureFormat::RG32UI};
    const uvec2 revealed(255u, 1u);
    fog.clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &revealed);
    vec4 position(-1.5f, 2.25f, 10.0f, 1.0f);
    const std::array<std::uint32_t, 3> voxel{0xFFFFFFFFu, 0u, 0u};
    const std::uint32_t one = 1;
    Buffer positions(&position, sizeof(position), BUFFER_STORAGE_DYNAMIC);
    Buffer colors(voxel.data(), sizeof(voxel), BUFFER_STORAGE_DYNAMIC);
    Buffer active(&one, sizeof(one), BUFFER_STORAGE_DYNAMIC);
    Buffer chunks(&one, sizeof(one), BUFFER_STORAGE_DYNAMIC);
    Buffer compacted(nullptr, 64 * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    Buffer counts(nullptr, 2 * stride, BUFFER_STORAGE_DYNAMIC);
    FrameDataVoxelToCanvas frame{};
    frame.voxelCount_ = 1;
    frame.voxelDispatchGrid_ = ivec2(1);
    frame.trixelCanvasOffsetZ1_ = ivec2(size);
    frame.canvasSizePixels_ = ivec2(size * 2);
    frame.cullIsoMin_ = ivec2(-4096);
    frame.cullIsoMax_ = ivec2(4096);
    frame.visibleIsoBounds_ = ivec4(-4096, -4096, 4096, 4096);
    frame.feederSubCap_ = 1;
    frame.feederPassTailBase_ = 1;
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    const IRComponents::FrameDataFogObservers observers{};
    Buffer fogUniform(&observers, sizeof(observers), BUFFER_STORAGE_DYNAMIC);
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_voxel_visibility_compact.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    std::vector<std::int32_t> pixels(size * size);
    auto admitted = [&] {
        hiZ.subImage2D(
            0,
            0,
            size,
            size,
            PixelDataFormat::RED_INTEGER,
            PixelDataType::INT32,
            pixels.data()
        );
        uniform.subData(0, sizeof(frame), &frame);
        device()->fillBuffer(&counts, 2 * stride, 0);
        positions.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelPositions);
        colors.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SingleVoxelColors);
        active.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_VoxelActiveMask);
        chunks.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_ChunkVisibility);
        compacted.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_CompactedVoxelIndices);
        counts.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
        uniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        fogUniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FogObservers);
        fog.bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::RG32UI);
        hiZ.bindAsImage(1, TextureAccess::READ_ONLY, TextureFormat::R32I);
        program.use();
        device()->dispatchCompute(1, 1, 1);
        device()->memoryBarrier(BarrierType::ALL);
        device()->finish();
        VoxelIndirectDispatchParams result{};
        counts.getSubData(0, sizeof(result), &result);
        return result.visibleCount;
    };
    for (int mode : {0, 1, 2}) {
        for (int density : {1, 4, 16}) {
            for (int cardinal = 0; cardinal < 4; ++cardinal) {
                SCOPED_TRACE(
                    ::testing::Message()
                    << "mode=" << mode << " density=" << density << " cardinal=" << cardinal
                );
                frame.voxelRenderOptions_ = ivec2(mode, density);
                frame.rasterYaw_ = cardinal * kHalfPi;
                frame.trixelCanvasOffsetZ1_ = ivec2(size);
                const int scale = mode == 0 ? 1 : density;
                const ivec3 origin = rotateCardinalZ(
                    roundVec3HalfUp(vec3(position) * float(scale)),
                    static_cast<CardinalIndex>(cardinal)
                );
                const int nearest = pos3DtoDistance(origin) * kDepthEncodeShift;
                std::fill(pixels.begin(), pixels.end(), nearest - 16);
                frame.occlusionCullMipCount_ = 0;
                EXPECT_EQ(admitted(), 1u) << "disabled gate must retain the depth candidate";
                frame.occlusionCullMipCount_ = 1;
                EXPECT_EQ(admitted(), 0u) << "strictly hidden positive control must fire";
                std::fill(pixels.begin(), pixels.end(), nearest);
                EXPECT_EQ(admitted(), 1u) << "ties must remain eligible for winner election";
                std::fill(pixels.begin(), pixels.end(), nearest - 16);
                const std::array<ivec2, 4> offsets =
                    mode == 0
                        ? std::array<ivec2, 4>{ivec2(0), ivec2(2, 0), ivec2(0, 3), ivec2(2, 3)}
                        : std::array<ivec2, 4>{
                              ivec2(0),
                              ivec2(-scale, -scale),
                              ivec2(scale, -scale),
                              ivec2(0, 2 * scale)
                          };
                for (const auto offset : offsets) {
                    // Independent iso projections of the cell origin and three
                    // positive-axis face endpoints. Any uncovered endpoint must
                    // keep the source voxel, including the high-density reach.
                    const ivec2 texel = (ivec2(size) + pos3DtoPos2DIso(origin) + offset) / 2;
                    const int index = texel.y * size + texel.x;
                    ASSERT_GE(index, 0);
                    ASSERT_LT(index, static_cast<int>(pixels.size()));
                    pixels[index] = 65535;
                    EXPECT_EQ(admitted(), 1u);
                    pixels[index] = nearest - 16;
                }
                frame.trixelCanvasOffsetZ1_ = ivec2(-4096);
                EXPECT_EQ(admitted(), 1u) << "off-canvas hulls must not clamp to occluders";
            }
        }
    }
}

void expectEmptyCanvasDepth(const IRRender::Texture2D &texture) {
    const IRMath::uvec2 size = texture.getSize();
    std::vector<std::int32_t> pixels(std::size_t(size.x) * size.y, -1);
    IRRender::device()->memoryBarrier(IRRender::BarrierType::ALL);
    IRRender::device()->finish();
    texture.getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RED_INTEGER,
        IRRender::PixelDataType::INT32,
        pixels.data()
    );
    EXPECT_TRUE(
        std::all_of(
            pixels.begin(),
            pixels.end(),
            [](std::int32_t value) { return value == IRConstants::kTrixelDistanceMaxDistance; }
        )
    ) << "depth extent "
      << size.x << "x" << size.y;
}

TEST_F(CanvasBackingResizeTest, CardinalGrowthClearsBackingAndPreservesAncillaryResources) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{128};
    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(
        new Canvas(IRMath::ivec2(8)),
        destroyCanvas
    );
    canvas->renderedSubdivisions_ = 4;
    canvas->sampleLayout_ = TrixelSampleLayout::LOCAL_TRIANGLES;
    canvas->renderedSampleLayout_ = TrixelSampleLayout::SOURCE_FACES;
    canvas->renderedCellOffset_ = IRMath::vec3(0.25f, -0.5f, 0.75f);
    canvas->sourceFaceRotation_ = IRMath::vec4(0.0f, 0.0f, 0.6f, 0.8f);
    canvas->anyPerTrixelPriority_ = 1;
    const std::array<std::uint32_t, 4> sourceData{11, 22, 33, 44};
    canvas->sourceFaces_ =
        createResource<Buffer>(sourceData.data(), sizeof(sourceData), BUFFER_STORAGE_DYNAMIC);
    canvas->sourceFaceCapacity_ = 1;
    canvas->sourceFaceOrder_ =
        createResource<Buffer>(sourceData.data(), sizeof(sourceData), BUFFER_STORAGE_DYNAMIC);
    canvas->sourceFaceOrderCapacity_ = 4;
    const auto sourceFaces = canvas->sourceFaces_;
    const auto sourceOrder = canvas->sourceFaceOrder_;
    canvas->shapeGeometry_.prepareSampleOwners(IRMath::ivec2(8));
    const auto shapeOwners = canvas->shapeGeometry_.sampleOwners_;
    canvas->shapeGeometry_.frameData_.shapeCount = 1;
    canvas->shapeGeometry_.tileCount_ = 1;
    canvas->shapeGeometry_.publishSamples(true, 1);
    const std::int32_t occupied = 17;
    const std::vector<int> occupiedDistances(8 * 8, occupied);
    canvas->writeDistances(IRMath::ivec2(0), IRMath::ivec2(8), occupiedDistances.data());
    for (const auto &mip : canvas->hiZMips_) {
        mip.second->clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &occupied);
    }

    canvas->resizeBacking(IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->size_, IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->getTextureColors()->getSize(), IRMath::uvec2(32, 16));
    EXPECT_EQ(canvas->getTextureEntityIds()->getSize(), IRMath::uvec2(32, 16));
    expectEmptyCanvasDepth(*canvas->getTextureDistances());
    IRMath::uvec2 expectedMipSize(32, 16);
    for (const auto &mip : canvas->hiZMips_) {
        expectedMipSize = IRMath::max((expectedMipSize + IRMath::uvec2(1)) / 2u, IRMath::uvec2(1));
        EXPECT_EQ(mip.second->getSize(), expectedMipSize);
        expectEmptyCanvasDepth(*mip.second);
    }
    EXPECT_EQ(expectedMipSize, IRMath::uvec2(1));
    EXPECT_EQ(canvas->renderedSubdivisions_, 4);
    EXPECT_EQ(canvas->sampleLayout_, TrixelSampleLayout::LOCAL_TRIANGLES);
    EXPECT_EQ(canvas->renderedSampleLayout_, TrixelSampleLayout::SOURCE_FACES);
    EXPECT_EQ(canvas->renderedCellOffset_, IRMath::vec3(0.25f, -0.5f, 0.75f));
    EXPECT_EQ(canvas->sourceFaceRotation_, IRMath::vec4(0.0f, 0.0f, 0.6f, 0.8f));
    EXPECT_EQ(canvas->anyPerTrixelPriority_, 1);
    EXPECT_EQ(canvas->sourceFaces_, sourceFaces);
    EXPECT_EQ(canvas->sourceFaceOrder_, sourceOrder);
    EXPECT_EQ(canvas->sourceFaceCapacity_, 1u);
    EXPECT_EQ(canvas->sourceFaceOrderCapacity_, 4u);
    EXPECT_EQ(canvas->shapeGeometry_.sampleOwners_, shapeOwners);
    EXPECT_FALSE(canvas->shapeGeometry_.samplesValid());
    EXPECT_EQ(canvas->shapeGeometry_.ownerSize_, IRMath::ivec2(0));
    std::array<std::uint32_t, 4> sourceReadback{};
    sourceFaces.second->getSubData(0, sizeof(sourceReadback), sourceReadback.data());
    EXPECT_EQ(sourceReadback, sourceData);
    const auto colors = canvas->textureTriangleColors_;
    const int liveResources = resources.liveResourceCount();
    canvas->resizeBacking(IRMath::ivec2(32, 16));
    EXPECT_EQ(canvas->textureTriangleColors_, colors);
    EXPECT_EQ(resources.liveResourceCount(), liveResources);
    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
    EXPECT_EQ(resources.freeIdCount(), 128u);
}

TEST_F(CanvasBackingResizeTest, GlitchPresentationImagesSurviveOrdinaryCreationAndFollowBacking) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{32};
    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(
        new Canvas(IRMath::ivec2(8)),
        destroyCanvas
    );

    EXPECT_TRUE(canvas->ensureGlitchPresentationImages());
    const auto source = canvas->glitchSourceLitColors_;
    const auto overrides = canvas->glitchPresentationOverrides_;
    EXPECT_FALSE(canvas->ensureGlitchPresentationImages());
    EXPECT_EQ(canvas->glitchSourceLitColors_, source);
    EXPECT_EQ(canvas->glitchPresentationOverrides_, overrides);
    canvas->createGlitchImages();
    EXPECT_EQ(canvas->glitchSourceLitColors_, source);
    EXPECT_EQ(canvas->glitchPresentationOverrides_, overrides);
    EXPECT_TRUE(canvas->hasGlitchImages());
    EXPECT_TRUE(canvas->hasGlitchPresentationImages());

    canvas->resizeBacking(IRMath::ivec2(16, 12));
    EXPECT_FALSE(canvas->hasGlitchImages());
    EXPECT_FALSE(canvas->hasGlitchPresentationImages());
    EXPECT_TRUE(canvas->ensureGlitchPresentationImages());
    EXPECT_EQ(canvas->glitchSourceLitColors_.second->getSize(), IRMath::uvec2(16, 12));
    EXPECT_EQ(canvas->glitchPresentationOverrides_.second->getSize(), IRMath::uvec2(16, 12));

    IRSystem::System<IRSystem::LIGHTING_TO_TRIXEL> lighting;
    Canvas secondCanvas(IRMath::ivec2(8));
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 0u);
    lighting.ensureGlitchPresentationImages(secondCanvas);
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 1u);
    const auto secondSource = secondCanvas.glitchSourceLitColors_;
    const auto secondOverrides = secondCanvas.glitchPresentationOverrides_;
    lighting.ensureGlitchPresentationImages(secondCanvas);
    EXPECT_EQ(lighting.glitchPresentationImageCreationCount_, 1u);
    EXPECT_EQ(secondCanvas.glitchSourceLitColors_, secondSource);
    EXPECT_EQ(secondCanvas.glitchPresentationOverrides_, secondOverrides);
    secondCanvas.onDestroy();

    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
}

// The decoded bulk readers strip every carrier field from a full 64-bit id:
// a non-square RG32UI plane seeded with ids whose masked high word is nonzero
// and carrier flags set reads back, per texel, as the seeded id on both the
// main canvas and a per-axis canvas — and as readEntityIdAt — while the raw
// reader still exposes the flags.
TEST_F(CanvasBackingResizeTest, DecodedEntityIdReadersStripCarrierFieldsFromFullIds) {
    using namespace IRRender;
    using Canvas = IRComponents::C_TriangleCanvasTextures;
    RenderingResourceManager resources{32};
    const IRMath::ivec2 size{5, 3};
    const std::uint32_t flags = kEntityIdFogBodyMaskInHighWord | kEntityIdCutFaceMaskInHighWord |
                                (1u << kEntityIdPriorityShiftInHighWord);
    std::vector<IREntity::EntityId> seeded;
    std::vector<IRMath::uvec2> carriers;
    for (int i = 0; i < size.x * size.y; ++i) {
        const IREntity::EntityId id = (IREntity::EntityId{0x2u + (i % 3u)} << 32) | (0x100u + i);
        seeded.push_back(id);
        carriers.emplace_back(
            static_cast<std::uint32_t>(id),
            static_cast<std::uint32_t>(id >> 32) | (i % 2 == 0 ? flags : 0u)
        );
    }
    ASSERT_NE(static_cast<std::uint32_t>(seeded.front() >> 32) & kEntityIdHighWordMask, 0u);

    const auto destroyCanvas = [](Canvas *canvas) {
        canvas->onDestroy();
        delete canvas;
    };
    std::unique_ptr<Canvas, decltype(destroyCanvas)> canvas(new Canvas(size), destroyCanvas);
    canvas->textureTriangleEntityIds_.second->subImage2D(
        0,
        0,
        size.x,
        size.y,
        PixelDataFormat::RG_INTEGER,
        PixelDataType::UINT32,
        carriers.data()
    );
    IRComponents::PerAxisCanvasStore::AxisTextures axis;
    axis.entityIds_ = IRComponents::detail::makeCanvasEntityIdTexture(size);
    axis.entityIds_.second->subImage2D(
        0,
        0,
        size.x,
        size.y,
        PixelDataFormat::RG_INTEGER,
        PixelDataType::UINT32,
        carriers.data()
    );
    device()->finish();

    std::vector<IREntity::EntityId> ids;
    std::vector<IRMath::uvec2> raw;
    std::vector<IREntity::EntityId> axisIds;
    canvas->readEntityIds(ids);
    canvas->readEntityIdCarriers(raw);
    axis.readEntityIds(size, axisIds);
    ASSERT_EQ(ids.size(), seeded.size());
    ASSERT_EQ(raw.size(), seeded.size());
    ASSERT_EQ(axisIds.size(), seeded.size());
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * size.x + x;
            EXPECT_EQ(ids[i], seeded[i]) << x << "," << y;
            EXPECT_EQ(ids[i], canvas->readEntityIdAt(IRMath::ivec2(x, y))) << x << "," << y;
            EXPECT_EQ(axisIds[i], seeded[i]) << x << "," << y;
            EXPECT_EQ(raw[i], carriers[i]) << x << "," << y;
        }
    }
    EXPECT_EQ(raw.front().y & flags, flags);

    destroyResource<Texture2D>(axis.entityIds_.first);
    canvas.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
}

TEST_F(CanvasBackingResizeTest, ResolveGrowthAndParkedResumePreserveFaceStoreAndScratch) {
    using namespace IRRender;
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    RenderingResourceManager resources{128};
    struct PoolEdgeRestore {
        int previous_ = VoxelPoolConfig::getEdge();
        ~PoolEdgeRestore() {
            VoxelPoolConfig::setSize(previous_);
        }
    } restorePool;
    VoxelPoolConfig::setSize(8);
    const auto destroyAxes = [](Axes *axes) {
        axes->onDestroy();
        delete axes;
    };
    std::unique_ptr<Axes, decltype(destroyAxes)> axes(new Axes, destroyAxes);
    axes->allocate(IRMath::ivec2(8, 16), IRMath::ivec2(8));
    for (auto &axis : axes->axes_) {
        axis.createGlitchScratch(axes->size_);
        axis.createGlitchHistory(axes->size_);
    }
    axes->createGlitchWorklist();
    const auto faceTextures = axes->axes_;
    const auto winners = axes->winnerIds_;
    const auto voxelEntityIds = axes->voxelEntityIds_;
    const auto compacted = axes->cellCompacted_;
    const auto indirect = axes->cellIndirect_;
    const auto glitchFlags = axes->glitchTileFlags_;
    const auto glitchList = axes->glitchTileList_;
    const auto glitchArgs = axes->glitchTileArgs_;
    const auto glitchGrid = axes->glitchTileGrid_;
    const int glitchStride = axes->glitchTileRegionStride_;
    const auto layout = axes->overflowScratchLayout();
    const int liveResources = resources.liveResourceCount();
    const std::uint32_t scratchValue = 0x12345678u;
    winners.second->subData(0, sizeof(scratchValue), &scratchValue);
    const std::array<std::uint32_t, 4> mainIds{13u, 1u, 17u, 2u};
    Buffer sharedIds(mainIds.data(), sizeof(mainIds), BUFFER_STORAGE_DYNAMIC);
    device()->copyBufferSubData(&sharedIds, 0, voxelEntityIds.second, 0, sizeof(mainIds));
    const std::array<std::uint32_t, 4> privateIds{91u, 3u, 97u, 4u};
    sharedIds.subData(0, sizeof(privateIds), privateIds.data());
    device()->finish();
    const auto expectRetainedFaces = [&] {
        for (int axis = 0; axis < Axes::kAxisCount; ++axis) {
            EXPECT_EQ(axes->axes_[axis].colors_, faceTextures[axis].colors_);
            EXPECT_EQ(axes->axes_[axis].distances_, faceTextures[axis].distances_);
            EXPECT_EQ(axes->axes_[axis].entityIds_, faceTextures[axis].entityIds_);
            EXPECT_EQ(axes->axes_[axis].ao_, faceTextures[axis].ao_);
            EXPECT_EQ(axes->axes_[axis].sunShadow_, faceTextures[axis].sunShadow_);
            EXPECT_EQ(
                axes->axes_[axis].glitchScratchColors_,
                faceTextures[axis].glitchScratchColors_
            );
            EXPECT_EQ(
                axes->axes_[axis].glitchHistoryColors_,
                faceTextures[axis].glitchHistoryColors_
            );
            EXPECT_EQ(
                axes->axes_[axis].glitchHistoryEntityIds_,
                faceTextures[axis].glitchHistoryEntityIds_
            );
        }
        EXPECT_EQ(axes->winnerIds_, winners);
        EXPECT_EQ(axes->voxelEntityIds_, voxelEntityIds);
        std::array<std::uint32_t, 4> retainedIds{};
        axes->voxelEntityIds_.second->getSubData(0, sizeof(retainedIds), retainedIds.data());
        EXPECT_EQ(retainedIds, mainIds);
        EXPECT_EQ(axes->cellCompacted_, compacted);
        EXPECT_EQ(axes->cellIndirect_, indirect);
        EXPECT_EQ(axes->glitchTileFlags_, glitchFlags);
        EXPECT_EQ(axes->glitchTileList_, glitchList);
        EXPECT_EQ(axes->glitchTileArgs_, glitchArgs);
        EXPECT_EQ(axes->glitchTileGrid_, glitchGrid);
        EXPECT_EQ(axes->glitchTileRegionStride_, glitchStride);
        EXPECT_EQ(axes->overflowScratchLayout(), layout);
        EXPECT_EQ(resources.liveResourceCount(), liveResources);
        std::uint32_t scratchReadback = 0;
        winners.second->getSubData(0, sizeof(scratchReadback), &scratchReadback);
        EXPECT_EQ(scratchReadback, scratchValue);
    };
    for (IRMath::ivec2 target : {IRMath::ivec2(16), IRMath::ivec2(32, 16)}) {
        if (target.x == 32) {
            axes->park();
            EXPECT_FALSE(axes->isAllocated());
            EXPECT_TRUE(axes->hasParked());
            axes->unpark();
        }
        const std::int32_t occupied = 17;
        axes->resolveDepth_.second
            ->clear(PixelDataFormat::RED_INTEGER, PixelDataType::INT32, &occupied);
        axes->resizeResolveDepth(target);
        EXPECT_EQ(axes->mainSize_, target);
        EXPECT_EQ(axes->resolveDepth_.second->getSize(), IRMath::uvec2(target));
        expectEmptyCanvasDepth(*axes->resolveDepth_.second);
        expectRetainedFaces();
        const auto resolve = axes->resolveDepth_;
        axes->resizeResolveDepth(target);
        EXPECT_EQ(axes->resolveDepth_, resolve);
    }
    axes.reset();
    EXPECT_EQ(resources.liveResourceCount(), 0);
    EXPECT_EQ(resources.freeIdCount(), 128u);
}

TEST_F(PositionUploadTest, FramebufferEntityIdsAllocateLazilyAndClearIndependently) {
    using namespace IRRender;
    Framebuffer target{
        IRMath::ivec2(4),
        IRMath::ivec2(2),
        TextureFormat::RGBA8,
        TextureFormat::DEPTH24_STENCIL8
    };
    EXPECT_THROW(target.getTextureEntityIds(), std::runtime_error);
    EXPECT_THROW(target.clearEntityIds(), std::runtime_error);
    target.bindWithEntityIds();
    EXPECT_EQ(target.getTextureEntityIds().getSize(), IRMath::uvec2(6));
    const IRMath::uvec2 owner(17u, 29u);
    const std::uint8_t color[4]{31, 63, 127, 255};
    target.getTextureColorForWrite()
        .clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, color);
    target.getTextureEntityIds().clear(PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &owner);
    target.clearEntityIds();
    target.bind();
    device()->finish();
    IRMath::uvec2 actual(1);
    target.getTextureEntityIds()
        .getSubImage2D(0, 0, 1, 1, PixelDataFormat::RG_INTEGER, PixelDataType::UINT32, &actual);
    EXPECT_EQ(actual, IRMath::uvec2(0));
    std::array<std::uint8_t, 4> actualColor{};
    target.getTextureColor().getSubImage2D(
        0,
        0,
        1,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        actualColor.data()
    );
    EXPECT_EQ(actualColor, (std::array<std::uint8_t, 4>{31, 63, 127, 255}));
    target.unbind();
}

TEST_F(PositionUploadTest, OverflowSortHandlesFirstPopulationAndCountTransitions) {
    using namespace IRRender;
    using Axes = IRComponents::C_PerAxisTrixelCanvases;
    constexpr std::uint32_t cap = 1u << 19;
    const auto layout = Axes::scratchLayoutFor(64, static_cast<int>(cap));
    const std::uint32_t ctrl = static_cast<std::uint32_t>(layout.y);
    const std::uint32_t entries = static_cast<std::uint32_t>(layout.z);
    using Record = std::array<std::uint32_t, kFaceSortRecordWords>;
    std::vector<std::uint32_t> words(entries + cap * kFaceSortRecordWords, 0xA5A5A5A5u);
    Buffer scratch(words.data(), words.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    FrameDataVoxelToCanvas frame{};
    frame.overflowScratchLayout_ = layout;
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    constexpr std::uint32_t argsUints =
        Axes::kOverflowSortCommandCount * Axes::kOverflowSortCommandUints;
    std::vector<std::uint32_t> argsWords(argsUints, 0xA5A5A5A5u);
    Buffer args(argsWords.data(), argsWords.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_overflow_sort.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    const auto recordLess = [](const Record &a, const Record &b) {
        if (a[0] != b[0])
            return a[0] < b[0];
        if (a[2] != b[2])
            return a[2] < b[2];
        if (a[1] != b[1])
            return a[1] < b[1];
        return a[3] < b[3];
    };
    struct SortCase {
        std::uint32_t count;
        std::uint32_t admittedChunks;
        std::uint32_t liveVoxels;
    };
    for (const SortCase sortCase : {
             SortCase{0u, 0u, 0u},
             SortCase{1024u, 4u, 1024u},
             SortCase{4097u, 6u, 1366u},
             SortCase{12291u, 17u, 4097u},
             SortCase{1u, 1u, 1u},
             SortCase{0u, 1u, 1u},
             SortCase{262145u, 342u, 87382u},
         }) {
        const std::uint32_t count = sortCase.count;
        SCOPED_TRACE(
            ::testing::Message() << "count=" << count << " admittedChunks="
                                 << sortCase.admittedChunks << " liveVoxels=" << sortCase.liveVoxels
        );
        words[ctrl + 1] = count;
        std::vector<Record> expected;
        expected.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            Record record{
                (i / 4u) % 37u,
                ((i / 4u) * 97u) % 65521u,
                ((i / 4u) * 41u) % 101u,
                count - i
            };
            expected.push_back(record);
            for (std::uint32_t word = 0; word < kFaceSortRecordWords; ++word)
                words[entries + i * kFaceSortRecordWords + word] = record[word];
        }
        std::sort(expected.begin(), expected.end(), recordLess);
        scratch.subData(0, words.size() * sizeof(std::uint32_t), words.data());
        args.subData(0, argsWords.size() * sizeof(std::uint32_t), argsWords.data());
        scratch.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisResolveScratch);
        args.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_IndirectDispatchParams);
        uniform.bindBase(BufferTarget::UNIFORM, kBufferIndex_FrameDataVoxelToCanvas);
        program.use();
        auto step = [&](int mode,
                        std::uint32_t k,
                        std::uint32_t lo,
                        std::uint32_t hi,
                        std::uint32_t command) {
            frame.overflowSortStep_ = IRMath::ivec4(mode, k, lo, hi);
            uniform.subData(0, sizeof(frame), &frame);
            const auto offset =
                static_cast<std::ptrdiff_t>(command * Axes::kOverflowSortCommandUints) *
                sizeof(std::uint32_t);
#if defined(IR_GRAPHICS_METAL)
            if (mode == 3)
                device_->dispatchCompute(1, 1, 1);
            else
                device_->dispatchComputeIndirect(&args, offset);
            device_->memoryBarrier(BarrierType::SHADER_STORAGE);
            device_->memoryBarrier(BarrierType::COMMAND);
#else
            if (mode == 3)
                ENG_API->glDispatchCompute(1, 1, 1);
            else {
                ENG_API->glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, args.getHandle());
                ENG_API->glDispatchComputeIndirect(offset);
            }
            ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
#endif
        };
        const auto entryBound = IRSystem::detail::overflowSortEntryBound(
            sortCase.admittedChunks,
            sortCase.liveVoxels,
            cap
        );
        const auto dispatchSpan = IRSystem::detail::overflowSortDispatchSpan(entryBound, cap);
        EXPECT_GE(entryBound, count);
        IRSystem::detail::forEachOverflowSortStep(
            dispatchSpan,
            [&](int mode,
                std::uint32_t k,
                std::uint32_t pLo,
                std::uint32_t pHi,
                std::uint32_t commandIndex) { step(mode, k, pLo, pHi, commandIndex); }
        );
        EXPECT_GE(dispatchSpan, count);
#if defined(IR_GRAPHICS_METAL)
        device_->finish();
#else
        ENG_API->glFinish();
#endif
        std::vector<std::uint32_t> actual(words.size());
        scratch.getSubData(0, actual.size() * sizeof(std::uint32_t), actual.data());
        std::vector<Record> observed;
        observed.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            Record record{};
            for (std::uint32_t word = 0; word < kFaceSortRecordWords; ++word) {
                record[word] = actual[entries + i * kFaceSortRecordWords + word];
            }
            observed.push_back(record);
        }
        EXPECT_EQ(observed, expected);
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(entries - ctrl); ++i)
            EXPECT_EQ(actual[ctrl + i], words[ctrl + i]);
        std::vector<std::uint32_t> grids(argsUints);
        args.getSubData(0, grids.size() * sizeof(std::uint32_t), grids.data());
        EXPECT_LE(grids[0], 1024u);
        EXPECT_EQ(grids[1] == 0, count == 0);
        if (count == 262145u)
            EXPECT_EQ(grids[1], 2u);
        if (count == 0) {
            for (std::uint32_t command = 0; command < Axes::kOverflowSortCommandCount; ++command)
                EXPECT_EQ(grids[command * Axes::kOverflowSortCommandUints + 1], 0u);
        }
    }
}

TEST(OverflowSortBoundTest, UsesAdmittedVoxelSlotsAndClampsToLiveCountAndCapacity) {
    constexpr std::uint32_t cap = 1u << 23;
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(0u, 0u, cap), 0u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(1u, 1u, cap), 3u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(1u, 256u, cap), 768u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(2u, 257u, cap), 771u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(8u, 17u, cap), 51u);
    EXPECT_EQ(IRSystem::detail::overflowSortEntryBound(8u, 2048u, 4096u), 4096u);
}

TEST_F(PositionUploadTest, OverflowLightingDispatchUsesCurrentCountAndPreservesDrawArguments) {
    using namespace IRRender;
    const std::string path =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_per_axis_cell_finalize.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    struct Case {
        std::uint32_t count;
        std::uint32_t groupsX;
        std::uint32_t groupsY;
    };
    // Nonempty-to-empty and X-to-Y spill transitions must overwrite stale args.
    const Case cases[] = {
        {8388608, 1024, 128},
        {0, 1, 0},
        {1, 1, 1},
        {64, 1, 1},
        {65, 2, 1},
        {65536, 1024, 1},
        {65537, 1024, 2},
        {0, 1, 0}
    };
    constexpr std::size_t stride = kPerAxisCellIndirectStrideBytes / sizeof(std::uint32_t);
    std::vector<std::uint32_t> expected(stride * 3, 0xA5A5A5A5u);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        expected[axis * stride + 1] = static_cast<std::uint32_t>(axis * 257);
    }
    Buffer indirect(
        expected.data(),
        expected.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC
    );
    std::vector<std::uint32_t> control(stride * 2, 0xDEADBEEFu);
    Buffer scratch(control.data(), control.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    for (const auto &entry : cases) {
        SCOPED_TRACE(entry.count);
        control[stride + 1] = entry.count;
        scratch.subData(0, control.size() * sizeof(std::uint32_t), control.data());
        scratch.bindRange(
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_PerAxisResolveScratch,
            kPerAxisCellIndirectStrideBytes,
            kPerAxisCellIndirectStrideBytes
        );
        indirect.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_PerAxisCellIndirect);
        program.use();
#if defined(IR_GRAPHICS_METAL)
        device_->dispatchCompute(3, 1, 1);
        device_->finish();
#else
        ENG_API->glDispatchCompute(3, 1, 1);
        ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
        ENG_API->glFinish();
#endif
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto base =
                axis * stride + kPerAxisCellDispatchArgsOffsetBytes / sizeof(std::uint32_t);
            expected[base] = axis == 0 ? 1 : static_cast<std::uint32_t>(axis + 1);
            expected[base + 1] = axis == 0 ? 0 : 1;
            expected[base + 2] = 1;
            expected[base + 3] = static_cast<std::uint32_t>(axis * 257);
        }
        const auto base = kOverflowLightingDispatchArgsOffsetBytes / sizeof(std::uint32_t);
        expected[base] = entry.groupsX;
        expected[base + 1] = entry.groupsY;
        expected[base + 2] = 1;
        expected[base + 3] = entry.count;
        std::vector<std::uint32_t> actual(expected.size());
        indirect.getSubData(0, actual.size() * sizeof(std::uint32_t), actual.data());
        EXPECT_EQ(actual, expected);
        std::vector<std::uint32_t> actualControl(control.size());
        scratch.getSubData(0, actualControl.size() * sizeof(std::uint32_t), actualControl.data());
        EXPECT_EQ(actualControl, control);
    }
}

TEST_F(PositionUploadTest, ScatterCellTieCodesSurviveDepthQuantization) {
    using namespace IRRender;
    const std::uint32_t bands[] = {0u, 1u, 131071u, 262143u, 262144u, 262145u, 524286u, 524287u};
    std::vector<float> values(128, -1.0f);
    Buffer output{
        values.data(),
        values.size() * sizeof(float),
        BUFFER_STORAGE_NONE,
        BufferTarget::SHADER_STORAGE,
        0
    };
    const std::string path = std::string(IR_TEST_GPU_SHADER_DIR) + "/c_scatter_depth_probe.glsl";
    ShaderProgram program{std::vector{ShaderStage{path.c_str(), ShaderType::COMPUTE}}};
    program.use();
    output.bindBase(BufferTarget::SHADER_STORAGE, 0);
#if defined(IR_GRAPHICS_METAL)
    device_->dispatchCompute(128, 1, 1);
    device_->finish();
#else
    ENG_API->glDispatchCompute(128, 1, 1);
    ENG_API->glMemoryBarrier(GL_ALL_BARRIER_BITS);
    ENG_API->glFinish();
#endif
    output.getSubData(0, values.size() * sizeof(float), values.data());
    for (std::uint32_t i = 0; i < values.size(); ++i) {
        // Each cell-tie step spans two D24 codes; odd codes are unused.
        const std::uint32_t expected = bands[i >> 4u] * 32u + (i & 15u) * 2u;
        ASSERT_GE(values[i], 0.0f);
        ASSERT_LE(values[i], 1.0f);
        const auto depth24 = static_cast<std::uint32_t>(double(values[i]) * 16777215.0 + 0.5);
        EXPECT_EQ(depth24, expected) << "code " << expected;
        if (i != 0) {
            EXPECT_GT(values[i], values[i - 1]) << "float depth code " << expected;
        }
    }
    EXPECT_EQ(values.front(), 0.0f);
    EXPECT_EQ(values.back(), 1.0f - 1.0f / 16777216.0f);
}

// Disjoint single-slot ranges, every other slot from 0, until the position
// queue saturates: repeats and touching ranges coalesce, so only this many
// disjoint ranges can. The pool needs `kSaturatingSlots` of capacity.
constexpr std::size_t kSaturatingSlots =
    2 * (IRComponents::C_VoxelPool::kMaxPendingPositionRanges + 1);
void saturatePositionQueue(IRComponents::C_VoxelPool &pool) {
    for (std::size_t i = 0; !pool.positionRangesSaturated(); i += 2) {
        pool.queuePositionRange(i, 1);
    }
}

// Slots whose bit is set in `gpuMask` are GPU-transform-owned. A saturated
// queue takes the static-scan path; otherwise every static slot is queued on
// its own, so GPU-owned slots split the pending batch into disjoint runs. A
// queued GPU fill stands in for the transform prepass, and a snapshot copied
// from the buffer before the flush must keep the pre-upload contents. The fill
// byte is nonzero so it cannot pass for a fresh allocation's zeroed memory.
void expectPositionFlushPreservesGpuOwnedSlots(
    bool saturate, bool queuedGpuWrite, unsigned gpuMask
) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::size_t slotCount = 8;
    // Saturation needs a pool wide enough for that many disjoint ranges; the
    // first `slotCount` slots carry the GPU mask and are the ones compared.
    const std::size_t poolSlots = saturate ? kSaturatingSlots : slotCount;
    const std::size_t bytes = poolSlots * sizeof(VoxelGpuPosition);
    constexpr std::uint8_t kGpuFill = 0x11;
    VoxelGpuPosition gpuFilled;
    std::memset(&gpuFilled, kGpuFill, sizeof(gpuFilled));
    C_VoxelPool pool(ivec3(static_cast<int>(poolSlots), 1, 1));
    pool.allocateVoxels(poolSlots);
    std::vector<VoxelGpuPosition> seeded(poolSlots, {vec3(-99.0f), 0.0f});
    for (std::size_t i = 0; i < slotCount; ++i) {
        pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
        pool.setTransformIndexForRange(i, 1, (gpuMask & (1u << i)) ? 0u : kVoxelTransformStatic);
    }
    pool.clearPendingPositionRanges();
    Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
    if (saturate) {
        saturatePositionQueue(pool);
        ASSERT_TRUE(pool.positionRangesSaturated());
    } else {
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (!(gpuMask & (1u << i))) {
                pool.queuePositionRange(i, 1);
            }
        }
    }
#if defined(IR_GRAPHICS_METAL)
    const std::vector<VoxelGpuPosition> snapshotSeed(poolSlots, {vec3(-7.0f), 0.0f});
    Buffer snapshot(snapshotSeed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
    if (queuedGpuWrite) {
        device()->fillBuffer(&positions, bytes, kGpuFill);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(positions.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            bytes
        );
        blit->endEncoding();
    }
#endif
    std::vector<BufferUploadRange> scratch;
    IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
#if defined(IR_GRAPHICS_METAL)
    device()->finish();
#endif
    std::vector<VoxelGpuPosition> result(poolSlots);
    positions.getSubData(0, bytes, result.data());
    for (std::size_t i = 0; i < slotCount; ++i) {
        const vec3 expected = (gpuMask & (1u << i))
                                  ? (queuedGpuWrite ? gpuFilled.pos_ : seeded[i].pos_)
                                  : pool.getPositionGlobals()[i].pos_;
        EXPECT_EQ(result[i].pos_, expected) << "slot " << i;
    }
#if defined(IR_GRAPHICS_METAL)
    if (queuedGpuWrite) {
        snapshot.getSubData(0, bytes, result.data());
        for (std::size_t i = 0; i < slotCount; ++i) {
            EXPECT_EQ(result[i].pos_, gpuFilled.pos_) << "snapshot slot " << i;
        }
    }
#endif
    EXPECT_TRUE(pool.getPendingPositionRanges().empty());
    EXPECT_TRUE(scratch.empty());
}

#if defined(IR_GRAPHICS_METAL)
const std::vector<bool> kQueuedGpuWriteModes{false, true};
#else
const std::vector<bool> kQueuedGpuWriteModes{false};
#endif
constexpr std::array<unsigned, 5> kGpuOwnedMasks{0u, 0x0Au, 0x55u, 0xAAu, 0xFFu};

TEST_F(PositionUploadTest, SaturatedQueuePreservesGpuOwnedPositions) {
    for (const bool queuedGpuWrite : kQueuedGpuWriteModes) {
        SCOPED_TRACE(queuedGpuWrite);
        for (const unsigned gpuMask : kGpuOwnedMasks) {
            SCOPED_TRACE(gpuMask);
            expectPositionFlushPreservesGpuOwnedSlots(true, queuedGpuWrite, gpuMask);
        }
    }
}

// The mostly-static million's shape: one single-voxel range per moving cell,
// scattered through a pool of settled cells. The flush submits those slots and
// nothing else: no fallback to a whole CPU-pool upload.
TEST_F(PositionUploadTest, TenThousandDisjointRangesSubmitOnlyTheirSlots) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::size_t kMoving = 10000;
    constexpr std::size_t kStride = 4;
    constexpr std::size_t slotCount = kMoving * kStride;
    constexpr std::size_t bytes = slotCount * sizeof(VoxelGpuPosition);
    C_VoxelPool pool(ivec3(static_cast<int>(slotCount), 1, 1));
    pool.allocateVoxels(slotCount);
    for (std::size_t i = 0; i < slotCount; ++i) {
        pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
    }
    pool.clearPendingPositionRanges();
    // Two catch-up updates queue every moving cell before the flush.
    for (int update = 0; update < 2; ++update) {
        for (std::size_t cell = 0; cell < kMoving; ++cell) {
            pool.queuePositionRange(cell * kStride, 1);
        }
    }
    ASSERT_FALSE(pool.positionRangesSaturated());

    const std::vector<VoxelGpuPosition> seeded(slotCount, {vec3(-99.0f), 0.0f});
    Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
    std::vector<BufferUploadRange> scratch;
    RenderRunWitness &witness = renderRunWitness();
    const std::uint64_t bytesBefore = witness.framePositionBytes_;
    IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
    EXPECT_EQ(witness.framePositionBytes_ - bytesBefore, kMoving * sizeof(VoxelGpuPosition));
    witness.framePositionBytes_ = bytesBefore;
#if defined(IR_GRAPHICS_METAL)
    device_->finish();
#endif
    std::vector<VoxelGpuPosition> result(slotCount);
    positions.getSubData(0, bytes, result.data());
    for (std::size_t i = 0; i < slotCount; ++i) {
        const vec3 expected = i % kStride == 0 ? pool.getPositionGlobals()[i].pos_ : vec3(-99.0f);
        ASSERT_EQ(result[i].pos_, expected) << "slot " << i;
    }
    EXPECT_TRUE(pool.getPendingPositionRanges().empty());
}

TEST_F(PositionUploadTest, PendingBatchPreservesGpuOwnedGaps) {
    for (const bool queuedGpuWrite : kQueuedGpuWriteModes) {
        SCOPED_TRACE(queuedGpuWrite);
        for (const unsigned gpuMask : kGpuOwnedMasks) {
            SCOPED_TRACE(gpuMask);
            expectPositionFlushPreservesGpuOwnedSlots(false, queuedGpuWrite, gpuMask);
        }
    }
}

TEST_F(PositionUploadTest, SparseRangesUpdateSpansAndKeepGaps) {
    using namespace IRRender;
    constexpr std::uint32_t kSeed = 0xA5A5A5A5u;
    const std::array<std::uint32_t, 2> first{1u, 2u};
    const std::uint32_t second = 3u;
    const std::array<std::uint32_t, 3> third{4u, 5u, 6u};
    const std::array<BufferUploadRange, 3> ranges{
        BufferUploadRange{1 * sizeof(std::uint32_t), sizeof(first), first.data()},
        BufferUploadRange{5 * sizeof(std::uint32_t), sizeof(second), &second},
        BufferUploadRange{12 * sizeof(std::uint32_t), sizeof(third), third.data()},
    };
    std::vector<std::uint32_t> expected(16, kSeed);
    std::copy(first.begin(), first.end(), expected.begin() + 1);
    expected[5] = second;
    std::copy(third.begin(), third.end(), expected.begin() + 12);

    const std::vector<std::uint32_t> seed(16, kSeed);
    Buffer buffer(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    buffer.subDataRanges(ranges);
#if defined(IR_GRAPHICS_METAL)
    device_->finish();
#endif
    std::vector<std::uint32_t> readback(seed.size());
    buffer.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
    EXPECT_EQ(readback, expected);
}

#if defined(IR_GRAPHICS_METAL)
TEST_F(PositionUploadTest, ConsecutivePartialUploadsPreserveGpuWritesAndOldSnapshots) {
    using namespace IRRender;
    for (const bool reverse : {false, true}) {
        std::vector<std::uint32_t> seed(4, 0u);
        Buffer positions(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
        Buffer snapshot(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&positions, seed.size() * sizeof(std::uint32_t), 0x11);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(positions.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            seed.size() * sizeof(std::uint32_t)
        );
        blit->endEncoding();
        const std::uint32_t first = 0x22222222;
        const std::uint32_t second = 0x33333333;
        if (reverse) {
            positions.subData(2 * sizeof(std::uint32_t), sizeof(second), &second);
            positions.subData(sizeof(std::uint32_t), sizeof(first), &first);
        } else {
            positions.subData(sizeof(std::uint32_t), sizeof(first), &first);
            positions.subData(2 * sizeof(std::uint32_t), sizeof(second), &second);
        }
        device_->finish();
        std::vector<std::uint32_t> readback(4);
        positions.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
        EXPECT_EQ(readback, (std::vector<std::uint32_t>{0x11111111, first, second, 0x11111111}));
        snapshot.getSubData(0, readback.size() * sizeof(std::uint32_t), readback.data());
        EXPECT_EQ(readback, std::vector<std::uint32_t>(4, 0x11111111));
    }
}

// One logical flush of many disjoint runs into an encoded buffer is one staged
// patch into the same backing, on both the pending-batch and the static-scan
// (saturated) paths.
TEST_F(PositionUploadTest, PositionFlushStagesOnePatchIntoAnEncodedBuffer) {
    using namespace IRRender;
    using namespace IRComponents;
    using namespace IRMath;
    constexpr std::uint8_t kGpuFill = 0x11;
    for (const bool saturate : {false, true}) {
        SCOPED_TRACE(saturate);
        const std::size_t slotCount = saturate ? kSaturatingSlots : 256;
        const std::size_t bytes = slotCount * sizeof(VoxelGpuPosition);
        C_VoxelPool pool(ivec3(static_cast<int>(slotCount), 1, 1));
        pool.allocateVoxels(slotCount);
        for (std::size_t i = 0; i < slotCount; ++i) {
            pool.getPositionGlobals()[i].pos_ = vec3(static_cast<float>(i + 1));
            // The static scan splits at GPU-owned slots; the pending batch
            // splits at unqueued ones.
            pool.setTransformIndexForRange(
                i,
                1,
                (saturate && i % 2 == 1) ? 0u : kVoxelTransformStatic
            );
        }
        pool.clearPendingPositionRanges();
        if (saturate) {
            saturatePositionQueue(pool);
        } else {
            for (std::size_t i = 0; i < slotCount; i += 2) {
                pool.queuePositionRange(i, 1);
            }
            ASSERT_EQ(pool.getPendingPositionRanges().size(), slotCount / 2);
        }
        const std::vector<VoxelGpuPosition> seeded(slotCount, {vec3(-99.0f), 0.0f});
        Buffer positions(seeded.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&positions, bytes, kGpuFill);

        std::vector<BufferUploadRange> scratch;
        const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
        const BufferWriteStats before = metalBufferWriteStats();
        void *const backing = positions.getNativeBuffer();
        IRSystem::flushPendingPositionRanges(pool, &positions, scratch);
        EXPECT_EQ(deferredMetalBufferReleaseCount(), retiredBefore);
        EXPECT_EQ(positions.getNativeBuffer(), backing);
        EXPECT_EQ(metalBufferWriteStats().stagedPatches_ - before.stagedPatches_, 1u);
        EXPECT_EQ(metalBufferWriteStats().stagedBytes_ - before.stagedBytes_, bytes / 2);
        device_->finish();

        std::vector<VoxelGpuPosition> result(slotCount);
        positions.getSubData(0, bytes, result.data());
        VoxelGpuPosition gpuFilled;
        std::memset(&gpuFilled, kGpuFill, sizeof(gpuFilled));
        for (std::size_t i = 0; i < slotCount; ++i) {
            if (i % 2 == 0) {
                EXPECT_EQ(result[i].pos_, pool.getPositionGlobals()[i].pos_) << "slot " << i;
            } else {
                EXPECT_EQ(std::memcmp(&result[i], &gpuFilled, sizeof(gpuFilled)), 0)
                    << "slot " << i;
            }
        }
    }
}

TEST_F(PositionUploadTest, EncodedSparseBatchPreservesGapsAndSnapshot) {
    using namespace IRRender;
    for (const bool coversWholeBuffer : {false, true}) {
        SCOPED_TRACE(coversWholeBuffer);
        const std::vector<std::uint32_t> seed(8, 0u);
        constexpr std::size_t bytes = 8 * sizeof(std::uint32_t);
        Buffer buffer(seed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        Buffer snapshot(seed.data(), bytes, BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&buffer, bytes, 0x11);
        auto *blit = metalCommandBuffer()->blitCommandEncoder();
        blit->copyFromBuffer(
            static_cast<MTL::Buffer *>(buffer.getNativeBuffer()),
            0,
            static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
            0,
            bytes
        );
        blit->endEncoding();

        const std::array<std::uint32_t, 4> head{1u, 2u, 3u, 4u};
        const std::array<std::uint32_t, 4> tail{5u, 6u, 7u, 8u};
        std::vector<BufferUploadRange> ranges;
        std::vector<std::uint32_t> expected(8, 0x11111111u);
        if (coversWholeBuffer) {
            ranges = {{0, sizeof(head), head.data()}, {sizeof(head), sizeof(tail), tail.data()}};
            std::copy(head.begin(), head.end(), expected.begin());
            std::copy(tail.begin(), tail.end(), expected.begin() + 4);
        } else {
            ranges = {
                {1 * sizeof(std::uint32_t), sizeof(std::uint32_t), &head[0]},
                {3 * sizeof(std::uint32_t), 2 * sizeof(std::uint32_t), &tail[0]},
            };
            expected[1] = head[0];
            expected[3] = tail[0];
            expected[4] = tail[1];
        }
        const std::size_t retiredBefore = deferredMetalBufferReleaseCount();
        buffer.subDataRanges(ranges);
        // Only a write covering every byte swaps the backing.
        EXPECT_EQ(deferredMetalBufferReleaseCount() - retiredBefore, coversWholeBuffer ? 1u : 0u);
        device_->finish();

        std::vector<std::uint32_t> readback(8);
        buffer.getSubData(0, bytes, readback.data());
        EXPECT_EQ(readback, expected);
        snapshot.getSubData(0, bytes, readback.data());
        EXPECT_EQ(readback, std::vector<std::uint32_t>(8, 0x11111111u));
    }
}

TEST_F(PositionUploadTest, UnalignedSparseBatchWaitsAndPatchesInPlace) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(16, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 12, 0x11);
    const std::uint8_t first = 0x7F;
    const std::array<std::uint8_t, 2> second{0x21, 0x22};
    const std::array<BufferUploadRange, 2> ranges{
        BufferUploadRange{3, 1, &first},
        BufferUploadRange{9, second.size(), second.data()},
    };
    const std::uint64_t waitsBefore = metalBufferWriteStats().midFrameWaits_;
    bytes.subDataRanges(ranges);
    EXPECT_EQ(metalBufferWriteStats().midFrameWaits_ - waitsBefore, 1u);
    // The wait drains every deferred release; a backing swap would leave one.
    EXPECT_EQ(deferredMetalBufferReleaseCount(), 0u);
    device_->finish();
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin(), expected.begin() + 12, 0x11);
    expected[3] = first;
    expected[9] = second[0];
    expected[10] = second[1];
    EXPECT_EQ(result, expected);
}

TEST_F(PositionUploadTest, OffsetFillLeavesTheBytesOutsideItsRangeUntouched) {
    using namespace IRRender;
    std::vector<std::uint8_t> expected(16, 0x55);
    Buffer bytes(expected.data(), expected.size(), BUFFER_STORAGE_DYNAMIC);
    device_->fillBuffer(&bytes, 4, 8, 0xFF);
    device_->fillBuffer(&bytes, 12, 2, 0x00);
    device_->finish();
    std::vector<std::uint8_t> result(expected.size());
    bytes.getSubData(0, result.size(), result.data());
    std::fill(expected.begin() + 4, expected.begin() + 12, 0xFF);
    std::fill(expected.begin() + 12, expected.begin() + 14, 0x00);
    EXPECT_EQ(result, expected);
}

TEST_F(PositionUploadTest, UnalignedPartialUploadPreservesPendingGpuBytes) {
    using namespace IRRender;
    for (const std::size_t byteCount : {8u, 9u}) {
        std::vector<std::uint8_t> seed(byteCount, 0x55);
        Buffer bytes(seed.data(), seed.size(), BUFFER_STORAGE_DYNAMIC);
        device_->fillBuffer(&bytes, 8, 0x11);
        const std::uint8_t patch = 0x7F;
        bytes.subData(3, 1, &patch);
        device_->finish();
        std::vector<std::uint8_t> result(byteCount);
        bytes.getSubData(0, result.size(), result.data());
        std::fill(seed.begin(), seed.begin() + 8, 0x11);
        seed[3] = patch;
        EXPECT_EQ(result, seed);
    }
}

using MetalBufferPatchTest = MetalGpuComputeDispatchTest;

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

std::vector<std::uint32_t> readWords(const IRRender::Buffer &buffer, std::size_t count) {
    std::vector<std::uint32_t> words(count);
    buffer.getSubData(0, count * sizeof(std::uint32_t), words.data());
    return words;
}

std::thread startDelayedMetalGateSignal(MTL::SharedEvent *gate, std::atomic_bool &canRelease) {
    return std::thread([gate, &canRelease]() {
        while (!canRelease.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        gate->setSignaledValue(1);
    });
}

using MetalFrameOverlapTest = MetalGpuComputeDispatchTest;

TEST_F(MetalFrameOverlapTest, ExecutingFrameKeepsOldBufferBytesAndStagingSlices) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> oldBytes{11, 22, 33, 44};
    const std::array<std::uint32_t, 4> newBytes{55, 66, 77, 88};
    Buffer source(oldBytes.data(), sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(oldBytes));
    const auto staging = stageMetalUpload(oldBytes.data(), sizeof(oldBytes));
    const auto serial = device_->submissionSerial();
    device_->setPresentingFrame(1);
    device_->present();
    EXPECT_LT(device_->completedSubmissionSerial(), serial);
    EXPECT_EQ(device_->framesInFlight(), 1u);
    source.subData(0, sizeof(newBytes), newBytes.data());
    const auto nextStaging = stageMetalUpload(newBytes.data(), sizeof(newBytes));
    EXPECT_NE(staging.buffer_, nextStaging.buffer_);
    EXPECT_EQ(std::memcmp(staging.contents(), oldBytes.data(), sizeof(oldBytes)), 0);
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(oldBytes.begin(), oldBytes.end()));
    EXPECT_EQ(readWords(source, 4), std::vector<std::uint32_t>(newBytes.begin(), newBytes.end()));
    EXPECT_GE(device_->completedSubmissionSerial(), serial);
    EXPECT_EQ(device_->framesInFlight(), 0u);
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, BufferReadbackJoinsSubmittedWorkWithoutCommittingRecordingFrame) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> expected{11, 22, 33, 44};
    Buffer source(expected.data(), sizeof(expected), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(expected), BUFFER_STORAGE_DYNAMIC);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(expected));
    std::atomic_bool canReleaseGate = false;
    std::thread releaseGate = startDelayedMetalGateSignal(gate, canReleaseGate);
    device_->present();
    EXPECT_EQ(device_->framesInFlight(), 1u);
    canReleaseGate.store(true, std::memory_order_release);
    const auto actual = readWords(snapshot, expected.size());
    releaseGate.join();
    gate->release();

    EXPECT_EQ(actual, std::vector<std::uint32_t>(expected.begin(), expected.end()));
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_NE(metalCommandBuffer(), nullptr);
    device_->finish();
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, TextureReadbackJoinsSubmittedWorkWithoutCommittingRecordingFrame) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    Texture2D texture{TextureKind::TEXTURE_2D, 4, 1, TextureFormat::RGBA8};
    const std::array<std::uint32_t, 4> initial{};
    const std::array<std::uint32_t, 4> expected{
        0x11223344u,
        0x55667788u,
        0x99AABBCCu,
        0xDDEEFF00u,
    };
    texture.subImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        initial.data()
    );
    device_->finish();
    device_->prepareCpuFrame(true);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    texture.subImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        expected.data()
    );
    std::atomic_bool canReleaseGate = false;
    std::thread releaseGate = startDelayedMetalGateSignal(gate, canReleaseGate);
    device_->present();
    EXPECT_EQ(device_->framesInFlight(), 1u);
    canReleaseGate.store(true, std::memory_order_release);
    std::array<std::uint32_t, 4> actual{};
    texture.getSubImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        actual.data()
    );
    releaseGate.join();
    gate->release();

    EXPECT_EQ(actual, expected);
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_NE(metalCommandBuffer(), nullptr);
    device_->finish();
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, TextureUploadCannotChangeAnExecutingFramesSnapshot) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 1, TextureFormat::RGBA8};
    const std::array<std::uint32_t, 64> oldBytes{};
    std::array<std::uint32_t, 64> newBytes;
    newBytes.fill(0xFFFFFFFFu);
    texture.subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        oldBytes.data()
    );
    device_->finish();
    device_->prepareCpuFrame(true);
    Buffer snapshot(nullptr, sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    snapshotClearTexture(texture, snapshot, 4);
    device_->present();
    texture.subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        newBytes.data()
    );
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 64), std::vector<std::uint32_t>(64, 0u));
    std::array<std::uint32_t, 64> after{};
    texture.getSubImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        after.data()
    );
    EXPECT_EQ(after, newBytes);
}

TEST_F(MetalFrameOverlapTest, VolumeUploadCannotChangeAnExecutingFramesSnapshot) {
    using namespace IRRender;
    Texture3D texture{TextureKind::TEXTURE_3D, 64, 1, 2, TextureFormat::RGBA8};
    const std::vector<std::uint32_t> oldBytes(128, 7u);
    const std::vector<std::uint32_t> newBytes(128, 19u);
    texture
        .subImage3D(64, 1, 2, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, oldBytes.data());
    device_->finish();
    device_->prepareCpuFrame(true);
    texture.bind(0);
    auto *native = boundMetalTexture(0);
    Buffer snapshot(nullptr, 512, BUFFER_STORAGE_DYNAMIC);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    auto *blit = metalCommandBuffer()->blitCommandEncoder();
    blit->copyFromTexture(
        native,
        0,
        0,
        MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(64, 1, 2),
        static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
        0,
        256,
        256
    );
    blit->endEncoding();
    device_->present();
    texture
        .subImage3D(64, 1, 2, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, newBytes.data());
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 128), oldBytes);
    std::vector<std::uint32_t> after(128);
    native->getBytes(after.data(), 256, 256, MTL::Region::Make3D(0, 0, 0, 64, 1, 2), 0, 0);
    EXPECT_EQ(after, newBytes);
}

TEST_F(MetalFrameOverlapTest, SubmittedCommandsRetainDestroyedResources) {
    using namespace IRRender;
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    auto source = std::make_unique<Buffer>(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    auto texture =
        std::make_unique<Texture2D>(TextureKind::TEXTURE_2D, 64, 1, TextureFormat::RGBA8);
    const std::array<std::uint32_t, 64> pixels{};
    texture->subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        pixels.data()
    );
    Buffer textureSnapshot(nullptr, sizeof(pixels), BUFFER_STORAGE_DYNAMIC);
    auto *gate = metalDevice()->newSharedEvent();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    EXPECT_TRUE(metalCommandBuffer()->retainedReferences());
    device_->copyBufferSubData(source.get(), 0, &snapshot, 0, sizeof(bytes));
    snapshotClearTexture(*texture, textureSnapshot, 4);
    device_->present();
    source.reset();
    texture.reset();
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(bytes.begin(), bytes.end()));
    EXPECT_EQ(readWords(textureSnapshot, 64), std::vector<std::uint32_t>(64, 0u));
}

TEST_F(MetalFrameOverlapTest, MissingDrawableKeepsCopiesOrderedAndQueueBounded) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    Buffer source(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    for (int frame = 0; frame < 6; ++frame) {
        device_->prepareCpuFrame(true);
        device_->beginFrame();
        EXPECT_EQ(metalDrawable(), nullptr);
        EXPECT_NE(metalCommandBuffer(), nullptr);
        device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(bytes));
        device_->setPresentingFrame(frame + 1);
        device_->present();
        EXPECT_LE(device_->framesInFlight(), 1u);
    }
    device_->finish();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(bytes.begin(), bytes.end()));
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_EQ(device_->gpuFrameTimingStats().validFrames_, 6u);
    device_->setGpuFrameTimingEnabled(false);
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
#endif

// The voxel record (binding 6) and active-mask (binding 8) uploads drain the
// pool's pending ranges. These tests seed each buffer with a sentinel, so a
// byte the flush wrote outside its ranges reads back as a mismatch.
using RecordUploadTest = PositionUploadTest;

constexpr std::size_t kUploadSlots = 64;
constexpr std::uint8_t kUploadSentinel = 0xAB;

struct UploadBuffers {
    IRRender::Buffer records_;
    IRRender::Buffer mask_;

    UploadBuffers()
        : records_(
              sentinel(kUploadSlots * sizeof(IRComponents::C_Voxel)).data(),
              kUploadSlots * sizeof(IRComponents::C_Voxel),
              IRRender::BUFFER_STORAGE_DYNAMIC
          )
        , mask_(
              sentinel(kUploadSlots / 32 * sizeof(std::uint32_t)).data(),
              kUploadSlots / 32 * sizeof(std::uint32_t),
              IRRender::BUFFER_STORAGE_DYNAMIC
          ) {}

    static std::vector<std::uint8_t> sentinel(std::size_t bytes) {
        return std::vector<std::uint8_t>(bytes, kUploadSentinel);
    }

    std::vector<IRComponents::C_Voxel> readRecords() {
        IRRender::device()->finish();
        std::vector<IRComponents::C_Voxel> out(kUploadSlots);
        records_.getSubData(0, out.size() * sizeof(IRComponents::C_Voxel), out.data());
        return out;
    }

    std::vector<std::uint32_t> readMask() {
        IRRender::device()->finish();
        std::vector<std::uint32_t> out(kUploadSlots / 32);
        mask_.getSubData(0, out.size() * sizeof(std::uint32_t), out.data());
        return out;
    }
};

IRComponents::C_Voxel sentinelVoxel() {
    IRComponents::C_Voxel voxel;
    std::memset(&voxel, kUploadSentinel, sizeof(voxel));
    return voxel;
}

bool sameVoxel(const IRComponents::C_Voxel &a, const IRComponents::C_Voxel &b) {
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

IRComponents::C_VoxelPool makeUploadPool() {
    IRComponents::C_VoxelPool pool(IRMath::ivec3(kUploadSlots, 1, 1));
    pool.allocateVoxels(kUploadSlots);
    for (std::size_t i = 0; i < kUploadSlots; ++i) {
        pool.getColors()[i].color_ = IRMath::Color{static_cast<std::uint8_t>(i), 20, 30, 255};
    }
    pool.setActiveMaskRange(0, kUploadSlots);
    pool.clearPendingRecordUploads();
    return pool;
}

std::size_t flushRecords(
    IRComponents::C_VoxelPool &pool,
    IRRender::Buffer &buffer,
    bool holdsPool,
    std::vector<IRComponents::C_Voxel> *copy = nullptr,
    bool audit = false
) {
    std::vector<IRRender::BufferUploadRange> scratch;
    return IRSystem::flushPendingPoolUploads(
        pool.getPendingRecordRanges(),
        pool.getColors(),
        kUploadSlots,
        IRSystem::PoolUploadTarget{&buffer, holdsPool},
        scratch,
        copy,
        audit,
        "records"
    );
}

TEST_F(RecordUploadTest, QueuedRangeReachesTheBufferAndNothingElseIsWritten) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    UploadBuffers buffers;
    pool.getColors()[10].color_ = IRMath::Color{1, 2, 3, 255};
    pool.getColors()[11].color_ = IRMath::Color{4, 5, 6, 255};
    pool.markRecordsChanged(10, 2);

    EXPECT_EQ(flushRecords(pool, buffers.records_, true), 2 * sizeof(IRComponents::C_Voxel));
    EXPECT_TRUE(pool.getPendingRecordRanges().empty());
    const auto readback = buffers.readRecords();
    for (std::size_t i = 0; i < kUploadSlots; ++i) {
        const bool queued = i == 10 || i == 11;
        EXPECT_TRUE(sameVoxel(readback[i], queued ? pool.getColors()[i] : sentinelVoxel()))
            << "slot " << i;
    }
    EXPECT_EQ(flushRecords(pool, buffers.records_, true), 0u) << "an empty queue uploads nothing";
}

TEST_F(RecordUploadTest, MaskMutatorQueuesOnlyItsWord) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    UploadBuffers buffers;
    pool.clearActiveBit(40);
    std::vector<IRRender::BufferUploadRange> scratch;
    const std::size_t bytes = IRSystem::flushPendingPoolUploads(
        pool.getPendingMaskWordRanges(),
        pool.getActiveMask(),
        kUploadSlots / 32,
        IRSystem::PoolUploadTarget{&buffers.mask_, true},
        scratch,
        static_cast<std::vector<std::uint32_t> *>(nullptr),
        false,
        "mask"
    );
    EXPECT_EQ(bytes, sizeof(std::uint32_t));
    const auto readback = buffers.readMask();
    EXPECT_EQ(readback[0], 0xABABABABu) << "word 0 was never queued";
    EXPECT_EQ(readback[1], pool.getActiveMask()[1]);
    EXPECT_EQ(readback[1] & (1u << (40 - 32)), 0u);
}

TEST_F(RecordUploadTest, AdjacentRangesCoalesce) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    pool.queueRecordRange(3, 2);
    pool.queueRecordRange(5, 1);
    pool.queueRecordRange(4, 3);
    EXPECT_EQ(pool.getPendingRecordRanges().size(), 1u)
        << "appends touching the last entry extend it";

    IRSystem::detail::PendingRanges ranges{{20, 2}, {1, 2}, {22, 1}, {3, 4}, {40, 1}, {60, 9}};
    IRSystem::detail::coalesceRanges(ranges, kUploadSlots, 0);
    const IRSystem::detail::PendingRanges expected{{1, 6}, {20, 3}, {40, 1}, {60, 4}};
    EXPECT_EQ(ranges, expected);
}

TEST_F(RecordUploadTest, CoalescingBoundsTheRunCount) {
    constexpr std::size_t live = 1 << 20;
    IRSystem::detail::PendingRanges ranges;
    for (std::size_t slot = 0; slot < live; slot += 17) {
        ranges.emplace_back(slot, 1);
    }
    IRSystem::detail::coalesceUploadRuns(ranges, live);
    EXPECT_LE(ranges.size(), IRSystem::detail::kMaxPoolUploadRuns + 1);
    std::size_t covered = 0;
    for (const auto &[start, count] : ranges) {
        covered += count;
    }
    EXPECT_LE(covered, live);
}

TEST_F(RecordUploadTest, SaturationUploadsTheWholePrefix) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    UploadBuffers buffers;
    while (pool.getPendingRecordRanges().size() <
           IRComponents::C_VoxelPool::kMaxPendingUploadRanges) {
        pool.queueRecordRange(2, 1);
        pool.queueRecordRange(0, 1);
    }
    EXPECT_EQ(
        flushRecords(pool, buffers.records_, true),
        kUploadSlots * sizeof(IRComponents::C_Voxel)
    );
    const auto readback = buffers.readRecords();
    for (std::size_t i = 0; i < kUploadSlots; ++i) {
        EXPECT_TRUE(sameVoxel(readback[i], pool.getColors()[i])) << "slot " << i;
    }
}

TEST_F(RecordUploadTest, CanvasSwitchUploadsTheWholePrefix) {
    IRComponents::C_VoxelPool first = makeUploadPool();
    IRComponents::C_VoxelPool second = makeUploadPool();
    for (std::size_t i = 0; i < kUploadSlots; ++i) {
        second.getColors()[i].color_ = IRMath::Color{9, 9, static_cast<std::uint8_t>(i), 255};
    }
    second.clearActiveMaskRange(0, kUploadSlots);
    second.clearPendingRecordUploads();
    UploadBuffers buffers;
    auto system = std::make_unique<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>();
    system->voxelColorBuf_ = &buffers.records_;
    system->voxelActiveMaskBuf_ = &buffers.mask_;
    constexpr IREntity::EntityId kFirst = 101;
    constexpr IREntity::EntityId kSecond = 102;
    const std::size_t prefixBytes = kUploadSlots * sizeof(IRComponents::C_Voxel);

    system->uploadPoolRecords(first, kFirst, kUploadSlots);
    EXPECT_EQ(system->frameRecordUploadBytes_, prefixBytes) << "the first upload is whole";
    system->uploadPoolRecords(first, kFirst, kUploadSlots);
    EXPECT_EQ(system->frameRecordUploadBytes_, prefixBytes) << "nothing queued, nothing sent";

    system->uploadPoolRecords(second, kSecond, kUploadSlots);
    EXPECT_EQ(system->frameRecordUploadBytes_, 2 * prefixBytes);
    system->uploadPoolRecords(first, kFirst, kUploadSlots);
    EXPECT_EQ(system->frameRecordUploadBytes_, 3 * prefixBytes)
        << "the buffer held another pool, so the queue-empty pool re-uploads whole";
    const auto records = buffers.readRecords();
    const auto mask = buffers.readMask();
    for (std::size_t i = 0; i < kUploadSlots; ++i) {
        EXPECT_TRUE(sameVoxel(records[i], first.getColors()[i])) << "slot " << i;
    }
    EXPECT_EQ(mask, first.getActiveMask());
}

#ifndef IR_RELEASE
TEST_F(RecordUploadTest, AnUnqueuedRecordWriteFailsTheAuditBySlot) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    UploadBuffers buffers;
    std::vector<IRComponents::C_Voxel> uploaded;
    flushRecords(pool, buffers.records_, false, &uploaded, true);
    ASSERT_EQ(uploaded.size(), kUploadSlots);

    pool.getColors()[17].color_ = IRMath::Color{250, 0, 0, 255};
    pool.markRecordsChanged(30, 1);
    IRSystem::detail::PendingRanges queued = pool.getPendingRecordRanges();
    IRSystem::detail::coalesceRanges(queued, kUploadSlots, 0);
    EXPECT_EQ(
        IRSystem::detail::firstUnqueuedChange<IRComponents::C_Voxel>(
            pool.getColors(),
            uploaded,
            queued
        ),
        std::optional<std::size_t>{17}
    );
    EXPECT_THROW(flushRecords(pool, buffers.records_, true, &uploaded, true), std::runtime_error);

    pool.markRecordsChanged(17, 1);
    EXPECT_NO_THROW(flushRecords(pool, buffers.records_, true, &uploaded, true));
}

TEST_F(RecordUploadTest, TheAuditSeesAnUnqueuedWriteInsideAMergedGap) {
    constexpr std::size_t slots = 4096;
    ASSERT_GT(slots / IRSystem::detail::kMaxPoolUploadRuns, 10u) << "the gap below must merge";
    IRComponents::C_VoxelPool pool(IRMath::ivec3(slots, 1, 1));
    pool.allocateVoxels(slots);
    IRRender::Buffer records(
        nullptr,
        slots * sizeof(IRComponents::C_Voxel),
        IRRender::BUFFER_STORAGE_DYNAMIC
    );
    std::vector<IRRender::BufferUploadRange> scratch;
    std::vector<IRComponents::C_Voxel> uploaded;
    const auto flush = [&](bool holdsPool) {
        return IRSystem::flushPendingPoolUploads(
            pool.getPendingRecordRanges(),
            pool.getColors(),
            slots,
            IRSystem::PoolUploadTarget{&records, holdsPool},
            scratch,
            &uploaded,
            true,
            "records"
        );
    };
    flush(false);

    pool.markRecordsChanged(100, 1);
    pool.markRecordsChanged(110, 1);
    pool.getColors()[105].color_ = IRMath::Color{1, 1, 1, 255};
    EXPECT_THROW(flush(true), std::runtime_error);
}

TEST_F(RecordUploadTest, StageOneAuditCatchesARawWriteThroughGetColors) {
    IRComponents::C_VoxelPool pool = makeUploadPool();
    UploadBuffers buffers;
    auto system = std::make_unique<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>();
    system->voxelColorBuf_ = &buffers.records_;
    system->voxelActiveMaskBuf_ = &buffers.mask_;
    system->uploadPoolRecords(pool, 7, kUploadSlots);

    pool.getColors()[5].flags_ ^= 0x1u;
    EXPECT_THROW(system->uploadPoolRecords(pool, 7, kUploadSlots), std::runtime_error);
}
#endif

} // namespace
#endif

#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/sun_shadow_probe.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

struct C_SunProbeFixture {};

class SunProbeFixture {
  public:
    SunProbeFixture()
        : path_(
              std::filesystem::temp_directory_path() /
              ("ir-sun-index-" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".csv")
          ) {}

    ~SunProbeFixture() {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP> &registerBake() {
        const auto id =
            IRSystem::createSystem<C_SunProbeFixture>("SunProbeFixture", [](C_SunProbeFixture &) {
            });
        IRSystem::getSystemManager().recordEngineSystemId(IRSystem::BAKE_SUN_SHADOW_MAP, id);
        auto params = std::make_unique<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>();
        auto &result = *params;
        IRSystem::setSystemParams(id, std::move(params));
        return result;
    }

    std::string contents() const {
        std::ifstream input(path_);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    void seedActiveFile() const {
        std::ofstream(path_) << "# active=1\n";
    }

    const std::filesystem::path path_;

  private:
    IREntity::EntityManager m_entities;
    IRSystem::SystemManager m_systems;
};

TEST(SunShadowProbeTest, MissingSystemReplacesStaleActiveCapture) {
    SunProbeFixture probe;
    probe.seedActiveFile();
    EXPECT_FALSE(IRPrefab::SunShadow::writeSourceFaceIndexProbe(probe.path_.string()));
    EXPECT_EQ(probe.contents(), "# active=0\n");
}

TEST(SunShadowProbeTest, DisabledModesDoNotAccessUnboundGpuResources) {
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    ASSERT_EQ(IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP), 0u);
    for (bool finiteCoverage : {false, true}) {
        SCOPED_TRACE(finiteCoverage);
        bake.frameUsesFiniteCoverage_ = finiteCoverage;
        bake.frameData_.shadowsEnabled_ = finiteCoverage ? 0 : 1;
        probe.seedActiveFile();
        EXPECT_FALSE(IRPrefab::SunShadow::writeSourceFaceIndexProbe(probe.path_.string()));
        EXPECT_EQ(probe.contents(), "# active=0\n");
    }
}

TEST(SunShadowProbeTest, UnwritablePathFailsBeforeGpuAccess) {
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    bake.frameUsesFiniteCoverage_ = true;
    bake.frameData_.shadowsEnabled_ = 1;
    probe.seedActiveFile();
    EXPECT_FALSE(
        IRPrefab::SunShadow::writeSourceFaceIndexProbe((probe.path_ / "child.csv").string())
    );
    EXPECT_EQ(probe.contents(), "# active=1\n");
}

#if defined(IR_GRAPHICS_METAL)
using SunProbeGpuTest = MetalGpuComputeDispatchTest;
#elif defined(IR_GRAPHICS_OPENGL)
using SunProbeGpuTest = GpuComputeDispatchTest;
#endif

#if defined(IR_GRAPHICS_METAL) || defined(IR_GRAPHICS_OPENGL)
TEST_F(SunProbeGpuTest, SourceFaceProbeReadsPendingGpuClearAndTileBoundaries) {
    using namespace IRRender;
    namespace Shadow = IRPrefab::SunShadow;
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    std::vector<std::uint32_t> seed(Shadow::kSourceFaceBufferWords, 0xDEADBEEFu);
    // The allocator's capacity word addresses every tail offset on Metal.
    seed[Shadow::kSourceFaceCapacityOffset] = Shadow::kSourceFaceCapacity;
    Buffer depth(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    FrameDataSun frame{};
    frame.sunBasisU_ = IRMath::vec4(0.125f, 0.25f, 0.5f, 0.0f);
    frame.sunBasisV_ = IRMath::vec4(-0.5f, 0.0f, 0.25f, 0.0f);
    frame.cascadeOriginUV_0_ = IRMath::vec2(-3, 5);
    frame.cascadeTexelSize_0_ = IRMath::vec2(0.25f, 0.5f);
    frame.cascadeOriginUV_1_ = IRMath::vec2(11, -7);
    frame.cascadeTexelSize_1_ = IRMath::vec2(1, 2);
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    bake.sunShadowDepthMap_ = &depth;
    bake.sunShadowFrameDataBuf_ = &uniform;
    bake.frameUsesFiniteCoverage_ = true;
    bake.frameData_.shadowsEnabled_ = 1;
    bake.frameData_.sunBasisU_ = IRMath::vec4(9.0f);

    const std::string shaderPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_clear_sun_shadow_map.glsl";
    ShaderProgram clear{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};
    depth.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
    clear.use();
    device()->dispatchCompute(64, 128, 1);
    // The capture helper owns the synchronization of this pending GPU write.
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const std::string cleared = probe.contents();
    EXPECT_NE(cleared.find("# active=1\n"), std::string::npos);
    EXPECT_NE(cleared.find("# geometry_records_captured=0\n"), std::string::npos);
    EXPECT_EQ(cleared.find("# geometry_record_0="), std::string::npos);
    ASSERT_NE(cleared.find("# face_records_requested=0\n"), std::string::npos);
    EXPECT_NE(cleared.find("# spill_nodes_requested=0\n"), std::string::npos);
    EXPECT_NE(cleared.find("# tile_capacity=256\n"), std::string::npos);
    std::vector<std::uint32_t> heads(Shadow::kSourceFaceTileCount);
    depth.getSubData(
        Shadow::kSourceFaceSpillHeadOffset * sizeof(std::uint32_t),
        heads.size() * sizeof(std::uint32_t),
        heads.data()
    );
    for (const auto head : heads)
        EXPECT_EQ(head, 0xFFFFFFFFu);
    std::uint32_t staleNode = 0;
    depth.getSubData(
        Shadow::kSourceFaceSpillNodeOffset * sizeof(std::uint32_t),
        sizeof(staleNode),
        &staleNode
    );
    EXPECT_EQ(staleNode, 0xDEADBEEFu);
    std::istringstream rows(cleared);
    std::string line;
    std::size_t tileRows = 0;
    while (std::getline(rows, line)) {
        if (line.empty() || line[0] == '#' || line.starts_with("cascade,"))
            continue;
        std::istringstream row(line);
        unsigned cascade, x, y, count, complete;
        char separator;
        ASSERT_TRUE(
            bool(
                row >> cascade >> separator >> x >> separator >> y >> separator >> count >>
                separator >> complete
            )
        );
        ASSERT_EQ(count, 0u);
        ASSERT_EQ(complete, 1u);
        ++tileRows;
    }
    EXPECT_EQ(tileRows, Shadow::kSourceFaceTileCount);

    const std::uint32_t requested = 257u;
    const std::uint32_t completeCount = 256u;
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(requested),
        &requested
    );
    depth.subData(
        Shadow::kSourceFaceTileOffset * sizeof(std::uint32_t),
        sizeof(completeCount),
        &completeCount
    );
    const auto lastTile =
        Shadow::kSourceFaceTileOffset +
        (Shadow::kSourceFaceTileCount - 1u) * (Shadow::kSourceFaceTileCapacity + 1u);
    depth.subData(lastTile * sizeof(std::uint32_t), sizeof(requested), &requested);
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string()));
    const std::string captured = probe.contents();
    EXPECT_NE(captured.find("# face_records_requested=257\n"), std::string::npos);
    EXPECT_NE(captured.find("# basis_u=0.125,0.25,0.5\n"), std::string::npos);
    EXPECT_NE(captured.find("# basis_v=-0.5,0,0.25\n"), std::string::npos);
    EXPECT_NE(captured.find("\n0,0,0,256,1,-3,5,-1,9,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n0,127,127,0,1,251,513,253,517,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n1,0,0,0,1,11,-7,19,9,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n1,127,127,257,0,1027,2025,1035,2041,0\n"), std::string::npos);
    EXPECT_EQ(captured.find("# geometry_version="), std::string::npos);

    const std::uint32_t lostCount = completeCount | Shadow::kSourceFaceTileRecordLost;
    depth.subData(
        Shadow::kSourceFaceTileOffset * sizeof(std::uint32_t),
        sizeof(lostCount),
        &lostCount
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string()));
    const std::string lost = probe.contents();
    EXPECT_NE(lost.find("\n0,0,0,256,0,-3,5,-1,9,1\n"), std::string::npos);

    const std::uint32_t recordCount = 1;
    const std::array<std::uint32_t, Shadow::kSourceFaceRecordWords> record{
        0x80000000u,
        0x3F800000u,
        0xC0000000u,
        0x00000001u,
        0x7F7FFFFFu,
        0x3F000000u,
        0u,
        0xBF800000u,
        0x40400000u,
        0u
    };
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(recordCount),
        &recordCount
    );
    depth.subData(
        Shadow::kSourceFaceRecordOffset * sizeof(std::uint32_t),
        sizeof(record),
        record.data()
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const auto geometry = probe.contents();
    EXPECT_NE(geometry.find("# geometry_version=1\n"), std::string::npos);
    EXPECT_NE(geometry.find("# geometry_records_captured=1\n"), std::string::npos);
    EXPECT_NE(geometry.find("# geometry_record_words=10\n"), std::string::npos);
    EXPECT_NE(
        geometry.find(
            "# "
            "geometry_record_0=2147483648,1065353216,3221225472,1,2139095039,1056964608,0,"
            "3212836864,1077936128,0\n"
        ),
        std::string::npos
    );
    EXPECT_EQ(geometry.find("# geometry_record_1="), std::string::npos);
    const auto exhausted = Shadow::kSourceFaceCapacity + 1u;
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(exhausted),
        &exhausted
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const auto partial = probe.contents();
    EXPECT_NE(partial.find("# face_records_requested=65537\n"), std::string::npos);
    EXPECT_NE(partial.find("# geometry_records_captured=65536\n"), std::string::npos);
    EXPECT_NE(partial.find("# geometry_record_65535="), std::string::npos);
    EXPECT_EQ(partial.find("# geometry_record_65536="), std::string::npos);
}
#endif

} // namespace

#if defined(IR_GRAPHICS_OPENGL) || defined(IR_GRAPHICS_METAL)
#include <irreden/render/gui_text_batch.hpp>

namespace {
#if defined(IR_GRAPHICS_METAL)
using GlyphDispatchTest = MetalGpuComputeDispatchTest;
#else
using GlyphDispatchTest = GpuComputeDispatchTest;
#endif

// Two full chunks plus a partial one, each command painting its own texel in a
// colour that encodes its index: a dropped, repeated or reordered chunk leaves
// texels clear or holding another command's colour.
TEST_F(GlyphDispatchTest, CommandListsLongerThanOneDispatchDrawEveryCommand) {
    using namespace IRRender;
    namespace GuiText = IRPrefab::GuiText;
    constexpr int width = 128;
    constexpr int count = 2 * GuiText::kMaxGlyphCommands + 7;
    constexpr int height = (count + width - 1) / width;
    constexpr std::uint8_t blue = 0x5A;

    const std::string shaderPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_text_to_trixel.glsl";
    ShaderProgram program{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};
    const std::vector<std::uint32_t> font = GuiText::buildFontBuffer();
    Buffer fontBuf{
        font.data(),
        font.size() * sizeof(std::uint32_t),
        BUFFER_STORAGE_DYNAMIC,
        BufferTarget::SHADER_STORAGE,
        kBufferIndex_FontData
    };
    Buffer cmdBuf{
        nullptr,
        GuiText::kMaxGlyphCommands * sizeof(GlyphDrawCommand),
        BUFFER_STORAGE_DYNAMIC,
        BufferTarget::SHADER_STORAGE,
        kBufferIndex_GlyphDrawCommands
    };
    Texture2D colors{TextureKind::TEXTURE_2D, width, height, TextureFormat::RGBA8};
    Texture2D distances{TextureKind::TEXTURE_2D, width, height, TextureFormat::R32I};
    colors.clear(PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, nullptr);

    std::vector<GlyphDrawCommand> commands(count);
    for (int i = 0; i < count; ++i) {
        GlyphDrawCommand &cmd = commands[i];
        cmd.positionPacked =
            static_cast<std::uint32_t>(i % width) | (static_cast<std::uint32_t>(i / width) << 16);
        cmd.firstFontRow = static_cast<std::uint32_t>(GuiText::kSolidCellStart);
        cmd.colorPacked =
            IRMath::Color{
                static_cast<std::uint8_t>(i & 0xFF),
                static_cast<std::uint8_t>(i >> 8),
                blue,
                255
            }
                .toPackedRGBA();
        cmd.distance = static_cast<std::uint32_t>(kGuiTextDistance);
        cmd.styleFlags =
            1u | (1u << kGlyphStyleCellWidthShift) | (1u << kGlyphStyleCellHeightShift);
    }

    program.use();
    colors.bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
    distances.bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
    GuiText::dispatchGlyphCommands(cmdBuf, commands);
    device()->finish();

    std::vector<std::uint8_t> texels(std::size_t(width) * height * 4);
    colors.getSubImage2D(
        0,
        0,
        width,
        height,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        texels.data()
    );
    int mismatches = 0;
    int firstMismatch = -1;
    for (int i = 0; i < width * height; ++i) {
        const std::array<std::uint8_t, 4> expected =
            i < count
                ? std::array<
                      std::uint8_t,
                      4>{static_cast<std::uint8_t>(i & 0xFF), static_cast<std::uint8_t>(i >> 8), blue, 255}
                : std::array<std::uint8_t, 4>{0, 0, 0, 0};
        if (std::memcmp(&texels[std::size_t(i) * 4], expected.data(), 4) != 0) {
            ++mismatches;
            if (firstMismatch < 0) {
                firstMismatch = i;
            }
        }
    }
    EXPECT_EQ(mismatches, 0) << "first mismatched texel " << firstMismatch << " of " << count
                             << " commands";
}
} // namespace
#endif
