#ifndef MODIFIER_H
#define MODIFIER_H

// Public API for the modifier framework — IRPrefab::Modifier:: namespace.
// Free functions only; the framework's state is world-scoped: the
// `C_ModifierFields` and `C_GlobalModifiers` singletons and the resolver
// systems registered in registerResolverPipeline().
//
// Per the engine prefab layering principle, this lives at the prefab
// layer (NOT in IRRender:: or any engine-library namespace). See
// engine/prefabs/irreden/render/CLAUDE.md §"Exposing system public API
// from the prefab layer".
//
// See docs/design/modifiers.md for the locked design and resolver
// evaluation order.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/modifier_compose.hpp>
#include <irreden/common/modifier_field_registry.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/common/systems/system_global_modifier_decay.hpp>
#include <irreden/common/systems/system_modifier_decay.hpp>
#include <irreden/common/systems/system_modifier_lambda_decay.hpp>
#include <irreden/common/systems/system_modifier_resolve_exempt.hpp>
#include <irreden/common/systems/system_modifier_resolve_global.hpp>
#include <irreden/common/systems/system_modifier_resolve_lambda.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>
#include <utility>
#include <vector>

namespace IRPrefab::Modifier {

using FieldRegistry = detail::FieldRegistry;

// Field registry — call at init from feature owners, on the main thread
// outside a tick: the first registration in a world creates its
// `C_ModifierFields`. The registry copies `name`; a null name returns
// kInvalidFieldId. Ids belong to the world that registered them.
inline IRComponents::FieldBindingId registerField(const char *name) {
    return detail::globalFieldRegistry().registerField(name);
}

// vec3-typed field. Pushes against this id must use the vec3 push()
// overloads; the scalar-typed overloads silently no-op for vec3 fields
// (caller bug, not data error).
inline IRComponents::FieldBindingId registerFieldVec3(const char *name) {
    return detail::globalFieldRegistry().registerFieldVec3(name);
}

// Quat-typed field. Pushes must use the vec4 push() overloads and the
// quaternion compose semantics (MULTIPLY = left-multiply, OVERRIDE/SET
// replace; ADD/CLAMP_MIN/CLAMP_MAX assert).
inline IRComponents::FieldBindingId registerFieldQuat(const char *name) {
    return detail::globalFieldRegistry().registerFieldQuat(name);
}

inline const char *fieldName(IRComponents::FieldBindingId id) {
    const FieldRegistry *registry = detail::fieldRegistryOrNull();
    return registry ? registry->fieldName(id) : detail::builtInFieldName(id);
}

inline IRComponents::FieldValueType fieldType(IRComponents::FieldBindingId id) {
    return detail::fieldTypeIn(detail::fieldRegistryOrNull(), id);
}

inline std::size_t fieldCount() {
    const FieldRegistry *registry = detail::fieldRegistryOrNull();
    return registry ? registry->fieldCount() : detail::kBuiltInFieldCount;
}

inline IRComponents::FieldBindingId findFieldId(const char *name) {
    const FieldRegistry *registry = detail::fieldRegistryOrNull();
    return registry ? registry->findFieldId(name) : detail::builtInFieldId(name);
}

// The world's registry, or null before anything registered a field. A
// system that pushes from its tick through the `FieldRegistry *` overloads
// resolves this once in `beginTick`.
inline FieldRegistry *fieldRegistryOrNull() {
    return detail::fieldRegistryOrNull();
}

namespace detail {

template <typename V> using Traits = IRComponents::detail::ModifierTraits<V>;

// ADD / CLAMP_MIN / CLAMP_MAX are not meaningful on a unit quaternion, so
// every quat insertion path fires `IR_ASSERT` in debug and drops the record
// in release. Scalar and vec3 records accept every kind.
template <typename V> inline bool acceptsKind(IRComponents::TransformKind kind) {
    if constexpr (std::is_same_v<V, IRMath::vec4>) {
        const bool unitQuatIncompatible = kind == IRComponents::TransformKind::ADD ||
                                          kind == IRComponents::TransformKind::CLAMP_MIN ||
                                          kind == IRComponents::TransformKind::CLAMP_MAX;
        IR_ASSERT(
            !unitQuatIncompatible,
            "Quat modifier kind: ADD/CLAMP_MIN/CLAMP_MAX are not meaningful on unit "
            "quaternions; use MULTIPLY for compose, OVERRIDE/SET for replacement."
        );
        return !unitQuatIncompatible;
    } else {
        (void)kind;
        return true;
    }
}

// Rejects kInvalidFieldId (so a default-constructed record can't slip into
// the pipeline) and a field registered with another value type (so the
// resolver sees one type per field) before the kind check.
template <typename V>
inline bool accepts(
    const FieldRegistry *registry,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind
) {
    return field != IRComponents::kInvalidFieldId &&
           fieldTypeIn(registry, field) == Traits<V>::kType && acceptsKind<V>(kind);
}

// The target's typed modifier vector after thawing it; null when the record
// is rejected or the target carries no `C_Modifiers`.
template <typename V>
inline std::vector<ModifierRecord<V>> *entityModifiersFor(
    const FieldRegistry *registry,
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind
) {
    if (!accepts<V>(registry, field, kind))
        return nullptr;
    auto *c = IREntity::getComponentOptional<IRComponents::C_Modifiers>(target).value_or(nullptr);
    if (!c)
        return nullptr;
    IRPrefab::Static::thaw(target);
    return &(c->*Traits<V>::kEntity);
}

// The singleton's typed global vector after advancing its revision (an
// upsert hit counts as a change); null when the record is rejected or no
// singleton exists.
template <typename V>
inline std::vector<ModifierRecord<V>> *
globalModifiersFor(IRComponents::FieldBindingId field, IRComponents::TransformKind kind) {
    if (!accepts<V>(fieldRegistryOrNull(), field, kind))
        return nullptr;
    auto *c = findGlobalModifiers();
    if (!c)
        return nullptr;
    ++c->revision_;
    IRPrefab::Static::detail::warnGlobalChangeMissesSettled(field);
    return &(c->*Traits<V>::kGlobal);
}

template <typename V>
inline void appendRecord(
    std::vector<ModifierRecord<V>> *mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining
) {
    if (mods)
        mods->push_back(ModifierRecord<V>{field, kind, param, source, ticksRemaining});
}

// Slot key is (source, field, kind). A hit overwrites `param_` and clears
// any decay; a miss appends a persistent record.
template <typename V>
inline void upsertRecord(
    std::vector<ModifierRecord<V>> *mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source
) {
    if (!mods)
        return;
    for (auto &m : *mods) {
        if (m.source_ == source && m.field_ == field && m.kind_ == kind) {
            m.param_ = param;
            m.ticksRemaining_ = -1;
            return;
        }
    }
    mods->push_back(ModifierRecord<V>{field, kind, param, source, -1});
}

template <typename V>
inline void pushTo(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining
) {
    FieldRegistry *registry = fieldRegistryOrNull();
    if (auto *mods = entityModifiersFor<V>(registry, target, field, kind)) {
        appendRecord<V>(mods, field, kind, param, source, ticksRemaining);
        armDecayIn(registry, ticksRemaining);
    }
}

// Direct-reference append: no entity lookup, field-type check, or thaw.
template <typename V>
inline void pushInPlace(
    FieldRegistry *registry,
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining
) {
    if (!acceptsKind<V>(kind))
        return;
    appendRecord<V>(&(mods.*Traits<V>::kEntity), field, kind, param, source, ticksRemaining);
    armDecayIn(registry, ticksRemaining);
}

template <typename V>
inline V applyTo(IREntity::EntityId target, IRComponents::FieldBindingId field, V baseValue) {
    auto *c = IREntity::getComponentOptional<IRComponents::C_Modifiers>(target).value_or(nullptr);
    const auto &entityMods = c ? (c->*Traits<V>::kEntity) : emptyModifiersOf<V>();
    const auto &globals = *globalModifiersOf<V>(findGlobalModifiers());
    return composeFor<V>(baseValue, field, globals, entityMods);
}

} // namespace detail

// A modifier needs resolving and decaying every update, so a push or an
// upsert that names a static target (docs/design/static-residents.md) thaws
// it. The overloads that take `C_Modifiers &` carry no entity id and thaw
// nothing: a registered system cannot hold that reference for a static
// entity, and a raw reference to one is followed by `Static::resettle`.
//
// Push a structured modifier onto the target entity. Defensively rejects
// kInvalidFieldId so a default-constructed Modifier{} can't slip into
// the pipeline. Also rejects mismatched typing (pushing a scalar against
// a vec3-registered field, or vice versa) so the resolver sees one type
// per field.
inline void push(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    detail::pushTo(target, field, kind, param, source, ticksRemaining);
}

inline void push(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    detail::pushTo(target, field, kind, param, source, ticksRemaining);
}

// Quat push. `param` is the engine's canonical quaternion layout
// (`vec4(qx, qy, qz, qw)`, identity `vec4(0, 0, 0, 1)`). ADD / CLAMP_MIN /
// CLAMP_MAX fire `IR_ASSERT` in debug and skip in release — they are
// not meaningful operations on a unit quaternion. MULTIPLY composes
// left-multiply (post-rotate); OVERRIDE/SET replace.
inline void push(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec4 param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    detail::pushTo(target, field, kind, param, source, ticksRemaining);
}

// Caller runs INSIDE the resolver pipeline, after MODIFIER_DECAY in the same
// UPDATE tick. Modifier survives this frame's compose; next frame's DECAY
// removes it. Use for system ticks positioned inside the pipeline.
inline void pushFrameLocal(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    push(target, field, kind, param, source, 1);
}

inline void pushFrameLocal(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    push(target, field, kind, param, source, 1);
}

// Direct-reference overloads for tick functions that already hold the
// component reference from the archetype iterator. Avoids the per-entity
// getComponentOptional lookup in push(EntityId, ...), but each call still
// looks up the world's registry to arm the decay; a system that pushes per
// row uses the `FieldRegistry *` overloads instead.
inline void pushFrameLocal(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 1);
}

