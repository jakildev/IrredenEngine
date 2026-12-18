#include <gtest/gtest.h>

#include <irreden/ir_render.hpp>

#include <stdexcept>

TEST(SunDirectionConvention, PositiveZIsRejected) {
    EXPECT_THROW(IRRender::setSunDirection(vec3(0.0f, 0.0f, 1.0f)), std::runtime_error);
}

TEST(SunDirectionConvention, NonUnitDirectionIsNormalized) {
    const IRMath::vec3 direction(3.0f, 0.0f, -4.0f);
    const IRMath::vec3 normalized = IRRender::normalizedSunDirection(direction);

    EXPECT_NEAR(IRMath::length(normalized), 1.0f, 1e-6f);
    EXPECT_FLOAT_EQ(normalized.x, 0.6f);
    EXPECT_FLOAT_EQ(normalized.y, 0.0f);
    EXPECT_FLOAT_EQ(normalized.z, -0.8f);
}

TEST(SunDirectionConvention, ZeroLengthDirectionFallsBackToDefault) {
    const IRMath::vec3 normalized = IRRender::normalizedSunDirection(IRMath::vec3(0.0f));

    EXPECT_EQ(normalized, IRRender::kDefaultSunDirection);
}
