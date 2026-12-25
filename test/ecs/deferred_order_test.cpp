#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/system/system_manager.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using IREntity::EntityId;

constexpr int kRows = 8192;
constexpr int kGrain = 256;

struct OrderRow {
    int n_ = 0;
};
struct OrderMark {
    int v_ = 0;
};
template <int K> struct OrderTag {
    int v_ = 0;
};

std::function<void(int, int)> overRange(const std::function<void(int)> &body) {
    return [&body](int begin, int end) {
        for (int i = begin; i < end; ++i) {
            body(i);
        }
    };
}

class DeferredOrderTest : public ::testing::TestWithParam<int> {
  protected:
    void SetUp() override {
        m_entities = std::make_unique<IREntity::EntityManager>();
        m_jobs = std::make_unique<IRJob::JobManager>(GetParam());
        m_systems = std::make_unique<IRSystem::SystemManager>();
        m_entities->resizeWorkerStaging(static_cast<std::size_t>(m_jobs->workerCount() + 1));
        m_entities->getComponentType<OrderRow>();
        m_entities->getComponentType<OrderMark>();
    }
    void TearDown() override {
        m_systems.reset();
        m_entities.reset();
        m_jobs.reset();
    }

    static std::vector<int> serial(int count) {
        std::vector<int> expected(static_cast<std::size_t>(count));
        std::iota(expected.begin(), expected.end(), 0);
        return expected;
    }
    static void eachRow(const std::function<void(int)> &body) {
        IRJob::parallelFor(0, kRows, kGrain, overRange(body));
    }
    static std::vector<int> rowOrder() {
        std::vector<int> order;
        IREntity::forEachComponent<OrderRow>([&](OrderRow &row) { order.push_back(row.n_); });
        return order;
    }
    std::vector<int> notes() {
        std::vector<EntityId> taken;
        m_entities->takeEntityNotes(taken);
        return {taken.begin(), taken.end()};
    }
    bool placed(EntityId id) {
        const auto *record = m_entities->findRecord(id);
        return record != nullptr && record->archetypeNode != nullptr;
    }

    template <typename... Extra> std::vector<EntityId> makeRows(const Extra &...extra) {
        std::vector<EntityId> ids;
        for (int i = 0; i < kRows; ++i) {
            ids.push_back(IREntity::createEntity(OrderRow{i}, extra...));
        }
        return ids;
    }
    // Runs `body(id, row)` over every row from a system registered PARALLEL_FOR.
    template <typename Body> void runParallelSystem(Body body) {
        const IRSystem::SystemId system = IRSystem::createSystem<OrderRow, IRSystem::ParallelSafe>(
            "DeferredOrder",
            [body](EntityId &id, OrderRow &row) { body(id, row); },
            nullptr,
            nullptr,
            {},
            nullptr,
            IRSystem::Concurrency::PARALLEL_FOR,
            kGrain
        );
        m_systems->registerPipeline(IRTime::Events::UPDATE, {system});
        m_systems->executePipeline(IRTime::Events::UPDATE);
    }

    std::unique_ptr<IREntity::EntityManager> m_entities;
    std::unique_ptr<IRJob::JobManager> m_jobs;
    std::unique_ptr<IRSystem::SystemManager> m_systems;
};

// One way into a dispatch: `dispatch_` calls the body once for each of
// `items_` indices.
struct Entry {
    const char *name_;
    int items_;
    // `pinTo` has no valid target without a worker.
    bool needsWorker_;
    // Below the fan-out threshold, so the body runs in place at any count.
    bool inlineAtAnyCount_;
    std::function<void(int, const std::function<void(int)> &)> dispatch_;
};

void runGrained(int count, const std::function<void(int)> &body) {
    IRJob::parallelFor(0, count, kGrain, overRange(body));
}

void runAutoGrained(int count, const std::function<void(int)> &body) {
    IRJob::parallelForAutoGrain(count, overRange(body));
}

void runTwoNodes(int count, const std::function<void(int)> &body) {
    const std::vector<int> lengths = {count / 4, count - count / 4};
    std::vector<IRJob::RowChunk> scratch;
    IRJob::parallelChunks(lengths, scratch, [&](int node, int begin, int end) {
        const int nodeBegin = node == 0 ? 0 : lengths[0];
        overRange(body)(nodeBegin + begin, nodeBegin + end);
    });
}

void runNamed(int, const std::function<void(int)> &body) {
    IRJob::run("DeferredOrder", [&body] { body(0); });
}

void runPinned(int, const std::function<void(int)> &body) {
    IRJob::pinTo(1, [&body] { body(0); });
}

