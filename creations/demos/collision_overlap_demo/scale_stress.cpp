#include "scale_stress.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>

#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

namespace ScaleStress {

namespace {

using Clock = std::chrono::steady_clock;

enum class Mode { EVENTS_ALL, EVENTS_MOVERS, RESPONSE, RESPONSE_SLEEP };

// 400 unit colliders a 32-block chunk: a 20 x 20 lattice at 1.6 blocks.
constexpr int kLatticeSide = 20;
constexpr int kLatticePerChunk = kLatticeSide * kLatticeSide;
constexpr float kChunkSize = 32.0f;
constexpr float kLatticeStep = kChunkSize / static_cast<float>(kLatticeSide);
constexpr float kHalfExtent = 0.5f;
// A mover starts 0.25 blocks from its neighbour's face and drifts into it.
constexpr float kMoverGap = 0.25f;
constexpr float kMoverShift = kLatticeStep - 2.0f * kHalfExtent - kMoverGap;
constexpr float kMoverSpeed = 0.5f;
// Every tenth mover sits midway between two lattice rows, so it reaches the
// neighbours ahead of it in both.
constexpr int kTwoContactEvery = 10;
constexpr float kTwoContactShiftY = 0.5f * kLatticeStep;
static_assert(kTwoContactShiftY < 2.0f * kHalfExtent);
static_assert(kLatticeStep - kTwoContactShiftY < 2.0f * kHalfExtent);
// A body's floor sits under its bottom face (+z is down).
constexpr float kFloorZ = kHalfExtent;

constexpr int kSummaryTick = 100;
constexpr int kTimedTicks = 2;
constexpr double kOverCapMs = 250.0;

// The mode that runs the response scene with its movers packed.
constexpr const char *kPackedResponseName = "response-packed";
constexpr const char *kSleepResponseName = "response-sleep";
// Lattice positions from one packed mover to the next.
constexpr int kPackedMoverStride = 10;

const char *const kModeNames[] = {
    "events-all", "events-movers", "response", kPackedResponseName, kSleepResponseName
};

int g_colliders = 0;
int g_movers = 0;
Mode g_mode = Mode::EVENTS_ALL;
Clock::time_point g_updateStart{};
int g_updates = 0;
bool g_reported = false;
bool g_settleReported = false;
bool g_sleepBeforeReported = false;
IRSystem::SystemId g_startSystem = IRSystem::kNullSystemId;
IRSystem::SystemId g_summarySystem = IRSystem::kNullSystemId;

Mode parseMode(const std::string &name) {
    if (name == kModeNames[1]) {
        return Mode::EVENTS_MOVERS;
    }
    if (name == kModeNames[2] || name == kPackedResponseName) {
        return Mode::RESPONSE;
    }
    if (name == kSleepResponseName) {
        return Mode::RESPONSE_SLEEP;
    }
    return Mode::EVENTS_ALL;
}

vec3 latticePosition(int index, int chunksPerRow) {
    const int chunk = index / kLatticePerChunk;
    const int cell = index % kLatticePerChunk;
    return vec3(
        static_cast<float>(chunk % chunksPerRow) * kChunkSize +
            static_cast<float>(cell % kLatticeSide) * kLatticeStep,
        static_cast<float>(chunk / chunksPerRow) * kChunkSize +
            static_cast<float>(cell / kLatticeSide) * kLatticeStep,
        0.0f
    );
}

template <typename... Extra>
void spawnNonMover(vec3 position, std::uint32_t layer, bool declareStatic, Extra &&...extra) {
    using namespace IRComponents;
    if (declareStatic) {
        IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(kHalfExtent)},
            C_CollisionLayer{layer, COLLISION_LAYER_DEFAULT, true},
            C_Velocity3D{0.0f, 0.0f, 0.0f},
            std::forward<Extra>(extra)...,
            C_Static{}
        );
        return;
    }
    IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{layer, COLLISION_LAYER_DEFAULT, true},
        C_Velocity3D{0.0f, 0.0f, 0.0f},
        std::forward<Extra>(extra)...
    );
}

void spawnMover(vec3 position, float direction) {
    using namespace IRComponents;
    const C_Velocity3D velocity{direction * kMoverSpeed, 0.0f, 0.0f};
    if (g_mode == Mode::RESPONSE) {
        IREntity::createEntity(
            C_LocalTransform{position},
            velocity,
            C_ColliderIso3DAABB{vec3(kHalfExtent)},
            C_CollisionLayer{COLLISION_LAYER_PARTICLE, COLLISION_LAYER_DEFAULT, true},
            C_CollisionResponse{0.0f, 0.0f, true, kFloorZ}
        );
        return;
    }
    IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{COLLISION_LAYER_DEFAULT, COLLISION_LAYER_DEFAULT, true},
        C_ContactEvent{},
        velocity
    );
}

