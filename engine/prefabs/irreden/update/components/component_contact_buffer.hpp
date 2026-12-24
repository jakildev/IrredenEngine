#ifndef COMPONENT_CONTACT_BUFFER_H
#define COMPONENT_CONTACT_BUFFER_H

#include <irreden/entity/ir_entity_types.hpp>
#include <irreden/system/ir_system_types.hpp>

#include <cstdint>
#include <vector>

namespace IRComponents {

struct ContactRecord {
    IREntity::EntityId self_;
    IREntity::EntityId other_;
    // In updates before the end of the update that tested the pair.
    float time_;
    int axis_;
    int sign_;
    std::uint32_t selfLayer_;
    std::uint32_t otherLayer_;
    // The cadence class whose dispatch found the contact: the pair is not
    // tested again before that class is next due.
    IRSystem::CadenceClassId clock_ = IRSystem::kDefaultCadenceClass;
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
    // The contacts that stand although this update did not test them: no
    // collider of the pair is awake, or the pair's cadence class is not due.
    // Held pairs carry no contact records.
    std::vector<HeldContactPair> heldPairs_;
    // False when neither `heldPairs_` nor the last update's records can differ
    // from this update's: with no records, no contact began or ended.
    bool heldPairsChanged_ = false;
    std::uint64_t tick_ = 0;
};

} // namespace IRComponents

#endif /* COMPONENT_CONTACT_BUFFER_H */
