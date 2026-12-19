#include "scale_stress.hpp"

#include "scale_scene.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>

#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ScaleStress {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kSummaryTick = 100;
constexpr int kTimedTicks = 2;
constexpr double kOverCapMs = 250.0;

// The mode that runs the response scene with its movers packed.
constexpr const char *kPackedResponseName = "response-packed";
constexpr const char *kSleepResponseName = "response-sleep";

const char *const kModeNames[] = {
    "events-all", "events-movers", "response", kPackedResponseName, kSleepResponseName
};

Scene g_scene{};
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

struct Counters {
    const char *system_;
    std::uint64_t rows_;
    std::uint64_t pairs_;
};

Counters readCounters() {
    using namespace IRSystem;
    if (g_scene.mode_ == Mode::RESPONSE || g_scene.mode_ == Mode::RESPONSE_SLEEP) {
        const auto *response =
            getSystemParams<System<COLLISION_RESPONSE>>(findSystem(COLLISION_RESPONSE));
        return Counters{"CollisionResponse", response->rows_, response->pairs_};
    }
    const auto *events =
        getSystemParams<System<COLLISION_NOTE_PLATFORM>>(findSystem(COLLISION_NOTE_PLATFORM));
    return Counters{"CollisionNotePlatform", events->rows_, events->pairs_};
}

// Hashes each listener's contact state and each body's resolved translation
// and rest flag, in archetype order, which no worker count changes.
void printSummary(const char *overCap) {
    using namespace IRComponents;
    int resting = 0;
    Fnv1a hash;
    const int touching = hashContacts(g_scene, hash);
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
        static_cast<int>(g_scene.colliders_.size()),
        g_scene.movers_,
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
    if (g_scene.mode_ == Mode::RESPONSE_SLEEP && !g_sleepBeforeReported) {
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
    const std::string modeName = args.getEnum("--scale-mode");
    SceneSpec spec;
    spec.mode_ = parseMode(modeName);
    spec.colliders_ = IRMath::max(1, args.getInt("--scale-colliders"));
    spec.movers_ = IRMath::clamp(args.getInt("--scale-movers"), 0, spec.colliders_);
    spec.declareStatic_ = args.getFlag("--scale-static");
    spec.packed_ = modeName == kPackedResponseName;
    // One UPDATE per rendered frame, the condition the collision budget is
    // stated at: a cell runs the same number of updates in an
    // --auto-profile window whatever the display's refresh rate or the cell's
    // cost.
    IRTime::getTimeManager().enableFixedStep();
    g_scene = spawnScene(spec);
}

bool responseMode() {
    return g_scene.mode_ == Mode::RESPONSE || g_scene.mode_ == Mode::RESPONSE_SLEEP;
}

bool sleepMode() {
    return g_scene.mode_ == Mode::RESPONSE_SLEEP;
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
