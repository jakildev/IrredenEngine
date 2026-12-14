#ifndef COMPONENT_COLLIDER_INDEXED_H
#define COMPONENT_COLLIDER_INDEXED_H

#include <irreden/ir_math.hpp>

namespace IRComponents {

// A static collider's membership in the collider index: the box its entries
// were filed from, which is how the index reaches every one of them again
// after the row's own box has changed. Attached and detached by the build
// only; derived, so never saved.
struct C_ColliderIndexed {
    IRMath::vec3 filedMin_{0.0f};
    IRMath::vec3 filedMax_{0.0f};
};

} // namespace IRComponents

#endif /* COMPONENT_COLLIDER_INDEXED_H */
