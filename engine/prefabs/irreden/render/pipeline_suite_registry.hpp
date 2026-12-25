#ifndef PIPELINE_SUITE_REGISTRY_H
#define PIPELINE_SUITE_REGISTRY_H

// The engine's pipeline suites, as data.
//
// Each table lists one stretch of a pipeline in the order the stages run and
// are created. A row is default-on only when every creation that lists that
// stretch carries it: stage membership is behaviour (stages read each other
// through `findSystem`), so a default must never add a stage to an adopter.
//
// DATA-ONLY: this header names `SystemName` values but never a
// `System<N>::create()` body, so enumerating a suite does not pull the system
// headers into scope. The creating headers (`pipeline_suite_present.hpp`,
// `pipeline_suite_unlit_world.hpp`, `pipeline_suite_voxel_update.hpp`,
// `pipeline_suite_world_render.hpp`) include only their own default-on stages.

#include <irreden/system/ir_system_types.hpp>

#include <cstddef>
#include <span>

namespace IRPrefab::Pipeline {

struct StageRow {
    IRSystem::SystemName name_;
    bool defaultOn_;
};

/// UPDATE: level of detail, transforms, then the voxel rebuilds.
inline constexpr StageRow kVoxelUpdate[] = {
    {IRSystem::LOD_UPDATE, true},
    {IRSystem::GATE_VOXEL_SETS_BY_LOD, false},
    {IRSystem::PROPAGATE_TRANSFORM, true},
    {IRSystem::UPDATE_VOXEL_SET_CHILDREN, true},
    {IRSystem::REBUILD_GRID_VOXELS, true},
    {IRSystem::REBUILD_GRID_VOXELS_IMPLICIT, true},
};

/// RENDER: the lit world, from occlusion grid to lighting and fog.
inline constexpr StageRow kWorldRender[] = {
    {IRSystem::BUILD_LIGHT_OCCLUSION_GRID, true},
    {IRSystem::FOG_LOS_BUILD, false},
    {IRSystem::UPDATE_JOINT_MATRICES, false},
    {IRSystem::UPDATE_VOXEL_POSITIONS_GPU, false},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, true},
    {IRSystem::SHAPES_TO_TRIXEL, false},
    {IRSystem::RENDER_STATELESS_PARTICLES_TO_TRIXEL, false},
    {IRSystem::COMPUTE_VOXEL_AO, true},
    {IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH, false},
    {IRSystem::COMPUTE_DISTANCE_HIZ, false},
    {IRSystem::BAKE_SUN_SHADOW_MAP, true},
    {IRSystem::COMPUTE_SUN_SHADOW, true},
    {IRSystem::COMPUTE_LIGHT_VOLUME, true},
    {IRSystem::LIGHTING_TO_TRIXEL, true},
    {IRSystem::FOG_TO_TRIXEL, false},
};

/// RENDER: world geometry without lighting.
inline constexpr StageRow kUnlitWorld[] = {
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, true},
    {IRSystem::SHAPES_TO_TRIXEL, false},
};

/// RENDER: the present tail, from the trixel composite to the screen.
inline constexpr StageRow kPresent[] = {
    {IRSystem::TRIXEL_TO_FRAMEBUFFER, true},
    {IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER, false},
    {IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER, false},
    {IRSystem::DEBUG_OVERLAY, false},
    {IRSystem::FRAMEBUFFER_TO_SCREEN, true},
    {IRSystem::SPRITE_TO_SCREEN, false},
    {IRSystem::GUI_CANVAS_TO_SCREEN, true},
    {IRSystem::SCREEN_TEXT, false},
};

/// RENDER: standard player-facing chrome, after text and before compositing.
inline constexpr StageRow kPresentation[] = {
    {IRSystem::PERF_HUD, true},
    {IRSystem::HELP_OVERLAY, true},
    {IRSystem::HOVER_HELP, true},
};

/// A consumer whose `create()` looks up a named resource its provider's
/// `create()` makes. `getNamedResource` asserts on a miss in a debug build and
/// is undefined in release, so the provider must be created first.
/// `scripts/lint_pipeline_create_edges.py` re-derives this table from the
/// stage headers and fails when the two disagree.
struct CreateEdge {
    IRSystem::SystemName provider_;
    IRSystem::SystemName consumer_;
};

inline constexpr CreateEdge kCreateEdges[] = {
    // SingleVoxelFrameData; the bake also takes FogCullVisiblePlaceholder and
    // RevoxelizeDetachedParamsBuffer.
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::COMPUTE_VOXEL_AO},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::BAKE_SUN_SHADOW_MAP},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::COMPUTE_SUN_SHADOW},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::LIGHTING_TO_TRIXEL},
    {IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::FOG_TO_TRIXEL},
    // LightOcclusionGridBuffer.
    {IRSystem::BUILD_LIGHT_OCCLUSION_GRID, IRSystem::COMPUTE_VOXEL_AO},
    {IRSystem::BUILD_LIGHT_OCCLUSION_GRID, IRSystem::COMPUTE_LIGHT_VOLUME},
    {IRSystem::BUILD_LIGHT_OCCLUSION_GRID, IRSystem::LIGHTING_TO_TRIXEL},
    // ComputeSunShadowFrameData.
    {IRSystem::COMPUTE_SUN_SHADOW, IRSystem::LIGHTING_TO_TRIXEL},
    // LightVolumeParamsBuffer, LightSourceBuffer.
    {IRSystem::COMPUTE_LIGHT_VOLUME, IRSystem::LIGHTING_TO_TRIXEL},
};

/// Row index of @p name in @p table, or `table.size()` when absent.
constexpr std::size_t rowIndex(std::span<const StageRow> table, IRSystem::SystemName name) {
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (table[i].name_ == name) {
            return i;
        }
    }
    return table.size();
}

/// True when every create edge's provider is a row of @p table ahead of its
/// consumer's row.
constexpr bool
createEdgesRunForward(std::span<const StageRow> table, std::span<const CreateEdge> edges) {
    for (const CreateEdge &edge : edges) {
        const std::size_t provider = rowIndex(table, edge.provider_);
        const std::size_t consumer = rowIndex(table, edge.consumer_);
        if (provider >= table.size() || consumer >= table.size() || provider >= consumer) {
            return false;
        }
    }
    return true;
}

namespace detail {

/// True when every row in @p subset appears in @p reference in the same order.
constexpr bool
rowsRunInReferenceOrder(std::span<const StageRow> subset, std::span<const StageRow> reference) {
    std::size_t referenceRow = 0;
    for (const StageRow &row : subset) {
        while (referenceRow < reference.size() && reference[referenceRow].name_ != row.name_) {
            ++referenceRow;
        }
        if (referenceRow == reference.size()) {
            return false;
        }
        ++referenceRow;
    }
    return true;
}

} // namespace detail

static_assert(
    createEdgesRunForward(kWorldRender, kCreateEdges),
    "kWorldRender must create every kCreateEdges provider ahead of its consumer"
);
static_assert(
    detail::rowsRunInReferenceOrder(kUnlitWorld, kWorldRender),
    "kUnlitWorld rows must appear in kWorldRender in the same order"
);

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_REGISTRY_H */
