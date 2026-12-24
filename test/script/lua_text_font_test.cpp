#include <gtest/gtest.h>

#include "common/lua_test_support.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/command/command_manager.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/components/component_text_style_lua.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

using IRComponents::C_TextStyle;

const std::string kMonoPath =
    (std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono.irfont").generic_string();

// IRText.loadFont / setDefault / measure and the font fields of C_TextStyle,
// driven through Lua against the font library singleton.
//
// m_lua is declared FIRST so it is destroyed LAST (test/CLAUDE.md).
class LuaTextFont : public testing::Test {
  protected:
    LuaTextFont() {
        m_lua.bindLuaDrivenEcs();
        m_lua.bindLuaCommands();
        m_lua.registerType<IRMath::Color, IRMath::Color(int, int, int, int)>(
            "Color",
            "red",
            &IRMath::Color::red_
        );
        m_lua.registerTypeFromTraits<C_TextStyle>();
        // A CPU-only atlas: resolving a native spec makes its strike resident.
        IRPrefab::Text::library().atlas_ = IRRender::GlyphAtlas(1024, false);
        m_lua.lua()["kMonoPath"] = kMonoPath;
    }

    void TearDown() override {
        m_entityManager.destroyAllEntities();
    }

    // The screen text route a running GUI publishes each frame, here at 4x2
    // device pixels per GUI texel.
    void enableNativeRoute() {
        auto &queue = IRPrefab::Text::screenQueue();
        queue.nativeEnabled_ = true;
        queue.canvasSize_ = {640, 720};
        queue.texelScreenPx_ = {4.0f, 2.0f};
        IRPrefab::Text::resetScreenQueue(queue);
    }

    void run(const char *script) {
        auto result = m_lua.lua().safe_script(script, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    }

    template <typename T> T eval(const char *expr) {
        auto result =
            m_lua.lua().safe_script(std::string("return ") + expr, sol::script_pass_on_error);
        EXPECT_TRUE(result.valid()) << (result.valid() ? "" : result.get<sol::error>().what());
        return result.valid() ? result.get<T>() : T{};
    }

    // The `width, height` pair @p expr yields.
    IRMath::ivec2 evalExtent(const char *expr) {
        const auto [width, height] = eval<std::tuple<int, int>>(expr);
        return {width, height};
    }

    std::string error(const char *script) {
        return IRTest::scriptError(m_lua.lua(), script);
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRCommand::CommandManager m_commandManager;
};

TEST_F(LuaTextFont, LoadReturnsOneHandlePerPath) {
    run("mono = IRText.loadFont(kMonoPath)");
    const auto font = eval<IRRender::FontId>("mono");
    EXPECT_NE(font, IRRender::kInvalidFontId);
    EXPECT_TRUE(IRPrefab::Text::isLoaded(font));
    EXPECT_EQ(eval<IRRender::FontId>("IRText.loadFont(kMonoPath)"), font);
    EXPECT_EQ(IRPrefab::Text::library().families_.size(), 1u);
}

TEST_F(LuaTextFont, LoadMissingFileRaises) {
    const std::string missing = error("IRText.loadFont('no_such_dir/no_such_font.irfont')");
    EXPECT_NE(missing.find("IRText.loadFont: "), std::string::npos) << missing;
    EXPECT_GT(missing.size(), std::string("IRText.loadFont: ").size()) << missing;

    const std::string extension = error("IRText.loadFont('font.woff')");
    EXPECT_NE(extension.find("IRText.loadFont: unsupported font file extension"), std::string::npos)
        << extension;
    EXPECT_TRUE(IRPrefab::Text::library().families_.empty());
}

TEST_F(LuaTextFont, SetDefaultSetsTheWidgetFont) {
    run("mono = IRText.loadFont(kMonoPath)\nIRText.setDefault(mono, 16)");
    const IRPrefab::Widget::WidgetTheme &theme = IRPrefab::Widget::defaultTheme();
    EXPECT_EQ(theme.font_, eval<IRRender::FontId>("mono"));
    EXPECT_EQ(theme.sizePx_, 16);

    for (const char *call : {"IRText.setDefault(mono + 1, 12)", "IRText.setDefault(nil, 12)"}) {
        EXPECT_NE(error(call).find("IRText.setDefault: font must be"), std::string::npos) << call;
    }
    for (const char *call : {"IRText.setDefault(mono, 0)", "IRText.setDefault(mono, 12.5)"}) {
        EXPECT_NE(error(call).find("IRText.setDefault: sizePx must be"), std::string::npos) << call;
    }
    EXPECT_EQ(theme.sizePx_, 16);
}

TEST_F(LuaTextFont, CppSetDefaultRejectsAnUnloadedFontAndANonPositiveSize) {
    EXPECT_THROW(IRPrefab::Text::setDefault(1, 12), std::runtime_error);
    const IRRender::FontId font = IRPrefab::Text::loadFont(kMonoPath);
    ASSERT_NE(font, IRRender::kInvalidFontId);
    EXPECT_THROW(IRPrefab::Text::setDefault(font, 0), std::runtime_error);
    EXPECT_EQ(IRPrefab::Text::defaultFont(), IRRender::kInvalidFontId);

    IRPrefab::Text::setDefault(font, 14);
    EXPECT_EQ(IRPrefab::Text::defaultFont(), font);
    IRPrefab::Text::setDefault(IRRender::kInvalidFontId, 12);
    EXPECT_EQ(IRPrefab::Text::defaultFont(), IRRender::kInvalidFontId);
}

TEST_F(LuaTextFont, MeasureMatchesCpp) {
    enableNativeRoute();
    run(
        "mono = IRText.loadFont(kMonoPath)\nw, h = IRText.measure('Ag', { font = mono, size = 12 })"
    );
    const auto font = eval<IRRender::FontId>("mono");
    const IRPrefab::Text::TextSpec spec = IRPrefab::Text::resolve({.font_ = font, .sizePx_ = 12});
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    const IRMath::ivec2 expected = IRPrefab::Text::measure("Ag", spec).size_;
    EXPECT_GT(expected.x, 0);
    EXPECT_GT(expected.y, 0);
    EXPECT_NE(expected, IRPrefab::Text::measure("Ag", {}).size_);
    EXPECT_EQ(eval<int>("w"), expected.x);
    EXPECT_EQ(eval<int>("h"), expected.y);

    // An omitted font and size take the default.
    run("IRText.setDefault(mono, 12)\ndw, dh = IRText.measure('Ag', {})");
    EXPECT_EQ(eval<int>("dw"), expected.x);
    EXPECT_EQ(eval<int>("dh"), expected.y);
}

TEST_F(LuaTextFont, AFontSpecWithoutAScreenRouteMeasuresAsTheLatticeLargeSet) {
    run("mono = IRText.loadFont(kMonoPath)\nw, h = IRText.measure('Ag', { font = mono })");
    const IRMath::ivec2 lattice = IRPrefab::Text::measure("Ag", {}).size_;
    EXPECT_EQ(eval<int>("w"), lattice.x);
    EXPECT_EQ(eval<int>("h"), lattice.y);
}

TEST_F(LuaTextFont, MeasureCaptionMeasuresASizeInTheNativeThemeFont) {
    enableNativeRoute();
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        IRText.setDefault(mono, 12)
        w, h = IRText.measureCaption('Ag', IRText.Size.SMALL)
        dw, dh = IRText.measureCaption('Ag')
        fw, fh = IRText.measure('Ag', IRText.Size.SMALL)
    )lua");
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    const IRMath::ivec2 drawn =
        IRPrefab::Text::measure(
            "Ag",
            IRPrefab::Widget::detail::widgetTextSpec(themeText, IRRender::TextSize::SMALL)
        )
            .size_;
    EXPECT_EQ(evalExtent("w, h"), drawn);
    EXPECT_EQ(evalExtent("dw, dh"), drawn);

    const IRMath::ivec2 lattice =
        IRPrefab::Text::measure("Ag", {IRRender::TextSize::SMALL, 1, 0}).size_;
    EXPECT_EQ(evalExtent("fw, fh"), lattice);
    EXPECT_NE(drawn, lattice);
}

TEST_F(LuaTextFont, MeasureCaptionWithoutANativeThemeFontMeasuresTheLatticeSet) {
    const IRMath::ivec2 small =
        IRPrefab::Text::measure("Ag", {IRRender::TextSize::SMALL, 1, 0}).size_;
    const IRMath::ivec2 large = IRPrefab::Text::measure("Ag", {}).size_;
    ASSERT_NE(small, large);

    // A default font with no live route, then a live route with no default font.
    run("mono = IRText.loadFont(kMonoPath)\nIRText.setDefault(mono, 12)");
    EXPECT_EQ(evalExtent("IRText.measureCaption('Ag', IRText.Size.SMALL)"), small);
    EXPECT_EQ(evalExtent("IRText.measureCaption('Ag', { font = mono, size = 16 })"), large);
    IRPrefab::Text::setDefault(IRRender::kInvalidFontId, 12);
    enableNativeRoute();
    EXPECT_EQ(evalExtent("IRText.measureCaption('Ag', IRText.Size.SMALL)"), small);
    EXPECT_EQ(evalExtent("IRText.measureCaption('Ag')"), large);
}

TEST_F(LuaTextFont, MeasureCaptionMeasuresAFontSpecAsItsWidgetDraws) {
    enableNativeRoute();
    // Measured before any widget names the 16 px face. The font has no strike
    // that fits 1 px, so that spec falls back to the default font.
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        IRText.setDefault(mono, 12)
        w, h = IRText.measureCaption('Ag', { font = mono, size = 16 })
        fw, fh = IRText.measureCaption('Ag', { font = mono, size = 1 })
        label = IRGui.makeLabel(0, 0, 'Ag', nil, { font = mono, size = 16 })
        fallback = IRGui.makeLabel(0, 0, 'Ag', nil, { font = mono, size = 1 })
    )lua");
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    const auto drawn = [&](const char *label) {
        const IRPrefab::WidgetText::TextRun textRun = IRPrefab::WidgetText::label(
            IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>(label)),
            IRMath::ivec2(0),
            themeText
        );
        return IRPrefab::Text::measure(textRun.text_, *textRun.spec_).size_;
    };
    EXPECT_EQ(evalExtent("w, h"), drawn("label"));
    EXPECT_EQ(evalExtent("fw, fh"), drawn("fallback"));
    EXPECT_EQ(evalExtent("fw, fh"), IRPrefab::Text::measure("Ag", themeText).size_);
    EXPECT_NE(drawn("label"), drawn("fallback"));
}