void spawnRestingBody(vec3 position) {
    using namespace IRComponents;
    IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{0.0f, 0.0f, 0.0f},
        C_Acceleration3D{0.0f, 0.0f, 60.0f},
        C_ColliderIso3DAABB{vec3(kHalfExtent)},
        C_CollisionLayer{COLLISION_LAYER_PARTICLE, COLLISION_LAYER_DEFAULT, true},
        C_CollisionResponse{0.0f, 0.0f, true, kFloorZ}
    );
}

struct Counters {
    const char *system_;
    std::uint64_t rows_;
    std::uint64_t pairs_;
};

Counters readCounters() {
    using namespace IRSystem;
    if (g_mode == Mode::RESPONSE || g_mode == Mode::RESPONSE_SLEEP) {
        const auto *response =
            getSystemParams<System<COLLISION_RESPONSE>>(findSystem(COLLISION_RESPONSE));
        return Counters{"CollisionResponse", response->rows_, response->pairs_};
    }
    const auto *events =
        getSystemParams<System<COLLISION_NOTE_PLATFORM>>(findSystem(COLLISION_NOTE_PLATFORM));
    return Counters{"CollisionNotePlatform", events->rows_, events->pairs_};
}

struct Fnv1a {
    std::uint64_t value_ = 0xcbf29ce484222325ull;

    void add(std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            value_ = (value_ ^ ((value >> (8 * byte)) & 0xffu)) * 0x100000001b3ull;
        }
    }
};

// Hashes each listener's contact state and each body's resolved translation
// and rest flag, in archetype order, which no worker count changes.
void printSummary(const char *overCap) {
    using namespace IRComponents;
    int touching = 0;
    int resting = 0;
    Fnv1a hash;
    IREntity::forEachComponent<C_ContactEvent>([&](const C_ContactEvent &event) {
        touching += event.touching_ ? 1 : 0;
        hash.add(
            (event.touching_ ? 1u : 0u) | (event.entered_ ? 2u : 0u) | (event.stayed_ ? 4u : 0u) |
            (event.exited_ ? 8u : 0u)
        );
        hash.add(event.otherEntity_);
        hash.add(event.count_);
    });
    const auto bodies = IREntity::queryArchetypeNodesSimple(
        IREntity::getArchetype<C_WorldTransform, C_CollisionResponse>()
    );
    for (auto *node : bodies) {
        const auto &transforms = IREntity::getComponentData<C_WorldTransform>(node);
        const auto &responses = IREntity::getComponentData<C_CollisionResponse>(node);
        for (int i = 0; i < node->length_; ++i) {
            resting += responses[i].resting_ ? 1 : 0;
            hash.add(responses[i].resting_ ? 1u : 0u);
            for (int axis = 0; axis < 3; ++axis) {
                hash.add(std::bit_cast<std::uint32_t>(transforms[i].translation_[axis]));
            }
        }
    }
    const Counters counters = readCounters();
    const auto *build = IRSystem::getSystemParams<IRSystem::System<IRSystem::BUILD_COLLIDER_INDEX>>(
        IRSystem::findSystem(IRSystem::BUILD_COLLIDER_INDEX)
    );
    std::printf(
        "SCALE_STRESS colliders=%d movers=%d touching=%d resting=%d hash=%016llx "
        "%s.rows=%llu %s.pairs=%llu BuildColliderIndex.rows=%llu "
        "BuildColliderIndex.pairs=%llu%s\n",
        g_colliders,
        g_movers,
        touching,
        resting,
        static_cast<unsigned long long>(hash.value_),
        counters.system_,
        static_cast<unsigned long long>(counters.rows_),
        counters.system_,
        static_cast<unsigned long long>(counters.pairs_),
        static_cast<unsigned long long>(build->rows_),
        static_cast<unsigned long long>(build->pairs_),
        overCap
    );
    std::fflush(stdout);
}

// The update at which the settling tier first empties: how many builds a
// burst of colliders declared static at once walked before every one of them
// was promoted.
void reportSettled() {
    if (g_settleReported || IRPrefab::Static::stats().settling_ != 0) {
        return;
    }
    g_settleReported = true;
    std::printf("SCALE_STRESS_SETTLED updates=%d\n", g_updates);
    std::fflush(stdout);
}

