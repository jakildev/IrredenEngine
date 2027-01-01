#include <gtest/gtest.h>

#include <irreden/render/widgets.hpp>

#include <initializer_list>
#include <vector>

namespace {

using Kind = IRComponents::WidgetKind;
using Names = std::vector<IRSystem::SystemName>;

Names inputNames(std::initializer_list<Kind> kinds) {
    return IRPrefab::Widget::detail::selectedSystemNames(
        kinds,
        IRPrefab::Widget::detail::SuiteEvent::INPUT
    );
}

Names renderNames(std::initializer_list<Kind> kinds) {
    return IRPrefab::Widget::detail::selectedSystemNames(
        kinds,
        IRPrefab::Widget::detail::SuiteEvent::RENDER
    );
}

Names renderNamesAfterText(std::initializer_list<Kind> kinds) {
    return IRPrefab::Widget::detail::selectedSystemNames(
        kinds,
        IRPrefab::Widget::detail::SuiteEvent::RENDER,
        false
    );
}

TEST(WidgetSuiteTest, EmptyKindSetCreatesNoSystems) {
    EXPECT_TRUE(inputNames({}).empty());
    EXPECT_TRUE(renderNames({}).empty());
}

TEST(WidgetSuiteTest, EachKindSelectsItsInputSystems) {
    EXPECT_EQ(inputNames({Kind::PANEL}), Names({}));
    EXPECT_EQ(inputNames({Kind::LABEL}), Names({}));
    EXPECT_EQ(inputNames({Kind::BUTTON}), Names({IRSystem::WIDGET_INPUT}));
    EXPECT_EQ(
        inputNames({Kind::SLIDER}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_SLIDER})
    );
    EXPECT_EQ(
        inputNames({Kind::CHECKBOX}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_CHECKBOX})
    );
    EXPECT_EQ(
        inputNames({Kind::LIST}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_LIST})
    );
    EXPECT_EQ(
        inputNames({Kind::TABLE}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_TABLE})
    );
    EXPECT_EQ(
        inputNames({Kind::DROPDOWN}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_DROPDOWN})
    );
    EXPECT_EQ(
        inputNames({Kind::RADIO}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_RADIO})
    );
    EXPECT_EQ(
        inputNames({Kind::TEXT_INPUT}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_TEXT_INPUT})
    );
    EXPECT_EQ(
        inputNames({Kind::SCROLL}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_SCROLL})
    );
    EXPECT_EQ(inputNames({Kind::COLOR_SWATCH}), Names({IRSystem::WIDGET_INPUT}));
    EXPECT_EQ(inputNames({Kind::HIT_REGION}), Names({IRSystem::WIDGET_INPUT}));
    EXPECT_EQ(
        inputNames({Kind::NUMBER_FIELD}),
        Names({IRSystem::WIDGET_INPUT, IRSystem::WIDGET_APPLY_NUMBER_FIELD})
    );
    EXPECT_EQ(inputNames({Kind::IMAGE}), Names({}));
}

TEST(WidgetSuiteTest, EachKindSelectsItsRenderSystems) {
    EXPECT_EQ(
        renderNames({Kind::PANEL}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_PANEL})
    );
    EXPECT_EQ(
        renderNames({Kind::LABEL}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_LABEL})
    );
    EXPECT_EQ(
        renderNames({Kind::BUTTON}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_BUTTON})
    );
    EXPECT_EQ(
        renderNames({Kind::SLIDER}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_SLIDER})
    );
    EXPECT_EQ(
        renderNames({Kind::CHECKBOX}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_CHECKBOX})
    );
    EXPECT_EQ(
        renderNames({Kind::LIST}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_LIST})
    );
    EXPECT_EQ(
        renderNames({Kind::DROPDOWN}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_DROPDOWN})
    );
    EXPECT_EQ(
        renderNames({Kind::RADIO}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_RADIO})
    );
    EXPECT_EQ(
        renderNames({Kind::TEXT_INPUT}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_TEXT_INPUT})
    );
    EXPECT_EQ(
        renderNames({Kind::SCROLL}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_SCROLL})
    );
    EXPECT_EQ(
        renderNames({Kind::COLOR_SWATCH}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_COLOR_SWATCH})
    );
    EXPECT_TRUE(renderNames({Kind::HIT_REGION}).empty());
    EXPECT_EQ(
        renderNames({Kind::NUMBER_FIELD}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_NUMBER_FIELD})
    );
    EXPECT_EQ(
        renderNames({Kind::IMAGE}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_IMAGE})
    );
    EXPECT_EQ(
        renderNames({Kind::TABLE}),
        Names({IRSystem::TEXT_TO_TRIXEL, IRSystem::WIDGET_RENDER_TABLE})
    );
}

TEST(WidgetSuiteTest, CombinedKindsFollowRequestedOrderWithDropdownsPaintedLast) {
    EXPECT_EQ(
        inputNames({Kind::DROPDOWN, Kind::SLIDER, Kind::CHECKBOX, Kind::SLIDER, Kind::BUTTON}),
        Names(
            {IRSystem::WIDGET_INPUT,
             IRSystem::WIDGET_APPLY_DROPDOWN,
             IRSystem::WIDGET_APPLY_SLIDER,
             IRSystem::WIDGET_APPLY_CHECKBOX}
        )
    );
    EXPECT_EQ(
        renderNames({Kind::DROPDOWN, Kind::IMAGE, Kind::PANEL, Kind::BUTTON}),
        Names(
            {IRSystem::TEXT_TO_TRIXEL,
             IRSystem::WIDGET_RENDER_IMAGE,
             IRSystem::WIDGET_RENDER_PANEL,
             IRSystem::WIDGET_RENDER_BUTTON,
             IRSystem::WIDGET_RENDER_DROPDOWN}
        )
    );
    EXPECT_EQ(
        renderNamesAfterText({Kind::DROPDOWN, Kind::DROPDOWN, Kind::LABEL}),
        Names({IRSystem::WIDGET_RENDER_LABEL, IRSystem::WIDGET_RENDER_DROPDOWN})
    );
}

TEST(WidgetSuiteTest, AfterTextVariantOmitsOnlyTextStage) {
    EXPECT_EQ(
        renderNamesAfterText({Kind::PANEL, Kind::DROPDOWN}),
        Names({IRSystem::WIDGET_RENDER_PANEL, IRSystem::WIDGET_RENDER_DROPDOWN})
    );
    EXPECT_TRUE(renderNamesAfterText({Kind::HIT_REGION}).empty());
}

} // namespace