TEST_F(LuaTextFont, MeasureCaptionRejectsABadSpec) {
    EXPECT_NE(
        error("IRText.measureCaption('A', 'SMALL')").find("IRText.measureCaption: size must be"),
        std::string::npos
    );
    EXPECT_NE(
        error("IRText.measureCaption('A', { px = 12 })")
            .find("IRText.measureCaption: a font spec takes only the keys font and size"),
        std::string::npos
    );
}

TEST_F(LuaTextFont, ABadFontSpecRaisesWithTheCallersName) {
    run("mono = IRText.loadFont(kMonoPath)");
    EXPECT_NE(
        error("IRText.measure('A', { font = mono, px = 12 })")
            .find("IRText.measure: a font spec takes only the keys font and size"),
        std::string::npos
    );
    EXPECT_NE(
        error("IRText.measure('A', { font = 0 })").find("IRText.measure: font must be"),
        std::string::npos
    );
    EXPECT_NE(
        error("IRText.measure('A', { size = -3 })")
            .find("IRText.measure: a font spec's size must be"),
        std::string::npos
    );
    const std::string wrongType = error("IRGui.makeLabel(0, 0, 'L', nil, 'big')");
    EXPECT_NE(wrongType.find("IRGui.makeLabel: size must be"), std::string::npos) << wrongType;
    EXPECT_NE(wrongType.find("or a font spec"), std::string::npos) << wrongType;
}

