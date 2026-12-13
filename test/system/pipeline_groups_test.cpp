#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/system/system_access.hpp>

#include <list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Two pipeline-group surfaces are under test:
//
//   1. The pure cross-system conflict-detection function
//      `findPipelineGroupConflict` over hand-built `SystemAccess`
//      values — no fixture needed.
//   2. The end-to-end `SystemManager::validateAllPipelineGroups`
//      driven through `IRSystem::createSystem` + `registerPipelineGroups`.
//      The validator IR_ASSERTs on conflicts (throws std::runtime_error
//      via engAssert), so each rejection case asserts EXPECT_THROW.

namespace {

struct C_VelA {
    int n_ = 0;
};
struct C_VelB {
    int m_ = 0;
};

using IRSystem::findPipelineGroupConflict;
using IRSystem::GroupConflictKind;
using IRSystem::SystemAccess;
using IRSystem::typeKey;

// ----------------------------------------------------------------------
// Pure validator — predicate-level coverage
// ----------------------------------------------------------------------

TEST(PipelineGroupsValidator, EmptyAndSingletonGroupsAreClean) {
    EXPECT_EQ(findPipelineGroupConflict(nullptr, 0).kind_, GroupConflictKind::NONE);
    SystemAccess one{};
    EXPECT_EQ(findPipelineGroupConflict(&one, 1).kind_, GroupConflictKind::NONE);
}

TEST(PipelineGroupsValidator, NonConflictingPairIsClean) {
    SystemAccess accesses[2]{};
    // A writes C_VelA, reads nothing.
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    // B writes C_VelB, reads nothing — disjoint columns.
    accesses[1].writes_[0] = typeKey<C_VelB>;
    accesses[1].writeCount_ = 1;
    EXPECT_EQ(findPipelineGroupConflict(accesses, 2).kind_, GroupConflictKind::NONE);
}

TEST(PipelineGroupsValidator, WriteWriteOnSameKeyConflicts) {
    SystemAccess accesses[2]{};
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    accesses[1].writes_[0] = typeKey<C_VelA>;
    accesses[1].writeCount_ = 1;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::WRITE_WRITE);
    EXPECT_EQ(c.indexA_, 0u);
    EXPECT_EQ(c.indexB_, 1u);
    EXPECT_EQ(c.componentKey_, typeKey<C_VelA>);
}

TEST(PipelineGroupsValidator, WriteReadConflictsInBothDirections) {
    SystemAccess accesses[2]{};
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    accesses[1].reads_[0] = typeKey<C_VelA>;
    accesses[1].readCount_ = 1;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::WRITE_READ);
    EXPECT_EQ(c.componentKey_, typeKey<C_VelA>);

    // Flip: A reads, B writes — still a conflict, opposite kind.
    SystemAccess flipped[2]{};
    flipped[0].reads_[0] = typeKey<C_VelA>;
    flipped[0].readCount_ = 1;
    flipped[1].writes_[0] = typeKey<C_VelA>;
    flipped[1].writeCount_ = 1;
    auto c2 = findPipelineGroupConflict(flipped, 2);
    EXPECT_EQ(c2.kind_, GroupConflictKind::READ_WRITE);
    EXPECT_EQ(c2.componentKey_, typeKey<C_VelA>);
}

TEST(PipelineGroupsValidator, MainThreadInGroupRejected) {
    SystemAccess accesses[2]{};
    accesses[0].mainThreadOnly_ = true;
    accesses[1].writes_[0] = typeKey<C_VelB>;
    accesses[1].writeCount_ = 1;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::MAIN_THREAD_IN_GROUP);
    EXPECT_EQ(c.indexA_, 0u);
}

TEST(PipelineGroupsValidator, TwoSpawnersInGroupAcceptedAfterT225) {
    // Two archetype-graph mutators may share a group because their mutations
    // are staged per worker.
    // Per-worker deferred-mutation buffers route every structural
    // change into a worker-private slot, and the main thread drains
    // them serially at flush, so two spawners can coexist in the
    // same parallel group as long as no other write/read conflict
    // applies. Validator returns NONE in this case.
    SystemAccess accesses[2]{};
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    accesses[0].mutatesArchetypeGraph_ = true;
    accesses[1].writes_[0] = typeKey<C_VelB>;
    accesses[1].writeCount_ = 1;
    accesses[1].mutatesArchetypeGraph_ = true;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::NONE);
}

TEST(PipelineGroupsValidator, SingleMutatorWithSiblingAcceptedAfterT225) {
    // A single mutator and a non-mutator sibling are also safe because
    // mutations are staged per worker.
    SystemAccess accesses[2]{};
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    accesses[0].mutatesArchetypeGraph_ = true;
    accesses[1].writes_[0] = typeKey<C_VelB>;
    accesses[1].writeCount_ = 1;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::NONE);
}

