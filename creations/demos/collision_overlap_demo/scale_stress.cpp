#include "scale_stress.hpp"

#include "scale_scene.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/spatial/collider_grid.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/world/systems/system_assign_cadence_class.hpp>

#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ScaleStress {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kSummaryTick = 100;
constexpr int kTimedTicks = 2;
constexpr double kOverCapMs = 250.0;
// The slow class is due in updates 48 and 52: the chunk changed after update 50
// changes class in update 52, read against the same step of update 48.
constexpr int kQuietAssignTick = 48;
constexpr int kChunkChangeTick = 50;

// The mode that runs the response scene with its movers packed.
constexpr const char *kPackedResponseName = "response-packed";
constexpr const char *kSleepResponseName = "response-sleep";
// The mode whose colliders are all bodies that respond to each other.
constexpr const char *kBodyResponseName = "response-bodies";
constexpr const char *kMaintenanceName = "maintenance";

struct NamedMode {
    const char *name_;
    Mode mode_;
    SlowChunks slowChunks_ = SlowChunks::UNCLASSED;
};

constexpr NamedMode kModes[] = {
    {"events-all", Mode::EVENTS_ALL},
    {"events-movers", Mode::EVENTS_MOVERS},
    {"response", Mode::RESPONSE},
    {kPackedResponseName, Mode::RESPONSE},
    {kSleepResponseName, Mode::RESPONSE_SLEEP},
    {kBodyResponseName, Mode::RESPONSE_BODIES},
    {"events-all-cadence4", Mode::EVENTS_ALL, SlowChunks::ALL},
    {"events-movers-cadence4", Mode::EVENTS_MOVERS, SlowChunks::ALL},
    {"response-cadence4", Mode::RESPONSE, SlowChunks::ALL},
    {"events-movers-chunk-change", Mode::EVENTS_MOVERS, SlowChunks::FIRST_LATER},
    {kMaintenanceName, Mode::EVENTS_ALL},
};

Scene g_scene{};
Clock::time_point g_updateStart{};
int g_updates = 0;
bool g_reported = false;
bool g_settleReported = false;
bool g_sleepBeforeReported = false;
SlowChunks g_slowChunks = SlowChunks::UNCLASSED;
Clock::time_point g_assignStart{};
double g_quietAssignMs = 0.0;
std::uint64_t g_bodyHits = 0;
std::uint64_t g_bodyRepairs = 0;
IRSystem::SystemId g_startSystem = IRSystem::kNullSystemId;
IRSystem::SystemId g_summarySystem = IRSystem::kNullSystemId;
IRSystem::SystemId g_assignStartSystem = IRSystem::kNullSystemId;
IRSystem::SystemId g_assignEndSystem = IRSystem::kNullSystemId;

const NamedMode &parseMode(const std::string &name) {
    for (const NamedMode &mode : kModes) {
        if (name == mode.name_) {
            return mode;
        }
    }
    return kModes[0];
}

struct Counters {
    const char *system_;
    std::uint64_t rows_;
    std::uint64_t pairs_;
};

struct Totals {
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;
    std::uint64_t buildRows_ = 0;
};

// The counters of every update so far. A classed cell does a class's work only
// in the updates it is due in, so one update's counters do not describe it.
Totals g_totals{};

Counters readCounters() {
    using namespace IRSystem;
    if (responseMode()) {
        const auto *response =
            getSystemParams<System<COLLISION_RESPONSE>>(findSystem(COLLISION_RESPONSE));
        return Counters{"CollisionResponse", response->rows_, response->pairs_};
    }
    const auto *events =
        getSystemParams<System<COLLISION_NOTE_PLATFORM>>(findSystem(COLLISION_NOTE_PLATFORM));
    return Counters{"CollisionNotePlatform", events->rows_, events->pairs_};
}

IRPrefab::Collision::BodyContactCounts bodyContacts() {
    return IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
               IRSystem::findSystem(IRSystem::COLLISION_RESPONSE)
    )
        ->bodyContacts();
}

