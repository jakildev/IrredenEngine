#ifndef IR_PREFAB_COLLISION_TOLERANCE_H
#define IR_PREFAB_COLLISION_TOLERANCE_H

#include <irreden/ir_math.hpp>

#include <limits>

namespace IRSystem {

// Rounding allowance, in float ulps of the pair's coordinate magnitude, used
// only to classify contacts. The sweep start, two separately built faces and
// the center-space subtractions each lose up to a couple of ulps; 8 doubles
// that worst case.
constexpr float kCollisionContactTolUlps = 8.0f;

namespace detail {

inline float maxAbsComponent(IRMath::vec3 value) {
    const IRMath::vec3 magnitude = IRMath::abs(value);
    return IRMath::max(magnitude.x, IRMath::max(magnitude.y, magnitude.z));
}

inline float collisionContactTolerance(float magnitude, float tolUlps) {
    return tolUlps * std::numeric_limits<float>::epsilon() * IRMath::max(1.0f, magnitude);
}

} // namespace detail

} // namespace IRSystem

#endif /* IR_PREFAB_COLLISION_TOLERANCE_H */