TEST(PipelineGroupsValidator, MutatorAloneInSingletonGroupAccepted) {
    // A mutator in a singleton group is fine (trivially no conflicts).
    SystemAccess one{};
    one.writes_[0] = typeKey<C_VelA>;
    one.writeCount_ = 1;
    one.mutatesArchetypeGraph_ = true;
    EXPECT_EQ(findPipelineGroupConflict(&one, 1).kind_, GroupConflictKind::NONE);
}

TEST(PipelineGroupsValidator, MainThreadPrioritizedOverOtherConflicts) {
    // When multiple conflict kinds are present, the MAIN_THREAD check
    // fires first so the diagnostic surfaces the strongest claim
    // ("MAIN_THREAD never co-executes" > "writes overlap").
    SystemAccess accesses[2]{};
    accesses[0].mainThreadOnly_ = true;
    accesses[0].writes_[0] = typeKey<C_VelA>;
    accesses[0].writeCount_ = 1;
    accesses[1].writes_[0] = typeKey<C_VelA>;
    accesses[1].writeCount_ = 1;
    auto c = findPipelineGroupConflict(accesses, 2);
    EXPECT_EQ(c.kind_, GroupConflictKind::MAIN_THREAD_IN_GROUP);
}

// ----------------------------------------------------------------------
// End-to-end — SystemManager::validateAllPipelineGroups
// ----------------------------------------------------------------------

class PipelineGroupsValidatorTest : public testing::Test {
  protected:
    PipelineGroupsValidatorTest()
        : m_entity_manager{}
        , m_system_manager{} {}

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(PipelineGroupsValidatorTest, SingletonGroupsAlwaysPass) {
    auto sysA = IRSystem::createSystem<C_VelA>("A", [](C_VelA &) {});
    auto sysB = IRSystem::createSystem<C_VelB>("B", [](C_VelB &) {});
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{sysA}, {sysB}});
    EXPECT_NO_THROW(m_system_manager.validateAllPipelineGroups());
}

TEST_F(PipelineGroupsValidatorTest, ConflictingWriteGroupRejected) {
    // Two systems both writing C_VelA — write/write conflict on the
    // same component column. validateAllPipelineGroups must throw
    // with a diagnostic naming both systems.
    auto sysA = IRSystem::createSystem<C_VelA>("WriteA1", [](C_VelA &) {});
    auto sysB = IRSystem::createSystem<C_VelA>("WriteA2", [](C_VelA &) {});
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{sysA, sysB}});
    EXPECT_THROW(m_system_manager.validateAllPipelineGroups(), std::runtime_error);
}

// `MainThread` / `Spawns` rejections live in the pure-function tests
// above. They can't ride through `IRSystem::createSystem`'s Components
// pack today — `InvocableWithComponents` probes the tick lambda with
// `(MainThread&)` etc. and falls into the static_assert branch. The
// production `System<N>` registration path can carry the tag; the overlay
// cases in `test/render/prefab_system_probe_test.cpp` cover that path through
// `SystemManager::validateAllPipelineGroups`.

TEST_F(PipelineGroupsValidatorTest, DisjointWritesInGroupAccepted) {
    // Two systems writing distinct component columns can share a
    // group — the validator clears it as the canonical "this group
    // is safe to parallelize" case.
    auto sysA = IRSystem::createSystem<C_VelA>("WriteAOnly", [](C_VelA &) {});
    auto sysB = IRSystem::createSystem<C_VelB>("WriteBOnly", [](C_VelB &) {});
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{sysA, sysB}});
    EXPECT_NO_THROW(m_system_manager.validateAllPipelineGroups());
}

TEST_F(PipelineGroupsValidatorTest, ParallelForInMultiGroupRejected) {
    // A PARALLEL_FOR system cannot share a parallel group with any sibling:
    // its inner IRJob::parallelFor would be reached from a worker thread,
    // violating the main-thread assert. It must run in its own singleton group.
    auto sysA = IRSystem::createSystem<C_VelA>(
        "ParForA",
        [](C_VelA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::PARALLEL_FOR
    );
    auto sysB = IRSystem::createSystem<C_VelB>("SerialB", [](C_VelB &) {});
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{sysA, sysB}});
    EXPECT_THROW(m_system_manager.validateAllPipelineGroups(), std::runtime_error);
}

