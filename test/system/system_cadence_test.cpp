#include <gtest/gtest.h>

#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/entity/entity_manager.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

// These tests exercise the SystemManager cadence gate end-to-end through
// IRSystem::createSystem + registerPipeline(Groups). A null g_jobManager keeps
// dispatch deterministic; beginTick counts due executions even with zero
// matches, while the per-entity tick body counts visited entities.

namespace {

struct C_CadA {
    int n_ = 0;
};
struct C_CadB {
    int m_ = 0;
};

} // namespace

namespace IRSystem {

// These specs exercise the second registration path through the same gate. The
// suite's other
// cases all drive the `createSystem` trailing-parameter spelling; these two
// specs cover `registerSystem<N>`'s constexpr-member detection
// (`detail::cadenceOf` / `cadenceOffsetOf`), which no test exercised.
// Execution counting rides beginTick, matching the file's convention.
template <> struct System<TEST_CADENCE_SPEC_MEMBER> {
    static constexpr std::uint32_t kCadence = 3;
    static constexpr std::uint32_t kCadenceOffset = 1;

    int execCount_ = 0;

    void beginTick() {
        execCount_++;
    }

    void tick(C_CadA &) {}

    static SystemId create() {
        return registerSystem<TEST_CADENCE_SPEC_MEMBER, C_CadA>("CadenceSpecMember");
    }
};

// The same shape declaring NEITHER member — the detectors must fall back to
// cadence 1 / offset 0 so every legacy spec keeps its every-tick behavior.
template <> struct System<TEST_CADENCE_SPEC_DEFAULT> {
    int execCount_ = 0;

    void beginTick() {
        execCount_++;
    }

    void tick(C_CadA &) {}

    static SystemId create() {
        return registerSystem<TEST_CADENCE_SPEC_DEFAULT, C_CadA>("CadenceSpecDefault");
    }
};

} // namespace IRSystem

namespace {

class SystemCadenceTest : public testing::Test {
  protected:
    SystemCadenceTest()
        : m_entity_manager{}
        , m_system_manager{} {}

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

// Acceptance 1: a cadence-N system fires on exactly 1-in-N phase ticks.
TEST_F(SystemCadenceTest, RunsOneInNTicks) {
    int exec = 0;
    auto sys = IRSystem::createSystem<C_CadA>(
        "Cad3",
        [](C_CadA &) {},
        [&exec]() { ++exec; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/3,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    for (int i = 0; i < 30; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    // Fires on ticks 3, 6, ..., 30 = 10 executions = floor(30/3).
    EXPECT_EQ(exec, 10);
    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 3u);
}

// The cadence clock is readable: one count per event, advanced once at the top
// of that event's pass and constant for every system in it, so a value stamped
// by one stage identifies the pass to a later one.
TEST_F(SystemCadenceTest, EventTickCountAdvancesOncePerPassOfItsOwnEvent) {
    std::vector<std::uint64_t> seen;
    auto first = IRSystem::createSystem<C_CadA>(
        "TickCountFirst",
        [](C_CadA &) {},
        [&seen]() { seen.push_back(IRSystem::getEventTickCount(IRTime::RENDER)); }
    );
    auto second = IRSystem::createSystem<C_CadB>(
        "TickCountSecond",
        [](C_CadB &) {},
        nullptr,
        [&seen]() { seen.push_back(IRSystem::getEventTickCount(IRTime::RENDER)); }
    );
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::RENDER), 0u);

    m_system_manager.registerPipeline(IRTime::RENDER, {first, second});
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::RENDER), 0u);

    m_system_manager.executePipeline(IRTime::RENDER);
    m_system_manager.executePipeline(IRTime::RENDER);
    EXPECT_EQ(seen, (std::vector<std::uint64_t>{1u, 1u, 2u, 2u}));
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::RENDER), 2u);
    EXPECT_EQ(m_system_manager.getEventTickCount(IRTime::RENDER), 2u);

    // UPDATE has no pipeline, so its pass runs nothing and counts nothing.
    m_system_manager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::UPDATE), 0u);
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::RENDER), 2u);

    m_system_manager.registerPipeline(IRTime::UPDATE, {});
    m_system_manager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::UPDATE), 1u);
    EXPECT_EQ(IRSystem::getEventTickCount(IRTime::RENDER), 2u);
}

// Acceptance 4: the default (unset) cadence runs every tick, unchanged.
TEST_F(SystemCadenceTest, DefaultCadenceRunsEveryTick) {
    int exec = 0;
    auto sys = IRSystem::createSystem<C_CadA>("Every", [](C_CadA &) {}, [&exec]() { ++exec; });
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    for (int i = 0; i < 12; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    EXPECT_EQ(exec, 12);
    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 1u);
    // A cadence-1 system covers exactly one phase tick per execution.
    EXPECT_EQ(m_system_manager.getAccumulatedTicks(sys), 1u);
}

