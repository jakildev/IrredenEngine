#ifndef SYSTEM_MODIFIER_RESOLVE_GLOBAL_H
#define SYSTEM_MODIFIER_RESOLVE_GLOBAL_H

// Composes structured modifiers for entities carrying both C_Modifiers
// and C_ResolvedFields. The combined sequence is
// (globals ++ entity_mods); composeFor handles OVERRIDE / clamp
// ordering across the boundary.
//
// The singleton C_GlobalModifiers vectors are resolved once per pipeline
// execution in beginTick (one entity name lookup + one component fetch
// per frame, not per entity) and held on the system instance until the
// next beginTick.
//
// The consumer system seeds C_ResolvedFields[field].value_ with the
// current base value before this system runs; the resolver mutates
// value_ in place.
//
// Entities tagged with C_NoGlobalModifiers are routed away by the
// archetype filter (Exclude<C_NoGlobalModifiers>) so they fall through
// to MODIFIER_RESOLVE_EXEMPT instead — no per-entity branching here.
//
// A deriving system for static residents (docs/design/static-residents.md):
// it excludes C_Settled, so a settled entity keeps the values resolved at
// its last round and later global modifiers do not reach it.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/modifier_compose.hpp>

#include <vector>

namespace IRPrefab::Modifier::detail {

// No-create accessor for the singleton globals entity. Returns
// `kNullEntity` if `registerResolverPipeline` has not yet wired up
// the singleton, so `beginTick` below can no-op cleanly when the
// modifier framework is registered later in init order than this
// system's first tick. Use `IREntity::singletonEntity<C_GlobalModifiers>`
// directly when you intend to lazy-create.
inline IREntity::EntityId globalsEntityId() {
    using IRComponents::C_GlobalModifiers;
    return IREntity::singletonEntityOrNull<C_GlobalModifiers>();
}

// The singleton's `C_GlobalModifiers`, or null while no singleton exists.
// One entity lookup and one component fetch per call.
inline IRComponents::C_GlobalModifiers *findGlobalModifiers() {
    const auto entity = globalsEntityId();
    if (entity == IREntity::kNullEntity)
        return nullptr;
    return IREntity::getComponentOptional<IRComponents::C_GlobalModifiers>(entity).value_or(
        nullptr
    );
}

// The global vector of value type `V`, or the shared empty one for a null
// singleton. The pointer is valid until the next structural change.
template <typename V>
inline const std::vector<ModifierRecord<V>> *
globalModifiersOf(const IRComponents::C_GlobalModifiers *gm) {
    return gm ? &(gm->*IRComponents::detail::ModifierTraits<V>::kGlobal) : &emptyModifiersOf<V>();
}

} // namespace IRPrefab::Modifier::detail

namespace IRSystem {

template <> struct System<MODIFIER_RESOLVE_GLOBAL> {
    // The global vectors this pipeline execution composes under each
    // entity's own: the singleton's, or the shared empty ones while no
    // singleton exists.
    const std::vector<IRComponents::Modifier> *globals_ =
        IRPrefab::Modifier::detail::globalModifiersOf<float>(nullptr);
    const std::vector<IRComponents::ModifierVec3> *globalsVec3_ =
        IRPrefab::Modifier::detail::globalModifiersOf<IRMath::vec3>(nullptr);
    const std::vector<IRComponents::ModifierQuat> *globalsQuat_ =
        IRPrefab::Modifier::detail::globalModifiersOf<IRMath::vec4>(nullptr);

    void beginTick() {
        using IRPrefab::Modifier::detail::globalModifiersOf;
        const IRComponents::C_GlobalModifiers *gm =
            IRPrefab::Modifier::detail::findGlobalModifiers();
        globals_ = globalModifiersOf<float>(gm);
        globalsVec3_ = globalModifiersOf<IRMath::vec3>(gm);
        globalsQuat_ = globalModifiersOf<IRMath::vec4>(gm);
    }

    void tick(const IRComponents::C_Modifiers &m, IRComponents::C_ResolvedFields &resolved) {
        using IRPrefab::Modifier::detail::resolveFields;
        resolveFields<float>(resolved, *globals_, m.modifiers_);
        resolveFields<IRMath::vec3>(resolved, *globalsVec3_, m.modifiersVec3_);
        resolveFields<IRMath::vec4>(resolved, *globalsQuat_, m.modifiersQuat_);
    }

    static SystemId create() {
        return registerSystem<
            MODIFIER_RESOLVE_GLOBAL,
            const IRComponents::C_Modifiers,
            IRComponents::C_ResolvedFields,
            Exclude<IRComponents::C_NoGlobalModifiers, IRComponents::C_Settled>>(
            "ModifierResolveGlobal"
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_MODIFIER_RESOLVE_GLOBAL_H */