TEST_F(PipelineGroupsValidatorTest, ParallelForAloneInSingletonGroupAccepted) {
    auto sysA = IRSystem::createSystem<C_VelA>(
        "ParForAlone",
        [](C_VelA &) {},
        nullptr,
        nullptr,
        {},
        nullptr,
        IRSystem::Concurrency::PARALLEL_FOR
    );
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{sysA}});
    EXPECT_NO_THROW(m_system_manager.validateAllPipelineGroups());
}

TEST_F(PipelineGroupsValidatorTest, RegisterPipelineProducesSingletonGroups) {
    // The legacy `registerPipeline(list<SystemId>)` API must translate
    // to single-system groups so existing call sites get the
    // bit-for-bit-equivalent dispatch behavior.
    auto sysA = IRSystem::createSystem<C_VelA>("A", [](C_VelA &) {});
    auto sysB = IRSystem::createSystem<C_VelA>("B", [](C_VelA &) {});
    // Two writers to C_VelA in a flat list would be a conflict if
    // they landed in the same group; the legacy API must spread them
    // across singleton groups instead. validateAllPipelineGroups
    // must NOT throw.
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {sysA, sysB});
    EXPECT_NO_THROW(m_system_manager.validateAllPipelineGroups());

    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].size(), 1u);
    EXPECT_EQ(groups[1].size(), 1u);
    EXPECT_EQ(groups[0][0], sysA);
    EXPECT_EQ(groups[1][0], sysB);
}

// ----------------------------------------------------------------------
// appendToPipeline / insertIntoPipeline (compose onto a live
// pipeline without replacing it)
// ----------------------------------------------------------------------

TEST_F(PipelineGroupsValidatorTest, AppendToPipelineAddsSingletonGroupAtEnd) {
    auto preBuilt = IRSystem::createSystem<C_VelA>("PreBuiltA", [](C_VelA &) {});
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {preBuilt});
    auto appended = IRSystem::createSystem<C_VelB>("AppendedB", [](C_VelB &) {});
    m_system_manager.appendToPipeline(IRTime::Events::UPDATE, appended);

    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 2u);
    ASSERT_EQ(groups[0].size(), 1u);
    ASSERT_EQ(groups[1].size(), 1u);
    EXPECT_EQ(groups[0][0], preBuilt); // pre-built system preserved, not replaced
    EXPECT_EQ(groups[1][0], appended); // new system at the end
}

TEST_F(PipelineGroupsValidatorTest, AppendToEmptyEventCreatesFirstGroup) {
    auto sys = IRSystem::createSystem<C_VelA>("LoneAppend", [](C_VelA &) {});
    m_system_manager.appendToPipeline(IRTime::Events::UPDATE, sys);
    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 1u);
    ASSERT_EQ(groups[0].size(), 1u);
    EXPECT_EQ(groups[0][0], sys);
}

TEST_F(PipelineGroupsValidatorTest, AppendedSystemRunsAlongsidePreBuiltPipeline) {
    // A pipeline built during C++ initialization plus a system appended
    // afterward must both
    // tick. Proves append does NOT wipe the existing systems the way
    // registerPipeline would.
    auto preBuilt = IRSystem::createSystem<C_VelA>("Pre", [](C_VelA &v) { v.n_ += 1; });
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {preBuilt});
    auto appended = IRSystem::createSystem<C_VelB>("Post", [](C_VelB &v) { v.m_ += 1; });
    m_system_manager.appendToPipeline(IRTime::Events::UPDATE, appended);

    const auto entity = IREntity::createEntity(C_VelA{0}, C_VelB{0});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    EXPECT_EQ(IREntity::getComponent<C_VelA>(entity).n_, 1); // pre-built ran
    EXPECT_EQ(IREntity::getComponent<C_VelB>(entity).m_, 1); // appended ran
}

TEST_F(PipelineGroupsValidatorTest, AppendDuplicateSystemAsserts) {
    auto sys = IRSystem::createSystem<C_VelA>("DupA", [](C_VelA &) {});
    m_system_manager.appendToPipeline(IRTime::Events::UPDATE, sys);
    // A second append would tick the same system twice per frame.
    EXPECT_THROW(
        m_system_manager.appendToPipeline(IRTime::Events::UPDATE, sys),
        std::runtime_error
    );
}

