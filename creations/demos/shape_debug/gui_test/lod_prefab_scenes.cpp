#include "lod_prefab_scenes.hpp"

#include "../sweep_shots.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/script/prefab_api.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>

namespace IRShapeDebug {
namespace {

// --lod-dense-swap: two DENSE sets sharing one origin on disjoint LOD bands, so
// exactly one rasterizes per zoom. The coarse cube's corners reach past the
// fine sphere's radius and the two differ in color, so a frame that stacked
// both — the band being ignored — shows the cube's corners through the sphere.
//   coarse cube   band [LOD_3 .. LOD_4]  -> zoom < 4
//   fine   sphere band [LOD_0 .. LOD_2]  -> zoom >= 4
constexpr IRVideo::AutoScreenshotShot kLodDenseSwapShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "lod_dense_swap_z2"},
    {8.0f, vec2(0, 0), 0.0f, "lod_dense_swap_z8"},
};

} // namespace

LodVariantPair
spawnLodVariantPair(int coarseSize, Color coarseColor, int fineSize, Color fineColor) {
    const EntityId coarse = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{ivec3(coarseSize), coarseColor, IRComponents::EntityAnchor::CENTER}
    );
    C_VoxelSetNew &coarseSet = IREntity::getComponent<C_VoxelSetNew>(coarse);
    coarseSet.lodMin_ = IRRender::LodLevel::LOD_4;
    coarseSet.lodMax_ = IRRender::LodLevel::LOD_3;

    const EntityId fine = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{ivec3(fineSize), fineColor, IRComponents::EntityAnchor::CENTER}
    );
    C_VoxelSetNew &fineSet = IREntity::getComponent<C_VoxelSetNew>(fine);
    const float radius = 0.5f * static_cast<float>(fineSize);
    fineSet.carve([radius](vec3 position) { return IRMath::length(position) > radius; });
    fineSet.lodMin_ = IRRender::LodLevel::LOD_2;
    fineSet.lodMax_ = IRRender::LodLevel::LOD_0;
    return {coarse, fine};
}

std::span<const IRVideo::AutoScreenshotShot> lodDenseSwapShots() {
    return kLodDenseSwapShots;
}

void initLodDenseSwapScene() {
    spawnLodVariantPair(8, Color{220, 150, 70, 255}, 12, Color{90, 160, 230, 255});
}

// --load-prefab: one shot per tier family a composite prefab's bands key on
// (LOD_4, LOD_2, LOD_0), labeled after the manifest's file stem.
void buildLoadPrefabShots(ShapeDebugState &state) {
    std::string stem = std::filesystem::path(state.loadPrefabPath_).filename().string();
    constexpr std::string_view kSuffix = ".prefab.lua";
    if (stem.size() > kSuffix.size() &&
        stem.compare(stem.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
        stem.resize(stem.size() - kSuffix.size());
    }
    constexpr int kDefaultZooms[] = {1, 4, 16};
    const int requestedZoom = static_cast<int>(state.initialZoom_);
    const int *zooms = kDefaultZooms;
    int numZooms = static_cast<int>(std::size(kDefaultZooms));
    if (state.initialZoom_ > 0.0f) {
        zooms = &requestedZoom;
        numZooms = 1;
    }
    emitSweepShots(
        state.loadPrefabShots_,
        state.loadPrefabShotLabels_,
        numZooms,
        [&](auto &label, int i) {
            std::snprintf(label.data(), label.size(), "prefab_%s_z%d", stem.c_str(), zooms[i]);
        },
        [&](int i) {
            IRVideo::AutoScreenshotShot shot{};
            shot.zoom_ = static_cast<float>(zooms[i]);
            shot.cameraIso_ = vec2(0.0f, 0.0f);
            return shot;
        }
    );
}

void initLoadPrefabScene(ShapeDebugState &state) {
    IR_ASSERT(state.prefabLua_ != nullptr, "--load-prefab: the World's Lua state was never bound");
    IRPrefab::Prefab::registerPrefab("load_prefab", state.loadPrefabPath_);
    const IRPrefab::Prefab::SpawnResult spawned =
        IRPrefab::Prefab::spawnPrefab(*state.prefabLua_, "load_prefab", vec3(0.0f));
    if (spawned.entity_ == IREntity::kNullEntity) {
        IR_LOG_ERROR(
            "--load-prefab: '{}' failed to spawn: {}",
            state.loadPrefabPath_,
            spawned.error_
        );
        std::exit(EXIT_FAILURE);
    }
    IR_LOG_INFO("--load-prefab: spawned '{}' -> entity {}", state.loadPrefabPath_, spawned.entity_);
}
} // namespace IRShapeDebug
