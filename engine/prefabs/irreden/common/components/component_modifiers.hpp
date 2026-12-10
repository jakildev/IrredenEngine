#ifndef COMPONENT_MODIFIERS_H
#define COMPONENT_MODIFIERS_H

// Generic modifier framework — data declarations.
// See docs/design/modifiers.md for the locked design choices, the
// resolver-pipeline contract, and the existing-pattern audit.

#include <irreden/entity/ir_entity_types.hpp>
#include <irreden/math/ir_math_types.hpp>

#include <cstdint>
#include <functional>
#include <type_traits>
#include <vector>

namespace IRComponents {

using FieldBindingId = std::uint16_t;
inline constexpr FieldBindingId kInvalidFieldId = 0;

/// Typed dispatch for a field-binding id. Set at registration time
/// (`registerField` for scalars, `registerFieldVec3` for vector fields,
/// `registerFieldQuat` for quaternion fields). Push/read paths consult
/// this on the registry to route to the correct internal vector.
/// Pushing a typed param against a field of the wrong type is a no-op
/// (defensive — caller bug, not data error).
enum class FieldValueType : std::uint8_t {
    SCALAR,
    VEC3,
    QUAT,
};

enum class TransformKind : std::uint8_t {
    ADD,
    MULTIPLY,
    SET,
    CLAMP_MIN,
    CLAMP_MAX,
    OVERRIDE,
};

/// Dense modulation request on one scalar field. The `static_assert` below
/// enforces trivial-copyability; anything that needs `std::function`
/// or `std::string` belongs in `LambdaModifier`. `ticksRemaining_ == -1`
/// is the sentinel for "no decay"; the decay system drops the modifier
/// once the counter reaches 0. See `docs/design/modifiers.md` §Data shapes
/// for per-field semantics.
struct Modifier {
    FieldBindingId field_;
    TransformKind kind_;
    float param_;
    IREntity::EntityId source_;
    std::int32_t ticksRemaining_;
};

static_assert(
    std::is_trivially_copyable_v<Modifier>,
    "Modifier must remain trivially-copyable; anything needing "
    "std::function/std::string belongs in LambdaModifier."
);

/// vec3 counterpart to `Modifier`. Compose semantics are component-wise:
/// ADD/MULTIPLY/SET apply per-axis in push-order; CLAMP_MIN/CLAMP_MAX
/// bound each axis independently. OVERRIDE replaces the entire vec3 and
/// short-circuits prior ops just like the scalar path.
struct ModifierVec3 {
    FieldBindingId field_;
    TransformKind kind_;
    IRMath::vec3 param_;
    IREntity::EntityId source_;
    std::int32_t ticksRemaining_;
};

static_assert(
    std::is_trivially_copyable_v<ModifierVec3>,
    "ModifierVec3 must remain trivially-copyable; the param_ field stays vec3."
);

/// Quaternion counterpart to `Modifier`. `param_` is stored as the engine's
/// canonical quaternion layout (`IRMath::vec4(qx, qy, qz, qw)`, identity =
/// `vec4(0, 0, 0, 1)`).
///
/// Compose rules differ from the scalar / vec3 path because quaternion
/// multiplication is non-commutative:
///   MULTIPLY → post-rotate: `value = quatMul(mod, value)` (mod * base)
///   OVERRIDE → replace value; latest OVERRIDE wins; short-circuits prior ops
///   SET      → replace value in push-order (no short-circuit)
///   ADD / CLAMP_MIN / CLAMP_MAX → not meaningful for unit quaternions;
///                                  the push API asserts and the compose path
///                                  silently skips them as a defensive no-op
///                                  (debug `IR_ASSERT` fires on direct vector
///                                  construction).
struct ModifierQuat {
    FieldBindingId field_;
    TransformKind kind_;
    IRMath::vec4 param_;
    IREntity::EntityId source_;
    std::int32_t ticksRemaining_;
};

static_assert(
    std::is_trivially_copyable_v<ModifierQuat>,
    "ModifierQuat must remain trivially-copyable; param_ stays vec4."
);

struct LambdaModifier {
    FieldBindingId field_;
    std::function<float(float)> fn_;
    IREntity::EntityId source_;
    std::int32_t ticksRemaining_;
};

struct ResolvedField {
    FieldBindingId field_;
    float value_;
};

struct ResolvedFieldVec3 {
    FieldBindingId field_;
    IRMath::vec3 value_;
};

struct ResolvedFieldQuat {
    FieldBindingId field_;
    IRMath::vec4 value_;
};

namespace detail {

// Linear scan over a resolved-field vector (`ResolvedField`,
// `ResolvedFieldVec3` or `ResolvedFieldQuat`, const or not). v1
// fields-per-entity counts are small (~5); a hash map would cost more than
// it saves. If a future entity carries dozens of fields, swap this for a
// sorted-binary or small-flat-map lookup — the API stays unchanged.
template <typename Fields>
inline auto findResolvedField(Fields &fields, FieldBindingId field) -> decltype(fields.data()) {
    for (auto &rf : fields) {
        if (rf.field_ == field)
            return &rf;
    }
    return nullptr;
}

template <typename Resolved, typename V>
inline void resetResolvedField(std::vector<Resolved> &fields, FieldBindingId field, V base) {
    if (auto *rf = findResolvedField(fields, field)) {
        rf->value_ = base;
        return;
    }
    fields.push_back(Resolved{field, base});
}

template <typename Resolved, typename V>
inline V getResolvedField(const std::vector<Resolved> &fields, FieldBindingId field, V fallback) {
    const auto *rf = findResolvedField(fields, field);
    return rf ? rf->value_ : fallback;
}

// Shared decay predicate for the three modifier-decay systems
// (`MODIFIER_DECAY`, `GLOBAL_MODIFIER_DECAY`, `LAMBDA_MODIFIER_DECAY`).
// `T` is `Modifier`, `ModifierVec3`, or `LambdaModifier` — all three
// expose `ticksRemaining_` with identical semantics. Mutates
// `mod.ticksRemaining_` in place.
template <typename T> inline bool tickAndExpired(T &mod) {
    if (mod.ticksRemaining_ == -1)
        return false;
    --mod.ticksRemaining_;
    return mod.ticksRemaining_ <= 0;
}

} // namespace detail

struct C_Modifiers {
    std::vector<Modifier> modifiers_;
    std::vector<ModifierVec3> modifiersVec3_;
    std::vector<ModifierQuat> modifiersQuat_;
};

struct C_GlobalModifiers {
    std::vector<Modifier> modifiers_;
    std::vector<ModifierVec3> modifiersVec3_;
    std::vector<ModifierQuat> modifiersQuat_;

