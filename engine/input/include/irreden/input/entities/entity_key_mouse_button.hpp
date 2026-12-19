#ifndef ENTITY_KEY_MOUSE_BUTTON_H
#define ENTITY_KEY_MOUSE_BUTTON_H

#include <irreden/ir_entity.hpp>

#include <irreden/input/ir_input_types.hpp>

#include <irreden/input/components/component_mouse_scroll.hpp>

namespace IREntity {
template <> struct Prefab<PrefabTypes::kMouseScroll> {
    static EntityId create(double xoffset, double yoffset) {
        return IREntity::createEntity(IRComponents::C_MouseScroll{xoffset, yoffset});
    }
};

} // namespace IREntity

#endif /* ENTITY_KEY_MOUSE_BUTTON_H */
