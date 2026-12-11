#ifndef IR_MATH_PHYSICS_H
#define IR_MATH_PHYSICS_H

#include <cmath>

#include <irreden/math/ir_math_types.hpp>

namespace IRMath {

/// Upward impulse speed (in units/s) required for a symmetric ballistic arc
/// reaching @p height under constant gravity @p gravity.
/// Formula: `sqrt(2 * g * h)`.
inline float impulseForHeight(float gravity, float height) {
    return std::sqrt(2.0f * gravity * height);
}

/// Total flight time (up + down) for a symmetric arc under constant gravity
/// @p gravity reaching @p height.
/// Formula: `2 * sqrt(2h / g)`.
inline float flightTimeForHeight(float gravity, float height) {
    return 2.0f * std::sqrt(2.0f * height / gravity);
}

/// Peak height reached by an object launched at @p impulseSpeed under
/// constant gravity @p gravity.
/// Formula: `v² / (2g)`.
constexpr float heightForImpulse(float gravity, float impulseSpeed) {
    return (impulseSpeed * impulseSpeed) / (2.0f * gravity);
}

/// Maximum position displacement in one frame: `velocity * dt`.
/// Used as the reference distance for tunneling checks.
constexpr float maxFrameDisplacement(float velocity, float dt) {
    return velocity * dt;
}

/// Returns `true` when the combined thickness of two colliders is large
/// enough that a body moving at @p maxVelocity cannot pass through both in
/// a single timestep @p dt.
/// Check: `maxVelocity * dt < colliderThicknessA + colliderThicknessB`.
constexpr bool isTunnelingSafe(
    float maxVelocity,
    float dt,
    float colliderThicknessA,
    float colliderThicknessB
) {
    return maxFrameDisplacement(maxVelocity, dt) < (colliderThicknessA + colliderThicknessB);
}

/// `SweptAabbHit::axis_` when the boxes already touched at the start of the
/// step: there is no face of first touch.
inline constexpr int kSweptAabbNoAxis = -1;

/// When and on which face a swept box first touched another; see
/// `sweptAabbHit`. On a miss every field keeps its default.
struct SweptAabbHit {
    bool hit_ = false;
    /// Fraction of the step in [0, 1] at first touch; 0 when the boxes
    /// already touched at the start.
    float fraction_ = 0.0f;
    /// Axis (0 = X, 1 = Y, 2 = Z) whose slab entry came last, or
    /// `kSweptAabbNoAxis`. Never set while `fraction_` is 0.
    int axis_ = kSweptAabbNoAxis;
    /// +1 or -1, the direction A moved relative to B along `axis_` (+1 meets
    /// B's min face); 0 with no axis.
    int sign_ = 0;
};

/// Box A ends a step at [@p minA, @p maxA] after moving by @p motion relative
/// to box B. Per axis, the slab entry/exit fractions of the step; the
/// intervals of the three axes must share a moment in [0, 1] for a hit. The
/// entry fraction is the latest per-axis entry and names that axis; axes that
/// enter at the same fraction resolve to the lowest index, so two records of
/// one pair agree bit for bit. Boundaries are inclusive, so a zero @p motion
/// reduces to the static closed-interval overlap test (a hit at 0, no axis).
inline SweptAabbHit sweptAabbHit(vec3 minA, vec3 maxA, vec3 minB, vec3 maxB, vec3 motion) {
    SweptAabbHit result{};
    float exit = 1.0f;
    for (int axis = 0; axis < 3; ++axis) {
        const float startMin = minA[axis] - motion[axis];
        const float startMax = maxA[axis] - motion[axis];
        const float step = motion[axis];
        if (step == 0.0f) {
            if (startMin > maxB[axis] || startMax < minB[axis]) {
                return SweptAabbHit{};
            }
            continue;
        }
        float tFirst = (minB[axis] - startMax) / step;
        float tLast = (maxB[axis] - startMin) / step;
        if (tFirst > tLast) {
            const float swap = tFirst;
            tFirst = tLast;
            tLast = swap;
        }
        if (tFirst > result.fraction_) {
            result.fraction_ = tFirst;
            result.axis_ = axis;
            result.sign_ = step > 0.0f ? 1 : -1;
        }
        exit = tLast < exit ? tLast : exit;
        if (result.fraction_ > exit) {
            return SweptAabbHit{};
        }
    }
    result.hit_ = true;
    return result;
}

/// Whether box A touched box B at any moment of the step; the hit flag of
/// `sweptAabbHit`.
inline bool sweptAabbOverlap(vec3 minA, vec3 maxA, vec3 minB, vec3 maxB, vec3 motion) {
    return sweptAabbHit(minA, maxA, minB, maxB, motion).hit_;
}

} // namespace IRMath

#endif /* IR_MATH_PHYSICS_H */
