#ifndef ENTITY_EXAMPLE_H
#define ENTITY_EXAMPLE_H

#include <irreden/ir_entity.hpp>

#include <irreden/demo/components/component_example.hpp>

using namespace IRComponents;

namespace IREntity {

template <> struct Prefab<PrefabTypes::kExample> {
    static EntityId create() {
        return createEntity(C_Example{});
    }
};
} // namespace IREntity

#endif /* ENTITY_EXAMPLE_H */