TEST_F(PipelineGroupsValidatorTest, InsertBeforeAndAfterPlaceSingletonGroups) {
    auto a = IRSystem::createSystem<C_VelA>("InsA", [](C_VelA &) {});
    auto b = IRSystem::createSystem<C_VelB>("InsB", [](C_VelB &) {});
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {a, b});

    auto before = IRSystem::createSystem<C_VelA>("InsBefore", [](C_VelA &) {});
    m_system_manager.insertIntoPipelineBefore(IRTime::Events::UPDATE, before, b);
    auto after = IRSystem::createSystem<C_VelB>("InsAfter", [](C_VelB &) {});
    m_system_manager.insertIntoPipelineAfter(IRTime::Events::UPDATE, after, b);

    // Resulting order: a, before, b, after.
    const auto &groups = m_system_manager.getPipelineGroups(IRTime::Events::UPDATE);
    ASSERT_EQ(groups.size(), 4u);
    EXPECT_EQ(groups[0][0], a);
    EXPECT_EQ(groups[1][0], before);
    EXPECT_EQ(groups[2][0], b);
    EXPECT_EQ(groups[3][0], after);
}

TEST_F(PipelineGroupsValidatorTest, InsertWithMissingAnchorAsserts) {
    auto a = IRSystem::createSystem<C_VelA>("AnchorA", [](C_VelA &) {});
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {a});
    auto orphan = IRSystem::createSystem<C_VelB>("Orphan", [](C_VelB &) {});
    auto notInPipeline = IRSystem::createSystem<C_VelB>("Ghost", [](C_VelB &) {});
    EXPECT_THROW(
        m_system_manager.insertIntoPipelineBefore(IRTime::Events::UPDATE, orphan, notInPipeline),
        std::runtime_error
    );
}

TEST_F(PipelineGroupsValidatorTest, InsertWithNoPipelineForEventAsserts) {
    auto sys = IRSystem::createSystem<C_VelA>("NoPipeSys", [](C_VelA &) {});
    auto anchor = IRSystem::createSystem<C_VelB>("NoPipeAnchor", [](C_VelB &) {});
    // RENDER never had a pipeline registered in this fixture.
    EXPECT_THROW(
        m_system_manager.insertIntoPipelineAfter(IRTime::Events::RENDER, sys, anchor),
        std::runtime_error
    );
}

// ----------------------------------------------------------------------
// insertBefore / insertAfter — anchors on a list not yet registered
// ----------------------------------------------------------------------

class PipelineGroupsListAnchorTest : public PipelineGroupsValidatorTest {
  protected:
    IRSystem::SystemId named(IRSystem::SystemName name, std::string label) {
        const auto id = IRSystem::createFrameSystem(std::move(label), []() {});
        m_system_manager.recordEngineSystemId(name, id);
        return id;
    }
};

TEST_F(PipelineGroupsListAnchorTest, InsertBeforeAndAfterTheNamedAnchor) {
    const auto first = named(IRSystem::TRIXEL_TO_FRAMEBUFFER, "First");
    const auto anchor = named(IRSystem::DEBUG_OVERLAY, "Anchor");
    const auto last = named(IRSystem::FRAMEBUFFER_TO_SCREEN, "Last");
    std::list<IRSystem::SystemId> list{first, anchor, last};

    const auto before = IRSystem::createFrameSystem("Before", []() {});
    const auto after = IRSystem::createFrameSystem("After", []() {});
    IRSystem::insertBefore(list, IRSystem::DEBUG_OVERLAY, before);
    IRSystem::insertAfter(list, IRSystem::DEBUG_OVERLAY, after);

    EXPECT_EQ(list, (std::list<IRSystem::SystemId>{first, before, anchor, after, last}));
}

TEST_F(PipelineGroupsListAnchorTest, InsertAfterTheLastEntryAppends) {
    const auto anchor = named(IRSystem::GUI_CANVAS_TO_SCREEN, "Tail");
    std::list<IRSystem::SystemId> list{anchor};
    const auto after = IRSystem::createFrameSystem("AfterTail", []() {});
    IRSystem::insertAfter(list, IRSystem::GUI_CANVAS_TO_SCREEN, after);
    EXPECT_EQ(list, (std::list<IRSystem::SystemId>{anchor, after}));
}

TEST_F(PipelineGroupsListAnchorTest, MissingAnchorAsserts) {
    const auto present = named(IRSystem::TRIXEL_TO_FRAMEBUFFER, "InList");
    named(IRSystem::DEBUG_OVERLAY, "NotInList");
    std::list<IRSystem::SystemId> list{present};
    const auto system = IRSystem::createFrameSystem("Inserted", []() {});

    // Registered under its name, but absent from this list.
    EXPECT_THROW(IRSystem::insertBefore(list, IRSystem::DEBUG_OVERLAY, system), std::runtime_error);
    // Never registered at all.
    EXPECT_THROW(IRSystem::insertAfter(list, IRSystem::SCREEN_TEXT, system), std::runtime_error);
    EXPECT_EQ(list, (std::list<IRSystem::SystemId>{present}));
}

