#ifndef COLLISION_OVERLAP_DEMO_SCALE_SCENE_H
#define COLLISION_OVERLAP_DEMO_SCALE_SCENE_H

// The collider scaling scene's layout and its contact hash, apart from the
// demo's arguments and printing, so a test can build the same cell.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/common/components/component_chunk_membership.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/world/cadence_class.hpp>
#include <irreden/world/chunk_coord.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace ScaleStress {

enum class Mode { EVENTS_ALL, EVENTS_MOVERS, RESPONSE, RESPONSE_SLEEP, RESPONSE_BODIES };

// Which of the scene's chunks run in the slow cadence class.
enum class SlowChunks {
    // No collider belongs to a chunk, so none takes a class.
    UNCLASSED,
    ALL,
    // None at first; `slowFirstChunk` puts the first one in.
    FIRST_LATER
};

inline constexpr IRSystem::CadenceClassId kSlowClass = 1;
inline constexpr int kSlowCadence = 4;

// 400 unit colliders a 32-block chunk: a 20 x 20 lattice at 1.6 blocks.
inline constexpr int kLatticeSide = 20;
inline constexpr int kLatticePerChunk = kLatticeSide * kLatticeSide;
inline constexpr float kChunkSize = 32.0f;
inline constexpr float kLatticeStep = kChunkSize / static_cast<float>(kLatticeSide);
inline constexpr float kHalfExtent = 0.5f;
// A mover starts 0.25 blocks from its neighbour's face and drifts into it.
inline constexpr float kMoverGap = 0.25f;
inline constexpr float kMoverShift = kLatticeStep - 2.0f * kHalfExtent - kMoverGap;
inline constexpr float kMoverSpeed = 0.5f;
// Every tenth mover sits midway between two lattice rows, so it reaches the
// neighbours ahead of it in both.
inline constexpr int kTwoContactEvery = 10;
inline constexpr float kTwoContactShiftY = 0.5f * kLatticeStep;
static_assert(kTwoContactShiftY < 2.0f * kHalfExtent);
static_assert(kLatticeStep - kTwoContactShiftY < 2.0f * kHalfExtent);
// A body's floor sits under its bottom face (+z is down).
inline constexpr float kFloorZ = kHalfExtent;
// Lattice positions from one packed mover to the next.
inline constexpr int kPackedMoverStride = 10;

struct SceneSpec {
    Mode mode_ = Mode::EVENTS_ALL;
    int colliders_ = 0;
    int movers_ = 0;
    bool declareStatic_ = false;
    // Response only: movers kPackedMoverStride apart instead of spread evenly.
    bool packed_ = false;
    SlowChunks slowChunks_ = SlowChunks::UNCLASSED;
};

struct Scene {
    Mode mode_ = Mode::EVENTS_ALL;
    int movers_ = 0;
    // In spawn order, which is ascending id order.
    std::vector<IREntity::EntityId> colliders_;
};

inline IRMath::vec3 latticePosition(int index, int chunksPerRow) {
    const int chunk = index / kLatticePerChunk;
    const int cell = index % kLatticePerChunk;
    return IRMath::vec3(
        static_cast<float>(chunk % chunksPerRow) * kChunkSize +
            static_cast<float>(cell % kLatticeSide) * kLatticeStep,
        static_cast<float>(chunk / chunksPerRow) * kChunkSize +
            static_cast<float>(cell / kLatticeSide) * kLatticeStep,
        0.0f
    );
}

template <typename... Extra>
IREntity::EntityId spawnNonMover(IRMath::vec3 position, bool declareStatic, Extra &&...extra) {
    using namespace IRComponents;
    using IRMath::vec3;
    if (declareStatic) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(kHalfExtent)},
            C_CollisionLayer{COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, true},
            C_Velocity3D{0.0f, 0.0f, 0.0f},
            std::forward<Extra>(extra)...,
            C_Static{}
        );
    }
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, true},
        C_Velocity3D{0.0f, 0.0f, 0.0f},
        std::forward<Extra>(extra)...
    );
}

inline IREntity::EntityId spawnMover(Mode mode, IRMath::vec3 position, float direction) {
    using namespace IRComponents;
    using IRMath::vec3;
    const C_Velocity3D velocity{direction * kMoverSpeed, 0.0f, 0.0f};
    if (mode == Mode::RESPONSE) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            velocity,
            C_ColliderIso3DAABB{vec3(kHalfExtent)},
            C_CollisionLayer{COLLISION_LAYER_PARTICLE, COLLISION_LAYER_DEFAULT, true},
            C_CollisionResponse{0.0f, 0.0f, true, kFloorZ}
        );
    }
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, true},
        C_ContactEvent{},
        velocity
    );
}

inline IREntity::EntityId spawnRestingBody(IRMath::vec3 position) {
    using namespace IRComponents;
    using IRMath::vec3;
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{0.0f, 0.0f, 0.0f},
        C_Acceleration3D{0.0f, 0.0f, 60.0f},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{COLLISION_LAYER_PARTICLE, COLLISION_LAYER_DEFAULT, true},
        C_CollisionResponse{0.0f, 0.0f, true, kFloorZ}
    );
}

// A body resting on the floor may sit a rounding step above it, in the chunk
// over its own, so a column of the scene is the two chunks around z = 0.
inline void slowColumn(int column, int row) {
    IRPrefab::CadenceClass::setChunkClass(IRMath::ivec3(column, row, 0), kSlowClass);
    IRPrefab::CadenceClass::setChunkClass(IRMath::ivec3(column, row, -1), kSlowClass);
}

