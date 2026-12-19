#ifndef COMPONENT_CONTACT_BUFFER_H
#define COMPONENT_CONTACT_BUFFER_H

#include <irreden/entity/ir_entity_types.hpp>

#include <cstdint>
#include <vector>

namespace IRComponents {

struct ContactRecord {
    IREntity::EntityId self_;
    IREntity::EntityId other_;
    float time_;
    int axis_;
    int sign_;
    std::uint32_t selfLayer_;
    std::uint32_t otherLayer_;
};

struct HeldContactPair {
    IREntity::EntityId a_;
    IREntity::EntityId b_;
    std::uint32_t layerA_;
    std::uint32_t layerB_;
};

struct C_ContactBuffer {
    std::vector<ContactRecord> records_;
    std::vector<ContactRecord> responsePending_;
    // Pair continuity for contacts whose colliders remain filed while no
    // awake record can evaluate them. Held pairs carry no contact records.
    std::vector<HeldContactPair> heldPairs_;
    bool heldPairsChanged_ = false;
    std::uint64_t tick_ = 0;
};

} // namespace IRComponents

#endif /* COMPONENT_CONTACT_BUFFER_H */