inline void pushFrameLocal(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 1);
}

inline void pushFrameLocal(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec4 param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 1);
}

// Caller runs OUTSIDE the resolver pipeline (Lua, input handler, command).
// Modifier survives the next frame's DECAY + compose; the frame after removes
// it. The extra tick accounts for DECAY running before the first compose.
inline void pushOneFrame(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    push(target, field, kind, param, source, 2);
}

inline void pushOneFrame(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    push(target, field, kind, param, source, 2);
}

// Direct-reference overloads for out-of-pipeline callers that already hold
// the component reference. ticksRemaining=2 accounts for DECAY running before
// the next frame's compose.
inline void pushOneFrame(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 2);
}

inline void pushOneFrame(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 2);
}

inline void pushOneFrame(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec4 param,
    IREntity::EntityId source
) {
    detail::pushInPlace(detail::fieldRegistryOrNull(), mods, field, kind, param, source, 2);
}

// Direct-reference overloads for a system that resolved
// `fieldRegistryOrNull()` in `beginTick`; safe from a worker tick. `V` is
// `float`, `IRMath::vec3` or `IRMath::vec4`. A null registry arms nothing.
template <typename V>
inline void pushFrameLocal(
    FieldRegistry *registry,
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source
) {
    detail::pushInPlace(registry, mods, field, kind, param, source, 1);
}

