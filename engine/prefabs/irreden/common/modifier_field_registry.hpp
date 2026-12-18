#ifndef MODIFIER_FIELD_REGISTRY_H
#define MODIFIER_FIELD_REGISTRY_H

// Accessors for the world's `C_ModifierFields` singleton, which holds the
// field registry and the framework's decay flag.
//
// Only registration creates the singleton: `registerField*`,
// `registerResolverPipeline()` and the `create()` of the decay system. The
// first `singleton<T>()` call is a `createEntity`, so it runs on the main
// thread outside a tick. Push, upsert and read paths take
// `fieldRegistryOrNull()`. Without the singleton the world knows only the two
// transform fields, and arming the decay is a no-op because no decay system
// exists to read the flag.
//
// See docs/design/modifiers.md §Public API surface.

#include <irreden/ir_entity.hpp>

#include <irreden/common/components/component_modifier_fields.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace IRPrefab::Modifier::detail {

inline FieldRegistry &globalFieldRegistry() {
    return IREntity::singleton<IRComponents::C_ModifierFields>().registry_;
}

// No lookup here registers a component type or creates an entity, so a
// worker may call it during a tick. A system that pushes per row resolves it
// once in `beginTick` instead.
inline FieldRegistry *fieldRegistryOrNull() {
    IREntity::EntityManager &manager = IREntity::getEntityManager();
    const IREntity::ComponentId type = manager.findComponentType<IRComponents::C_ModifierFields>();
    if (type == IREntity::kNullComponent)
        return nullptr;
    const IREntity::EntityId entity = manager.getSingletonByComponentIdOrNull(type);
    if (entity == IREntity::kNullEntity)
        return nullptr;
    auto *fields =
        IREntity::getComponentOptional<IRComponents::C_ModifierFields>(entity).value_or(nullptr);
    return fields ? &fields->registry_ : nullptr;
}

// The answers a fresh `C_ModifierFields` gives, for a world without one.
inline IRComponents::FieldValueType builtInFieldType(IRComponents::FieldBindingId id) {
    return id == IRComponents::kTransformTranslationField ||
                   id == IRComponents::kTransformScaleField
               ? IRComponents::FieldValueType::VEC3
               : IRComponents::FieldValueType::SCALAR;
}

inline const char *builtInFieldName(IRComponents::FieldBindingId id) {
    if (id == IRComponents::kTransformTranslationField)
        return IRComponents::kTransformTranslationFieldName;
    if (id == IRComponents::kTransformScaleField)
        return IRComponents::kTransformScaleFieldName;
    return nullptr;
}

inline IRComponents::FieldBindingId builtInFieldId(const char *name) {
    if (name == nullptr)
        return IRComponents::kInvalidFieldId;
    if (std::strcmp(name, IRComponents::kTransformTranslationFieldName) == 0)
        return IRComponents::kTransformTranslationField;
    if (std::strcmp(name, IRComponents::kTransformScaleFieldName) == 0)
        return IRComponents::kTransformScaleField;
    return IRComponents::kInvalidFieldId;
}

inline constexpr std::size_t kBuiltInFieldCount = 2;

inline IRComponents::FieldValueType
fieldTypeIn(const FieldRegistry *registry, IRComponents::FieldBindingId id) {
    return registry ? registry->fieldType(id) : builtInFieldType(id);
}

inline void armDecayIn(FieldRegistry *registry, std::int32_t ticksRemaining) {
    if (registry != nullptr && ticksRemaining != -1) {
        registry->armDecay();
    }
}

inline void armDecay() {
    if (FieldRegistry *registry = fieldRegistryOrNull()) {
        registry->armDecay();
    }
}

inline void armDecayFor(std::int32_t ticksRemaining) {
    if (ticksRemaining != -1) {
        armDecay();
    }
}

} // namespace IRPrefab::Modifier::detail

#endif /* MODIFIER_FIELD_REGISTRY_H */
