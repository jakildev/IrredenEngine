#ifndef EASING_FUNCTIONS_H
#define EASING_FUNCTIONS_H

#include <array>
#include <cstddef>

#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif
#include <glm/gtx/easing.hpp>

namespace IRMath {

/// Identifies an easing curve backed by `glm/gtx/easing.hpp`.
/// Not every GLM easing overload is exposed — some variants (e.g. back-ease
/// overshoot parameters) are pre-configured with engine defaults in
/// @ref ease.
enum IREasingFunctions {
    kLinearInterpolation,
    kQuadraticEaseIn,
    kQuadraticEaseOut,
    kQuadraticEaseInOut,
    kCubicEaseIn,
    kCubicEaseOut,
    kCubicEaseInOut,
    kQuarticEaseIn,
    kQuarticEaseOut,
    kQuarticEaseInOut,
    kQuinticEaseIn,
    kQuinticEaseOut,
    kQuinticEaseInOut,
    kSineEaseIn,
    kSineEaseOut,
    kSineEaseInOut,
    kCircularEaseIn,
    kCircularEaseOut,
    kCircularEaseInOut,
    kExponentialEaseIn,
    kExponentialEaseOut,
    kExponentialEaseInOut,
    kElasticEaseIn,
    kElasticEaseOut,
    kElasticEaseInOut,
    kBackEaseIn,
    kBackEaseOut,
    kBackEaseInOut,
    kBounceEaseIn,
    kBounceEaseOut,
    kBounceEaseInOut
};

namespace detail {

using EasingFunction = float (*)(float);

inline constexpr std::array<EasingFunction, 31> kEasingDispatch = {
    [](float t) { return glm::linearInterpolation(t); },
    [](float t) { return glm::quadraticEaseIn(t); },
    [](float t) { return glm::quadraticEaseOut(t); },
    [](float t) { return glm::quadraticEaseInOut(t); },
    [](float t) { return glm::cubicEaseIn(t); },
    [](float t) { return glm::cubicEaseOut(t); },
    [](float t) { return glm::cubicEaseInOut(t); },
    [](float t) { return glm::quarticEaseIn(t); },
    [](float t) { return glm::quarticEaseOut(t); },
    [](float t) { return glm::quarticEaseInOut(t); },
    [](float t) { return glm::quinticEaseIn(t); },
    [](float t) { return glm::quinticEaseOut(t); },
    [](float t) { return glm::quinticEaseInOut(t); },
    [](float t) { return glm::sineEaseIn(t); },
    [](float t) { return glm::sineEaseOut(t); },
    [](float t) { return glm::sineEaseInOut(t); },
    [](float t) { return glm::circularEaseIn(t); },
    [](float t) { return glm::circularEaseOut(t); },
    [](float t) { return glm::circularEaseInOut(t); },
    [](float t) { return glm::exponentialEaseIn(t); },
    [](float t) { return glm::exponentialEaseOut(t); },
    // GLM 1.1.0 exponentialEaseInOut lacks boundary guards: at t=0 the formula
    // evaluates to 0.5*2^(-10) ≈ 1/2048 instead of 0, and at t=1 it evaluates
    // to 1-1/2048 instead of 1.
    [](float t) {
        if (t == 0.0f) {
            return 0.0f;
        }
        if (t == 1.0f) {
            return 1.0f;
        }
        return glm::exponentialEaseInOut(t);
    },
    [](float t) { return glm::elasticEaseIn(t); },
    [](float t) { return glm::elasticEaseOut(t); },
    [](float t) { return glm::elasticEaseInOut(t); },
    [](float t) { return glm::backEaseIn(t, 0.0f); },
    [](float t) { return glm::backEaseOut(t, 6.0f); },
    [](float t) { return glm::backEaseInOut(t, 0.5f); },
    [](float t) { return glm::bounceEaseIn(t); },
    [](float t) { return glm::bounceEaseOut(t); },
    [](float t) { return glm::bounceEaseInOut(t); },
};

static_assert(kEasingDispatch.size() == static_cast<std::size_t>(kBounceEaseInOut) + 1);

} // namespace detail

/// Evaluates an easing curve without clamping `t`.
/// @throws std::out_of_range when `easing` is not a registered curve.
inline float ease(IREasingFunctions easing, float t) {
    return detail::kEasingDispatch.at(static_cast<std::size_t>(easing))(t);
}

} // namespace IRMath

#endif /* EASING_FUNCTIONS_H */