TEST_F(LuaTextFont, AWidgetFontSpecDrawsTheWidgetInItsOwnFace) {
    enableNativeRoute();
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        IRText.setDefault(mono, 12)
        label = IRGui.makeLabel(0, 0, 'Ag', nil, { font = mono, size = 16 })
        themed = IRGui.makeLabel(0, 0, 'Ag')
        button = IRGui.makeButton(0, 0, 60, 30, 'Ag', nil, { font = mono, size = 16 })
        sx, sy = IRGui.glyphStep({ font = mono, size = 16 })
        lx, ly = IRGui.glyphStep(IRText.Size.LARGE)
    )lua");
    const auto font = eval<IRRender::FontId>("mono");
    const auto &label =
        IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>("label"));
    const auto &themed =
        IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>("themed"));
    EXPECT_EQ(label.font_.font_, font);
    EXPECT_EQ(label.font_.sizePx_, 16);
    EXPECT_EQ(themed.font_.font_, IRRender::kInvalidFontId);

    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    const IRPrefab::Text::TextSpec own =
        *IRPrefab::WidgetText::label(label, IRMath::ivec2(0), themeText).spec_;
    ASSERT_TRUE(IRPrefab::Text::isNative(own));
    EXPECT_EQ(own.font_, font);
    EXPECT_EQ(own.sizePx_, 16);
    EXPECT_EQ(own.native_.strike_->pixelSize_, 16);

    // The widget's face measures apart from the theme's 12 px one.
    const IRPrefab::Text::TextSpec theme =
        *IRPrefab::WidgetText::label(themed, IRMath::ivec2(0), themeText).spec_;
    EXPECT_EQ(theme.sizePx_, 12);
    EXPECT_NE(IRPrefab::Text::measure("Ag", own).size_, IRPrefab::Text::measure("Ag", theme).size_);

    const auto buttonId = eval<IREntity::EntityId>("button");
    const IRPrefab::Text::TextSpec caption =
        *IRPrefab::WidgetText::buttonCaption(
             IREntity::getComponent<IRComponents::C_Widget>(buttonId),
             IREntity::getComponent<IRComponents::C_WidgetButton>(buttonId),
             IRMath::ivec2(0),
             themeText
        )
             .spec_;
    EXPECT_EQ(caption.native_.strike_, own.native_.strike_);

    // Drawing a label queues glyphs from its own strike, and no lattice glyphs:
    // the 16 px face's glyphs stand taller than the theme's 12 px ones.
    const auto tallestQueuedGlyph = [&](const IRComponents::C_WidgetLabel &data) {
        IRComponents::C_ScreenTextQueue &queue = IRPrefab::Text::screenQueue();
        IRPrefab::Text::resetScreenQueue(queue);
        std::vector<IRRender::GlyphDrawCommand> lattice;
        IRPrefab::WidgetText::queue(
            lattice,
            IRPrefab::WidgetText::label(data, IRMath::ivec2(0), themeText),
            queue.canvasSize_,
            IRMath::IRColors::kWhite
        );
        EXPECT_TRUE(lattice.empty());
        EXPECT_FALSE(queue.instances_.empty());
        int tallest = 0;
        for (const IRComponents::ScreenTextInstance &instance : queue.instances_) {
            tallest = IRMath::max(tallest, instance.atlasSize_.y);
        }
        return tallest;
    };
    EXPECT_GT(tallestQueuedGlyph(label), tallestQueuedGlyph(themed));

    EXPECT_EQ(eval<int>("sx"), IRPrefab::Text::advance(own));
    EXPECT_EQ(eval<int>("sy"), IRPrefab::Text::lineHeight(own));
    EXPECT_NE(eval<int>("sy"), eval<int>("ly"));
}

