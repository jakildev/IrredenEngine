#ifndef MATH_EXPECT_H
#define MATH_EXPECT_H

#include <gtest/gtest.h>

#include <irreden/ir_math.hpp>

namespace IRTest {

inline void expectVec3Near(
    IRMath::vec3 actual,
    IRMath::vec3 expected,
    float epsilon = 0.0001f,
    const char *description = ""
) {
    EXPECT_NEAR(actual.x, expected.x, epsilon) << description << " .x";
    EXPECT_NEAR(actual.y, expected.y, epsilon) << description << " .y";
    EXPECT_NEAR(actual.z, expected.z, epsilon) << description << " .z";
}

inline void
expectVec3Near(IRMath::vec3 actual, IRMath::vec3 expected, const char *description, float epsilon) {
    expectVec3Near(actual, expected, epsilon, description);
}

inline void
expectSameRotation(IRMath::vec4 actual, IRMath::vec4 expected, float epsilon = 0.0001f) {
    for (const IRMath::vec3 axis :
         {IRMath::vec3(1.0f, 0.0f, 0.0f),
          IRMath::vec3(0.0f, 1.0f, 0.0f),
          IRMath::vec3(0.0f, 0.0f, 1.0f)}) {
        expectVec3Near(
            IRMath::rotateVectorByQuat(axis, actual),
            IRMath::rotateVectorByQuat(axis, expected),
            epsilon
        );
    }
}

} // namespace IRTest

#endif
