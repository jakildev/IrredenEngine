#ifndef COMPONENT_COLLIDER_MOVER_H
#define COMPONENT_COLLIDER_MOVER_H

#include <irreden/ir_math.hpp>

#include <cstdint>

namespace IRComponents {

// An awake collider's state in the collider index: where its next sweep
// starts, and its record in the index's mover array. `record_` is valid only
// while `tick_` equals the index's build tick; between the updates its cadence
// class is due in, a row keeps the tick it was sampled at. Written by the build
// only; derived, so never saved.
struct C_ColliderMover {
    IRMath::vec3 previousTranslation_{0.0f};
    std::uint32_t record_ = 0;
    std::uint64_t tick_ = 0;
};

} // namespace IRComponents

#endif /* COMPONENT_COLLIDER_MOVER_H */