// The bodies and body pairs the last update tested, then how many impacts and
// start-overlap placements the scene has had.
void printBodySummary() {
    const auto counts = bodyContacts();
    std::printf(
        "SCALE_STRESS_BODIES rows=%llu pairs=%llu hits=%llu repairs=%llu\n",
        static_cast<unsigned long long>(counts.bodies_),
        static_cast<unsigned long long>(counts.pairs_),
        static_cast<unsigned long long>(g_bodyHits),
        static_cast<unsigned long long>(g_bodyRepairs)
    );
    std::fflush(stdout);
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
    if (responseMode()) {
        printBodySummary();
    }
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

void addTotals() {
    const Counters counters = readCounters();
    g_totals.rows_ += counters.rows_;
    g_totals.pairs_ += counters.pairs_;
    g_totals.buildRows_ +=
        IRSystem::getSystemParams<IRSystem::System<IRSystem::BUILD_COLLIDER_INDEX>>(
            IRSystem::findSystem(IRSystem::BUILD_COLLIDER_INDEX)
        )
            ->rows_;
}

void printTotals() {
    const char *system = readCounters().system_;
    std::printf(
        "SCALE_STRESS_TOTALS updates=%d %s.rows=%llu %s.pairs=%llu BuildColliderIndex.rows=%llu\n",
        g_updates,
        system,
        static_cast<unsigned long long>(g_totals.rows_),
        system,
        static_cast<unsigned long long>(g_totals.pairs_),
        static_cast<unsigned long long>(g_totals.buildRows_)
    );
    std::fflush(stdout);
}

// Runs before the update is counted, so update n reads g_updates == n - 1.
void onAssignEnd() {
    if (g_reported || g_slowChunks != SlowChunks::FIRST_LATER) {
        return;
    }
    const int update = g_updates + 1;
    const double ms =
        std::chrono::duration<double, std::milli>(Clock::now() - g_assignStart).count();
    if (update == kQuietAssignTick) {
        g_quietAssignMs = ms;
        return;
    }
    const std::uint64_t rows =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::ASSIGN_CADENCE_CLASS>>(
            IRSystem::findSystem(IRSystem::ASSIGN_CADENCE_CLASS)
        )
            ->retagged_;
    if (update > kChunkChangeTick && rows > 0) {
        std::printf(
            "SCALE_STRESS_CHUNK_CHANGE update=%d rows=%llu ms=%.4f quiet_ms=%.4f\n",
            update,
            static_cast<unsigned long long>(rows),
            ms,
            g_quietAssignMs
        );
        std::fflush(stdout);
    }
}

void onUpdateEnd() {
    if (g_reported) {
        return;
    }
    ++g_updates;
    addTotals();
    if (responseMode()) {
        const auto counts = bodyContacts();
        g_bodyHits += counts.hits_;
        g_bodyRepairs += counts.repairs_;
    }
    if (g_slowChunks == SlowChunks::FIRST_LATER && g_updates == kChunkChangeTick) {
        slowFirstChunk();
    }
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
        printTotals();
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
    std::vector<const char *> modeNames;
    for (const NamedMode &mode : kModes) {
        modeNames.push_back(mode.name_);
    }
    args.enumValue(
        "--scale-mode",
        "Scaling scene: events-all (every collider listens) | events-movers (only movers "
        "listen) | response (movers are bodies, non-movers solids) | response-packed (response "
        "with the movers ten lattice positions apart) | response-sleep (all bodies rest on the "
        "floor and leave the awake tier) | response-bodies (every collider is a body that "
        "responds to the others) | <mode>-cadence4 (every chunk in a class that runs "
        "every fourth update) | events-movers-chunk-change (the first chunk joins that class "
        "after update 50) | maintenance (measure collider teardown and response scratch)",
        modeNames,
        kModes[0].name_
    );
}

bool maintenanceRequested() {
    return IREngine::args().getEnum("--scale-mode") == kMaintenanceName;
}

void runMaintenanceProbe() {
    using IRPrefab::Spatial::ColliderBox;
    using IRPrefab::Spatial::ColliderGrid;
    using IRPrefab::Spatial::ColliderGridRemoval;
    using IRPrefab::Spatial::ColliderRecord;

    for (const IREntity::EntityId count : {400u, 4000u, 32000u}) {
        ColliderGrid grid;
        std::vector<ColliderGridRemoval> removals;
        removals.reserve(count);
        for (IREntity::EntityId id = 1; id <= count; ++id) {
            const IREntity::EntityId cell = id - 1;
            const IRMath::vec3 min{
                static_cast<float>(cell % 32u),
                static_cast<float>((cell / 32u) % 32u),
                static_cast<float>(cell / 1024u)
            };
            const ColliderBox box{min, min + IRMath::vec3(0.5f)};
            grid.insertStatic(ColliderRecord{id, box, 1u, 1u, 0u});
            removals.push_back(ColliderGridRemoval{id, box});
        }
        grid.build();
        const Clock::time_point start = Clock::now();
        for (const ColliderGridRemoval &removal : removals) {
            grid.removeStatics(std::span<const ColliderGridRemoval>(&removal, 1));
        }
        grid.build();
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        const auto [compactions, records] =
            IRPrefab::Spatial::detail::ColliderGridMaintenanceProbe::work(grid);
        std::printf(
            "COLLIDER_MAINTENANCE_DESTROY count=%llu ms=%.4f compactions=%llu records=%llu "
            "remaining=%llu\n",
            static_cast<unsigned long long>(count),
            elapsedMs,
            static_cast<unsigned long long>(compactions),
            static_cast<unsigned long long>(records),
            static_cast<unsigned long long>(grid.staticEntryCount())
        );
    }

    IRSystem::System<IRSystem::COLLISION_RESPONSE> response;
    response.solidCount_ = 100000u;
    response.clearScratch();
    std::size_t aggregateBytes = 0;
    for (const auto &slot : response.candidatesByWorker_) {
        aggregateBytes += slot.capacity() * sizeof(IRSystem::detail::CollisionCandidate);
    }
    std::printf(
        "COLLIDER_MAINTENANCE_CANDIDATES solids=100000 workers=%d slots=%llu candidate_size=%llu "
        "aggregate_bytes=%llu capacities=",
        IRJob::workerCount(),
        static_cast<unsigned long long>(response.candidatesByWorker_.size()),
        static_cast<unsigned long long>(sizeof(IRSystem::detail::CollisionCandidate)),
        static_cast<unsigned long long>(aggregateBytes)
    );
    for (std::size_t slot = 0; slot < response.candidatesByWorker_.size(); ++slot) {
        std::printf(
            "%s%llu",
            slot == 0 ? "" : ",",
            static_cast<unsigned long long>(response.candidatesByWorker_[slot].capacity())
        );
    }
    std::printf("\n");
    std::fflush(stdout);
}

bool requested() {
    return IREngine::args().getFlag("--scale-stress");
}

void spawn() {
    const IRArgs::Parser &args = IREngine::args();
    const std::string modeName = args.getEnum("--scale-mode");
    const NamedMode &mode = parseMode(modeName);
    SceneSpec spec;
    spec.mode_ = mode.mode_;
    spec.slowChunks_ = mode.slowChunks_;
    spec.colliders_ = IRMath::max(1, args.getInt("--scale-colliders"));
    spec.movers_ = IRMath::clamp(args.getInt("--scale-movers"), 0, spec.colliders_);
    spec.declareStatic_ = args.getFlag("--scale-static");
    spec.packed_ = modeName == kPackedResponseName;
    // One UPDATE per rendered frame, the condition the collision budget is
    // stated at: a cell runs the same number of updates in an
    // --auto-profile window whatever the display's refresh rate or the cell's
    // cost.
    IRTime::getTimeManager().enableFixedStep();
    g_slowChunks = spec.slowChunks_;
    g_scene = spawnScene(spec);
}

bool responseMode() {
    return g_scene.mode_ == Mode::RESPONSE || g_scene.mode_ == Mode::RESPONSE_SLEEP ||
           g_scene.mode_ == Mode::RESPONSE_BODIES;
}

bool sleepMode() {
    return g_scene.mode_ == Mode::RESPONSE_SLEEP;
}

bool classedMode() {
    return g_slowChunks != SlowChunks::UNCLASSED;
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

IRSystem::SystemId assignStartSystem() {
    if (g_assignStartSystem == IRSystem::kNullSystemId) {
        g_assignStartSystem = IRSystem::createFrameSystem("ScaleStressAssignStart", []() {
            g_assignStart = Clock::now();
        });
    }
    return g_assignStartSystem;
}

IRSystem::SystemId assignEndSystem() {
    if (g_assignEndSystem == IRSystem::kNullSystemId) {
        g_assignEndSystem = IRSystem::createFrameSystem("ScaleStressAssignEnd", onAssignEnd);
    }
    return g_assignEndSystem;
}

} // namespace ScaleStress
