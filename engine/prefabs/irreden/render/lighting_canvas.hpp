#ifndef LIGHTING_CANVAS_H
#define LIGHTING_CANVAS_H

// `IRPrefab::Lighting::attachToCanvas`: the per-canvas targets the lit stages
// write, and the behaviour component their archetype filters also require.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>

namespace IRPrefab::Lighting {

/// Adds to @p canvas each of `C_CanvasAOTexture`, `C_CanvasSunShadow`,
/// `C_CanvasLightVolume` and `C_TrixelCanvasRenderBehavior` it lacks; one it
/// already carries keeps its values. The AO and sun-shadow targets take the
/// size of @p canvas's `C_TriangleCanvasTextures`, which it must carry. Each
/// lit stage filters on its own target plus the behaviour, so a canvas missing
/// one is skipped by that stage with no error.
inline void attachToCanvas(IREntity::EntityId canvas) {
    const IRMath::ivec2 size =
        IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(canvas).size_;
    if (!IREntity::getComponentOptional<IRComponents::C_CanvasAOTexture>(canvas).has_value()) {
        IREntity::setComponent(canvas, IRComponents::C_CanvasAOTexture{size});
    }
    if (!IREntity::getComponentOptional<IRComponents::C_CanvasSunShadow>(canvas).has_value()) {
        IREntity::setComponent(canvas, IRComponents::C_CanvasSunShadow{size});
    }
    if (!IREntity::getComponentOptional<IRComponents::C_CanvasLightVolume>(canvas).has_value()) {
        IREntity::setComponent(canvas, IRComponents::C_CanvasLightVolume{});
    }
    if (!IREntity::getComponentOptional<IRComponents::C_TrixelCanvasRenderBehavior>(canvas)
             .has_value()) {
        IREntity::setComponent(canvas, IRComponents::C_TrixelCanvasRenderBehavior{});
    }
}

} // namespace IRPrefab::Lighting

#endif /* LIGHTING_CANVAS_H */
