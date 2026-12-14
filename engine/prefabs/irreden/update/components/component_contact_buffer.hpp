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

struct C_ContactBuffer {
    std::vector<ContactRecord> records_;
    std::vector<ContactRecord> responsePending_;
    std::uint64_t tick_ = 0;
};

} // namespace IRComponents

#endif /* COMPONENT_CONTACT_BUFFER_H */