const std::vector<Entry> &entries() {
    static const std::vector<Entry> kEntries = {
        {"parallelFor", kRows, false, false, runGrained},
        {"parallelForAutoGrain", 65536, false, false, runAutoGrained},
        {"parallelForAutoGrain fallback", 64, false, true, runAutoGrained},
        {"parallelChunks", 65536, false, false, runTwoNodes},
        {"parallelChunks fallback", 64, false, true, runTwoNodes},
        {"run", 1, false, false, runNamed},
        {"pinTo", 1, true, false, runPinned},
    };
    return kEntries;
}

} // namespace

TEST_P(DeferredOrderTest, SetFromParallelSystem) {
    makeRows();
    runParallelSystem([this](EntityId id, OrderRow &row) {
        m_entities->setComponentDeferred(id, OrderMark{row.n_});
    });
    EXPECT_EQ(rowOrder(), serial(kRows));
}

TEST_P(DeferredOrderTest, RemoveFromParallelSystem) {
    makeRows(OrderMark{});
    runParallelSystem([this](EntityId id, OrderRow &) {
        m_entities->removeComponentDeferred<OrderMark>(id);
    });
    // One group is applied from its last row to its first.
    std::vector<int> expected = serial(kRows);
    std::reverse(expected.begin(), expected.end());
    EXPECT_EQ(rowOrder(), expected);
}

TEST_P(DeferredOrderTest, DestroyFromParallelSystem) {
    makeRows();
    std::vector<int> destroyed;
    m_entities->registerPreDestroyHook([&](EntityId id) {
        destroyed.push_back(IREntity::getComponent<OrderRow>(id).n_);
    });
    runParallelSystem([this](EntityId id, OrderRow &row) {
        if (row.n_ % 5 == 0) {
            m_entities->markEntityForDeletion(id);
        }
    });
    m_entities->destroyMarkedEntities();
    std::vector<int> expected;
    std::vector<int> rows = serial(kRows);
    for (int n = 0; n < kRows; n += 5) {
        expected.push_back(n);
        const auto hole = std::find(rows.begin(), rows.end(), n);
        *hole = rows.back();
        rows.pop_back();
    }
    EXPECT_EQ(destroyed, expected);
    EXPECT_EQ(rowOrder(), rows);
}

template <int... K> static EntityId taggedRow(int i, std::integer_sequence<int, K...>) {
    EntityId id = IREntity::kNullEntity;
    ((i % static_cast<int>(sizeof...(K)) == K
          ? void(id = IREntity::createEntity(OrderRow{i}, OrderMark{}, OrderTag<K>{}))
          : void()),
     ...);
    return id;
}

TEST_P(DeferredOrderTest, RemoveAcrossSixteenArchetypes) {
    constexpr int kTags = 16;
    std::vector<EntityId> ids;
    for (int i = 0; i < kRows; ++i) {
        ids.push_back(taggedRow(i, std::make_integer_sequence<int, kTags>{}));
    }
    eachRow([&](int i) { m_entities->removeComponentDeferred<OrderMark>(ids[i]); });
    m_entities->flushStructuralChanges();
    std::vector<int> expected;
    for (int tag = 0; tag < kTags; ++tag) {
        for (int i = kRows - kTags + tag; i >= 0; i -= kTags) {
            expected.push_back(i);
        }
    }
    EXPECT_EQ(rowOrder(), expected);
}

TEST_P(DeferredOrderTest, CreateInsideDispatch) {
    eachRow([](int i) { IREntity::createEntity(OrderRow{i}); });
    EXPECT_TRUE(rowOrder().empty());
    m_entities->flushStructuralChanges();
    EXPECT_EQ(rowOrder(), serial(kRows));
}

TEST_P(DeferredOrderTest, EqualDepthTreeMarks) {
    const std::vector<EntityId> ids = makeRows();
    std::vector<int> destroyed;
    m_entities->registerPreDestroyHook([&](EntityId id) {
        destroyed.push_back(IREntity::getComponent<OrderRow>(id).n_);
    });
    eachRow([&](int i) { m_entities->markTreeForDeletion(ids[i]); });
    m_entities->destroyMarkedEntities();
    EXPECT_EQ(destroyed, serial(kRows));
}

TEST_P(DeferredOrderTest, HookMarksDrainInTheSameCall) {
    const std::vector<EntityId> dying = makeRows();
    std::vector<EntityId> peers;
    for (int i = 0; i < kRows; ++i) {
        peers.push_back(IREntity::createEntity(OrderMark{i}));
    }
    int stillMarked = 0;
    m_entities->registerPreDestroyHook([&](EntityId id) {
        const auto row = IREntity::getComponentOptional<OrderRow>(id);
        if (!row.has_value()) {
            return;
        }
        const int n = (*row)->n_;
        stillMarked += m_entities->isMarkedForDeletion(dying[kRows - 1]) ? 1 : 0;
        EntityId peer = peers[n];
        m_entities->markEntityForDeletion(peer);
    });
    eachRow([&](int i) {
        EntityId id = dying[i];
        m_entities->markEntityForDeletion(id);
    });
    m_entities->destroyMarkedEntities();
    EXPECT_EQ(stillMarked, kRows);
    EXPECT_EQ(
        std::count_if(
            peers.begin(),
            peers.end(),
            [&](EntityId id) { return m_entities->entityExists(id); }
        ),
        0
    );
}

