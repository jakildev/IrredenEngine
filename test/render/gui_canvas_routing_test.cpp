// The GUI canvas reaches the screen through exactly one of two composites: the
// main gather (into the game-resolution framebuffer) or GUI_CANVAS_TO_SCREEN
// (at screen resolution). `IRPrefab::GuiCanvas::compositesOnScreen()` is the
// one decision both read, so these arms pin its three routing states:
//
//   * screen pass never registered — the gather keeps the canvas, so a
//     pipeline that predates the pass still shows its GUI;
//   * screen pass registered — the gather hands the canvas over;
//   * pixelated — the gather takes it back and the screen pass idles.
//
// A decision that read true with no screen pass would drop the GUI from both
// composites; one that ignored the pixelated setting would draw it twice.
//
// Native text follows the same decision: the screen composite draws it with
// SCREEN_TEXT at the text scale, and the gather route draws it with
// SCREEN_TEXT_TO_FRAMEBUFFER in game pixels at scale 1.
//
// GL-free by construction: the arms register the systems without calling
// their `create()` (which also builds the shader programs and buffers), since
// the registry entries are all the routing reads.

#include <gtest/gtest.h>

#include "test_paths.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/components/component_gui_canvas.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_screen_text_to_framebuffer.hpp>

#include <cstddef>
#include <filesystem>

namespace {

using ScreenPass = IRSystem::System<IRSystem::GUI_CANVAS_TO_SCREEN>;
using ScreenTextPass = IRSystem::System<IRSystem::SCREEN_TEXT>;
using FramebufferTextPass = IRSystem::System<IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER>;

// What one frame's latched route does with a native run.
struct NativeRoute {
    bool screenPassDraws_ = false;
    bool framebufferPassDraws_ = false;
    std::size_t queued_ = 0;
    int textScale_ = 0;
};

class GuiCanvasRoutingTest : public testing::Test {
  protected:
    GuiCanvasRoutingTest()
        : m_entity_manager{}
        , m_system_manager{} {}

    static ScreenPass *registerScreenPass() {
        const IRSystem::SystemId id = IRSystem::registerSystem<
            IRSystem::GUI_CANVAS_TO_SCREEN,
            IRComponents::C_TriangleCanvasTextures,
            IRComponents::C_GuiCanvas>("GuiCanvasToScreen");
        return IRSystem::getSystemParams<ScreenPass>(id);
    }

    static void registerScreenTextPass() {
        IRSystem::registerSystem<IRSystem::SCREEN_TEXT, IRComponents::C_ScreenTextQueue>(
            "ScreenText"
        );
    }

    static void registerFramebufferTextPass() {
        IRSystem::registerSystem<
            IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER,
            IRComponents::C_ScreenTextQueue>("ScreenTextToFramebuffer");
    }