template <typename V>
inline void pushOneFrame(
    FieldRegistry *registry,
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    V param,
    IREntity::EntityId source
) {
    detail::pushInPlace(registry, mods, field, kind, param, source, 2);
}

inline void pushGlobal(
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    auto *mods = detail::globalModifiersFor<float>(field, kind);
    detail::appendRecord(mods, field, kind, param, source, ticksRemaining);
}

inline void pushGlobal(
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    auto *mods = detail::globalModifiersFor<IRMath::vec3>(field, kind);
    detail::appendRecord(mods, field, kind, param, source, ticksRemaining);
}

inline void pushGlobal(
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec4 param,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    auto *mods = detail::globalModifiersFor<IRMath::vec4>(field, kind);
    detail::appendRecord(mods, field, kind, param, source, ticksRemaining);
}

// `ticksRemaining` is honored by `LAMBDA_MODIFIER_DECAY`, registered alongside
// the structured-modifier decay systems in `registerResolverPipeline`. Decay
// runs at the start of the resolver pipeline, so a value of 1 fires for zero
// frames; use 2 to fire for exactly one frame. `-1` is the sentinel for
// "no decay" (modifier persists until manually removed via `removeBySource`).
inline void pushLambda(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    std::function<float(float)> fn,
    IREntity::EntityId source,
    std::int32_t ticksRemaining = -1
) {
    if (field == IRComponents::kInvalidFieldId)
        return;
    auto *c =
        IREntity::getComponentOptional<IRComponents::C_LambdaModifiers>(target).value_or(nullptr);
    if (!c)
        return;
    IRPrefab::Static::thaw(target);
    c->modifiers_.push_back(
        IRComponents::LambdaModifier{field, std::move(fn), source, ticksRemaining}
    );
}

