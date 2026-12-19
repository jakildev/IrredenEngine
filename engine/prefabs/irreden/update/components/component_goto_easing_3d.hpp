#ifndef COMPONENT_GOTO_EASING_3D_H
#define COMPONENT_GOTO_EASING_3D_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/math/easing_functions.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

using namespace IRMath;

namespace IRComponents {

struct C_GotoEasing3D {
    IRMath::vec3 startPos_;
    IRMath::vec3 endPos_;
    int durationFrames_;
    int currentFrame_;
    // Authored curve identity, resolved per tick by GOTO_3D via IRMath::ease.
    // Stored as the enum so the component stays
    // trivially copyable and the curve survives a save/load round trip.
    IREasingFunctions easingFunction_ = IREasingFunctions::kLinearInterpolation;
    bool done_ = false;
    // Version 1 saves the full object image. Preserve the opaque tail across value copies.
    std::array<std::uint8_t, 3> reserved_{};

    C_GotoEasing3D(
        IRMath::vec3 start,
        IRMath::vec3 end,
        float durationSeconds,
        IREasingFunctions easingFunction = IREasingFunctions::kLinearInterpolation
    )
        : startPos_{start}
        , endPos_{end}
        , durationFrames_{IRMath::secondsToFrames<IRConstants::kFPS>(durationSeconds)}
        , currentFrame_{0}
        , easingFunction_{easingFunction} {}

    C_GotoEasing3D()
        : C_GotoEasing3D{IRMath::vec3{0.0f}, IRMath::vec3{0.0f}, 0.0f} {}
};

static_assert(std::is_standard_layout_v<C_GotoEasing3D>);
static_assert(std::is_trivially_copyable_v<C_GotoEasing3D>);
static_assert(sizeof(IRMath::vec3) == 3 * sizeof(float));
static_assert(alignof(C_GotoEasing3D) == 4);
static_assert(sizeof(C_GotoEasing3D) == 40);
static_assert(offsetof(C_GotoEasing3D, startPos_) == 0);
static_assert(offsetof(C_GotoEasing3D, endPos_) == 12);
static_assert(offsetof(C_GotoEasing3D, durationFrames_) == 24);
static_assert(offsetof(C_GotoEasing3D, currentFrame_) == 28);
static_assert(offsetof(C_GotoEasing3D, easingFunction_) == 32);
static_assert(offsetof(C_GotoEasing3D, done_) == 36);
static_assert(offsetof(C_GotoEasing3D, reserved_) == 37);
static_assert(
    sizeof(C_GotoEasing3D) == sizeof(C_GotoEasing3D::startPos_) + sizeof(C_GotoEasing3D::endPos_) +
                                  sizeof(C_GotoEasing3D::durationFrames_) +
                                  sizeof(C_GotoEasing3D::currentFrame_) +
                                  sizeof(C_GotoEasing3D::easingFunction_) +
                                  sizeof(C_GotoEasing3D::done_) + sizeof(C_GotoEasing3D::reserved_),
    "The version-1 object image must contain no padding"
);

} // namespace IRComponents

#endif /* COMPONENT_GOTO_EASING_3D_H */
