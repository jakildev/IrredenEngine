#include "scenes.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec2;
using IRMath::vec3;
using IRMath::vec4;

namespace FogDemo {
namespace {

constexpr float kOcclusionRadius = 12.0f;
constexpr float kOcclusionGroundZ = 4.5f;
constexpr float kOcclusionEyeHeight = 1.5f;
constexpr vec2 kOcclusionGroundObserver{-6.0f, 0.0f};
constexpr vec3 kOcclusionRidgeObserver{0.0f, 0.0f, -0.5f};
constexpr vec3 kOcclusionRidgeCenter{0.0f, 0.0f, 1.0f};
constexpr IRMath::ivec3 kOcclusionRidgeSize{2, 16, 4};
constexpr vec3 kOcclusionBlockerCenter{0.5f, 0.5f, 1.5f};
constexpr vec4 kOcclusionBlockerSize{2.0f, 16.0f, 4.0f, 0.0f};
constexpr IRMath::ivec3 kOcclusionLongWallSize{2, 30, 4};
constexpr float kOcclusionTwoSourcesRadius = 10.0f;
constexpr vec2 kOcclusionSourceA{-6.0f, -6.0f};
constexpr vec2 kOcclusionSourceB{7.0f, 6.0f};
constexpr Color kOcclusionRidgeColor{200, 170, 120, 255};
constexpr Color kOcclusionBlockerColor{200, 120, 220, 255};
constexpr IRMath::ivec3 kColumnTopPlateauSize{6, 6, 9};
constexpr vec2 kColumnTopPlateauMin{-3.0f, -3.0f};
constexpr vec2 kColumnTopControlMin{-15.0f, 1.0f};
constexpr float kColumnTopGroundPlaneZ = 4.0f;
constexpr float kColumnTopTopPlaneZ =
    kColumnTopGroundPlaneZ - static_cast<float>(kColumnTopPlateauSize.z);
constexpr float kColumnTopEdge = 1.0f;
constexpr vec2 kColumnTopTopObserver{0.0f, 0.0f};
constexpr float kColumnTopTopRadius = 6.0f;
constexpr vec2 kColumnTopFootObserver{-8.0f, -8.0f};
constexpr float kColumnTopFootRadius = 20.0f;
constexpr float kColumnTopFootCeiling = 4.0f;
constexpr Color kColumnTopPlateauColor{225, 180, 95, 255};
constexpr Color kColumnTopControlColor{120, 200, 215, 255};
constexpr float kRevealTreatmentDensity = 0.5f;
constexpr float kRevealTreatmentTone = 0.5f;

int addOcclusionSource(
    State &state,
    vec2 center,
    float observerZ,
    float radius,
    bool lineOfSight,
    float edge = kFogVisionEdgeDefault
) {
    const int slot = IRPrefab::Fog::addVisionCircle(center.x, center.y, radius, edge, observerZ);
    IR_ASSERT(slot >= 0, "occlusion scene vision circle was rejected");
    if (lineOfSight) {
        IRPrefab::Fog::setVisionCircleLineOfSight(
            slot,
            kOcclusionEyeHeight,
            state.occlusion_.losSoftness_
        );
    }
    return slot;
}

IREntity::EntityId createOcclusionTerrain(vec3 center, IRMath::ivec3 size, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{center},
        C_VoxelSetNew{size, color, true},
        C_FogField{}
    );
}

IREntity::EntityId createColumnTopPlateau(vec2 minXY, Color color) {
    const vec3 firstVoxel(minXY, kColumnTopTopPlaneZ);
    return createOcclusionTerrain(
        firstVoxel + vec3(kColumnTopPlateauSize - IRMath::ivec3(1)) * 0.5f,
        kColumnTopPlateauSize,
        color
    );
}

void createOcclusionWall(IRMath::ivec3 size) {
    createOcclusionTerrain(kOcclusionRidgeCenter, size, kOcclusionRidgeColor);
}

} // namespace

