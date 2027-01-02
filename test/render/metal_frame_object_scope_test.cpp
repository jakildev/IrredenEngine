// The ownership rule of a Metal frame: everything one frame creates is freed
// when its FrameObjectScope closes, except what the device retains. None of
// these cases needs a shared event, so they run on a host whose supply is used
// up.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"
#include "common/hidden_window.hpp"

#include <irreden/render/frame_object_scope.hpp>
#include <irreden/render/metal/metal_render_impl.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>

#include <algorithm>
#include <cstddef>
#include <deque>
#include <optional>
#include <stdexcept>

// The Objective-C runtime's weak-reference entry points, a stable ABI that only
// Objective-C headers declare.
extern "C" {
void *objc_initWeak(void **location, void *object);
void *objc_loadWeakRetained(void **location);
void objc_destroyWeak(void **location);
void objc_release(void *object);
}

namespace {

// The runtime stores the address of m_slot, so an instance never moves.
class WeakObject {
  public:
    explicit WeakObject(void *object) {
        objc_initWeak(&m_slot, object);
    }
    ~WeakObject() {
        objc_destroyWeak(&m_slot);
    }
    WeakObject(const WeakObject &) = delete;
    WeakObject &operator=(const WeakObject &) = delete;

    bool alive() const {
        void *object = objc_loadWeakRetained(&m_slot);
        if (object == nullptr) {
            return false;
        }
        objc_release(object);
        return true;
    }

  private:
    mutable void *m_slot = nullptr;
};

std::ptrdiff_t aliveCount(const std::deque<WeakObject> &objects) {
    return std::count_if(objects.begin(), objects.end(), [](const WeakObject &object) {
        return object.alive();
    });
}

struct FrameObjects {
    std::deque<WeakObject> drawables_;
    std::deque<WeakObject> commandBuffers_;
};

constexpr int kFrames = 8;

class MetalFrameObjectScopeTest : public IRTest::HeadlessMetalTest {
  protected:
    void SetUp() override {
        HeadlessMetalTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        const IRRender::FrameObjectScope setup;
        // bootstrapHeadlessRenderDevice opens a buffer outside every scope.
        IRRender::setMetalCommandBuffer(nullptr);
        layer_ = CA::MetalLayer::layer()->retain();
        layer_->setDevice(IRRender::metalDevice());
        layer_->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
        layer_->setDrawableSize(CGSizeMake(4, 4));
        IRRender::setMetalLayerForTesting(layer_);
    }

    void TearDown() override {
        if (layer_ != nullptr) {
            IRRender::setMetalLayerForTesting(nullptr);
            layer_->release();
            layer_ = nullptr;
        }
        HeadlessMetalTest::TearDown();
    }

    // Opens a frame on the layer and records the two objects it acquired.
    void beginFrame(FrameObjects &objects, bool overlap) {
        device_->prepareCpuFrame(overlap);
        device_->beginFrame();
        ASSERT_NE(IRRender::metalDrawable(), nullptr);
        ASSERT_NE(IRRender::metalCommandBuffer(), nullptr);
        objects.drawables_.emplace_back(IRRender::metalDrawable());
        objects.commandBuffers_.emplace_back(IRRender::metalCommandBuffer());
    }

    void drawFrame(FrameObjects &objects, bool overlap) {
        ASSERT_NO_FATAL_FAILURE(beginFrame(objects, overlap));
        device_->setPresentingFrame(objects.drawables_.size());
        device_->present();
    }