TEST_F(LuaTextFont, PanelFontSpecIsValidatedBeforeTheWidgetExists) {
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        panel = IRGui.makePanel(0, 0, 80, 40, 'T', nil, nil, { font = mono, size = 16 })
        plain = IRGui.makePanel(0, 50, 80, 40)
    )lua");
    const auto font = eval<IRRender::FontId>("mono");
    const auto &panel =
        IREntity::getComponent<IRComponents::C_WidgetPanel>(eval<IREntity::EntityId>("panel"));
    const auto &plain =
        IREntity::getComponent<IRComponents::C_WidgetPanel>(eval<IREntity::EntityId>("plain"));
    EXPECT_EQ(panel.font_.font_, font);
    EXPECT_EQ(panel.font_.sizePx_, 16);
    EXPECT_EQ(plain.font_.font_, IRRender::kInvalidFontId);

    const std::size_t before = m_entityManager.getLiveEntityCount();
    for (const char *call : {
             "IRGui.makePanel(0, 0, 80, 40, 'T', nil, nil, { font = mono, nope = 1 })",
             "IRGui.makePanel(0, 0, 80, 40, 'T', nil, nil, { font = mono, size = 0 })",
             "IRGui.makePanel(0, 0, 80, 40, 'T', nil, nil, IRText.Size.SMALL)",
         }) {
        const std::string message = error(call);
        EXPECT_NE(message.find("IRGui.makePanel"), std::string::npos) << message;
        EXPECT_EQ(m_entityManager.getLiveEntityCount(), before);
    }
}