// Sweep both per-entity and global modifier vectors, removing any whose
// source_ matches `source`. Sweeps scalar AND vec3 vectors on every
// component touched. Linear in the total number of (entity ×
// modifier) pairs in the world. Wired automatically into
// `EntityManager::destroyEntity` by `registerResolverPipeline()` — a
// pre-destroy hook fires `removeBySource(destroyedEntity)` before the
// EntityId is recycled. Callers who want to drop a source's modifiers
// without destroying the source (e.g. "ability ends but caster
// persists") still invoke this directly.
inline void removeBySource(IREntity::EntityId source) {
    auto stripVec = [&](auto &v) {
        const std::size_t before = v.size();
        v.erase(
            std::remove_if(
                v.begin(),
                v.end(),
                [&](const auto &mod) { return mod.source_ == source; }
            ),
            v.end()
        );
        return v.size() != before;
    };

    // A static entity whose modifiers shortened is derived again; the node
    // walk carries the ids that needs, and only nodes holding C_Static test
    // for the change.
    const IREntity::ComponentId staticTag = IRPrefab::Static::detail::staticTagOrNull();
    for (IREntity::ArchetypeNode *node :
         IREntity::queryArchetypeNodesSimple(IREntity::getArchetype<IRComponents::C_Modifiers>())) {
        auto &column = IREntity::getComponentData<IRComponents::C_Modifiers>(node);
        const bool isStatic = IRPrefab::Static::detail::nodeHas(node, staticTag);
        for (int row = 0; row < node->length_; ++row) {
            IRComponents::C_Modifiers &c = column[row];
            bool changed = stripVec(c.modifiers_);
            changed = stripVec(c.modifiersVec3_) || changed;
            changed = stripVec(c.modifiersQuat_) || changed;
            if (changed && isStatic) {
                IRPrefab::Static::resettle(node->entities_[row]);
            }
        }
    }
    IREntity::forEachComponent<IRComponents::C_GlobalModifiers>(
        [&](IRComponents::C_GlobalModifiers &c) {
            bool changed = stripVec(c.modifiers_);
            changed = stripVec(c.modifiersVec3_) || changed;
            changed = stripVec(c.modifiersQuat_) || changed;
            if (changed) {
                ++c.revision_;
            }
        }
    );
    for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
             IREntity::getArchetype<IRComponents::C_LambdaModifiers>()
         )) {
        auto &column = IREntity::getComponentData<IRComponents::C_LambdaModifiers>(node);
        const bool isStatic = IRPrefab::Static::detail::nodeHas(node, staticTag);
        for (int row = 0; row < node->length_; ++row) {
            if (stripVec(column[row].modifiers_) && isStatic) {
                IRPrefab::Static::resettle(node->entities_[row]);
            }
        }
    }
}

// Direct query — composes the entity's structured modifiers (and the
// global vector) on top of `baseValue` and returns the resolved value
// without touching C_ResolvedFields. The resolver pipeline and
// applyToField share `composeFor`, so the two read paths give the same
// answer for the same input.
inline float
applyToField(IREntity::EntityId target, IRComponents::FieldBindingId field, float baseValue) {
    return detail::applyTo(target, field, baseValue);
}

inline IRMath::vec3 applyToFieldVec3(
    IREntity::EntityId target, IRComponents::FieldBindingId field, IRMath::vec3 baseValue
) {
    return detail::applyTo(target, field, baseValue);
}

// Returns the composed rotation, normalized when any modifier touched it.
// Pass `vec4(0, 0, 0, 1)` as `baseValue` if you have no other base rotation
// in mind.
inline IRMath::vec4 applyToFieldQuat(
    IREntity::EntityId target, IRComponents::FieldBindingId field, IRMath::vec4 baseValue
) {
    return detail::applyTo(target, field, baseValue);
}

// Upsert a steady-state modifier keyed on the triple (source, field, kind).
// On hit: overwrite param_ and reset ticksRemaining_ to -1 (no decay). On
// miss: push_back with ticksRemaining_ = -1. Performs the same defensive
// field-type and kInvalidFieldId checks as push(). Use when one source
// writes the same slot every tick forever (e.g. an idle bob driven by a
// tick), so the vector holds exactly one entry per slot instead of growing
// without bound.
inline void upsertBySource(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    auto *mods =
        detail::entityModifiersFor<float>(detail::fieldRegistryOrNull(), target, field, kind);
    detail::upsertRecord(mods, field, kind, param, source);
}

