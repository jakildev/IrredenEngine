#include "playground_scene.hpp"

#include "playground_hits.hpp"
#include "voxel_recolor.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_name.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace Playground {

namespace {

using namespace IRComponents;

constexpr int kBodyCount = 300;
constexpr int kSummaryTick = 900;
constexpr int kLongevityTick = 1800;
constexpr int kLongevityWindow = 300;

// The arena's open floor is kInterior on a side; +z is down and the floor's top
// face is z = 0.
constexpr int kInterior = 128;
constexpr int kWallThickness = 3;
constexpr int kBackWallHeight = 14;
constexpr int kFrontWallHeight = 3;
// Every wall collides far above its drawn top, so no launch leaves the arena
// and the near walls can stay low enough to see over.
constexpr float kWallColliderHeight = 120.0f;

constexpr Color kFloorColor{46, 54, 68, 255};
constexpr Color kWallColor{92, 104, 126, 255};
constexpr Color kObstacleColor{122, 134, 156, 255};
constexpr Color kHitColor{255, 226, 40, 255};
// Cool and red body colours, so the yellow hit colour is never a body's own.
constexpr std::array kBodyColors{
    Color{78, 142, 245, 255},
    Color{64, 190, 170, 255},
    Color{150, 104, 232, 255},
    Color{214, 78, 92, 255},
    Color{214, 92, 178, 255},
    Color{96, 176, 92, 255},
};

enum class Shape { BOX, BALL, DRUM, PYRAMID, L, FRAME, JACK, RAGGED };

struct Recipe {
    Shape shape_;
    const char *name_;
    std::array<ivec3, 3> sizes_;
};

constexpr std::array kRecipes{
    Recipe{Shape::BOX, "Box", {ivec3(3, 3, 3), ivec3(6, 3, 2), ivec3(4, 4, 6)}},
    Recipe{Shape::BALL, "Ball", {ivec3(4), ivec3(6), ivec3(7)}},
    Recipe{Shape::DRUM, "Drum", {ivec3(4, 4, 3), ivec3(6, 6, 2), ivec3(4, 4, 7)}},
    Recipe{Shape::PYRAMID, "Pyramid", {ivec3(5, 5, 2), ivec3(7, 7, 3), ivec3(6, 6, 6)}},
    Recipe{Shape::L, "L", {ivec3(5, 2, 5), ivec3(6, 2, 6), ivec3(7, 2, 5)}},
    Recipe{Shape::FRAME, "Frame", {ivec3(5), ivec3(6), ivec3(7)}},
    Recipe{Shape::JACK, "Jack", {ivec3(5), ivec3(6), ivec3(7)}},
    Recipe{Shape::RAGGED, "Ragged", {ivec3(5), ivec3(6), ivec3(7, 6, 6)}},
};

// The ragged cluster's lumps in the unit box of its bound: centre and radius.
constexpr std::array kRaggedLumps{
    vec4(-0.5f, -0.4f, 0.5f, 0.55f),
    vec4(0.55f, 0.2f, 0.6f, 0.45f),
    vec4(0.0f, 0.6f, -0.1f, 0.45f),
    vec4(0.3f, -0.6f, -0.6f, 0.42f),
};

// Whether `cell`, a voxel centre relative to the middle of a `size` box, is part
// of the shape.
bool occupies(Shape shape, vec3 cell, ivec3 size) {
    const vec3 half = vec3(size) * 0.5f;
    const vec3 unit = cell / half;
    const vec3 distance = IRMath::abs(cell);
    switch (shape) {
    case Shape::BOX:
        return true;
    case Shape::BALL:
        return IRMath::length(unit) <= 1.0f;
    case Shape::DRUM:
        return IRMath::length(vec2(unit)) <= 1.0f;
    case Shape::PYRAMID: {
        // The half-width left at this height; the base is the +z end.
        const float width = half.x * (cell.z + half.z + 0.5f) / static_cast<float>(size.z);
        return distance.x <= width && distance.y <= width;
    }
    case Shape::L:
        return cell.x < -half.x + 2.0f || cell.z > half.z - 2.0f;
    case Shape::FRAME: {
        const int edges = (distance.x > half.x - 1.0f ? 1 : 0) +
                          (distance.y > half.y - 1.0f ? 1 : 0) +
                          (distance.z > half.z - 1.0f ? 1 : 0);
        return edges >= 2;
    }
    case Shape::JACK: {
        const int inner = (distance.x <= 1.0f ? 1 : 0) + (distance.y <= 1.0f ? 1 : 0) +
                          (distance.z <= 1.0f ? 1 : 0);
        return inner >= 2;
    }
    case Shape::RAGGED:
        for (const vec4 &lump : kRaggedLumps) {
            if (IRMath::length(unit - vec3(lump)) <= lump.w) {
                return true;
            }
        }
        return false;
    }
    return false;
}

IREntity::EntityId spawnSolid(vec3 floorCenter, ivec3 size, Color color, float colliderHeight) {
    const float drawnHeight = static_cast<float>(size.z);
    return IREntity::createEntity(
        C_Name{"Arena solid"},
        C_LocalTransform{floorCenter - vec3(0.0f, 0.0f, 0.5f * drawnHeight)},
        C_ColliderIso3DAABB{
            vec3(0.5f * size.x, 0.5f * size.y, 0.5f * colliderHeight),
            vec3(0.0f, 0.0f, 0.5f * (drawnHeight - colliderHeight))
        },
        C_CollisionLayer{kArenaLayer, 0u, true},
        C_VoxelSetNew{size, color, EntityAnchor::CENTER}
    );
}

void spawnArena() {
    constexpr int kOuter = kInterior + 2 * kWallThickness;
    constexpr float kWallCenter = 0.5f * (kInterior + kWallThickness);
    IREntity::createEntity(
        C_Name{"Arena floor"},
        C_LocalTransform{vec3(0.0f, 0.0f, 0.5f)},
        C_VoxelSetNew{ivec3(kOuter, kOuter, 1), kFloorColor, EntityAnchor::CENTER}
    );

    // The camera looks along +x, +y: the far walls are the positive ones.
    for (const int side : {-1, 1}) {
        const int height = side > 0 ? kBackWallHeight : kFrontWallHeight;
        const float center = kWallCenter * static_cast<float>(side);
        const auto xWall = spawnSolid(
            vec3(center, 0.0f, 0.0f),
            ivec3(kWallThickness, kOuter, height),
            kWallColor,
            kWallColliderHeight
        );
        const auto yWall = spawnSolid(
            vec3(0.0f, center, 0.0f),
            ivec3(kInterior, kWallThickness, height),
            kWallColor,
            kWallColliderHeight
        );
        IRPrefab::HoverHelp::set(xWall, "Arena wall");
        IRPrefab::HoverHelp::set(yWall, "Arena wall");
    }

    struct Obstacle {
        vec2 center_;
        ivec3 size_;
        bool probeTarget_ = false;
    };
    constexpr std::array kObstacles{
        Obstacle{vec2(-36.0f, -30.0f), ivec3(16, 16, 6)},
        Obstacle{vec2(30.0f, -38.0f), ivec3(10, 28, 4)},
        Obstacle{vec2(-30.0f, 30.0f), ivec3(28, 8, 8)},
        Obstacle{vec2(36.0f, 34.0f), ivec3(14, 14, 12)},
        Obstacle{vec2(2.0f, 2.0f), ivec3(10, 10, 10)},
        // The launch grid leaves this obstacle's center visible during the probe.
        Obstacle{vec2(-52.0f, 4.0f), ivec3(6, 6, 12), true},
        Obstacle{vec2(50.0f, 0.0f), ivec3(8, 8, 5)},
    };
    for (const Obstacle &obstacle : kObstacles) {
        const auto entity = spawnSolid(
            vec3(obstacle.center_, 0.0f),
            obstacle.size_,
            kObstacleColor,
            static_cast<float>(obstacle.size_.z)
        );
        IRPrefab::HoverHelp::set(entity, "Obstacle");
        if (obstacle.probeTarget_) {
            IRPrefab::HoverHelp::setProbeTarget(entity);
        }
    }
}

// A 10 x 10 grid in three layers above the obstacles, its cells wider than any
// body, so no body starts inside another.
void spawnBodies() {
    constexpr int kSide = 10;
    constexpr float kCell = 12.0f;
    constexpr float kLayerStep = 11.0f;
    constexpr float kLowestLayer = -20.0f;
    static_assert(kCell * kSide <= kInterior);

    for (int ordinal = 0; ordinal < kBodyCount; ++ordinal) {
        const Recipe &recipe = kRecipes[ordinal % kRecipes.size()];
        const ivec3 size = recipe.sizes_[(ordinal / kRecipes.size()) % recipe.sizes_.size()];
        const Color color = kBodyColors[(ordinal * 5 + ordinal / 8) % kBodyColors.size()];
        const vec3 position(
            kCell * (static_cast<float>(ordinal % kSide) - 0.5f * (kSide - 1)),
            kCell * (static_cast<float>(ordinal / kSide % kSide) - 0.5f * (kSide - 1)),
            kLowestLayer - kLayerStep * static_cast<float>(ordinal / (kSide * kSide))
        );
        const vec3 launch = launchVelocity(ordinal, 0);

        C_VoxelSetNew voxels{size, color, EntityAnchor::CENTER};
        voxels.carve([&](vec3 cell) { return !occupies(recipe.shape_, cell, size); });

        C_CollisionResponse response{
            0.3f + 0.06f * static_cast<float>(ordinal % 5),
            0.04f * static_cast<float>(ordinal % 4),
            true,
            0.0f
        };
        response.restSpeed_ = kRestSpeed;

        C_PlaygroundBody body;
        body.ordinal_ = ordinal;
        body.baseColor_ = color;
        const auto entity = IREntity::createEntity(
            C_Name{std::string(recipe.name_) + " " + std::to_string(ordinal)},
            C_LocalTransform{position},
            C_Velocity3D{launch.x, launch.y, 0.0f},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(size) * 0.5f},
            C_CollisionLayer{kBodyLayer, kBodyLayer | kArenaLayer, true},
            C_ContactEvent{},
            C_BodyContactResponse{},
            response,
            std::move(voxels),
            body
        );
        IRPrefab::HoverHelp::set(
            entity,
            std::string(recipe.name_) + " body. It flashes yellow for a fifth of a second "
                                        "when it hits a wall, an obstacle or another body."
        );
    }
}