// Acceptance 3: off-cadence ticks incur no per-entity iteration — the
// visit count scales with 1/N, not with the tick count.
TEST_F(SystemCadenceTest, OffCadenceTicksSkipIteration) {
    int exec = 0;
    int visits = 0;
    auto sys = IRSystem::createSystem<C_CadA>(
        "Skip",
        [&visits](C_CadA &) { ++visits; },
        [&exec]() { ++exec; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/4,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{});

    for (int i = 0; i < 20; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    EXPECT_EQ(exec, 5);       // fires on 4, 8, 12, 16, 20
    EXPECT_EQ(visits, 5 * 2); // two entities iterated only on due ticks
}

// Acceptance 2: getAccumulatedTicks reports the phase-tick gap each
// execution covers, re-phasing correctly across a mid-run cadence change,
// and the per-execution values sum to the total elapsed phase ticks.
TEST_F(SystemCadenceTest, AccumulatedTicksRephaseOnCadenceChange) {
    int exec = 0;
    int prevExec = 0;
    std::vector<std::uint64_t> accs;
    auto sys = IRSystem::createSystem<C_CadA>(
        "Acc",
        [](C_CadA &) {},
        [&exec]() { ++exec; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/3,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    auto tickAndRecord = [&]() {
        m_system_manager.executePipeline(IRTime::UPDATE);
        if (exec != prevExec) {
            accs.push_back(m_system_manager.getAccumulatedTicks(sys));
            prevExec = exec;
        }
    };

    for (int i = 0; i < 9; ++i) { // fires at 3, 6, 9 — each covering 3 ticks
        tickAndRecord();
    }
    m_system_manager.setSystemCadence(sys, 5); // re-phase from last run (tick 9)
    for (int i = 0; i < 10; ++i) {             // ticks 10..19 — fires at 14, 19 — 5 ticks each
        tickAndRecord();
    }

    ASSERT_EQ(accs.size(), 5u);
    EXPECT_EQ(accs[0], 3u);
    EXPECT_EQ(accs[1], 3u);
    EXPECT_EQ(accs[2], 3u);
    EXPECT_EQ(accs[3], 5u);
    EXPECT_EQ(accs[4], 5u);

    std::uint64_t sum = 0;
    for (std::uint64_t a : accs) {
        sum += a;
    }
    EXPECT_EQ(sum, 19u); // last fire landed on phase tick 19
}

// Acceptance 5: in a mixed-cadence multi-system group, only the due
// members dispatch on a given tick (serial fallback, no worker pool).
TEST_F(SystemCadenceTest, MultiSystemGroupFiltersDueMembers) {
    int execA = 0;
    int execB = 0;
    auto a = IRSystem::createSystem<C_CadA>(
        "GroupA",
        [](C_CadA &) {},
        [&execA]() { ++execA; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );
    auto b = IRSystem::createSystem<C_CadB>(
        "GroupB",
        [](C_CadB &) {},
        [&execB]() { ++execB; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/3,
        /*offset=*/0
    );
    m_system_manager.registerPipelineGroups(IRTime::UPDATE, {{a, b}});

    for (int i = 0; i < 6; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    EXPECT_EQ(execA, 3); // 2, 4, 6
    EXPECT_EQ(execB, 2); // 3, 6
}

// Amendment 1: an initial-phase offset staggers sibling systems registered
// together so they fire on distinct ticks instead of spiking together.
TEST_F(SystemCadenceTest, OffsetStaggersSiblings) {
    int exec0 = 0;
    int exec1 = 0;
    auto s0 = IRSystem::createSystem<C_CadA>(
        "Off0",
        [](C_CadA &) {},
        [&exec0]() { ++exec0; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );
    auto s1 = IRSystem::createSystem<C_CadB>(
        "Off1",
        [](C_CadB &) {},
        [&exec1]() { ++exec1; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/1
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {s0, s1});

    std::vector<int> fires0;
    std::vector<int> fires1;
    for (int t = 1; t <= 6; ++t) {
        const int p0 = exec0;
        const int p1 = exec1;
        m_system_manager.executePipeline(IRTime::UPDATE);
        if (exec0 != p0) {
            fires0.push_back(t);
        }
        if (exec1 != p1) {
            fires1.push_back(t);
        }
        // Staggered: the two never fire on the same tick.
        EXPECT_FALSE(exec0 != p0 && exec1 != p1);
    }
    EXPECT_EQ(fires0, (std::vector<int>{2, 4, 6}));
    EXPECT_EQ(fires1, (std::vector<int>{3, 5}));
    EXPECT_EQ(m_system_manager.getSystemCadenceOffset(s1), 1u);
}

// Runtime setters normalize their inputs; cadenceFromRate maps a target
// sub-rate onto the integer divisor primitive.
TEST_F(SystemCadenceTest, RuntimeSettersNormalizeAndCadenceFromRate) {
    auto sys = IRSystem::createSystem<C_CadA>("Setters", [](C_CadA &) {});
    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 1u);
    EXPECT_EQ(m_system_manager.getSystemCadenceOffset(sys), 0u);

    m_system_manager.setSystemCadence(sys, 0); // 0 normalizes to 1
    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 1u);

    m_system_manager.setSystemCadence(sys, 5);
    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 5u);

    m_system_manager.setSystemCadenceOffset(sys, 7); // clamps into [0, 5) → 2
    EXPECT_EQ(m_system_manager.getSystemCadenceOffset(sys), 2u);

    EXPECT_EQ(IRSystem::cadenceFromRate(0.0), 1u); // non-positive → every tick
    EXPECT_EQ(
        IRSystem::cadenceFromRate(static_cast<double>(IRConstants::kFPS)),
        1u
    ); // full rate → 1
    EXPECT_EQ(
        IRSystem::cadenceFromRate(static_cast<double>(IRConstants::kFPS) / 2.0),
        2u
    ); // half rate → 2
}

// A runtime drop to cadence 1 while `lastRunTick` is still ahead of `now`
// (from a nonzero offset seed a prior, larger cadence hadn't yet caught up
// to) must keep waiting for `now` to catch up, not fire immediately — firing
// early would compute `now - lastRunTick` as an underflowed uint64_t.
TEST_F(SystemCadenceTest, CadenceDropToOneDoesNotUnderflow) {
    int exec = 0;
    auto sys = IRSystem::createSystem<C_CadA>(
        "DropToOne",
        [](C_CadA &) {},
        [&exec]() { ++exec; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/4,
        /*offset=*/3
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys}); // stamp: lastRun = 0 + 3 = 3

    m_system_manager.executePipeline(IRTime::UPDATE); // now=1: off-cadence, no fire.
    EXPECT_EQ(exec, 0);

    m_system_manager.setSystemCadence(sys, 1); // cadence=1, offset clamps to 0; lastRun stays 3.

    // now=2, now=3: still off-cadence — due at now >= lastRun(3) + cadence(1) = 4.
    m_system_manager.executePipeline(IRTime::UPDATE);
    m_system_manager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(exec, 0);

    m_system_manager.executePipeline(IRTime::UPDATE); // now=4: due.
    EXPECT_EQ(exec, 1);
    EXPECT_EQ(m_system_manager.getAccumulatedTicks(sys), 1u); // not ~1.8e19 (UINT64_MAX underflow).
}

// setSystemCadenceOffset must re-phase against the system's own pipeline
// event clock, not another event's counter — events advance at different
// rates (RENDER is uncapped, UPDATE is fixed-step), so seeding from a
// foreign clock can put `lastRunTick` far ahead of this system's `now` and
// silently stall it.
TEST_F(SystemCadenceTest, OffsetRephaseUsesOwnEventClock) {
    int exec = 0;
    auto sys = IRSystem::createSystem<C_CadA>(
        "OwnClock",
        [](C_CadA &) {},
        [&exec]() { ++exec; },
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/4,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    m_system_manager.registerPipelineGroups(IRTime::RENDER, {}); // establish RENDER's counter.

    // Advance RENDER far past UPDATE — representative of a real World,
    // where RENDER is uncapped and UPDATE is pinned to the fixed step.
    for (int i = 0; i < 50; ++i) {
        m_system_manager.executePipeline(IRTime::RENDER);
    }

    m_system_manager.setSystemCadenceOffset(sys, 1); // must re-phase against UPDATE's own clock.

    // Fires within offset + cadence UPDATE ticks (5) — not stalled for
    // ~50 ticks waiting for UPDATE to catch up to RENDER's counter.
    for (int i = 0; i < 5; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    EXPECT_EQ(exec, 1);
}

// A system's cadence clock is bound to one event (stampCadenceJoin). Joining
// it to a second event while it is STILL listed in the first one would leave
// it live in two pipelines, thrashing m_lastRunTick between two counters that
// advance at different rates. stampCadenceJoin IR_ASSERTs on that; the assert
// throws std::runtime_error via engAssert, as in pipeline_groups_test.cpp.
TEST_F(SystemCadenceTest, JoinToSecondEventWhileLiveInFirstAsserts) {
    auto sys = IRSystem::createSystem<C_CadA>(
        "TwoPipelinesLive",
        [](C_CadA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    // UPDATE's pipeline still lists sys — joining RENDER must be rejected.
    EXPECT_THROW(m_system_manager.appendToPipeline(IRTime::RENDER, sys), std::runtime_error);
}

// The counterpart success path: clearing the old event's pipeline first makes
// the re-join legitimate (a scene transition re-purposing the SystemId), so
// the guard must stay silent rather than false-assert on any re-join.
TEST_F(SystemCadenceTest, RejoinAfterClearingPriorPipelineIsSilent) {
    auto sys = IRSystem::createSystem<C_CadA>(
        "RejoinAfterClear",
        [](C_CadA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    m_system_manager.clearPipeline(IRTime::UPDATE); // no longer live in UPDATE.

    EXPECT_NO_THROW(m_system_manager.appendToPipeline(IRTime::RENDER, sys));
}

// A system whose FIRST-EVER join is to a non-UPDATE event: m_cadenceEvent still
// holds the inert UPDATE placeholder from emplaceCadenceState, so the guard's
// `m_cadenceEvent[system] != event` arm is true and the pipeline lookup is the
// only thing keeping it silent. Here UPDATE has no pipeline at all,
// so the lookup returns via the map-miss arm. A render-only system is a
// legitimate usage pattern and must never false-assert on its first join.
TEST_F(SystemCadenceTest, FirstEverJoinToRenderIsSilent) {
    auto sys = IRSystem::createSystem<C_CadA>(
        "FirstJoinRender",
        [](C_CadA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );

    // No UPDATE registration whatsoever — RENDER is this system's first join.
    EXPECT_NO_THROW(m_system_manager.appendToPipeline(IRTime::RENDER, sys));
}

// The same first-ever-join-to-RENDER case, but with UPDATE's pipeline populated
// by an unrelated system. find(UPDATE) now succeeds, so the guard falls through
// to the pipelineGroupsContain arm — which must report sys absent — instead of
// short-circuiting on a map miss. This is the arm that distinguishes "someone
// else is in the placeholder event" from "I am still live there".
TEST_F(SystemCadenceTest, FirstEverJoinToRenderIsSilentWhenUpdateHostsAnotherSystem) {
    auto resident = IRSystem::createSystem<C_CadB>(
        "UpdateResident",
        [](C_CadB &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/1,
        /*offset=*/0
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {resident});

    auto sys = IRSystem::createSystem<C_CadA>(
        "FirstJoinRenderForeignUpdate",
        [](C_CadA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2,
        /*offset=*/0
    );

    // UPDATE's pipeline exists but lists only `resident` — sys has never joined
    // anything, so the prior-pipeline lookup must find it absent.
    EXPECT_NO_THROW(m_system_manager.appendToPipeline(IRTime::RENDER, sys));
}

// A System<N> spec's `kCadence` / `kCadenceOffset` members are both
// DETECTED (readable through the public getters) and DRIVE the gate (an
// observable fire count), with no createSystem trailing-parameter spelling
// anywhere in the path.
TEST_F(SystemCadenceTest, SpecMemberCadenceDetectedAndDrivesGate) {
    auto sys = IRSystem::createSystem<IRSystem::TEST_CADENCE_SPEC_MEMBER>();
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys}); // stamp: lastRun = 0 + 1 = 1

    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 3u);
    EXPECT_EQ(m_system_manager.getSystemCadenceOffset(sys), 1u);

    for (int i = 0; i < 12; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    auto *params =
        m_system_manager.getSystemParams<IRSystem::System<IRSystem::TEST_CADENCE_SPEC_MEMBER>>(sys);
    ASSERT_NE(params, nullptr);
    // Due at now >= lastRun + cadence: fires on phase ticks 4, 7, 10.
    EXPECT_EQ(params->execCount_, 3);
    EXPECT_EQ(m_system_manager.getAccumulatedTicks(sys), 3u);
}

// A spec that declares neither member must register at cadence 1 / offset 0
// and fire every tick — the guarantee
// that made the detectors safe to add to every legacy spec.
TEST_F(SystemCadenceTest, SpecWithoutCadenceMembersDefaultsToEveryTick) {
    auto sys = IRSystem::createSystem<IRSystem::TEST_CADENCE_SPEC_DEFAULT>();
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    EXPECT_EQ(m_system_manager.getSystemCadence(sys), 1u);
    EXPECT_EQ(m_system_manager.getSystemCadenceOffset(sys), 0u);

    for (int i = 0; i < 5; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    auto *params =
        m_system_manager.getSystemParams<IRSystem::System<IRSystem::TEST_CADENCE_SPEC_DEFAULT>>(
            sys
        );
    ASSERT_NE(params, nullptr);
    EXPECT_EQ(params->execCount_, 5);
}

} // namespace

// Cadence classes (docs/design/cadence-classes.md, "Validators"). The class
// clock sits beside the per-system gate; a system that is not classed never
// enters the class path.

namespace IRSystem {

template <> struct System<TEST_CADENCE_CLASSED_SPEC> {
    static constexpr bool kCadenceClassed = true;

    void tick(C_CadA &) {}

    static SystemId create() {
        return registerSystem<TEST_CADENCE_CLASSED_SPEC, C_CadA>("CadenceClassedSpec");
    }
};

} // namespace IRSystem

namespace {

using IRComponents::C_CadenceClass;
using IRSystem::CadenceClassId;
using IRSystem::SystemId;

// One dispatch of a classed system, as its hooks and rows saw it.
struct ClassDispatch {
    std::uint64_t tick_ = 0;
    CadenceClassId cls_ = 0;
    std::uint64_t accumulatedTicks_ = 0;
    int rows_ = 0;
    bool ended_ = false;
};

// Records every dispatch of the system it is registered for. `id_` is set
// after registration, before the first pass.
struct DispatchLog {
    SystemId id_ = IRSystem::kNullSystemId;
    std::vector<ClassDispatch> dispatches_;

    void begin() {
        dispatches_.push_back(
            {IRSystem::getEventTickCount(IRTime::UPDATE),
             IRSystem::dispatchClass(id_),
             IRSystem::getAccumulatedTicks(id_),
             0,
             false}
        );
    }
    void row() {
        ++dispatches_.back().rows_;
    }
    void end() {
        dispatches_.back().ended_ = true;
    }
    std::vector<ClassDispatch> ofClass(CadenceClassId cls) const {
        std::vector<ClassDispatch> out;
        for (const ClassDispatch &d : dispatches_) {
            if (d.cls_ == cls) {
                out.push_back(d);
            }
        }
        return out;
    }
};

SystemId createLoggedSystem(const char *name, DispatchLog &log, bool classed) {
    const SystemId id = IRSystem::createSystem<C_CadA>(
        name,
        [&log](C_CadA &) { log.row(); },
        [&log]() { log.begin(); },
        [&log]() { log.end(); }
    );
    log.id_ = id;
    IRSystem::setSystemCadenceClassed(id, classed);
    return id;
}

// The positive-fire case: over 8 updates a class at cadence 4 is dispatched on
// the fourth and the eighth, each reporting four ticks, while class 0 of the
// same system is dispatched every update with one tick. A class above 0 with no
// matched row runs no hook, and `C_CadenceClass<0>` is class 0.
TEST_F(SystemCadenceTest, ClassAtCadenceFourDispatchesBesideClassZero) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<0>{});
    for (int i = 0; i < 3; ++i) {
        IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    }
    IRSystem::setCadenceClass(1, 4);
    IRSystem::setCadenceClass(2, 2);

    DispatchLog log;
    const SystemId sys = createLoggedSystem("Classed", log, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    for (int i = 0; i < 8; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    const std::vector<ClassDispatch> slow = log.ofClass(1);
    ASSERT_EQ(slow.size(), 2u);
    EXPECT_EQ(slow[0].tick_, 4u);
    EXPECT_EQ(slow[1].tick_, 8u);
    for (const ClassDispatch &d : slow) {
        EXPECT_EQ(d.accumulatedTicks_, 4u);
        EXPECT_EQ(d.rows_, 3);
    }
    const std::vector<ClassDispatch> fast = log.ofClass(0);
    ASSERT_EQ(fast.size(), 8u);
    for (std::size_t i = 0; i < fast.size(); ++i) {
        EXPECT_EQ(fast[i].tick_, i + 1);
        EXPECT_EQ(fast[i].accumulatedTicks_, 1u);
        EXPECT_EQ(fast[i].rows_, 2);
    }
    EXPECT_TRUE(log.ofClass(2).empty()) << "a class with no matched row runs no hook";
    EXPECT_EQ(log.dispatches_.size(), 10u);
    for (const ClassDispatch &d : log.dispatches_) {
        EXPECT_TRUE(d.ended_) << "every begin hook is paired with its end hook";
    }
    EXPECT_EQ(IRSystem::dispatchClass(sys), 0) << "0 outside a dispatch";
    EXPECT_EQ(m_system_manager.getAccumulatedTicks(sys), 4u)
        << "after the pass the system holds the last class dispatched";
}

// A classed system over untagged rows, and an unclassed system over tagged
// rows, each count the dispatches and rows they count on master.
TEST_F(SystemCadenceTest, ClassedWithoutTagsAndUnclassedWithTagsDispatchAsBefore) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<1>{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<2>{});
    IREntity::createEntity(C_CadB{});
    IRSystem::setCadenceClass(1, 4);
    IRSystem::setCadenceClass(2, 2);
    m_system_manager.setTimingEnabled(true);

    DispatchLog classedLog;
    const SystemId classed = createLoggedSystem("ClassedNoTags", classedLog, true);
    int unclassedBegins = 0;
    int unclassedRows = 0;
    const SystemId unclassed = IRSystem::createSystem<C_CadB>(
        "UnclassedOverTags",
        [&unclassedRows](C_CadB &) { ++unclassedRows; },
        [&unclassedBegins]() { ++unclassedBegins; }
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {classed, unclassed});
    for (int i = 0; i < 8; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    EXPECT_EQ(classedLog.dispatches_.size(), 8u);
    EXPECT_EQ(classedLog.ofClass(0).size(), 8u);
    EXPECT_EQ(m_system_manager.getTimingAccum(classed).callCount_, 8u);
    EXPECT_EQ(m_system_manager.getTimingAccum(classed).totalEntityCount_, 16u);

    EXPECT_EQ(unclassedBegins, 8);
    EXPECT_EQ(unclassedRows, 24);
    EXPECT_EQ(m_system_manager.getTimingAccum(unclassed).callCount_, 8u);
    EXPECT_EQ(m_system_manager.getTimingAccum(unclassed).totalEntityCount_, 24u);
    EXPECT_EQ(m_system_manager.getAccumulatedTicks(unclassed), 1u);
    for (CadenceClassId cls = 1; cls < IRSystem::kCadenceClassCount; ++cls) {
        EXPECT_EQ(m_system_manager.getTimingAccum(unclassed, cls).callCount_, 0u);
        EXPECT_EQ(m_system_manager.getTimingAccum(classed, cls).callCount_, 0u);
    }
}

// The clock belongs to the class: two classed systems of one pipeline read the
// same due classes and accumulated ticks in every update, one of them appended
// two updates before the cadence-4 class is due. Its first class-1 dispatch
// reports the class's four ticks, not the two it has been in the pipeline.
TEST_F(SystemCadenceTest, ClassClockIsSharedBySystemsJoinedAtDifferentTicks) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IRSystem::setCadenceClass(1, 4);

    DispatchLog early;
    DispatchLog late;
    const SystemId earlySys = createLoggedSystem("ClassedEarly", early, true);
    const SystemId lateSys = createLoggedSystem("ClassedLate", late, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {earlySys});
    m_system_manager.executePipeline(IRTime::UPDATE);
    m_system_manager.executePipeline(IRTime::UPDATE);
    m_system_manager.appendToPipeline(IRTime::UPDATE, lateSys);
    for (int i = 0; i < 10; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    std::vector<ClassDispatch> earlyTail;
    for (const ClassDispatch &d : early.dispatches_) {
        if (d.tick_ > 2) {
            earlyTail.push_back(d);
        }
    }
    ASSERT_EQ(earlyTail.size(), late.dispatches_.size());
    for (std::size_t i = 0; i < earlyTail.size(); ++i) {
        EXPECT_EQ(earlyTail[i].tick_, late.dispatches_[i].tick_);
        EXPECT_EQ(earlyTail[i].cls_, late.dispatches_[i].cls_);
        EXPECT_EQ(earlyTail[i].accumulatedTicks_, late.dispatches_[i].accumulatedTicks_);
    }
    const std::vector<ClassDispatch> lateSlow = late.ofClass(1);
    ASSERT_EQ(lateSlow.size(), 3u);
    EXPECT_EQ(lateSlow[0].tick_, 4u);
    EXPECT_EQ(lateSlow[0].accumulatedTicks_, 4u);
    EXPECT_EQ(lateSlow[1].tick_, 8u);
    EXPECT_EQ(lateSlow[2].tick_, 12u);
}

// `cadenceClassDue` and `cadenceClassTicks` answer the same from the hook of an
// unclassed system as from a classed one.
TEST_F(SystemCadenceTest, ClassClockQueryAnswersTheSameFromAnUnclassedHook) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<3>{});
    IRSystem::setCadenceClass(3, 3, 1);

    struct Reading {
        bool due_ = false;
        std::uint64_t ticks_ = 0;
    };
    std::vector<Reading> fromClassed;
    std::vector<Reading> fromUnclassed;
    auto read = [](std::vector<Reading> &out) {
        out.push_back(
            {IRSystem::cadenceClassDue(IRTime::UPDATE, 3),
             IRSystem::cadenceClassTicks(IRTime::UPDATE, 3)}
        );
    };
    const SystemId classed = IRSystem::createSystem<C_CadA>(
        "ClassedReader",
        [](C_CadA &) {},
        [&]() {
            if (IRSystem::dispatchClass(classed) == 0) {
                read(fromClassed);
            }
        }
    );
    IRSystem::setSystemCadenceClassed(classed, true);
    const SystemId unclassed =
        IRSystem::createFrameSystem("UnclassedReader", [&]() { read(fromUnclassed); });
    m_system_manager.registerPipeline(IRTime::UPDATE, {classed, unclassed});
    for (int i = 0; i < 9; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    ASSERT_EQ(fromClassed.size(), 9u);
    ASSERT_EQ(fromUnclassed.size(), 9u);
    int dueCount = 0;
    for (std::size_t i = 0; i < 9; ++i) {
        EXPECT_EQ(fromClassed[i].due_, fromUnclassed[i].due_);
        EXPECT_EQ(fromClassed[i].ticks_, fromUnclassed[i].ticks_);
        dueCount += fromUnclassed[i].due_ ? 1 : 0;
    }
    // Offset 1 seeds the clock at tick 1: due on ticks 4 and 7.
    EXPECT_EQ(dueCount, 2);
    EXPECT_TRUE(fromUnclassed[3].due_);
    EXPECT_TRUE(fromUnclassed[6].due_);
    EXPECT_EQ(fromUnclassed[6].ticks_, 3u);
    EXPECT_TRUE(IRSystem::cadenceClassDue(IRTime::UPDATE, 0));
}

// With a class switched off for one system, that class runs no hook and no
// row, and the other classes dispatch unchanged.
TEST_F(SystemCadenceTest, DisabledClassRunsNoHookAndNoRow) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<2>{});
    IRSystem::setCadenceClass(1, 2);
    IRSystem::setCadenceClass(2, 2);

    DispatchLog log;
    const SystemId sys = createLoggedSystem("ClassedSwitch", log, true);
    IRSystem::setSystemClassEnabled(sys, 1, false);
    EXPECT_FALSE(m_system_manager.isSystemClassEnabled(sys, 1));
    EXPECT_TRUE(m_system_manager.isSystemClassEnabled(sys, 2));
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    for (int i = 0; i < 4; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    EXPECT_TRUE(log.ofClass(1).empty());
    EXPECT_EQ(log.ofClass(0).size(), 4u);
    EXPECT_EQ(log.ofClass(2).size(), 2u);

    IRSystem::setSystemClassEnabled(sys, 1, true);
    for (int i = 0; i < 2; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    ASSERT_EQ(log.ofClass(1).size(), 1u);
    EXPECT_EQ(log.ofClass(1)[0].tick_, 6u);
    EXPECT_EQ(log.ofClass(1)[0].rows_, 1);
}

// Each thing a classed system may not be is a registration assertion, and so
// is setting class 0's cadence.
TEST_F(SystemCadenceTest, ClassedSystemRestrictionsAssert) {
    EXPECT_THROW(IRSystem::setCadenceClass(0, 2), std::runtime_error);
    EXPECT_THROW(IRSystem::setCadenceClass(IRSystem::kCadenceClassCount, 2), std::runtime_error);

    const SystemId throttled = IRSystem::createSystem<C_CadA>(
        "ClassedThrottled",
        [](C_CadA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::SERIAL,
        IRSystem::kDefaultGrainSize,
        /*cadence=*/2
    );
    EXPECT_THROW(IRSystem::setSystemCadenceClassed(throttled, true), std::runtime_error);

    const SystemId classed = IRSystem::createSystem<C_CadA>("ClassedPlain", [](C_CadA &) {});
    IRSystem::setSystemCadenceClassed(classed, true);
    EXPECT_THROW(IRSystem::setSystemCadence(classed, 2), std::runtime_error);
    EXPECT_THROW(
        IRSystem::addSystemExcludeTag<IRComponents::C_Settled>(classed),
        std::runtime_error
    );

    const SystemId deriving = IRSystem::createSystem<C_CadB, IRSystem::Exclude<C_Settled>>(
        "ClassedDeriving",
        [](C_CadB &) {}
    );
    EXPECT_THROW(IRSystem::setSystemCadenceClassed(deriving, true), std::runtime_error);

    const SystemId frame = IRSystem::createFrameSystem("ClassedFrame", []() {});
    EXPECT_THROW(IRSystem::setSystemCadenceClassed(frame, true), std::runtime_error);

    const SystemId relation = IRSystem::createSystem<C_CadB>(
        "ClassedRelation",
        [](C_CadB &) {},
        nullptr,
        nullptr,
        IRSystem::RelationParams<>{IREntity::Relation::CHILD_OF}
    );
    EXPECT_THROW(IRSystem::setSystemCadenceClassed(relation, true), std::runtime_error);

    const SystemId other = IRSystem::createSystem<C_CadB>("ClassedSibling", [](C_CadB &) {});
    const SystemId classedB = IRSystem::createSystem<C_CadB>("ClassedB", [](C_CadB &) {});
    IRSystem::setSystemCadenceClassed(classedB, true);
    EXPECT_THROW(
        m_system_manager.registerPipelineGroups(IRTime::UPDATE, {{classedB, other}}),
        std::runtime_error
    );
    const SystemId grouped = IRSystem::createSystem<C_CadA>("ClassedLater", [](C_CadA &) {});
    m_system_manager.registerPipelineGroups(IRTime::RENDER, {{grouped, other}});
    EXPECT_THROW(IRSystem::setSystemCadenceClassed(grouped, true), std::runtime_error);
}

// A classed system's class-c dispatches accumulate under `Name[c]`, and class
// 0's under the system's own name.
TEST_F(SystemCadenceTest, ClassDispatchesAccumulateUnderTheirReportRow) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IRSystem::setCadenceClass(1, 4);
    m_system_manager.setTimingEnabled(true);

    const SystemId sys = IRSystem::createSystem<C_CadA>("Reported", [](C_CadA &) {});
    IRSystem::setSystemCadenceClassed(sys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    for (int i = 0; i < 8; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    EXPECT_EQ(m_system_manager.getTimingRowName(sys, 0), "Reported");
    EXPECT_EQ(m_system_manager.getTimingRowName(sys, 1), "Reported[1]");
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 0).callCount_, 8u);
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 0).totalEntityCount_, 8u);
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 1).callCount_, 2u);
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 1).totalEntityCount_, 4u);
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 2).callCount_, 0u);

    m_system_manager.resetTimingStats();
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, 1).callCount_, 0u);
}

// `kCadenceClassed` is detected on a `System<N>` spec; the class setters
// normalize as the per-system ones do; hot reload keeps the classed state.
TEST_F(SystemCadenceTest, ClassedSpecMemberAndSetterNormalization) {
    const SystemId spec = IRSystem::createSystem<IRSystem::TEST_CADENCE_CLASSED_SPEC>();
    EXPECT_TRUE(m_system_manager.isSystemCadenceClassed(spec));

    const SystemId plain = IRSystem::createSystem<IRSystem::TEST_CADENCE_SPEC_DEFAULT>();
    EXPECT_FALSE(m_system_manager.isSystemCadenceClassed(plain));

    IRSystem::setCadenceClass(2, 0, 5);
    EXPECT_EQ(IRSystem::getCadenceClassCadence(2), 1u);
    EXPECT_EQ(IRSystem::getCadenceClassCadence(3), 1u);
    EXPECT_EQ(IRSystem::cadenceClassTicks(IRTime::UPDATE, 3), 0u);

    const SystemId dynamic = IRSystem::createSystemDynamic(
        "ClassedDynamic",
        IREntity::getArchetype<C_CadA>(),
        {},
        [](IREntity::ArchetypeNode *) {}
    );
    IRSystem::setSystemCadenceClassed(dynamic, true);
    IRSystem::setSystemClassEnabled(dynamic, 2, false);
    IRSystem::replaceSystemBody(dynamic, [](IREntity::ArchetypeNode *) {});
    EXPECT_TRUE(m_system_manager.isSystemCadenceClassed(dynamic));
    EXPECT_FALSE(m_system_manager.isSystemClassEnabled(dynamic, 2));
}

// A class's cadence change re-phases from its last due tick, on every event
// clock; the out-of-range system and class arguments assert.
TEST_F(SystemCadenceTest, ClassCadenceChangeRephasesFromLastDueTick) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IRSystem::setCadenceClass(1, 2);

    DispatchLog log;
    const SystemId sys = createLoggedSystem("ClassedRephase", log, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    for (int i = 0; i < 5; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }
    IRSystem::setCadenceClass(1, 4);
    for (int i = 0; i < 4; ++i) {
        m_system_manager.executePipeline(IRTime::UPDATE);
    }

    const std::vector<ClassDispatch> slow = log.ofClass(1);
    ASSERT_EQ(slow.size(), 3u);
    EXPECT_EQ(slow[0].tick_, 2u);
    EXPECT_EQ(slow[1].tick_, 4u);
    EXPECT_EQ(slow[2].tick_, 8u) << "cadence 4 counts from the last due tick, 4";
    EXPECT_EQ(slow[2].accumulatedTicks_, 4u);

    EXPECT_THROW(
        IRSystem::setSystemCadenceClassed(IRSystem::kNullSystemId, true),
        std::runtime_error
    );
    EXPECT_THROW(
        IRSystem::setSystemClassEnabled(sys, IRSystem::kCadenceClassCount, false),
        std::runtime_error
    );
}

// A classed pass nested in a class hook leaves the outer dispatch intact: the
// outer system reads its own class after the nested pass returns, and its rows
// are the ones it ordered, not the nested system's.
TEST_F(SystemCadenceTest, NestedClassedPassRestoresTheOuterDispatch) {
    for (int i = 0; i < 3; ++i) {
        IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    }
    IREntity::createEntity(C_CadB{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<1>{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<2>{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<3>{});

    DispatchLog inner;
    const SystemId innerSys = IRSystem::createSystem<C_CadB>(
        "NestedInner",
        [&inner](C_CadB &) { inner.row(); },
        [&inner]() { inner.begin(); },
        [&inner]() { inner.end(); }
    );
    inner.id_ = innerSys;
    IRSystem::setSystemCadenceClassed(innerSys, true);
    m_system_manager.registerPipeline(IRTime::RENDER, {innerSys});

    SystemId outerSys = IRSystem::kNullSystemId;
    std::vector<CadenceClassId> classAfterNested;
    int outerClassOneRows = 0;
    outerSys = IRSystem::createSystem<C_CadA>(
        "NestedOuter",
        [&](C_CadA &) {
            if (IRSystem::dispatchClass(outerSys) == 1) {
                ++outerClassOneRows;
            }
        },
        [&]() {
            m_system_manager.executePipeline(IRTime::RENDER);
            classAfterNested.push_back(IRSystem::dispatchClass(outerSys));
        }
    );
    IRSystem::setSystemCadenceClassed(outerSys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {outerSys});
    m_system_manager.executePipeline(IRTime::UPDATE);

    EXPECT_EQ(classAfterNested, (std::vector<CadenceClassId>{0, 1}));
    EXPECT_EQ(outerClassOneRows, 3) << "the outer walks its own class-1 rows";
    ASSERT_EQ(inner.dispatches_.size(), 8u) << "two nested passes, four classes each";
    for (const ClassDispatch &d : inner.dispatches_) {
        EXPECT_EQ(d.rows_, 1);
        EXPECT_TRUE(d.ended_);
    }
    EXPECT_EQ(IRSystem::dispatchClass(outerSys), 0) << "0 outside a dispatch";
    EXPECT_EQ(IRSystem::dispatchClass(innerSys), 0) << "0 outside a dispatch";
}

// `lastDispatchClass` names the class whose dispatch ends the system's update:
// the highest due class that is on and holds rows. Every dispatch of the update
// reads the same answer, also after a nested classed pass.
TEST_F(SystemCadenceTest, LastDispatchClassNamesTheDispatchThatEndsTheUpdate) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<2>{});
    IREntity::createEntity(C_CadB{}, C_CadenceClass<3>{});
    IRSystem::setCadenceClass(1, 2);
    IRSystem::setCadenceClass(2, 4);

    const SystemId nested =
        IRSystem::createSystem<C_CadB>("LastClassNested", [](C_CadB &) {}, []() {});
    IRSystem::setSystemCadenceClassed(nested, true);
    m_system_manager.registerPipeline(IRTime::RENDER, {nested});

    SystemId sys = IRSystem::kNullSystemId;
    std::vector<std::vector<CadenceClassId>> updates;
    std::vector<CadenceClassId> dispatched;
    sys = IRSystem::createSystem<C_CadA>(
        "LastClass",
        [](C_CadA &) {},
        [&]() {
            m_system_manager.executePipeline(IRTime::RENDER);
            updates.back().push_back(IRSystem::lastDispatchClass(sys));
            dispatched.push_back(IRSystem::dispatchClass(sys));
        }
    );
    IRSystem::setSystemCadenceClassed(sys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    const auto update = [&]() {
        updates.emplace_back();
        dispatched.clear();
        m_system_manager.executePipeline(IRTime::UPDATE);
        EXPECT_EQ(dispatched.back(), updates.back().back());
    };
    for (int i = 0; i < 4; ++i) {
        update();
    }
    IRSystem::setSystemClassEnabled(sys, 2, false);
    for (int i = 0; i < 4; ++i) {
        update();
    }

    using Classes = std::vector<CadenceClassId>;
    ASSERT_EQ(updates.size(), 8u);
    EXPECT_EQ(updates[0], (Classes{0}));
    EXPECT_EQ(updates[1], (Classes{1, 1}));
    EXPECT_EQ(updates[2], (Classes{0}));
    EXPECT_EQ(updates[3], (Classes{2, 2, 2}));
    EXPECT_EQ(updates[7], (Classes{1, 1})) << "class 2 is off for the system";
    EXPECT_EQ(IRSystem::lastDispatchClass(sys), 0) << "0 outside a dispatch";
}

TEST_F(SystemCadenceTest, LastDispatchClassIsZeroForAnUnclassedSystem) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});
    SystemId sys = IRSystem::kNullSystemId;
    std::vector<CadenceClassId> read;
    sys = IRSystem::createSystem<C_CadA>(
        "LastClassUnclassed",
        [](C_CadA &) {},
        [&]() { read.push_back(IRSystem::lastDispatchClass(sys)); }
    );
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    m_system_manager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(read, (std::vector<CadenceClassId>{0}));
}

// A class hook that throws leaves no dispatch context behind, and the next pass
// dispatches every class as usual.
TEST_F(SystemCadenceTest, ThrowingClassHookLeavesNoDispatchContext) {
    IREntity::createEntity(C_CadA{});
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{});

    SystemId sys = IRSystem::kNullSystemId;
    bool armed = true;
    DispatchLog log;
    sys = IRSystem::createSystem<C_CadA>(
        "ThrowingHook",
        [&log](C_CadA &) { log.row(); },
        [&]() {
            if (armed && IRSystem::dispatchClass(sys) == 1) {
                armed = false;
                throw std::runtime_error("class hook");
            }
            log.begin();
        }
    );
    log.id_ = sys;
    IRSystem::setSystemCadenceClassed(sys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});

    EXPECT_THROW(m_system_manager.executePipeline(IRTime::UPDATE), std::runtime_error);
    EXPECT_EQ(IRSystem::dispatchClass(sys), 0) << "0 outside a dispatch";

    log.dispatches_.clear();
    m_system_manager.executePipeline(IRTime::UPDATE);
    ASSERT_EQ(log.dispatches_.size(), 2u);
    EXPECT_EQ(log.dispatches_[0].cls_, 0);
    EXPECT_EQ(log.dispatches_[0].rows_, 1);
    EXPECT_EQ(log.dispatches_[1].cls_, 1);
    EXPECT_EQ(log.dispatches_[1].rows_, 1);
}