inline void upsertBySource(
    IREntity::EntityId target,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    auto *mods = detail::entityModifiersFor<IRMath::vec3>(
        detail::fieldRegistryOrNull(),
        target,
        field,
        kind
    );
    detail::upsertRecord(mods, field, kind, param, source);
}

// upsertBySource targeting the singleton globals entity.
inline void upsertBySourceGlobal(
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    auto *mods = detail::globalModifiersFor<float>(field, kind);
    detail::upsertRecord(mods, field, kind, param, source);
}

inline void upsertBySourceGlobal(
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    auto *mods = detail::globalModifiersFor<IRMath::vec3>(field, kind);
    detail::upsertRecord(mods, field, kind, param, source);
}

// In-place upsert for system ticks that already hold C_Modifiers& from
// archetype iteration. Skips the getComponentOptional probe and the field-type
// check — caller (a system) already knows the field id from init-time
// registration. Same slot key and overwrite semantics as upsertBySource.
inline void upsertBySourceInPlace(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    float param,
    IREntity::EntityId source
) {
    detail::upsertRecord(&mods.modifiers_, field, kind, param, source);
}

inline void upsertBySourceInPlace(
    IRComponents::C_Modifiers &mods,
    IRComponents::FieldBindingId field,
    IRComponents::TransformKind kind,
    IRMath::vec3 param,
    IREntity::EntityId source
) {
    detail::upsertRecord(&mods.modifiersVec3_, field, kind, param, source);
}

// Wires up the singleton globals entity and registers the six resolver
// systems in the canonical order. Must be called once at creation init,
// before any system that depends on resolved fields.
//
// Pipeline ordering chosen by the caller's registerPipeline(); this
// function returns the SystemIds in resolver order so the caller can
// splice them in. The two RESOLVE_GLOBAL/RESOLVE_EXEMPT systems
// archetype-route on C_NoGlobalModifiers so each entity hits exactly
// one (no per-entity branching).
struct ResolverPipelineSystems {
    IRSystem::SystemId modifierDecay_;
    IRSystem::SystemId globalModifierDecay_;
    IRSystem::SystemId lambdaModifierDecay_;
    IRSystem::SystemId modifierResolveGlobal_;
    IRSystem::SystemId modifierResolveExempt_;
    IRSystem::SystemId modifierResolveLambda_;
};

inline ResolverPipelineSystems registerResolverPipeline() {
    IR_ASSERT(
        IRSystem::findSystem(IRSystem::MODIFIER_DECAY) == IRSystem::kNullSystemId,
        "registerResolverPipeline called more than once — duplicate decay/resolve systems would "
        "double-apply per tick"
    );
    // Name the singleton globals entity so tooling that scans named
    // entities (and `globalsEntity()` below) can find it by lookup
    // rather than by re-resolving the singleton.
    auto globalsEntity = IREntity::singletonEntity<IRComponents::C_GlobalModifiers>();
    IREntity::setName(globalsEntity, "modifierGlobals");
    // Auto-sweep source-attributed modifiers when their source entity is
    // destroyed. Without this, a target outliving its source keeps the
    // dead source's modifiers applied indefinitely; recycled EntityIds
    // would then inherit them on a future allocation. Linear sweep is
    // acceptable for v1 — see CLAUDE.md "Open follow-ups" for the
    // reverse-index option if churn becomes a profile hotspot.
    (void)IREntity::getEntityManager().registerPreDestroyHook([](IREntity::EntityId destroyed) {
        removeBySource(destroyed);
    });
    return ResolverPipelineSystems{
        IRSystem::createSystem<IRSystem::MODIFIER_DECAY>(),
        IRSystem::createSystem<IRSystem::GLOBAL_MODIFIER_DECAY>(),
        IRSystem::createSystem<IRSystem::LAMBDA_MODIFIER_DECAY>(),
        IRSystem::createSystem<IRSystem::MODIFIER_RESOLVE_GLOBAL>(),
        IRSystem::createSystem<IRSystem::MODIFIER_RESOLVE_EXEMPT>(),
        IRSystem::createSystem<IRSystem::MODIFIER_RESOLVE_LAMBDA>(),
    };
}

// For tests and diagnostics only; production code should use pushGlobal /
// removeBySource rather than touching the entity directly.
inline IREntity::EntityId globalsEntity() {
    return detail::globalsEntityId();
}

} // namespace IRPrefab::Modifier

#endif /* MODIFIER_H */
