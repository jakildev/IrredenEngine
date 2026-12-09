#ifndef SYSTEM_MODIFIER_RESOLVE_GLOBAL_H
#define SYSTEM_MODIFIER_RESOLVE_GLOBAL_H

// Composes structured modifiers for entities carrying both C_Modifiers
// and C_ResolvedFields. The combined sequence is
// (globals ++ entity_mods); composeForField handles OVERRIDE / clamp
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

} // namespace IRPrefab::Modifier::detail

namespace IRSystem {

template <> struct System<MODIFIER_RESOLVE_GLOBAL> {
    // The global vectors this pipeline execution composes under each
    // entity's own: the singleton's, or the shared empty ones while no
    // singleton exists.
    const std::vector<IRComponents::Modifier> *globals_ =
        &IRPrefab::Modifier::detail::emptyModifiers();
    const std::vector<IRComponents::ModifierVec3> *globalsVec3_ =
        &IRPrefab::Modifier::detail::emptyModifiersVec3();
    const std::vector<IRComponents::ModifierQuat> *globalsQuat_ =
        &IRPrefab::Modifier::detail::emptyModifiersQuat();

    void beginTick() {
        using IRComponents::C_GlobalModifiers;
        const C_GlobalModifiers *gm = nullptr;
        const auto entity = IRPrefab::Modifier::detail::globalsEntityId();
        if (entity != IREntity::kNullEntity) {
            gm = IREntity::getComponentOptional<C_GlobalModifiers>(entity).value_or(nullptr);
        }
        globals_ = gm ? &gm->modifiers_ : &IRPrefab::Modifier::detail::emptyModifiers();
        globalsVec3_ = gm ? &gm->modifiersVec3_ : &IRPrefab::Modifier::detail::emptyModifiersVec3();
        globalsQuat_ = gm ? &gm->modifiersQuat_ : &IRPrefab::Modifier::detail::emptyModifiersQuat();
    }

    void tick(const IRComponents::C_Modifiers &m, IRComponents::C_ResolvedFields &resolved) {
        for (auto &rf : resolved.fields_) {
            rf.value_ = IRPrefab::Modifier::detail::composeForField(
                rf.value_,
                rf.field_,
                *globals_,
                m.modifiers_
            );
        }
        for (auto &rf : resolved.fieldsVec3_) {
            rf.value_ = IRPrefab::Modifier::detail::composeForFieldVec3(
                rf.value_,
                rf.field_,
                *globalsVec3_,
                m.modifiersVec3_
            );
        }
        for (auto &rf : resolved.fieldsQuat_) {
            rf.value_ = IRPrefab::Modifier::detail::composeForFieldQuat(
                rf.value_,
                rf.field_,
                *globalsQuat_,
                m.modifiersQuat_
            );
        }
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
