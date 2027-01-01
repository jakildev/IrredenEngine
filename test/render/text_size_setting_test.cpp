// The TEXT SIZE settings row: it lists the sizes the default font draws from a
// strike of its own at the text scale, keeps the size that was asked for, and
// makes default text draw at the listed size nearest it.

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/components/component_gui_canvas.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/text_size_setting.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_theme.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

using Labels = std::vector<std::string>;

class TextSizeSetting : public testing::Test {
  protected:
    TextSizeSetting()
        : m_entity_manager{}
        , m_system_manager{} {
        auto &fonts = IRPrefab::Text::library();
        fonts.atlas_ = IRRender::GlyphAtlas(1024, false);
        m_mono = IRPrefab::Text::loadFont(
            (std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono.irfont").string()
        );
        // The screen route, where the text scale setting applies.
        IRSystem::registerSystem<
            IRSystem::GUI_CANVAS_TO_SCREEN,
            IRComponents::C_TriangleCanvasTextures,
            IRComponents::C_GuiCanvas>("GuiCanvasToScreen");
        IRSystem::registerSystem<IRSystem::SCREEN_TEXT, IRComponents::C_ScreenTextQueue>(
            "ScreenText"
        );
    }

    static IRComponents::C_SettingsRegistry &registry() {
        return IRPrefab::Settings::registry();
    }

    static Labels labels() {
        registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName);
        return registry().find(IRPrefab::Text::kTextSizeSettingName)->enumLabels_;
    }

    // The label the row shows as selected; empty for the placeholder.
    static std::string selected() {
        const Labels listed = labels();
        const int index = static_cast<int>(registry().get(IRPrefab::Text::kTextSizeSettingName));
        return index >= 0 && index < static_cast<int>(listed.size())
                   ? listed[static_cast<std::size_t>(index)]
                   : std::string{};
    }

    // Picks the row whose label is `label`, as the menu's dropdown would.
    static void choose(const std::string &label) {
        const Labels listed = labels();
        for (std::size_t i = 0; i < listed.size(); ++i) {
            if (listed[i] == label) {
                registry().set(IRPrefab::Text::kTextSizeSettingName, static_cast<float>(i));
                return;
            }
        }
        FAIL() << label << " is not listed";
    }

    // The theme text a widget system resolves after a frame boundary.
    static IRPrefab::Text::TextSpec themeTextNextFrame() {
        auto &fonts = IRPrefab::Text::library();
        auto &queue = IRPrefab::Text::screenQueue();
        IRPrefab::Text::resetScreenQueue(queue, &fonts);
        IRPrefab::Text::latchRoute(queue, &fonts, {640, 360}, {1280.0f, 720.0f});
        return IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    }

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRRender::FontId m_mono = IRRender::kInvalidFontId;
};

TEST_F(TextSizeSetting, RowListsTheDefaultFontsStrikeSizesAtEveryTextScale) {
    ASSERT_NE(m_mono, IRRender::kInvalidFontId);
    IRPrefab::Text::setDefault(m_mono, 12);
    IRPrefab::Text::registerTextSizeSetting();

    IRPrefab::Text::setTextScale(1);
    EXPECT_EQ(labels(), (Labels{"11", "12", "16", "20", "24", "36", "48"}));
    EXPECT_EQ(selected(), "12");
    IRPrefab::Text::setTextScale(2);
    EXPECT_EQ(labels(), (Labels{"6", "8", "10", "12", "18", "24"}));
    EXPECT_EQ(selected(), "12");
    IRPrefab::Text::setTextScale(3);
    EXPECT_EQ(labels(), (Labels{"4", "8", "12", "16"}));
    EXPECT_EQ(selected(), "12");
    IRPrefab::Text::setTextScale(4);
    EXPECT_EQ(labels(), (Labels{"3", "4", "5", "6", "9", "12"}));
    EXPECT_EQ(selected(), "12");
}

TEST_F(TextSizeSetting, RowReportsAChangeOnlyWhenItsListChanges) {
    IRPrefab::Text::setDefault(m_mono, 12);
    IRPrefab::Text::registerTextSizeSetting();
    IRPrefab::Text::setTextScale(2);
    EXPECT_TRUE(registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName));
    EXPECT_FALSE(registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName));

    IRPrefab::Text::setTextScale(3);
    EXPECT_TRUE(registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName))
        << "a shorter list";
    IRPrefab::Text::setTextScale(1);
    EXPECT_TRUE(registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName))
        << "a longer list";
    EXPECT_FALSE(registry().refreshEnumLabels(IRPrefab::Text::kTextSizeSettingName));

    registry().set(IRPrefab::Text::kTextSizeSettingName, 99.0f);
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), 12) << "an index past the list chooses nothing";
    registry().set(IRPrefab::Text::kTextSizeSettingName, -1.0f);
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), 12);
}

