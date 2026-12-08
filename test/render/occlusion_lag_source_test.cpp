#include <gtest/gtest.h>

#include <irreden/render/occlusion_lag_source.hpp>

namespace {

using IRPrefab::OcclusionCull::buildsDistanceHiZ;
using IRPrefab::OcclusionCull::LagSource;
using IRPrefab::OcclusionCull::LagSourceView;

LagSourceView steadyView() {
    return {
        .cameraIso_ = IRMath::vec2(10.0f, -4.0f),
        .zoom_ = IRMath::vec2(2.0f),
        .density_ = 1,
        .cutThreshold_ = 50.0f,
        .backingResized_ = false,
    };
}

TEST(OcclusionLagSource, FinalDistanceBuildIsDisabledWithoutAConsumer) {
    EXPECT_FALSE(buildsDistanceHiZ(false));
    EXPECT_FALSE(buildsDistanceHiZ(true));
}

TEST(OcclusionLagSource, FirstEnabledFrameIsStaleThenTheSteadyViewIsNot) {
    LagSource lag;
    EXPECT_TRUE(lag.advance(true, steadyView()));
    EXPECT_FALSE(lag.advance(true, steadyView()));
    EXPECT_FALSE(lag.advance(true, steadyView()));
}

TEST(OcclusionLagSource, FrameAfterAReEnableIsStale) {
    LagSource lag;
    lag.advance(true, steadyView());
    ASSERT_FALSE(lag.advance(true, steadyView()));
    EXPECT_TRUE(lag.advance(false, {}));
    EXPECT_FALSE(buildsDistanceHiZ(false));
    EXPECT_TRUE(lag.advance(true, steadyView()));
    EXPECT_FALSE(lag.advance(true, steadyView()));
}

TEST(OcclusionLagSource, ViewDiscontinuitiesAreStaleForOneFrame) {
    LagSource lag;
    lag.advance(true, steadyView());
    ASSERT_FALSE(lag.advance(true, steadyView()));

    LagSourceView cut = steadyView();
    cut.cameraIso_ += IRMath::vec2(51.0f, 0.0f);
    EXPECT_TRUE(lag.advance(true, cut));
    EXPECT_FALSE(lag.advance(true, cut));

    LagSourceView pan = cut;
    pan.cameraIso_ += IRMath::vec2(49.0f, 0.0f);
    EXPECT_FALSE(lag.advance(true, pan));

    LagSourceView zoomed = pan;
    zoomed.zoom_ = IRMath::vec2(4.0f);
    EXPECT_TRUE(lag.advance(true, zoomed));

    LagSourceView denser = zoomed;
    denser.density_ = 2;
    EXPECT_TRUE(lag.advance(true, denser));

    LagSourceView resized = denser;
    resized.backingResized_ = true;
    EXPECT_TRUE(lag.advance(true, resized));
    resized.backingResized_ = false;
    EXPECT_FALSE(lag.advance(true, resized));
}

} // namespace
