#include <gtest/gtest.h>

#include <irreden/ir_constants.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/update/components/component_periodic_idle.hpp>

namespace {

using IRComponents::C_PeriodicIdle;
using IRComponents::PeriodStage;

void expectStage(const PeriodStage &actual, const PeriodStage &expected) {
    EXPECT_FLOAT_EQ(actual.startAngle_, expected.startAngle_);
    EXPECT_FLOAT_EQ(actual.endAngle_, expected.endAngle_);
    EXPECT_FLOAT_EQ(actual.startTValue_, expected.startTValue_);
    EXPECT_FLOAT_EQ(actual.endTValue_, expected.endTValue_);
    EXPECT_EQ(actual.easingFunction_, expected.easingFunction_);
    EXPECT_EQ(actual.isReversed_, expected.isReversed_);
}

TEST(PeriodicIdleReverseLoopTest, MirrorsEveryStageAcrossPi) {
    C_PeriodicIdle idle{1.0f, 1.0f};
    idle.addStagePeriodRange(0.0f, 1.0f, -1.0f, 0.25f, IREasingFunctions::kLinearInterpolation);
    idle.addStagePeriodRange(1.0f, 3.0f, 0.25f, 1.0f, IREasingFunctions::kBackEaseOut);

    idle.makeReverseLoop();

    ASSERT_EQ(idle.stages_.size(), 4u);
    const PeriodStage expected[] = {
        {0.0f, 1.0f, -1.0f, 0.25f, IREasingFunctions::kLinearInterpolation},
        {1.0f, 3.0f, 0.25f, 1.0f, IREasingFunctions::kBackEaseOut},
        // Mirrors keep the source value pair, and a back ease loses its overshoot.
        {IRMath::kTwoPi - 3.0f,
         IRMath::kTwoPi - 1.0f,
         0.25f,
         1.0f,
         IREasingFunctions::kCubicEaseOut,
         true},
        {IRMath::kTwoPi - 1.0f,
         IRMath::kTwoPi,
         -1.0f,
         0.25f,
         IREasingFunctions::kLinearInterpolation,
         true},
    };
    for (int i = 0; i < 4; ++i) {
        SCOPED_TRACE(i);
        expectStage(idle.stages_[i], expected[i]);
    }
}

} // namespace
