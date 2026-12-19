#ifndef COLLISION_OVERLAP_DEMO_PLAYGROUND_HITS_H
#define COLLISION_OVERLAP_DEMO_PLAYGROUND_HITS_H

// The playground's simulation stages and its hit detection, apart from the
// scene and its voxels, so a test can run them without a window.

#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_acceleration.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <utility>
#include <vector>

namespace IRComponents {

struct C_PlaygroundBody {
    int ordinal_ = 0;
    Color baseColor_ = IRColors::kWhite;
    int relaunches_ = 0;
    // Update ticks the hit colour still has to show.
    int flashTicks_ = 0;
    bool showsHitColor_ = false;
    vec3 velocityBeforeResponse_ = vec3(0.0f);
};

} // namespace IRComponents

namespace Playground {

inline constexpr std::uint32_t kBodyLayer = 1u << 10u;
inline constexpr std::uint32_t kArenaLayer = 1u << 11u;
// A fifth of a second. A body hits two or three times a second, so a longer flash leaves
// most of the scene in the hit colour.
inline constexpr int kFlashTicks = 12;

inline constexpr float kGravity = 30.0f;
// A landing slower than this rests, which launches the body again before its
// bounces get too small to see.
inline constexpr float kRestSpeed = 12.0f;
static_assert(kGravity < kRestSpeed * IRConstants::kFPS, "a supported body must come to rest");

// The velocity of a body's n-th launch: up (-z), and sideways along a heading
// that turns by the golden angle from one body to the next.
inline IRMath::vec3 launchVelocity(int ordinal, int launch) {
    constexpr float kGoldenAngle = 2.39996323f;
    const float heading = kGoldenAngle * static_cast<float>(ordinal + 7 * launch);
    const float sideways = 8.0f + static_cast<float>((ordinal * 5 + launch * 3) % 13);
    const float up = 44.0f + 3.0f * static_cast<float>((ordinal * 7 + launch) % 6);
    return IRMath::vec3(sideways * IRMath::cos(heading), sideways * IRMath::sin(heading), -up);
}

// Finds the body pairs that began touching this update and counts body hits.
//
// C_ContactEvent::entered_ cannot stand in for it: the flag covers a listener's
// whole contact set, so a second body joining a body that already touches
// something never sets it.
class HitTracker {
  public:
    explicit HitTracker(std::size_t bodies) {
        const std::size_t maxPairs = bodies * (bodies - 1u) / 2u;
        current_.reserve(maxPairs);
        previous_.reserve(maxPairs);
        startedBodies_.reserve(2u * maxPairs);
    }

    void recordPairs(const IRComponents::C_ContactBuffer &buffer) {
        current_.clear();
        startedBodies_.clear();
        for (const IRComponents::ContactRecord &record : buffer.records_) {
            // Both bodies listen, so each pair is filed once from either side.
            if (record.self_ < record.other_ && record.selfLayer_ == kBodyLayer &&
                record.otherLayer_ == kBodyLayer) {
                current_.emplace_back(record.self_, record.other_);
            }
        }
        std::sort(current_.begin(), current_.end());
        auto previous = previous_.cbegin();
        for (const Pair &pair : current_) {
            while (previous != previous_.cend() && *previous < pair) {
                ++previous;
            }
            if (previous == previous_.cend() || *previous != pair) {
                startedBodies_.push_back(pair.first);
                startedBodies_.push_back(pair.second);
            }
        }
        std::sort(startedBodies_.begin(), startedBodies_.end());
        startedBodies_.erase(
            std::unique(startedBodies_.begin(), startedBodies_.end()),
            startedBodies_.end()
        );
        previous_.swap(current_);
    }

    bool startedPair(IREntity::EntityId body) const {
        return std::binary_search(startedBodies_.begin(), startedBodies_.end(), body);
    }

    void addHit() {
        ++hits_;
    }

    std::int64_t hits() const {
        return hits_;
    }

  private:
    using Pair = std::pair<IREntity::EntityId, IREntity::EntityId>;

    std::vector<Pair> current_;
    std::vector<Pair> previous_;
    // Sorted and unique.
    std::vector<IREntity::EntityId> startedBodies_;
    std::int64_t hits_ = 0;
};

struct Simulation {
    std::list<IRSystem::SystemId> systems_;
    // Owned by the last system's params.
    const HitTracker *hits_ = nullptr;
};

// The UPDATE stages from acceleration to the hit state, in order. No stage
// between VELOCITY_3D and COLLISION_RESPONSE writes a velocity.
//
// A body hit is a new body pair, or a velocity the response changed. The second
// covers the floor plane, which is no entity and so files no contact record. A
// body that did both in one update counts two hits and flashes once.
inline Simulation createSimulation(std::size_t bodies) {
    using namespace IRComponents;
    auto owner = std::make_unique<HitTracker>(bodies);
    HitTracker *hits = owner.get();
    Simulation simulation;
    simulation.hits_ = hits;
    simulation.systems_ = {
        IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
        IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
    };
    simulation.systems_.splice(
        simulation.systems_.end(),
        IRPrefab::Pipeline::voxelUpdate(
            {.omit_ = {
                 IRSystem::LOD_UPDATE,
                 IRSystem::UPDATE_VOXEL_SET_CHILDREN,
                 IRSystem::REBUILD_GRID_VOXELS,
                 IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
             }}
        )
    );
    const std::list<IRSystem::SystemId> collision = {
        IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>(),
        IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
        IRSystem::createSystem<C_ContactBuffer>(
            "PlaygroundPairs",
            [hits](const C_ContactBuffer &buffer) { hits->recordPairs(buffer); }
        ),
        IRSystem::createSystem<C_PlaygroundBody, C_Velocity3D>(
            "PlaygroundBeforeResponse",
            [](C_PlaygroundBody &body, const C_Velocity3D &velocity) {
                body.velocityBeforeResponse_ = velocity.velocity_;
            }
        ),
        IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>(),
        IRSystem::createSystem<C_PlaygroundBody, C_Velocity3D, C_CollisionResponse>(
            "PlaygroundHits",
            [hits](
                IREntity::EntityId entity,
                C_PlaygroundBody &body,
                C_Velocity3D &velocity,
                const C_CollisionResponse &response
            ) {
                body.flashTicks_ = IRMath::max(body.flashTicks_ - 1, 0);
                if (hits->startedPair(entity)) {
                    hits->addHit();
                    body.flashTicks_ = kFlashTicks;
                }
                if (velocity.velocity_ != body.velocityBeforeResponse_) {
                    hits->addHit();
                    body.flashTicks_ = kFlashTicks;
                }
                if (response.resting_) {
                    ++body.relaunches_;
                    velocity.velocity_ = launchVelocity(body.ordinal_, body.relaunches_);
                }
            }
        ),
    };
    simulation.systems_.insert(simulation.systems_.end(), collision.begin(), collision.end());
    IRSystem::setSystemParams(simulation.systems_.back(), std::move(owner));
    return simulation;
}

} // namespace Playground

#endif /* COLLISION_OVERLAP_DEMO_PLAYGROUND_HITS_H */