// ----------------------------------------------------------------------
// createFrameSystem — hooks with no component pack
// ----------------------------------------------------------------------

class FrameSystemTest : public PipelineGroupsValidatorTest {};

TEST_F(FrameSystemTest, HooksRunOncePerPassInAWorldWithNoEntities) {
    std::vector<char> calls;
    const auto frame = IRSystem::createFrameSystem(
        "FrameHooks",
        [&calls]() { calls.push_back('b'); },
        [&calls]() { calls.push_back('e'); }
    );
    m_system_manager.registerPipeline(IRTime::Events::RENDER, {frame});

    for (int pass = 0; pass < 3; ++pass) {
        m_system_manager.executePipeline(IRTime::Events::RENDER);
    }

    EXPECT_EQ(calls, (std::vector<char>{'b', 'e', 'b', 'e', 'b', 'e'}));
}

TEST_F(FrameSystemTest, EndHookIsOptional) {
    int begins = 0;
    const auto frame = IRSystem::createFrameSystem("BeginOnly", [&begins]() { ++begins; });
    m_system_manager.registerPipeline(IRTime::Events::RENDER, {frame});

    m_system_manager.executePipeline(IRTime::Events::RENDER);
    m_system_manager.executePipeline(IRTime::Events::RENDER);

    EXPECT_EQ(begins, 2);
}

TEST_F(FrameSystemTest, RunsInListPositionBetweenOrdinarySystems) {
    std::vector<char> order;
    const auto before =
        IRSystem::createSystem<C_VelA>("Before", [&order](C_VelA &) { order.push_back('a'); });
    const auto frame = IRSystem::createFrameSystem("Between", [&order]() { order.push_back('f'); });
    const auto after =
        IRSystem::createSystem<C_VelB>("After", [&order](C_VelB &) { order.push_back('b'); });
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {before, frame, after});

    // Two entities per ordinary system: the frame hook still runs once, and
    // it never visits a row.
    IREntity::createEntity(C_VelA{}, C_VelB{});
    IREntity::createEntity(C_VelA{}, C_VelB{});
    m_system_manager.executePipeline(IRTime::Events::UPDATE);

    EXPECT_EQ(order, (std::vector<char>{'a', 'a', 'f', 'b', 'b'}));
}

TEST_F(FrameSystemTest, KeepsItsRegisteredName) {
    const auto frame = IRSystem::createFrameSystem("AutoScreenshot", []() {});
    EXPECT_EQ(m_system_manager.getSystemName(frame), "AutoScreenshot");
}

TEST_F(FrameSystemTest, PassesPipelineValidationInSingletonGroups) {
    const auto a = IRSystem::createSystem<C_VelA>("WriterA", [](C_VelA &) {});
    const auto frame = IRSystem::createFrameSystem("FrameBarrier", []() {});
    const auto b = IRSystem::createSystem<C_VelB>("WriterB", [](C_VelB &) {});
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {a, frame, b});
    EXPECT_NO_THROW(m_system_manager.validateAllPipelineGroups());
}

TEST_F(FrameSystemTest, MultiSystemGroupRejected) {
    // A frame hook's closure can touch anything, so it is a serial barrier
    // even beside a sibling that declares no access of its own.
    const auto frame = IRSystem::createFrameSystem("FrameInGroup", []() {});
    const auto other = IRSystem::createFrameSystem("OtherFrame", []() {});
    m_system_manager.registerPipelineGroups(IRTime::Events::UPDATE, {{frame, other}});
    EXPECT_THROW(m_system_manager.validateAllPipelineGroups(), std::runtime_error);
}

TEST_F(FrameSystemTest, StaticPolicyAcceptsIt) {
    const auto frame = IRSystem::createFrameSystem("FrameStatic", []() {});
    EXPECT_FALSE(m_system_manager.isDerivingSystem(frame));
    EXPECT_TRUE(m_system_manager.isFrameSystem(frame));

    const IRSystem::SystemAccess &access = m_system_manager.getSystemAccess(frame);
    EXPECT_EQ(access.readCount_, 0u);
    EXPECT_EQ(access.writeCount_, 0u);

    const auto ordinary = IRSystem::createSystem<C_VelA>("Ordinary", [](C_VelA &) {});
    EXPECT_FALSE(m_system_manager.isFrameSystem(ordinary));
}

TEST_F(FrameSystemTest, ReplaceSystemBodyRejected) {
    const auto frame = IRSystem::createFrameSystem("FrameNoBody", []() {});
    EXPECT_THROW(
        IRSystem::replaceSystemBody(frame, [](IREntity::ArchetypeNode *) {}),
        std::runtime_error
    );
}

} // namespace