TEST_P(DeferredOrderTest, NotesKeepSerialOrderThroughEveryEntry) {
    for (const Entry &entry : entries()) {
        if (entry.needsWorker_ && IRJob::workerCount() == 0) {
            continue;
        }
        SCOPED_TRACE(entry.name_);
        // Two dispatches with main-thread notes before, between and after.
        const int span = entry.items_ + 1;
        m_entities->stageEntityNote(0);
        entry.dispatch_(entry.items_, [&](int i) {
            m_entities->stageEntityNote(static_cast<EntityId>(1 + i));
        });
        m_entities->stageEntityNote(static_cast<EntityId>(span));
        entry.dispatch_(entry.items_, [&](int i) {
            m_entities->stageEntityNote(static_cast<EntityId>(span + 1 + i));
        });
        m_entities->stageEntityNote(static_cast<EntityId>(2 * span));
        EXPECT_TRUE(notes() == serial(2 * span + 1));
    }
}

TEST_P(DeferredOrderTest, CreateStagesInsideEveryEntryAndPlacesAfterIt) {
    for (const Entry &entry : entries()) {
        if (entry.needsWorker_ && IRJob::workerCount() == 0) {
            continue;
        }
        SCOPED_TRACE(entry.name_);
        std::vector<EntityId> ids(static_cast<std::size_t>(entry.items_));
        entry.dispatch_(entry.items_, [&](int i) {
            if (i % 64 == 0) {
                ids[i] = IREntity::createEntity(OrderRow{i});
            }
        });
        int placedEarly = 0;
        for (std::size_t i = 0; i < ids.size(); i += 64) {
            placedEarly += placed(ids[i]) ? 1 : 0;
        }
        EXPECT_EQ(placedEarly, 0);
        EXPECT_TRUE(placed(IREntity::createEntity(OrderRow{-1})));
        m_entities->flushStructuralChanges();
        EXPECT_TRUE(placed(ids[0]));
    }
}

TEST_P(DeferredOrderTest, FallbackInsideABodyKeepsItsPlace) {
    eachRow([&](int i) {
        const EntityId base = static_cast<EntityId>(3 * i);
        m_entities->stageEntityNote(base);
        IRJob::parallelForAutoGrain(1, [&](int, int) { m_entities->stageEntityNote(base + 1); });
        m_entities->stageEntityNote(base + 2);
    });
    EXPECT_TRUE(notes() == serial(3 * kRows));
}

TEST_P(DeferredOrderTest, ThrowLeavesTheDispatch) {
    for (const Entry &entry : entries()) {
        // A body that throws on a worker ends the process, so only entries
        // that run in place can be driven.
        const bool inPlace = entry.inlineAtAnyCount_ || IRJob::workerCount() == 0;
        if (!inPlace || entry.needsWorker_) {
            continue;
        }
        SCOPED_TRACE(entry.name_);
        bool stagedInside = false;
        EXPECT_THROW(
            entry.dispatch_(
                entry.items_,
                [&](int) {
                    stagedInside = !placed(IREntity::createEntity(OrderRow{0}));
                    throw std::runtime_error("body");
                }
            ),
            std::runtime_error
        );
        EXPECT_TRUE(stagedInside);
        EXPECT_TRUE(placed(IREntity::createEntity(OrderRow{1})));
        m_entities->flushStructuralChanges();
    }
}

TEST_P(DeferredOrderTest, FlushCostReading) {
    constexpr int kFlushes = 21;
    std::vector<double> millis;
    for (int flush = 0; flush < kFlushes; ++flush) {
        const std::vector<EntityId> ids = makeRows();
        eachRow([&](int i) { m_entities->setComponentDeferred(ids[i], OrderMark{i}); });
        const auto start = std::chrono::steady_clock::now();
        m_entities->flushStructuralChanges();
        millis.push_back(
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count()
        );
    }
    std::sort(millis.begin(), millis.end());
    std::printf(
        "flushStructuralChanges workers=%d sets=%d median_ms=%.3f\n",
        IRJob::workerCount(),
        kRows,
        millis[kFlushes / 2]
    );
    int marked = 0;
    IREntity::forEachComponent<OrderMark>([&](OrderMark &) { ++marked; });
    EXPECT_EQ(marked, kFlushes * kRows);
}

INSTANTIATE_TEST_SUITE_P(
    Workers, DeferredOrderTest, ::testing::Values(0, 1, 2, -1), [](const auto &info) {
        return info.param < 0 ? std::string("Default") : std::to_string(info.param);
    }
);
