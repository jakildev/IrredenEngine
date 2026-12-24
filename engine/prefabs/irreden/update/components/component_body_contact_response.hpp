#ifndef COMPONENT_BODY_CONTACT_RESPONSE_H
#define COMPONENT_BODY_CONTACT_RESPONSE_H

namespace IRComponents {

// Opts a C_CollisionResponse body into stopping, and being stopped by, the
// other bodies that carry this tag. A pair responds only when both bodies
// carry it, both layers are solid and each mask selects the other's layer;
// any other pair of bodies passes through (docs/design/collision-body-response.md).
struct C_BodyContactResponse {};

} // namespace IRComponents

#endif /* COMPONENT_BODY_CONTACT_RESPONSE_H */