OcclusionScene parseOcclusionScene(const std::string &name) {
    if (name == "ground")
        return OcclusionScene::GROUND;
    if (name == "high-ground")
        return OcclusionScene::HIGH_GROUND;
    if (name == "blocker")
        return OcclusionScene::BLOCKER;
    if (name == "blocker-inert")
        return OcclusionScene::BLOCKER_INERT;
    if (name == "two-sources")
        return OcclusionScene::TWO_SOURCES;
    if (name == "flat")
        return OcclusionScene::FLAT;
    if (name == "ground-los-off")
        return OcclusionScene::GROUND_LOS_OFF;
    if (name == "column-top")
        return OcclusionScene::COLUMN_TOP;
    return OcclusionScene::NONE;
}

IRMath::vec3 occlusionGroundEye() {
    return IRMath::vec3(kOcclusionGroundObserver, kOcclusionGroundZ - kOcclusionEyeHeight);
}

void initOcclusionScene(State &state) {
    state.occlusion_.slab_ = createEdgeGroundSlab();
    IRPrefab::Fog::clearVisionCircles();
    if (state.ceiling_.revealTreatment_) {
        IRPrefab::Fog::setRevealSurfaceTreatment(kRevealTreatmentDensity, kRevealTreatmentTone);
    }
    switch (state.occlusion_.scene_) {
    case OcclusionScene::GROUND:
    case OcclusionScene::GROUND_LOS_OFF:
        createOcclusionWall(kOcclusionRidgeSize);
        addOcclusionSource(
            state,
            kOcclusionGroundObserver,
            kOcclusionGroundZ,
            kOcclusionRadius,
            state.occlusion_.scene_ == OcclusionScene::GROUND
        );
        break;
    case OcclusionScene::HIGH_GROUND:
        createOcclusionWall(kOcclusionRidgeSize);
        addOcclusionSource(
            state,
            vec2(kOcclusionRidgeObserver),
            kOcclusionRidgeObserver.z,
            kOcclusionRadius,
            true
        );
        break;
    case OcclusionScene::BLOCKER:
    case OcclusionScene::BLOCKER_INERT: {
        const IREntity::EntityId blocker = IREntity::createEntity(
            C_LocalTransform{kOcclusionBlockerCenter},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                kOcclusionBlockerSize,
                kOcclusionBlockerColor
            },
            C_FogField{}
        );
        IREntity::setComponent(
            blocker,
            C_LightBlocker{state.occlusion_.scene_ == OcclusionScene::BLOCKER, false, 1.0f}
        );
        addOcclusionSource(
            state,
            kOcclusionGroundObserver,
            kOcclusionGroundZ,
            kOcclusionRadius,
            true
        );
        break;
    }
    case OcclusionScene::TWO_SOURCES:
        createOcclusionWall(kOcclusionLongWallSize);
        addOcclusionSource(
            state,
            kOcclusionSourceA,
            kOcclusionGroundZ,
            kOcclusionTwoSourcesRadius,
            true
        );
        addOcclusionSource(
            state,
            kOcclusionSourceB,
            kOcclusionGroundZ,
            kOcclusionTwoSourcesRadius,
            true
        );
        break;
    case OcclusionScene::FLAT:
        addOcclusionSource(state, vec2(0.0f), kOcclusionGroundZ, kOcclusionRadius, true);
        break;
    case OcclusionScene::COLUMN_TOP: {
        state.occlusion_.columnTopPlateau_ =
            createColumnTopPlateau(kColumnTopPlateauMin, kColumnTopPlateauColor);
        state.occlusion_.columnTopControl_ =
            createColumnTopPlateau(kColumnTopControlMin, kColumnTopControlColor);
        addOcclusionSource(
            state,
            kColumnTopTopObserver,
            kColumnTopTopPlaneZ,
            kColumnTopTopRadius,
            true,
            kColumnTopEdge
        );
        const int footSlot = addOcclusionSource(
            state,
            kColumnTopFootObserver,
            kColumnTopGroundPlaneZ,
            kColumnTopFootRadius,
            true,
            kColumnTopEdge
        );
        IRPrefab::Fog::setVisionCircleCeiling(footSlot, kColumnTopFootCeiling);
        break;
    }
    case OcclusionScene::NONE:
        break;
    }
}

} // namespace FogDemo