    // Latches a frame boundary and queues one native run, as TEXT_TO_TRIXEL
    // and a text system would.
    static NativeRoute queueNativeRun() {
        auto &fonts = IRPrefab::Text::library();
        fonts.atlas_ = IRRender::GlyphAtlas(64, false);
        const IRRender::FontId font = IRPrefab::Text::loadFont(
            (std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono.irfont").string()
        );
        auto &queue = IRPrefab::Text::screenQueue();
        IRPrefab::Text::resetScreenQueue(queue, &fonts);
        IRPrefab::Text::latchRoute(queue, &fonts, {640, 360}, {1280.0f, 360.0f});
        IRPrefab::Text::detail::queueNative(
            queue,
            fonts,
            "Agjp",
            {10, 10},
            {.font_ = font, .sizePx_ = 12},
            IRMath::IRColors::kWhite
        );
        return {
            ScreenTextPass::draws(queue),
            FramebufferTextPass::draws(queue),
            queue.instances_.size(),
            queue.textScale_
        };
    }

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(GuiCanvasRoutingTest, GatherKeepsTheCanvasWhenTheScreenPassIsNotRegistered) {
    ASSERT_EQ(IRSystem::findSystem(IRSystem::GUI_CANVAS_TO_SCREEN), IRSystem::kNullSystemId)
        << "fixture precondition: nothing registered GUI_CANVAS_TO_SCREEN";

    EXPECT_FALSE(IRPrefab::GuiCanvas::isPixelated());
    EXPECT_FALSE(IRPrefab::GuiCanvas::compositesOnScreen());

    IRPrefab::GuiCanvas::setPixelated(true);
    EXPECT_FALSE(IRPrefab::GuiCanvas::compositesOnScreen());
}

TEST_F(GuiCanvasRoutingTest, HeadlessGuiLookupReturnsZero) {
    ASSERT_EQ(IRRender::g_renderManager, nullptr)
        << "fixture precondition: no render manager owns a GUI canvas";

    EXPECT_EQ(IRPrefab::GuiCanvas::texturesOrNull(), nullptr);
    EXPECT_EQ(IRPrefab::GuiCanvas::size(), IRMath::ivec2(0));
    EXPECT_EQ(IRPrefab::Layout::guiCanvasSize(), IRMath::ivec2(0));
    EXPECT_EQ(IRPrefab::Layout::mousePositionInGuiTrixels(), IRMath::vec2(0.0f));
}

TEST_F(GuiCanvasRoutingTest, RegisteredScreenPassTakesTheCanvasOffTheGather) {
    ScreenPass *screenPass = registerScreenPass();

    EXPECT_TRUE(IRPrefab::GuiCanvas::compositesOnScreen());

    screenPass->beginTick();
    EXPECT_TRUE(screenPass->compositesOnScreen_);
}

TEST_F(GuiCanvasRoutingTest, PixelatedReturnsTheCanvasToTheGatherAndIdlesTheScreenPass) {
    ScreenPass *screenPass = registerScreenPass();
    screenPass->beginTick();
    ASSERT_TRUE(screenPass->compositesOnScreen_)
        << "arm precondition: the screen pass draws before the setting flips";

    IRPrefab::GuiCanvas::setPixelated(true);

    EXPECT_TRUE(IRPrefab::GuiCanvas::isPixelated());
    EXPECT_FALSE(IRPrefab::GuiCanvas::compositesOnScreen());
    screenPass->beginTick();
    EXPECT_FALSE(screenPass->compositesOnScreen_);

    IRPrefab::GuiCanvas::setPixelated(false);

    EXPECT_TRUE(IRPrefab::GuiCanvas::compositesOnScreen());
    screenPass->beginTick();
    EXPECT_TRUE(screenPass->compositesOnScreen_);
}

// `World` applies the `gui_pixelated` config key once, at construction; a
// scene transition must not drop the canvas back onto the screen pass.
TEST_F(GuiCanvasRoutingTest, PixelatedSettingSurvivesSceneTransition) {
    registerScreenPass();
    IRPrefab::GuiCanvas::setPixelated(true);

    IREntity::resetGameplay();

    EXPECT_TRUE(IRPrefab::GuiCanvas::isPixelated());
    EXPECT_FALSE(IRPrefab::GuiCanvas::compositesOnScreen());
}

// No screen composite: the gather keeps the canvas, so the framebuffer pass
// draws the text in game pixels, and with no pass for the route the run
// queues nothing (it falls back to the lattice).
TEST_F(GuiCanvasRoutingTest, GatherRouteDrawsNativeTextIntoTheFramebuffer) {
    registerScreenTextPass();
    IRPrefab::Text::setTextScale(2);

    const NativeRoute unregistered = queueNativeRun();
    EXPECT_FALSE(unregistered.screenPassDraws_);
    EXPECT_FALSE(unregistered.framebufferPassDraws_);
    EXPECT_EQ(unregistered.queued_, 0u);

    registerFramebufferTextPass();
    const NativeRoute route = queueNativeRun();
    EXPECT_FALSE(route.screenPassDraws_);
    EXPECT_TRUE(route.framebufferPassDraws_);
    EXPECT_GT(route.queued_, 0u);
    EXPECT_EQ(route.textScale_, 1);
    EXPECT_EQ(IRPrefab::Text::textScale(), 1);
}

TEST_F(GuiCanvasRoutingTest, ScreenRouteDrawsNativeTextOnScreenAtTheTextScale) {
    registerScreenPass();
    registerScreenTextPass();
    registerFramebufferTextPass();
    IRPrefab::Text::setTextScale(2);

    const NativeRoute route = queueNativeRun();
    EXPECT_TRUE(route.screenPassDraws_);
    EXPECT_FALSE(route.framebufferPassDraws_);
    EXPECT_GT(route.queued_, 0u);
    EXPECT_EQ(route.textScale_, 2);
    EXPECT_EQ(IRPrefab::Text::textScale(), 2);
}

TEST_F(GuiCanvasRoutingTest, PixelatedRouteDrawsNativeTextIntoTheFramebufferAtScaleOne) {
    registerScreenPass();
    registerScreenTextPass();
    registerFramebufferTextPass();
    IRPrefab::Text::setTextScale(2);
    IRPrefab::GuiCanvas::setPixelated(true);

    const NativeRoute route = queueNativeRun();
    EXPECT_FALSE(route.screenPassDraws_);
    EXPECT_TRUE(route.framebufferPassDraws_);
    EXPECT_GT(route.queued_, 0u);
    EXPECT_EQ(route.textScale_, 1);
    EXPECT_EQ(IRPrefab::Text::textScale(), 1);
}

} // namespace