TEST_F(TextSizeSetting, AChoiceIsKeptAndDrawnAtTheNearestListedSize) {
    IRPrefab::Text::setDefault(m_mono, 12);
    IRPrefab::Text::registerTextSizeSetting();
    IRPrefab::Text::setTextScale(1);
    choose("20");
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), 20);
    EXPECT_EQ(IRPrefab::Text::defaultDrawnSizePx(), 20);
    EXPECT_EQ(selected(), "20");

    IRPrefab::Text::setTextScale(2);
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), 20) << "the size asked for is kept";
    EXPECT_EQ(IRPrefab::Text::defaultDrawnSizePx(), 18);
    EXPECT_EQ(selected(), "18");

    IRPrefab::Text::setTextScale(1);
    EXPECT_EQ(IRPrefab::Text::defaultDrawnSizePx(), 20) << "and comes back with its scale";
    EXPECT_EQ(selected(), "20");

    IRPrefab::Text::setDefault(m_mono, 11);
    IRPrefab::Text::setTextScale(2);
    EXPECT_EQ(IRPrefab::Text::defaultDrawnSizePx(), 10) << "10 and 12 are equally near";
    EXPECT_EQ(selected(), "10");

    registry().set(IRPrefab::Text::kTextSizeSettingName, 99.0f);
    registry().set(IRPrefab::Text::kTextSizeSettingName, -1.0f);
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), 11) << "an index outside the list changes nothing";
}

TEST_F(TextSizeSetting, ThemeTextResolvesAtTheDrawnSizeFromAStrikeOfItsOwn) {
    IRPrefab::Text::setDefault(m_mono, 16);
    IRPrefab::Text::setTextScale(2);

    IRPrefab::Text::TextSpec themeText = themeTextNextFrame();
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    EXPECT_EQ(themeText.sizePx_, 16);
    EXPECT_EQ(themeText.native_.strike_->pixelSize_, 16);
    EXPECT_EQ(themeText.native_.factor_, 2) << "unregistered: the 16 strike, replicated";

    IRPrefab::Text::registerTextSizeSetting();
    EXPECT_TRUE(IRPrefab::Widget::defaultTheme().snapSizeToStrikes_);
    themeText = themeTextNextFrame();
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    EXPECT_EQ(themeText.sizePx_, 18);
    EXPECT_EQ(themeText.native_.strike_->pixelSize_, 36);
    EXPECT_EQ(themeText.native_.factor_, 1);

    // The theme resolves at the scale the frame latched, not the setting's
    // value since.
    IRPrefab::Text::setTextScale(1);
    themeText = IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    EXPECT_EQ(themeText.sizePx_, 18);
    themeText = themeTextNextFrame();
    EXPECT_EQ(themeText.sizePx_, 16);
    EXPECT_EQ(themeText.native_.strike_->pixelSize_, 16);
    EXPECT_EQ(themeText.native_.factor_, 1);
}

TEST_F(TextSizeSetting, ADefaultFontWithNoStrikesListsNothing) {
    IRPrefab::Text::registerTextSizeSetting();
    ASSERT_EQ(IRPrefab::Text::defaultFont(), IRRender::kInvalidFontId);
    EXPECT_TRUE(labels().empty());
    EXPECT_EQ(registry().get(IRPrefab::Text::kTextSizeSettingName), -1.0f);
    const int before = IRPrefab::Text::defaultSizePx();
    registry().set(IRPrefab::Text::kTextSizeSettingName, 0.0f);
    EXPECT_EQ(IRPrefab::Text::defaultSizePx(), before);
    EXPECT_EQ(IRPrefab::Text::defaultDrawnSizePx(), before);
}

TEST_F(TextSizeSetting, RegisteringTwiceKeepsOneDescribedRow) {
    IRPrefab::Text::registerTextSizeSetting();
    IRPrefab::Text::registerTextSizeSetting();
    int rows = 0;
    for (const auto &entry : registry().settings_) {
        rows += entry.name_ == IRPrefab::Text::kTextSizeSettingName ? 1 : 0;
    }
    EXPECT_EQ(rows, 1);
    const auto *entry = registry().find(IRPrefab::Text::kTextSizeSettingName);
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->kind_, IRComponents::SettingEntry::Kind::ENUM);
    EXPECT_FALSE(entry->description_.empty());
}

} // namespace
