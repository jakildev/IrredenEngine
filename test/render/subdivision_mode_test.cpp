#include <gtest/gtest.h>
#include <irreden/render/ir_render_types.hpp>

TEST(SubdivisionModeNameTest, ParsesAcceptedNames) {
    EXPECT_EQ(IRRender::subdivisionModeFromString("none"), IRRender::SubdivisionMode::NONE);
    EXPECT_EQ(
        IRRender::subdivisionModeFromString("position"),
        IRRender::SubdivisionMode::POSITION_ONLY
    );
    EXPECT_EQ(
        IRRender::subdivisionModeFromString("position_only"),
        IRRender::SubdivisionMode::POSITION_ONLY
    );
    EXPECT_EQ(IRRender::subdivisionModeFromString("full"), IRRender::SubdivisionMode::FULL);
    EXPECT_FALSE(IRRender::subdivisionModeFromString("smooth").has_value());
}

TEST(SubdivisionModeNameTest, CanonicalNamesRoundTrip) {
    for (const auto mode : {
             IRRender::SubdivisionMode::NONE,
             IRRender::SubdivisionMode::POSITION_ONLY,
             IRRender::SubdivisionMode::FULL,
         }) {
        const char *name = IRRender::subdivisionModeName(mode);
        EXPECT_EQ(IRRender::subdivisionModeFromString(name), mode);
    }
}