// The class-indexed timing helpers accept classes 0 to 3 and assert above.
TEST_F(SystemCadenceTest, TimingHelpersRejectAnOutOfRangeClass) {
    const SystemId sys = IRSystem::createSystem<C_CadA>("TimingRange", [](C_CadA &) {});
    IRSystem::setSystemCadenceClassed(sys, true);
    const CadenceClassId top = IRSystem::kCadenceClassCount - 1;
    EXPECT_EQ(m_system_manager.getTimingAccum(sys, top).callCount_, 0u);
    EXPECT_EQ(m_system_manager.getTimingRowName(sys, top), "TimingRange[3]");
    EXPECT_THROW(
        m_system_manager.getTimingAccum(sys, IRSystem::kCadenceClassCount),
        std::runtime_error
    );
    EXPECT_THROW(
        m_system_manager.getTimingRowName(sys, IRSystem::kCadenceClassCount),
        std::runtime_error
    );
}

// A row takes at most one class tag; a classed dispatch over a row carrying two
// asserts (the logged message names both classes), while an unclassed system
// over the same row dispatches as usual.
TEST_F(SystemCadenceTest, RowWithTwoClassTagsAsserts) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<1>{}, C_CadenceClass<3>{});
    int rows = 0;
    const SystemId sys = IRSystem::createSystem<C_CadA>("TwoTags", [&rows](C_CadA &) { ++rows; });
    IRSystem::setSystemCadenceClassed(sys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    EXPECT_THROW(m_system_manager.executePipeline(IRTime::UPDATE), std::runtime_error);
    EXPECT_EQ(IRSystem::dispatchClass(sys), 0);

    IRSystem::setSystemCadenceClassed(sys, false);
    m_system_manager.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(rows, 1);
}

TEST_F(SystemCadenceTest, RowWithClassZeroAndANonzeroTagAsserts) {
    IREntity::createEntity(C_CadA{}, C_CadenceClass<0>{}, C_CadenceClass<2>{});
    int rows = 0;
    const SystemId sys =
        IRSystem::createSystem<C_CadA>("ZeroAndTwo", [&rows](C_CadA &) { ++rows; });
    IRSystem::setSystemCadenceClassed(sys, true);
    m_system_manager.registerPipeline(IRTime::UPDATE, {sys});
    EXPECT_THROW(m_system_manager.executePipeline(IRTime::UPDATE), std::runtime_error);
    EXPECT_EQ(IRSystem::dispatchClass(sys), 0);
    EXPECT_EQ(rows, 0);
}

} // namespace