    /// Advanced by every mutation that changes a composed value: a push, an
    /// upsert, a source sweep that removed an entry, an expiry. Never
    /// reset. The static-resident transition step compares it with the
    /// value it last saw (`docs/design/static-residents.md`, "The
    /// global-modifier floor"); a write to the vectors that bypasses the
    /// `IRPrefab::Modifier` mutators must advance it too.
    std::uint64_t revision_ = 0;
};

/// Empty tag opting an entity out of `C_GlobalModifiers`. The
/// resolver's global vs exempt dispatch is **archetype-routed** — two
/// resolver systems with include / exclude filters on this tag —
/// never a runtime branch inside a tick body.
struct C_NoGlobalModifiers {};

struct C_LambdaModifiers {
    std::vector<LambdaModifier> modifiers_;
};

struct C_ResolvedFields {
    std::vector<ResolvedField> fields_;
    std::vector<ResolvedFieldVec3> fieldsVec3_;
    std::vector<ResolvedFieldQuat> fieldsQuat_;

    // Insert or update (field, base) so the resolver's compose pass
    // starts from `base`. Consumer systems call this in a pre-resolver
    // tick to seed the field for this frame's compose pass.
    void reset(FieldBindingId field, float base) {
        detail::resetResolvedField(fields_, field, base);
    }

    void resetVec3(FieldBindingId field, IRMath::vec3 base) {
        detail::resetResolvedField(fieldsVec3_, field, base);
    }

    void resetQuat(FieldBindingId field, IRMath::vec4 base) {
        detail::resetResolvedField(fieldsQuat_, field, base);
    }

    // Read with a fallback when the field hasn't been registered.
    float get(FieldBindingId field, float fallback = 0.0f) const {
        return detail::getResolvedField(fields_, field, fallback);
    }

    IRMath::vec3 getVec3(FieldBindingId field, IRMath::vec3 fallback = IRMath::vec3(0.0f)) const {
        return detail::getResolvedField(fieldsVec3_, field, fallback);
    }

    // Identity (`vec4(0, 0, 0, 1)`) is the canonical fallback for a missing
    // quat field; callers that want a different "neutral" rotation should
    // pass it explicitly.
    IRMath::vec4 getQuat(
        FieldBindingId field, IRMath::vec4 fallback = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f)
    ) const {
        return detail::getResolvedField(fieldsQuat_, field, fallback);
    }
};

namespace detail {

// Maps a modifier value type (`float`, `IRMath::vec3`, `IRMath::vec4` for
// quaternions) to its record type, its registered `FieldValueType`, and
// the matching member vectors.
template <typename V> struct ModifierTraits;

template <> struct ModifierTraits<float> {
    using Record = Modifier;
    static constexpr FieldValueType kType = FieldValueType::SCALAR;
    static constexpr auto kEntity = &C_Modifiers::modifiers_;
    static constexpr auto kGlobal = &C_GlobalModifiers::modifiers_;
    static constexpr auto kResolved = &C_ResolvedFields::fields_;
};

template <> struct ModifierTraits<IRMath::vec3> {
    using Record = ModifierVec3;
    static constexpr FieldValueType kType = FieldValueType::VEC3;
    static constexpr auto kEntity = &C_Modifiers::modifiersVec3_;
    static constexpr auto kGlobal = &C_GlobalModifiers::modifiersVec3_;
    static constexpr auto kResolved = &C_ResolvedFields::fieldsVec3_;
};

template <> struct ModifierTraits<IRMath::vec4> {
    using Record = ModifierQuat;
    static constexpr FieldValueType kType = FieldValueType::QUAT;
    static constexpr auto kEntity = &C_Modifiers::modifiersQuat_;
    static constexpr auto kGlobal = &C_GlobalModifiers::modifiersQuat_;
    static constexpr auto kResolved = &C_ResolvedFields::fieldsQuat_;
};

template <typename V> using ModifierRecord = typename ModifierTraits<V>::Record;

} // namespace detail

} // namespace IRComponents

namespace IREntity {

// Pose input and derived pose of a static resident
// (docs/design/static-residents.md, "The matching policy").
template <>
inline constexpr StaticGuard kStaticGuard<IRComponents::C_Modifiers> = StaticGuard::INPUT;
template <>
inline constexpr StaticGuard kStaticGuard<IRComponents::C_ResolvedFields> = StaticGuard::DERIVED;

} // namespace IREntity

#endif /* COMPONENT_MODIFIERS_H */
