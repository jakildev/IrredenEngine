#include <stdexcept>

#include <gtest/gtest.h>

#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif
#include <glm/gtx/color_space.hpp>

#include <irreden/ir_math.hpp>
#include <irreden/math/color.hpp>
#include <irreden/math/easing_functions.hpp>

namespace {

constexpr float kTolerance = 1e-5f;

float expectedEase(IRMath::IREasingFunctions easing, float t) {
    switch (easing) {
    case IRMath::kLinearInterpolation:
        return glm::linearInterpolation(t);
    case IRMath::kQuadraticEaseIn:
        return glm::quadraticEaseIn(t);
    case IRMath::kQuadraticEaseOut:
        return glm::quadraticEaseOut(t);
    case IRMath::kQuadraticEaseInOut:
        return glm::quadraticEaseInOut(t);
    case IRMath::kCubicEaseIn:
        return glm::cubicEaseIn(t);
    case IRMath::kCubicEaseOut:
        return glm::cubicEaseOut(t);
    case IRMath::kCubicEaseInOut:
        return glm::cubicEaseInOut(t);
    case IRMath::kQuarticEaseIn:
        return glm::quarticEaseIn(t);
    case IRMath::kQuarticEaseOut:
        return glm::quarticEaseOut(t);
    case IRMath::kQuarticEaseInOut:
        return glm::quarticEaseInOut(t);
    case IRMath::kQuinticEaseIn:
        return glm::quinticEaseIn(t);
    case IRMath::kQuinticEaseOut:
        return glm::quinticEaseOut(t);
    case IRMath::kQuinticEaseInOut:
        return glm::quinticEaseInOut(t);
    case IRMath::kSineEaseIn:
        return glm::sineEaseIn(t);
    case IRMath::kSineEaseOut:
        return glm::sineEaseOut(t);
    case IRMath::kSineEaseInOut:
        return glm::sineEaseInOut(t);
    case IRMath::kCircularEaseIn:
        return glm::circularEaseIn(t);
    case IRMath::kCircularEaseOut:
        return glm::circularEaseOut(t);
    case IRMath::kCircularEaseInOut:
        return glm::circularEaseInOut(t);
    case IRMath::kExponentialEaseIn:
        return glm::exponentialEaseIn(t);
    case IRMath::kExponentialEaseOut:
        return glm::exponentialEaseOut(t);
    case IRMath::kExponentialEaseInOut:
        if (t == 0.0f) {
            return 0.0f;
        }
        if (t == 1.0f) {
            return 1.0f;
        }
        return glm::exponentialEaseInOut(t);
    case IRMath::kElasticEaseIn:
        return glm::elasticEaseIn(t);
    case IRMath::kElasticEaseOut:
        return glm::elasticEaseOut(t);
    case IRMath::kElasticEaseInOut:
        return glm::elasticEaseInOut(t);
    case IRMath::kBackEaseIn:
        return glm::backEaseIn(t, 0.0f);
    case IRMath::kBackEaseOut:
        return glm::backEaseOut(t, 6.0f);
    case IRMath::kBackEaseInOut:
        return glm::backEaseInOut(t, 0.5f);
    case IRMath::kBounceEaseIn:
        return glm::bounceEaseIn(t);
    case IRMath::kBounceEaseOut:
        return glm::bounceEaseOut(t);
    case IRMath::kBounceEaseInOut:
        return glm::bounceEaseInOut(t);
    }
    throw std::out_of_range("unknown easing function");
}

// Returns the HSV vec3 for a Color (H in [0,360), S and V in [0,1]).
auto hsvOf = [](const IRMath::Color &c) {
    return glm::hsvColor(glm::vec3(c.red_ / 255.0f, c.green_ / 255.0f, c.blue_ / 255.0f));
};

TEST(EasingTest, DispatchesAllEnumValues) {
    int exercised = 0;
    for (int value = IRMath::kLinearInterpolation; value <= IRMath::kBounceEaseInOut; ++value) {
        const auto easing = static_cast<IRMath::IREasingFunctions>(value);
        EXPECT_NEAR(IRMath::ease(easing, 0.0f), 0.0f, kTolerance) << value;
        EXPECT_NEAR(IRMath::ease(easing, 1.0f), 1.0f, kTolerance) << value;
        EXPECT_NEAR(IRMath::ease(easing, 0.5f), expectedEase(easing, 0.5f), kTolerance) << value;
        ++exercised;
    }
    EXPECT_EQ(exercised, 31);
}

TEST(EasingTest, RejectsOutOfRangeEnumValue) {
    EXPECT_THROW(IRMath::ease(static_cast<IRMath::IREasingFunctions>(31), 0.5f), std::out_of_range);
}

TEST(EasingTest, LinearInterpolationIsLinear) {
    EXPECT_NEAR(IRMath::ease(IRMath::kLinearInterpolation, 0.0f), 0.0f, kTolerance);
    EXPECT_NEAR(IRMath::ease(IRMath::kLinearInterpolation, 0.5f), 0.5f, kTolerance);
    EXPECT_NEAR(IRMath::ease(IRMath::kLinearInterpolation, 1.0f), 1.0f, kTolerance);
}

TEST(EasingTest, QuadraticCurvesHaveExpectedMidpoints) {
    EXPECT_LT(IRMath::ease(IRMath::kQuadraticEaseIn, 0.5f), 0.5f);
    EXPECT_GT(IRMath::ease(IRMath::kQuadraticEaseOut, 0.5f), 0.5f);
    EXPECT_NEAR(IRMath::ease(IRMath::kQuadraticEaseInOut, 0.5f), 0.5f, kTolerance);
}

TEST(EasingTest, EaseInIsMonotonicallyIncreasing) {
    float prev = IRMath::ease(IRMath::kCubicEaseIn, 0.0f);
    for (int i = 1; i <= 20; ++i) {
        float t = static_cast<float>(i) / 20.0f;
        float cur = IRMath::ease(IRMath::kCubicEaseIn, t);
        EXPECT_GE(cur, prev - kTolerance) << "cubic ease-in decreased at t=" << t;
        prev = cur;
    }
}

// ─────────────────────────────────────────────
// sortByHue / sortBySaturation / sortByValue / sortByLuminance
// ─────────────────────────────────────────────

TEST(ColorSortTest, SortByHueOrdersRedGreenBlue) {
    // Red hue≈0°, green≈120°, blue≈240° — after sort: R, G, B
    std::vector<IRMath::Color> colors = {
        {0, 0, 255, 255}, // blue
        {255, 0, 0, 255}, // red
        {0, 255, 0, 255}, // green
    };
    auto sorted = IRMath::sortByHue(colors);
    // Hue of sorted[0] ≤ sorted[1] ≤ sorted[2]
    EXPECT_LE(hsvOf(sorted[0]).x, hsvOf(sorted[1]).x);
    EXPECT_LE(hsvOf(sorted[1]).x, hsvOf(sorted[2]).x);
    // Specifically: red should be first, blue should be last
    EXPECT_EQ(sorted[0].red_, 255u);
    EXPECT_EQ(sorted[2].blue_, 255u);
}

TEST(ColorSortTest, SortBySaturationLowToHigh) {
    // Gray (sat≈0) should sort before fully-saturated red (sat≈1).
    std::vector<IRMath::Color> colors = {
        {255, 0, 0, 255},     // pure red, sat=1
        {200, 200, 200, 255}, // light gray, sat≈0
        {128, 64, 64, 255},   // muted, sat≈0.5
    };
    auto sorted = IRMath::sortBySaturation(colors);
    EXPECT_LE(hsvOf(sorted[0]).y, hsvOf(sorted[1]).y);
    EXPECT_LE(hsvOf(sorted[1]).y, hsvOf(sorted[2]).y);
}

TEST(ColorSortTest, SortByValueLowToHigh) {
    // Black (val=0) < dark (val≈0.5) < white (val=1).
    std::vector<IRMath::Color> colors = {
        {255, 255, 255, 255}, // white, val=1
        {0, 0, 0, 255},       // black, val=0
        {128, 128, 128, 255}, // gray, val≈0.5
    };
    auto sorted = IRMath::sortByValue(colors);
    EXPECT_LE(hsvOf(sorted[0]).z, hsvOf(sorted[1]).z);
    EXPECT_LE(hsvOf(sorted[1]).z, hsvOf(sorted[2]).z);
    EXPECT_EQ(sorted[0].red_, 0u);   // black first
    EXPECT_EQ(sorted[2].red_, 255u); // white last
}

TEST(ColorSortTest, SortByLuminanceLowToHigh) {
    // Luminance = 0.299R + 0.587G + 0.114B
    // Black < red (lum≈76) < green (lum≈150) < white (lum≈255)
    std::vector<IRMath::Color> colors = {
        {0, 255, 0, 255},   // green ~150
        {255, 255, 255, 255}, // white ~255
        {0, 0, 0, 255},     // black 0
        {255, 0, 0, 255},   // red ~76
    };
    auto sorted = IRMath::sortByLuminance(colors);
    auto lum = [](const IRMath::Color &c) {
        return 0.299f * c.red_ + 0.587f * c.green_ + 0.114f * c.blue_;
    };
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        EXPECT_LE(lum(sorted[i - 1]), lum(sorted[i])) << "order broken at i=" << i;
    }
}

