#include <gtest/gtest.h>

#include "test_paths.hpp"

#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/systems/system_widget_input_panel_drag.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/system/system_manager.hpp>

#include <filesystem>

namespace {

class WidgetPanelDrag : public testing::Test {
  protected:
    WidgetPanelDrag() {
        auto &fonts = IRPrefab::Text::library();
        fonts.atlas_ = IRRender::GlyphAtlas(1024, false);
        m_themeFont = IRPrefab::Text::loadFont(
            (std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono.irfont").generic_string()
        );
        m_panelFont = IRPrefab::Text::loadFont((std::filesystem::path(IR_TEST_FONT_DATA_DIR) /
                                                "irreden_mono_10x16b.bdf")
                                                   .generic_string());
        auto &queue = IRPrefab::Text::screenQueue();
        queue.nativeEnabled_ = true;
        queue.canvasSize_ = {640, 720};
        queue.texelScreenPx_ = {4.0f, 2.0f};
        IRPrefab::Text::resetScreenQueue(queue);
        IRPrefab::Text::setDefault(m_themeFont, 12);

        m_system = IRSystem::System<IRSystem::WIDGET_INPUT_PANEL_DRAG>::create();
        m_systemManager.registerPipeline(IRTime::Events::INPUT, {m_system});
        IREntity::singletonEntity<IRComponents::C_WidgetInputFrame>();

        m_fonted =
            IRPrefab::Widget::makePanel({0, 0}, {80, 40}, "FONTED", true, 0, {m_panelFont, 16});
        m_plain = IRPrefab::Widget::makePanel({0, 100}, {80, 40}, "PLAIN");
        m_nonPanel = IREntity::createEntity(
            IRComponents::C_Widget{IRComponents::WidgetKind::LABEL, {80, 40}},
            IRComponents::C_GuiPosition{{0, 200}},
            IRComponents::C_GuiElement{}
        );
        m_fontedNode = IRPrefab::Layout::makeLeaf(-1, {}, m_fonted);
        m_plainNode = IRPrefab::Layout::makeLeaf(-1, {}, m_plain);
        m_nonPanelNode = IRPrefab::Layout::makeLeaf(-1, {}, m_nonPanel);
    }

    void TearDown() override {
        IRPrefab::Layout::cancelPanelDrag();
        m_entityManager.destroyAllEntities();
    }

    void press(IRMath::ivec2 position) {
        auto &frame = IREntity::singleton<IRComponents::C_WidgetInputFrame>();
        frame.mouseGuiTrixel_ = IRMath::vec2(position);
        frame.mouseLeftPressed_ = true;
        frame.mouseLeftDown_ = true;
        m_systemManager.executePipeline(IRTime::Events::INPUT);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRRender::FontId m_themeFont = IRRender::kInvalidFontId;
    IRRender::FontId m_panelFont = IRRender::kInvalidFontId;
    IRSystem::SystemId m_system = IRSystem::kNullSystemId;
    IREntity::EntityId m_fonted = IREntity::kNullEntity;
    IREntity::EntityId m_plain = IREntity::kNullEntity;
    IREntity::EntityId m_nonPanel = IREntity::kNullEntity;
    int m_fontedNode = -1;
    int m_plainNode = -1;
    int m_nonPanelNode = -1;
};

TEST_F(WidgetPanelDrag, EachLeafUsesItsOwnPanelTitleHeight) {
    const auto &theme = IRPrefab::Widget::defaultTheme();
    const IRPrefab::Text::TextSpec themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
    const int plainHeight = IRPrefab::WidgetText::panelTitleBarHeight(
        IREntity::getComponent<IRComponents::C_WidgetPanel>(m_plain),
        theme,
        themeText
    );
    const int fontedHeight = IRPrefab::WidgetText::panelTitleBarHeight(
        IREntity::getComponent<IRComponents::C_WidgetPanel>(m_fonted),
        theme,
        themeText
    );
    ASSERT_GT(fontedHeight, plainHeight);

    press({2, plainHeight});
    ASSERT_TRUE(IRPrefab::Layout::isDraggingPanel());
    EXPECT_EQ(IRPrefab::Layout::getDraggedPanelNodeIdx(), m_fontedNode);
    IRPrefab::Layout::cancelPanelDrag();

    press({2, 100 + plainHeight});
    EXPECT_FALSE(IRPrefab::Layout::isDraggingPanel());
    press({2, 200 + plainHeight});
    EXPECT_FALSE(IRPrefab::Layout::isDraggingPanel());

    for (const auto &[position, expectedNode] : {
             std::pair{IRMath::ivec2{2, 1}, m_fontedNode},
             std::pair{IRMath::ivec2{2, 101}, m_plainNode},
             std::pair{IRMath::ivec2{2, 201}, m_nonPanelNode},
         }) {
        press(position);
        ASSERT_TRUE(IRPrefab::Layout::isDraggingPanel());
        EXPECT_EQ(IRPrefab::Layout::getDraggedPanelNodeIdx(), expectedNode);
        IRPrefab::Layout::cancelPanelDrag();
    }
}

} // namespace
