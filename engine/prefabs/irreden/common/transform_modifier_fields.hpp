#ifndef TRANSFORM_MODIFIER_FIELDS_H
#define TRANSFORM_MODIFIER_FIELDS_H

// Well-known vec3 modifier fields read by SYSTEM_PROPAGATE_TRANSFORM
// each tick. Writers (per-frame perturbations: shake, recoil, wobble,
// animation-blend overlays) push vec3 modifiers under these field ids;
// the modifier resolver composes them into C_ResolvedFields; the
// propagation system reads the resolved values and folds them into the
// world transform per the SQT formula in
// `engine/prefabs/irreden/common/CLAUDE.md`.
//
// Compose semantics: TRANSFORM_TRANSLATION accumulates additively
// (base vec3(0), ADD/MULTIPLY/SET per-axis); TRANSFORM_SCALE composes
// multiplicatively against a base of vec3(1). Both are vec3 fields —
// scalar pushes silently no-op per the modifier framework rule.
//
// Propagation applies modifier-driven translation and scale only; rotation
// remains the local transform composed with the parent rotation.
//
// Every world's `C_ModifierFields` registers both first, so each id is a
// constant that holds in every world.

#include <irreden/common/components/component_modifier_fields.hpp>
#include <irreden/common/modifier.hpp>

namespace IRPrefab::TransformModifier {

inline constexpr IRComponents::FieldBindingId translationField() {
    return IRComponents::kTransformTranslationField;
}

inline constexpr IRComponents::FieldBindingId scaleField() {
    return IRComponents::kTransformScaleField;
}

} // namespace IRPrefab::TransformModifier

#endif /* TRANSFORM_MODIFIER_FIELDS_H */
