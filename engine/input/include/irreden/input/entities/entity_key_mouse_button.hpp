#ifndef ENTITY_KEY_MOUSE_BUTTON_H
#define ENTITY_KEY_MOUSE_BUTTON_H

#include <irreden/ir_entity.hpp>

#include <irreden/input/ir_input_types.hpp>

#include <irreden/input/components/component_key_mouse_button.hpp>
#include <irreden/input/components/component_mouse_scroll.hpp>
#include <irreden/input/components/component_keyboard_key_status.hpp>

namespace IREntity {
template <> struct Prefab<PrefabTypes::kKeyMouseButton> {
    static EntityId create(
        IRInput::KeyMouseButtons button,
        IRInput::ButtonStatuses status = IRInput::ButtonStatuses::NOT_HELD
    ) {
        return createEntity(
            IRComponents::C_KeyMouseButton{button},
            IRComponents::C_KeyStatus{status}
        );
    }
};

template <> struct Prefab<PrefabTypes::kMouseScroll> {
    static EntityId create(double xoffset, double yoffset) {
        return IREntity::createEntity(IRComponents::C_MouseScroll{xoffset, yoffset});
    }
};

} // namespace IREntity

#endif /* ENTITY_KEY_MOUSE_BUTTON_H */
