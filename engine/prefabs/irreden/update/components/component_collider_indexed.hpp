#ifndef COMPONENT_COLLIDER_INDEXED_H
#define COMPONENT_COLLIDER_INDEXED_H

#include <irreden/ir_math.hpp>

#include <cstdint>

namespace IRComponents {

// A static collider's membership in the collider index: the record its
// entries were filed from. The box is how the index reaches every entry again
// after the row's own box has changed. Attached and detached by the build
// only; derived, so never saved.
struct C_ColliderIndexed {
    IRMath::vec3 filedMin_{0.0f};
    IRMath::vec3 filedMax_{0.0f};
    std::uint32_t filedLayer_ = 0;
    std::uint32_t filedMask_ = 0;
    std::uint32_t filedFlags_ = 0;
    float filedContactMagnitude_ = 0.0f;
};

} // namespace IRComponents

#endif /* COMPONENT_COLLIDER_INDEXED_H */