void onUpdateEnd() {
    if (g_reported) {
        return;
    }
    ++g_updates;
    if (g_mode == Mode::RESPONSE_SLEEP && !g_sleepBeforeReported) {
        g_sleepBeforeReported = true;
        const Counters response = readCounters();
        const auto *build =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::BUILD_COLLIDER_INDEX>>(
                IRSystem::findSystem(IRSystem::BUILD_COLLIDER_INDEX)
            );
        std::printf(
            "SCALE_STRESS_SLEEP_BEFORE CollisionResponse.rows=%llu BuildColliderIndex.rows=%llu\n",
            static_cast<unsigned long long>(response.rows_),
            static_cast<unsigned long long>(build->rows_)
        );
        std::fflush(stdout);
    }
    reportSettled();
    const double ms =
        std::chrono::duration<double, std::milli>(Clock::now() - g_updateStart).count();
    if (g_updates <= kTimedTicks && ms > kOverCapMs) {
        char marker[48];
        std::snprintf(marker, sizeof(marker), " over_cap ms=%.1f", ms);
        printSummary(marker);
        g_reported = true;
        IRWindow::closeWindow();
        return;
    }
    if (g_updates == kSummaryTick) {
        printSummary("");
        g_reported = true;
    }
}

} // namespace

void registerArgs() {
    IRArgs::Parser &args = IREngine::args();
    args.flag("--scale-stress", "Run the collider scaling scene (scale_stress.lua)");
    args.integer("--scale-colliders", "Scaling scene: unit colliders on the lattice", 1000);
    args.integer("--scale-movers", "Scaling scene: how many of them move", 100);
    args.flag("--scale-static", "Scaling scene: declare the non-movers C_Static");
    args.enumValue(
        "--scale-mode",
        "Scaling scene: events-all (every collider listens) | events-movers (only movers "
        "listen) | response (movers are bodies, non-movers solids) | response-packed (response "
        "with the movers ten lattice positions apart) | response-sleep (all bodies rest on the "
        "floor and leave the awake tier)",
        {kModeNames[0], kModeNames[1], kModeNames[2], kModeNames[3], kModeNames[4]},
        kModeNames[0]
    );
}

bool requested() {
    return IREngine::args().getFlag("--scale-stress");
}

void spawn() {
    const IRArgs::Parser &args = IREngine::args();
    g_colliders = IRMath::max(1, args.getInt("--scale-colliders"));
    const int movers = IRMath::clamp(args.getInt("--scale-movers"), 0, g_colliders);
    const bool declareStatic = args.getFlag("--scale-static");
    const std::string modeName = args.getEnum("--scale-mode");
    g_mode = parseMode(modeName);
    // One UPDATE per rendered frame, the condition the collision budget is
    // stated at: a cell runs the same number of updates in an
    // --auto-profile window whatever the display's refresh rate or the cell's
    // cost.
    IRTime::getTimeManager().enableFixedStep();

    const int chunks = (g_colliders + kLatticePerChunk - 1) / kLatticePerChunk;
    int chunksPerRow = 1;
    while (chunksPerRow * chunksPerRow < chunks) {
        ++chunksPerRow;
    }
    const int stride = movers == 0                       ? 0
                       : modeName == kPackedResponseName ? kPackedMoverStride
                                                         : g_colliders / movers;
    g_movers = 0;
    for (int n = 0; n < g_colliders; ++n) {
        vec3 position = latticePosition(n, chunksPerRow);
        if (g_mode == Mode::RESPONSE_SLEEP) {
            spawnRestingBody(position);
            ++g_movers;
            continue;
        }
        if (stride > 0 && n % stride == 0 && g_movers < movers) {
            // Alternate columns drift opposite ways, so neighbouring movers
            // close on each other instead of travelling together.
            const float direction = (n % kLatticeSide) % 2 == 0 ? 1.0f : -1.0f;
            position.x += direction * kMoverShift;
            if (g_movers % kTwoContactEvery == 0) {
                position.y += kTwoContactShiftY;
            }
            spawnMover(position, direction);
            ++g_movers;
            continue;
        }
        switch (g_mode) {
        case Mode::EVENTS_ALL:
            spawnNonMover(
                position,
                COLLISION_LAYER_DEFAULT,
                declareStatic,
                IRComponents::C_ContactEvent{}
            );
            break;
        case Mode::EVENTS_MOVERS:
        case Mode::RESPONSE:
            spawnNonMover(position, COLLISION_LAYER_DEFAULT, declareStatic);
            break;
        case Mode::RESPONSE_SLEEP:
            break;
        }
    }
}

bool responseMode() {
    return g_mode == Mode::RESPONSE || g_mode == Mode::RESPONSE_SLEEP;
}

bool sleepMode() {
    return g_mode == Mode::RESPONSE_SLEEP;
}

IRSystem::SystemId startSystem() {
    if (g_startSystem == IRSystem::kNullSystemId) {
        g_startSystem =
            IRSystem::createFrameSystem("ScaleStressStart", []() { g_updateStart = Clock::now(); });
    }
    return g_startSystem;
}

IRSystem::SystemId summarySystem() {
    if (g_summarySystem == IRSystem::kNullSystemId) {
        g_summarySystem = IRSystem::createFrameSystem("ScaleStressSummary", onUpdateEnd);
    }
    return g_summarySystem;
}

} // namespace ScaleStress