    CA::MetalLayer *layer_ = nullptr;
};

TEST_F(MetalFrameObjectScopeTest, ASerializedFrameLeavesNothingAliveAfterItsScope) {
    FrameObjects objects;
    for (int frame = 0; frame < kFrames; ++frame) {
        {
            const IRRender::FrameObjectScope scope;
            ASSERT_NO_FATAL_FAILURE(drawFrame(objects, false));
        }
        EXPECT_EQ(aliveCount(objects.drawables_), 0) << "frame " << frame;
        EXPECT_EQ(aliveCount(objects.commandBuffers_), 0) << "frame " << frame;
    }
}

// The control: the same frames without a scope of their own all stay alive, so
// the case above measures the scope and not objects Metal frees by itself.
TEST_F(MetalFrameObjectScopeTest, WithoutAScopeEveryFramesObjectsStayAlive) {
    FrameObjects objects;
    {
        const IRRender::FrameObjectScope wholeRun;
        for (int frame = 0; frame < kFrames; ++frame) {
            ASSERT_NO_FATAL_FAILURE(drawFrame(objects, false));
        }
        EXPECT_EQ(aliveCount(objects.drawables_), kFrames);
        EXPECT_EQ(aliveCount(objects.commandBuffers_), kFrames);
    }
    EXPECT_EQ(aliveCount(objects.drawables_), 0);
    EXPECT_EQ(aliveCount(objects.commandBuffers_), 0);
}

// An overlapped frame is still owned by the device after its scope closes: it
// is executing, and the next recording buffer is already open.
TEST_F(MetalFrameObjectScopeTest, OverlappedFramesKeepABoundedNumberOfCommandBuffers) {
    // These frames do almost no GPU work, so the device would join each of them.
    device_->setOverlapCpuBoundFrames(true);
    FrameObjects objects;
    for (int frame = 0; frame < kFrames; ++frame) {
        {
            const IRRender::FrameObjectScope scope;
            ASSERT_NO_FATAL_FAILURE(drawFrame(objects, true));
        }
        EXPECT_LE(aliveCount(objects.commandBuffers_), 2) << "frame " << frame;
        EXPECT_NE(IRRender::metalCommandBuffer(), nullptr) << "frame " << frame;
    }
    {
        const IRRender::FrameObjectScope scope;
        device_->finish();
    }
    device_->setOverlapCpuBoundFrames(false);
    EXPECT_EQ(aliveCount(objects.drawables_), 0);
    EXPECT_EQ(aliveCount(objects.commandBuffers_), 0);
}

// An exception can leave a frame between beginFrame and present. The stored
// drawable stays valid until the runtime drops it.
TEST_F(MetalFrameObjectScopeTest, AnAbandonedFramesDrawableLivesUntilItIsCleared) {
    FrameObjects objects;
    bool thrown = false;
    try {
        const IRRender::FrameObjectScope scope;
        ASSERT_NO_FATAL_FAILURE(beginFrame(objects, false));
        throw std::runtime_error("abandoned frame");
    } catch (const std::runtime_error &) {
        thrown = true;
    }
    EXPECT_TRUE(thrown);
    EXPECT_EQ(aliveCount(objects.drawables_), 1);
    ASSERT_NE(IRRender::metalDrawable(), nullptr);
    {
        const IRRender::FrameObjectScope scope;
        EXPECT_EQ(IRRender::metalDefaultColorTexture()->width(), 4u);
        IRRender::setMetalDrawable(nullptr);
    }
    EXPECT_EQ(aliveCount(objects.drawables_), 0);
}

TEST_F(MetalFrameObjectScopeTest, ShutdownReleasesAnAbandonedFramesDrawable) {
    FrameObjects objects;
    {
        const IRRender::FrameObjectScope scope;
        ASSERT_NO_FATAL_FAILURE(beginFrame(objects, false));
    }
    ASSERT_EQ(aliveCount(objects.drawables_), 1);
    {
        const IRRender::FrameObjectScope scope;
        MTL::Device *rawDevice = IRRender::metalDevice();
        IRRender::shutdownMetalRuntime();
        IRRender::initializeMetalRuntime(rawDevice, layer_);
    }
    EXPECT_EQ(aliveCount(objects.drawables_), 0);
}

// The offscreen target outlives the scope it was resized in, and its creation
// leaves nothing over-released for the drain to trip on.
TEST_F(MetalFrameObjectScopeTest, AnOffscreenTargetResizedInAScopeSurvivesTheDrain) {
    // MetalRenderImpl brings up the same process-wide device itself.
    TearDown();
    IRTest::HiddenWindow hidden;
    if (!hidden.open(IRWindow::WindowMode::OFFSCREEN)) {
        GTEST_SKIP() << "no GLFW window on this host";
    }
    std::optional<IRRender::MetalRenderImpl> renderer;
    {
        const IRRender::FrameObjectScope scope;
        renderer.emplace();
        renderer->init();
    }
    for (int step = 1; step <= 4; ++step) {
        {
            const IRRender::FrameObjectScope scope;
            IRRender::metalCallback_framebuffer_size(nullptr, 16 * step, 8 * step);
        }
        MTL::Texture *target = IRRender::metalDefaultColorTexture();
        ASSERT_NE(target, nullptr);
        EXPECT_EQ(target->width(), static_cast<NS::UInteger>(16 * step));
        EXPECT_EQ(target->height(), static_cast<NS::UInteger>(8 * step));
        EXPECT_EQ(target->pixelFormat(), MTL::PixelFormatBGRA8Unorm);
    }
    renderer.reset();
    IRRender::setDevice(nullptr);
}

} // namespace

#endif // IR_GRAPHICS_METAL