IRSystem::SystemId createAppearanceSystem() {
    return IRSystem::createSystem<C_VoxelSetNew, C_PlaygroundBody>(
        "PlaygroundAppearance",
        [](C_VoxelSetNew &voxelSet, C_PlaygroundBody &body) {
            const bool hit = body.flashTicks_ > 0;
            if (hit == body.showsHitColor_) {
                return;
            }
            CollisionDemo::recolorOccupied(voxelSet, hit ? kHitColor : body.baseColor_);
            body.showsHitColor_ = hit;
        }
    );
}

void printSummary(const HitTracker &hits) {
    int bodies = 0;
    std::uint32_t shapes = 0u;
    IREntity::forEachComponent<C_PlaygroundBody>([&](const C_PlaygroundBody &body) {
        ++bodies;
        shapes |= 1u << static_cast<std::uint32_t>(body.ordinal_ % kRecipes.size());
    });
    std::printf(
        "PLAYGROUND bodies=%d shapes=%d hits=%lld body_hits=%llu overlapping_pairs=%llu\n",
        bodies,
        std::popcount(shapes),
        static_cast<long long>(hits.hits()),
        static_cast<unsigned long long>(hits.bodyHits()),
        static_cast<unsigned long long>(hits.overlappingPairs())
    );
    std::fflush(stdout);
}

