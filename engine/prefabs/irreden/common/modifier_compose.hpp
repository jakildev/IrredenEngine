#ifndef MODIFIER_COMPOSE_H
#define MODIFIER_COMPOSE_H

// Pure-function composition core for the modifier framework.
// Takes a base value, a field id, and zero-to-two modifier vectors
// (logically concatenated, vector A before vector B), returns the
// effective value per the locked evaluation order:
//
//   1. Latest OVERRIDE across the combined sequence wins; everything
//      earlier than it is discarded. OVERRIDE in B trumps OVERRIDE in A.
//   2. ADD / MULTIPLY / SET applied in push-order.
//   3. CLAMP_MIN / CLAMP_MAX applied last across the combined remainder
//      (always after the algebra so they bound the result).
//
// See docs/design/modifiers.md §Resolver evaluation order.

#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/ir_math.hpp>

#include <cstddef>
#include <type_traits>
#include <vector>

namespace IRPrefab::Modifier::detail {

using IRComponents::detail::ModifierRecord;

template <typename V> inline const std::vector<ModifierRecord<V>> &emptyModifiersOf() {
    static const std::vector<ModifierRecord<V>> kEmpty;
    return kEmpty;
}

// One evaluator for every value type; `PROPAGATE_TRANSFORM` runs it twice
// per entity.
//
// Scalar and vec3 run the algebra pass then the clamp pass; vec3 ops are
// component-wise via IRMath (ADD/MULTIPLY/SET use vec3 operators,
// CLAMP_MIN/MAX template-dispatch to glm component-wise max/min). The clamp
// pass runs only when the algebra pass saw a clamp record, so the common
// clamp-free field reads its records once.
//
// Quaternions (`V = vec4`) reduce the algebra to MULTIPLY/SET and have no
// clamp pass: ADD and CLAMP_MIN/MAX are not meaningful on unit quaternions
// and are silently skipped here (the push API asserts in debug, so
// direct-vector construction is the only path that reaches this
// fallthrough). MULTIPLY is left-multiply (post-rotate):
// `value = quatMul(mod, value)` composes the new rotation on top of the
// running base, matching `engine/math/ir_math.hpp::quatMul` ("rotates b
// first then a") — `quatMul(parent_world, local)` is the bone-chain idiom.
// The result is normalized once at the end, and only when a modifier
// touched the value: the identity-only fast path skips a normalize on
// every entity with a registered quat field but no active modifier.
template <typename V>
inline V composeFor(
    V base,
    IRComponents::FieldBindingId field,
    const std::vector<ModifierRecord<V>> &modsA,
    const std::vector<ModifierRecord<V>> &modsB
) {
    using IRComponents::TransformKind;

    // The steady idle-bob path carries exactly one vec3 ADD record. Keep
    // that common case out of the generic override/algebra/clamp scans; the
    // same branch also makes every empty or singleton modifier field cheap.
    const std::size_t totalMods = modsA.size() + modsB.size();
    if (totalMods == 0) {
        return base;
    }
    if (totalMods == 1) {
        const ModifierRecord<V> &mod = modsA.empty() ? modsB.front() : modsA.front();
        if (mod.field_ != field) {
            return base;
        }
        if constexpr (std::is_same_v<V, IRMath::vec4>) {
            switch (mod.kind_) {
            case TransformKind::MULTIPLY:
                return IRMath::normalize(IRMath::quatMul(mod.param_, base));
            case TransformKind::SET:
            case TransformKind::OVERRIDE:
                return IRMath::normalize(mod.param_);
            default:
                return base;
            }
        } else {
            switch (mod.kind_) {
            case TransformKind::ADD:
                return base + mod.param_;
            case TransformKind::MULTIPLY:
                return base * mod.param_;
            case TransformKind::SET:
            case TransformKind::OVERRIDE:
                return mod.param_;
            case TransformKind::CLAMP_MIN:
                return IRMath::max(base, mod.param_);
            case TransformKind::CLAMP_MAX:
                return IRMath::min(base, mod.param_);
            }
        }
    }

    const std::vector<ModifierRecord<V>> *const seqs[2] = {&modsA, &modsB};

    int latestOverride[2] = {-1, -1};
    for (int s = 0; s < 2; ++s) {
        const auto &mods = *seqs[s];
        for (std::size_t i = 0; i < mods.size(); ++i) {
            const auto &mod = mods[i];
            if (mod.field_ == field && mod.kind_ == TransformKind::OVERRIDE) {
                latestOverride[s] = static_cast<int>(i);
            }
        }
    }

    V value = base;
    std::size_t start[2] = {0, 0};
    if (latestOverride[1] >= 0) {
        value = modsB[latestOverride[1]].param_;
        start[0] = modsA.size();
        start[1] = static_cast<std::size_t>(latestOverride[1]) + 1;
    } else if (latestOverride[0] >= 0) {
        value = modsA[latestOverride[0]].param_;
        start[0] = static_cast<std::size_t>(latestOverride[0]) + 1;
    }

    if constexpr (std::is_same_v<V, IRMath::vec4>) {
        bool touched = latestOverride[0] >= 0 || latestOverride[1] >= 0;
        for (int s = 0; s < 2; ++s) {
            const auto &mods = *seqs[s];
            for (std::size_t i = start[s]; i < mods.size(); ++i) {
                const auto &mod = mods[i];
                if (mod.field_ != field)
                    continue;
                switch (mod.kind_) {
                case TransformKind::MULTIPLY:
                    value = IRMath::quatMul(mod.param_, value);
                    touched = true;
                    break;
                case TransformKind::SET:
                    value = mod.param_;
                    touched = true;
                    break;
                default:
                    break;
                }
            }
        }
        return touched ? IRMath::normalize(value) : value;
    } else {
        bool clamped = false;
        for (int s = 0; s < 2; ++s) {
            const auto &mods = *seqs[s];
            for (std::size_t i = start[s]; i < mods.size(); ++i) {
                const auto &mod = mods[i];
                if (mod.field_ != field)
                    continue;
                switch (mod.kind_) {
                case TransformKind::ADD:
                    value += mod.param_;
                    break;
                case TransformKind::MULTIPLY:
                    value *= mod.param_;
                    break;
                case TransformKind::SET:
                    value = mod.param_;
                    break;
                case TransformKind::CLAMP_MIN:
                case TransformKind::CLAMP_MAX:
                    clamped = true;
                    break;
                default:
                    break;
                }
            }
        }
        for (int s = 0; clamped && s < 2; ++s) {
            const auto &mods = *seqs[s];
            for (std::size_t i = start[s]; i < mods.size(); ++i) {
                const auto &mod = mods[i];
                if (mod.field_ != field)
                    continue;
                switch (mod.kind_) {
                case TransformKind::CLAMP_MIN:
                    value = IRMath::max(value, mod.param_);
                    break;
                case TransformKind::CLAMP_MAX:
                    value = IRMath::min(value, mod.param_);
                    break;
                default:
                    break;
                }
            }
        }
        return value;
    }
}

// Composes every resolved field of value type `V` in place, globals first.
template <typename V>
inline void resolveFields(
    IRComponents::C_ResolvedFields &resolved,
    const std::vector<ModifierRecord<V>> &globals,
    const std::vector<ModifierRecord<V>> &mods
) {
    for (auto &rf : resolved.*IRComponents::detail::ModifierTraits<V>::kResolved) {
        rf.value_ = composeFor<V>(rf.value_, rf.field_, globals, mods);
    }
}

inline float composeForField(
    float base,
    IRComponents::FieldBindingId field,
    const std::vector<IRComponents::Modifier> &modsA,
    const std::vector<IRComponents::Modifier> &modsB
) {
    return composeFor<float>(base, field, modsA, modsB);
}

inline const std::vector<IRComponents::Modifier> &emptyModifiers() {
    return emptyModifiersOf<float>();
}

inline float composeForField(
    float base, IRComponents::FieldBindingId field, const std::vector<IRComponents::Modifier> &mods
) {
    return composeFor<float>(base, field, emptyModifiersOf<float>(), mods);
}

inline IRMath::vec3 composeForFieldVec3(
    IRMath::vec3 base,
    IRComponents::FieldBindingId field,
    const std::vector<IRComponents::ModifierVec3> &modsA,
    const std::vector<IRComponents::ModifierVec3> &modsB
) {
    return composeFor<IRMath::vec3>(base, field, modsA, modsB);
}

inline const std::vector<IRComponents::ModifierVec3> &emptyModifiersVec3() {
    return emptyModifiersOf<IRMath::vec3>();
}

inline IRMath::vec3 composeForFieldVec3(
    IRMath::vec3 base,
    IRComponents::FieldBindingId field,
    const std::vector<IRComponents::ModifierVec3> &mods
) {
    return composeFor<IRMath::vec3>(base, field, emptyModifiersOf<IRMath::vec3>(), mods);
}

inline IRMath::vec4 composeForFieldQuat(
    IRMath::vec4 base,
    IRComponents::FieldBindingId field,
    const std::vector<IRComponents::ModifierQuat> &modsA,
    const std::vector<IRComponents::ModifierQuat> &modsB
) {
    return composeFor<IRMath::vec4>(base, field, modsA, modsB);
}

inline const std::vector<IRComponents::ModifierQuat> &emptyModifiersQuat() {
    return emptyModifiersOf<IRMath::vec4>();
}

inline IRMath::vec4 composeForFieldQuat(
    IRMath::vec4 base,
    IRComponents::FieldBindingId field,
    const std::vector<IRComponents::ModifierQuat> &mods
) {
    return composeFor<IRMath::vec4>(base, field, emptyModifiersOf<IRMath::vec4>(), mods);
}

} // namespace IRPrefab::Modifier::detail

#endif /* MODIFIER_COMPOSE_H */
