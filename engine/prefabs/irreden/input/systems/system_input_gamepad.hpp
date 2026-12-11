#ifndef SYSTEM_INPUT_GAMEPAD_H
#define SYSTEM_INPUT_GAMEPAD_H

#include <irreden/ir_system.hpp>

namespace IRSystem {

// DEPRECATED — InputManager polls gamepads; drop the registration.
template <> struct System<INPUT_GAMEPAD> {
    static SystemId create() {
        return getSystemManager().createSystemDynamic(
            "InputGamepad",
            {IREntity::kNullComponent},
            {},
            [](IREntity::ArchetypeNode *) {}
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_INPUT_GAMEPAD_H */