TEST(ColorSortTest, SingleElementUnchanged) {
    std::vector<IRMath::Color> single = {{100, 50, 200, 255}};
    EXPECT_EQ(IRMath::sortByHue(single).front().red_, 100u);
    EXPECT_EQ(IRMath::sortBySaturation(single).front().green_, 50u);
    EXPECT_EQ(IRMath::sortByValue(single).front().blue_, 200u);
}

TEST(ColorSortTest, EmptyVectorReturnsEmpty) {
    std::vector<IRMath::Color> empty;
    EXPECT_TRUE(IRMath::sortByHue(empty).empty());
    EXPECT_TRUE(IRMath::sortBySaturation(empty).empty());
    EXPECT_TRUE(IRMath::sortByValue(empty).empty());
    EXPECT_TRUE(IRMath::sortByLuminance(empty).empty());
}

TEST(ColorSortTest, AlreadySortedByHueIsStable) {
    std::vector<IRMath::Color> ordered = {
        {255, 0, 0, 255},   // red  hue≈0
        {0, 255, 0, 255},   // green hue≈120
        {0, 0, 255, 255},   // blue  hue≈240
    };
    auto result = IRMath::sortByHue(ordered);
    EXPECT_EQ(result[0].red_, 255u);
    EXPECT_EQ(result[1].green_, 255u);
    EXPECT_EQ(result[2].blue_, 255u);
}

} // namespace