// The first draw of a custom-font widget finds its strike resident: the
// builder prepared the face and the widget beginTick prepass resolved it, so
// the per-entity layout neither resolves nor uploads. No `IRGui.glyphStep`
// runs first.
TEST_F(LuaTextFont, AWidgetBuilderPreparesItsFaceForTheFirstDraw) {
    enableNativeRoute();
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        label = IRGui.makeLabel(0, 0, 'Ag', nil, { font = mono, size = 24 })
        plain = IRGui.makeLabel(0, 0, 'Ag')
    )lua");
    const auto font = eval<IRRender::FontId>("mono");
    auto &fonts = IRPrefab::Text::library();
    const IRRender::FontStrike *builtStrike =
        IRPrefab::Text::strike(fonts, font, 24, IRRender::FontWeight::REGULAR);
    ASSERT_NE(builtStrike, nullptr);
    const std::uint32_t builtId = builtStrike->atlasId_;
    EXPECT_NE(IRPrefab::Text::detail::findPreparedFace(fonts, font, 24), nullptr);

    IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    EXPECT_NE(fonts.atlas_.find({builtId, U'A'}), nullptr);
    const auto queueLabel = [&](const IRComponents::C_WidgetLabel &data) {
        IRComponents::C_ScreenTextQueue &queue = IRPrefab::Text::screenQueue();
        IRPrefab::Text::resetScreenQueue(queue);
        std::vector<IRRender::GlyphDrawCommand> lattice;
        const IRPrefab::WidgetText::TextRun run =
            IRPrefab::WidgetText::label(data, IRMath::ivec2(0), themeText);
        IRPrefab::WidgetText::queue(lattice, run, queue.canvasSize_, IRMath::IRColors::kWhite);
        return *run.spec_;
    };
    const IRPrefab::Text::TextSpec built = queueLabel(
        IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>("label"))
    );
    ASSERT_TRUE(IRPrefab::Text::isNative(built));
    EXPECT_EQ(built.native_.strikeId_, builtId);
    EXPECT_FALSE(IRPrefab::Text::screenQueue().instances_.empty());

    // A face written onto a widget without a builder (as a save restores it)
    // is never resolved by the per-entity layout: it draws in the theme's spec,
    // uploads nothing and leaves the face table as it was until the next
    // beginTick prepass prepares it.
    auto &plain =
        IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>("plain"));
    plain.font_ = {font, 20};
    const IRRender::FontStrike *unpreparedStrike =
        IRPrefab::Text::strike(fonts, font, 20, IRRender::FontWeight::REGULAR);
    ASSERT_NE(unpreparedStrike, nullptr);
    const std::uint32_t unpreparedId = unpreparedStrike->atlasId_;
    const std::size_t faces = fonts.preparedFaces_.size();
    const std::size_t buckets = fonts.preparedFaces_.bucket_count();
    const IRPrefab::Text::TextSpec unprepared = queueLabel(plain);
    EXPECT_NE(unprepared.sizePx_, 20);
    EXPECT_EQ(fonts.atlas_.find({unpreparedId, U'A'}), nullptr);
    EXPECT_EQ(fonts.preparedFaces_.size(), faces);
    EXPECT_EQ(fonts.preparedFaces_.bucket_count(), buckets);
    EXPECT_EQ(IRPrefab::Text::detail::findPreparedFace(fonts, font, 20), nullptr);

    themeText = IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    EXPECT_NE(fonts.atlas_.find({unpreparedId, U'A'}), nullptr);
    const IRPrefab::Text::TextSpec prepared = queueLabel(plain);
    ASSERT_TRUE(IRPrefab::Text::isNative(prepared));
    EXPECT_EQ(prepared.native_.strikeId_, unpreparedId);
}