inline void slowFirstChunk() {
    slowColumn(0, 0);
}

inline void joinChunks(const Scene &scene, SlowChunks slowChunks) {
    using namespace IRComponents;
    IRSystem::setCadenceClass(kSlowClass, kSlowCadence);
    for (const IREntity::EntityId collider : scene.colliders_) {
        const IRMath::ivec3 chunk = IRWorld::Chunk::worldToChunk(
            IRMath::ivec3(
                IRMath::floor(IREntity::getComponent<C_LocalTransform>(collider).translation_)
            )
        );
        IREntity::setComponent(collider, C_ChunkMembership{chunk});
        if (slowChunks == SlowChunks::ALL) {
            // Movers travel along x, so the outermost ones leave the chunk they
            // start in for a neighbour no collider starts in.
            for (int column = chunk.x - 1; column <= chunk.x + 1; ++column) {
                slowColumn(column, chunk.y);
            }
        }
    }
}

// A body that stops, and is stopped by, every other one in the scene.
inline IREntity::EntityId spawnContactBody(IRMath::vec3 position, float velocityX) {
    using namespace IRComponents;
    using IRMath::vec3;
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{velocityX, 0.0f, 0.0f},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{
            COLLISION_LAYER_PARTICLE,
            COLLISION_LAYER_DEFAULT | COLLISION_LAYER_PARTICLE,
            true
        },
        C_CollisionResponse{0.0f, 0.0f, true, kFloorZ},
        C_BodyContactResponse{}
    );
}

inline Scene spawnScene(const SceneSpec &spec) {
    const int chunks = (spec.colliders_ + kLatticePerChunk - 1) / kLatticePerChunk;
    int chunksPerRow = 1;
    while (chunksPerRow * chunksPerRow < chunks) {
        ++chunksPerRow;
    }
    const int stride = spec.movers_ == 0 ? 0
                       : spec.packed_    ? kPackedMoverStride
                                         : spec.colliders_ / spec.movers_;
    Scene scene;
    scene.mode_ = spec.mode_;
    scene.colliders_.reserve(static_cast<std::size_t>(spec.colliders_));
    for (int n = 0; n < spec.colliders_; ++n) {
        IRMath::vec3 position = latticePosition(n, chunksPerRow);
        if (spec.mode_ == Mode::RESPONSE_SLEEP) {
            scene.colliders_.push_back(spawnRestingBody(position));
            ++scene.movers_;
            continue;
        }
        if (stride > 0 && n % stride == 0 && scene.movers_ < spec.movers_) {
            // Alternate columns drift opposite ways, so neighbouring movers
            // close on each other instead of travelling together.
            const float direction = (n % kLatticeSide) % 2 == 0 ? 1.0f : -1.0f;
            position.x += direction * kMoverShift;
            if (scene.movers_ % kTwoContactEvery == 0) {
                position.y += kTwoContactShiftY;
            }
            scene.colliders_.push_back(
                spec.mode_ == Mode::RESPONSE_BODIES
                    ? spawnContactBody(position, direction * kMoverSpeed)
                    : spawnMover(spec.mode_, position, direction)
            );
            ++scene.movers_;
            continue;
        }
        if (spec.mode_ == Mode::RESPONSE_BODIES) {
            scene.colliders_.push_back(spawnContactBody(position, 0.0f));
        } else if (spec.mode_ == Mode::EVENTS_ALL) {
            scene.colliders_.push_back(
                spawnNonMover(position, spec.declareStatic_, IRComponents::C_ContactEvent{})
            );
        } else {
            scene.colliders_.push_back(spawnNonMover(position, spec.declareStatic_));
        }
    }
    if (spec.slowChunks_ != SlowChunks::UNCLASSED) {
        joinChunks(scene, spec.slowChunks_);
    }
    return scene;
}

struct Fnv1a {
    std::uint64_t value_ = 0xcbf29ce484222325ull;

    void add(std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            value_ = (value_ ^ ((value >> (8 * byte)) & 0xffu)) * 0x100000001b3ull;
        }
    }
};

// One past the collider's place in spawn order, or 0 for no entity. A raw id
// also counts every entity and component type registered before the scene.
inline std::uint64_t sceneIndex(const Scene &scene, IREntity::EntityId collider) {
    if (collider == IREntity::kNullEntity) {
        return 0;
    }
    const auto found = std::lower_bound(scene.colliders_.begin(), scene.colliders_.end(), collider);
    return static_cast<std::uint64_t>(found - scene.colliders_.begin()) + 1u;
}

// Adds each listener's contact state to `hash`, in archetype order. Returns
// how many listeners touch something.
inline int hashContacts(const Scene &scene, Fnv1a &hash) {
    using IRComponents::C_ContactEvent;
    int touching = 0;
    IREntity::forEachComponent<C_ContactEvent>([&](const C_ContactEvent &event) {
        touching += event.touching_ ? 1 : 0;
        hash.add(
            (event.touching_ ? 1u : 0u) | (event.entered_ ? 2u : 0u) | (event.stayed_ ? 4u : 0u) |
            (event.exited_ ? 8u : 0u)
        );
        hash.add(sceneIndex(scene, event.otherEntity_));
        hash.add(event.count_);
    });
    return touching;
}

} // namespace ScaleStress

#endif /* COLLISION_OVERLAP_DEMO_SCALE_SCENE_H */
