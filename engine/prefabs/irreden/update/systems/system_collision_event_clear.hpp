#ifndef SYSTEM_COLLISION_EVENT_CLEAR_H
#define SYSTEM_COLLISION_EVENT_CLEAR_H

#include <irreden/ir_system.hpp>

#include <irreden/update/components/component_contact_event.hpp>

#include <vector>

namespace IRSystem {

// DEPRECATED — COLLISION_NOTE_PLATFORM ages the events it writes; this system
// does nothing.
template <> struct System<COLLISION_EVENT_CLEAR> {
    static SystemId create() {
        return createSystem<IRComponents::C_ContactEvent>(
            "CollisionEventClear",
            [](const IREntity::Archetype &,
               std::vector<IREntity::EntityId> &,
               std::vector<IRComponents::C_ContactEvent> &) {}
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_COLLISION_EVENT_CLEAR_H */