// A face prepared under a font id before that font is loaded resolves at the
// first prepass after the load.
TEST_F(LuaTextFont, AFacePreparedBeforeItsFontLoadsResolvesAfterTheLoad) {
    enableNativeRoute();
    auto &fonts = IRPrefab::Text::library();
    const auto nextId = static_cast<IRRender::FontId>(fonts.families_.size() + 1);
    IRPrefab::Text::prepareFace(fonts, nextId, 16);
    ASSERT_NE(IRPrefab::Text::detail::findPreparedFace(fonts, nextId, 16), nullptr);
    IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    EXPECT_EQ(IRPrefab::Text::preparedSpec(themeText, nextId, 16), nullptr);

    run("mono = IRText.loadFont(kMonoPath)");
    ASSERT_EQ(eval<IRRender::FontId>("mono"), nextId);
    themeText = IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    const IRPrefab::Text::TextSpec *spec = IRPrefab::Text::preparedSpec(themeText, nextId, 16);
    ASSERT_NE(spec, nullptr);
    ASSERT_EQ(spec->native_.chain_.size(), 1u);
    EXPECT_EQ(spec->native_.strike_->pixelSize_, 16);
    EXPECT_NE(fonts.atlas_.find({spec->native_.strikeId_, U'A'}), nullptr);
}

TEST_F(LuaTextFont, AWidgetFontSpecWithoutAScreenRouteDrawsTheLatticeLargeSet) {
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        label = IRGui.makeLabel(0, 0, 'L', nil, { font = mono, size = 16 })
        sx, sy = IRGui.glyphStep({ font = mono })
        lx, ly = IRGui.glyphStep(IRText.Size.LARGE)
    )lua");
    const auto &label =
        IREntity::getComponent<IRComponents::C_WidgetLabel>(eval<IREntity::EntityId>("label"));
    EXPECT_EQ(label.textSize_, IRRender::TextSize::LARGE);
    EXPECT_EQ(label.font_.font_, eval<IRRender::FontId>("mono"));
    const IRPrefab::Text::TextSpec spec = *IRPrefab::WidgetText::label(
                                               label,
                                               IRMath::ivec2(0),
                                               IRPrefab::WidgetText::latticeThemeText()
    )
                                               .spec_;
    EXPECT_FALSE(IRPrefab::Text::isNative(spec));
    EXPECT_EQ(spec.size_, IRRender::TextSize::LARGE);
    EXPECT_EQ(eval<int>("sx"), eval<int>("lx"));
    EXPECT_EQ(eval<int>("sy"), eval<int>("ly"));
}

TEST_F(LuaTextFont, TextStyleCarriesAFontAndPixelSize) {
    run(R"lua(
        mono = IRText.loadFont(kMonoPath)
        style = C_TextStyle.new()
        before = style.font
        style.font = mono
        style.sizePx = 16
    )lua");
    EXPECT_TRUE(eval<sol::object>("before").get_type() == sol::type::lua_nil);
    const auto style = eval<C_TextStyle>("style");
    EXPECT_EQ(style.font_, eval<IRRender::FontId>("mono"));
    EXPECT_EQ(style.sizePx_, 16);
    EXPECT_EQ(eval<int>("style.sizePx"), 16);

    EXPECT_NE(error("style.font = 7").find("C_TextStyle.font: font must be"), std::string::npos);
    EXPECT_NE(
        error("style.sizePx = 0").find("C_TextStyle.sizePx: sizePx must be"),
        std::string::npos
    );
    run("style.font = nil");
    EXPECT_EQ(eval<C_TextStyle>("style").font_, IRRender::kInvalidFontId);
}

} // namespace
