#ifndef PIPELINE_SUITE_WORLD_RENDER_H
#define PIPELINE_SUITE_WORLD_RENDER_H

// `IRPrefab::Pipeline::worldRender()`: the RENDER lit world from
// `kWorldRender`, and the main-canvas lighting attach.

#include <irreden/ir_render.hpp>
#include <irreden/render/lighting_canvas.hpp>
#include <irreden/render/pipeline_suite_create.hpp>

#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_build_light_occlusion_grid.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/systems/system_compute_voxel_ao.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>

#include <list>
#include <span>
#include <utility>
#include <vector>

namespace IRPrefab::Pipeline {

/// Controls the active-canvas setup performed after the world stages are created.
struct WorldRenderOptions {
    bool attachLighting_ = true;
};

namespace detail {

constexpr bool
providersAreDefaultOn(std::span<const StageRow> table, std::span<const CreateEdge> edges) {
    for (const CreateEdge &edge : edges) {
        const std::size_t row = rowIndex(table, edge.provider_);
        if (row >= table.size() || !table[row].defaultOn_) {
            return false;
        }
    }
    return true;
}

} // namespace detail

// `worldRender()` has no `omit_`, so this keeps every provider in every call.
static_assert(
    detail::providersAreDefaultOn(kWorldRender, kCreateEdges),
    "every kCreateEdges provider must be a default-on row of kWorldRender"
);

/// Creates `kWorldRender`'s default-on stages (`BUILD_LIGHT_OCCLUSION_GRID`,
/// `VOXEL_TO_TRIXEL_STAGE_1`, `COMPUTE_VOXEL_AO`, `BAKE_SUN_SHADOW_MAP`,
/// `COMPUTE_SUN_SHADOW`, `COMPUTE_LIGHT_VOLUME`, `LIGHTING_TO_TRIXEL`) and each
/// optional stage in @p with, in table order, and returns them in that order.
/// With the default options, attaches the lit-canvas components to the active
/// canvas (`Lighting::attachToCanvas`), so call it after `IREngine::init`. Set
/// `attachLighting_` false when the stages must remain registered while the
/// active canvas intentionally uses the unlit route. A creation that lists any
/// of these stages itself cannot also call this:
/// `createSystem<N>` asserts on a second registration.
inline std::list<IRSystem::SystemId>
worldRender(std::vector<Stage> with = {}, WorldRenderOptions options = {}) {
    std::list<IRSystem::SystemId> ids =
        detail::createSuite<kWorldRender>({.with_ = std::move(with), .omit_ = {}});
    if (options.attachLighting_) {
        Lighting::attachToCanvas(IRRender::getActiveCanvasEntity());
    }
    return ids;
}

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_WORLD_RENDER_H */
