#ifndef IR_TEST_HEADLESS_GPU_H
#define IR_TEST_HEADLESS_GPU_H

// PURPOSE: GPU bring-up for tests that dispatch or draw without the engine's
//   window: `IRTest::HeadlessGlTest` (hidden OpenGL 4.5 core context) or
//   `IRTest::HeadlessMetalTest` (device and command queue, no swapchain),
//   with `IRTest::HeadlessGpuTest` naming the one this build has. Each skips on
//   a host that cannot create it, so a derived SetUp returns early when
//   `IsSkipped()`, and a derived TearDown releases its GPU objects before
//   calling the base's. Also the readback helpers those tests share.

#include <gtest/gtest.h>

#include <irreden/render/buffer.hpp>

#if defined(IR_GRAPHICS_OPENGL)
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <irreden/render/opengl/opengl_render_impl.hpp>
#include <irreden/render/render_device.hpp>
#elif defined(IR_GRAPHICS_METAL)
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/texture.hpp>
#endif

#include <cstddef>
#include <cstdint>
#include <vector>

namespace IRTest {

inline std::vector<std::uint32_t> readWords(const IRRender::Buffer &buffer, std::size_t count) {
    std::vector<std::uint32_t> words(count);
    buffer.getSubData(0, count * sizeof(std::uint32_t), words.data());
    return words;
}

#if defined(IR_GRAPHICS_OPENGL)

// The window hints mirror the engine's own (ir_glfw_window.hpp).
class HeadlessGlTest : public ::testing::Test {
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
        window_ = glfwCreateWindow(16, 16, "ir-headless-gpu-test", nullptr, nullptr);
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

using HeadlessGpuTest = HeadlessGlTest;

#elif defined(IR_GRAPHICS_METAL)

class HeadlessMetalTest : public ::testing::Test {
  protected:
    void SetUp() override {
        device_ = IRRender::bootstrapHeadlessRenderDevice();
        if (device_ == nullptr) {
            GTEST_SKIP() << "No Metal device available — headless host without a GPU.";
        }
    }

    // Without this, each SetUp's initializeMetalRuntime reassigns the command
    // queue and depth-stencil states without releasing the previous test's,
    // leaking them and the raw MTL::Device, which shutdownMetalRuntime does
    // not own.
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

using HeadlessGpuTest = HeadlessMetalTest;

// Encodes a copy of @p texture's whole first level into @p snapshot at this
// point in the frame.
inline void snapshotClearTexture(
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

#endif

} // namespace IRTest

#endif /* IR_TEST_HEADLESS_GPU_H */