struct Progress {
    int updates_ = 0;
    std::int64_t hitsBeforeWindow_ = 0;
};

IRSystem::SystemId createSummarySystem(const HitTracker *hits, bool longevity) {
    auto owner = std::make_unique<Progress>();
    Progress *progress = owner.get();
    const IRSystem::SystemId system =
        IRSystem::createFrameSystem("PlaygroundSummary", [hits, longevity, progress]() {
            ++progress->updates_;
            if (progress->updates_ == kSummaryTick) {
                printSummary(*hits);
            }
            if (!longevity) {
                return;
            }
            if (progress->updates_ == kLongevityTick - kLongevityWindow) {
                progress->hitsBeforeWindow_ = hits->hits();
            }
            if (progress->updates_ == kLongevityTick) {
                std::printf(
                    "PLAYGROUND_LONGEVITY tick=%d hits_last_%d=%lld\n",
                    kLongevityTick,
                    kLongevityWindow,
                    static_cast<long long>(hits->hits() - progress->hitsBeforeWindow_)
                );
                std::fflush(stdout);
                IRWindow::closeWindow();
            }
        });
    IRSystem::setSystemParams(system, std::move(owner));
    return system;
}

} // namespace

std::optional<Config> readPreset(const std::string &path) {
    if (path.empty()) {
        return Config{};
    }
    IRScript::LuaScript script{path.c_str()};
    if (script.getTable("explainer").valid()) {
        return std::nullopt;
    }
    const sol::table table = script.getTable("playground");
    return Config{.longevity_ = table.valid() && table.get_or("longevity", false)};
}

void spawn() {
    spawnArena();
    spawnBodies();
    IRPrefab::Presentation::applyDefaultView(kShots[0]);
}

std::list<IRSystem::SystemId> createUpdatePipeline(const Config &config, bool &relaunchRequested) {
    Simulation simulation = createSimulation(kBodyCount, &relaunchRequested);
    std::list<IRSystem::SystemId> pipeline = std::move(simulation.systems_);
    pipeline.push_back(createAppearanceSystem());
    pipeline.push_back(createSummarySystem(simulation.hits_, config.longevity_));
    pipeline.splice(
        pipeline.end(),
        IRPrefab::Pipeline::voxelUpdate({.omit_ = {IRSystem::PROPAGATE_TRANSFORM}})
    );
    return pipeline;
}

} // namespace Playground
