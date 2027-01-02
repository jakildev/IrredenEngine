#include "common/allocation_counter.hpp"

#include <gtest/gtest.h>

#include <irreden/ir_job.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/job/worker_block_queue.hpp>

#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

namespace {

using Queue = IRJob::WorkerBlockQueue<int>;

// Every pushed entry drains exactly once, across block boundaries and across
// executors whose current blocks end partly filled.
TEST(WorkerBlockQueueTest, ParallelPushesDrainExactlyOnce) {
    auto jobs = std::make_unique<IRJob::JobManager>(3);
    constexpr int kCount = 10007;
    Queue queue;
    queue.reset(kCount);
    IRJob::parallelFor(0, kCount, 97, [&queue](int rangeBegin, int rangeEnd) {
        for (int i = rangeBegin; i < rangeEnd; ++i) {
            queue.push(i);
        }
    });

    std::vector<int> seen(kCount, 0);
    queue.forEach([&seen](int value) { ++seen[static_cast<std::size_t>(value)]; });
    for (int i = 0; i < kCount; ++i) {
        ASSERT_EQ(seen[static_cast<std::size_t>(i)], 1) << "entry " << i;
    }
    EXPECT_EQ(queue.size(), static_cast<std::size_t>(kCount));
}

// A pushed-into subset of a population leaves the unfilled tails of each
// executor's last block out of the drain.
TEST(WorkerBlockQueueTest, PartialBlocksDrainOnlyTheirFilledPrefix) {
    auto jobs = std::make_unique<IRJob::JobManager>(3);
    constexpr int kCount = 4096;
    Queue queue;
    queue.reset(kCount);
    IRJob::parallelFor(0, kCount, 64, [&queue](int rangeBegin, int rangeEnd) {
        for (int i = rangeBegin; i < rangeEnd; ++i) {
            if (i % 7 == 0) {
                queue.push(i);
            }
        }
    });

    int drained = 0;
    queue.forEach([&drained](int value) {
        EXPECT_EQ(value % 7, 0);
        ++drained;
    });
    EXPECT_EQ(drained, (kCount + 6) / 7);
}

// `reset` empties the queue; storage is reused, so a smaller frame after a
// larger one drains only its own entries.
TEST(WorkerBlockQueueTest, ResetStartsAnEmptyFrame) {
    Queue queue;
    queue.reset(200);
    for (int i = 0; i < 150; ++i) {
        queue.push(i);
    }
    EXPECT_EQ(queue.size(), 150u);

    queue.reset(200);
    EXPECT_EQ(queue.size(), 0u);
    queue.push(42);
    std::vector<int> drained;
    queue.forEach([&drained](int value) { drained.push_back(value); });
    ASSERT_EQ(drained.size(), 1u);
    EXPECT_EQ(drained[0], 42);
}

std::vector<int> drain(Queue &queue) {
    std::vector<int> drained;
    queue.forEach([&drained](int value) { drained.push_back(value); });
    return drained;
}

// Reservations of any size fit while their sum stays within the population,
// and one executor making them all drains them in push order.
TEST(WorkerBlockQueueTest, ReservationsWithinThePopulationAlwaysFit) {
    for (const int rowEntries : {1, 2, 33, 63, 64, 65, 200}) {
        constexpr int kRows = 300;
        Queue queue;
        queue.reset(static_cast<std::size_t>(kRows * rowEntries));
        const std::size_t capacity = queue.capacity();
        std::vector<int> pushed;
        const IRTest::AllocationCounter allocations;
        std::size_t refused = 0;
        for (int row = 0; row < kRows; ++row) {
            if (!queue.tryReserve(static_cast<std::size_t>(rowEntries))) {
                ++refused;
                continue;
            }
            for (int i = 0; i < rowEntries; ++i) {
                queue.push(row * rowEntries + i);
            }
        }
        EXPECT_EQ(allocations.allocations(), 0u);
        EXPECT_EQ(refused, 0u) << rowEntries;
        EXPECT_EQ(queue.capacity(), capacity);
        for (int i = 0; i < kRows * rowEntries; ++i) {
            pushed.push_back(i);
        }
        EXPECT_EQ(drain(queue), pushed) << rowEntries;
    }
}

// A refused reservation takes nothing: what was pushed still drains, and a
// smaller one still fits.
TEST(WorkerBlockQueueTest, ARefusedReservationTakesNothing) {
    Queue queue;
    queue.reset(0);
    ASSERT_EQ(queue.capacity(), Queue::kBlock);
    ASSERT_TRUE(queue.tryReserve(1));
    queue.push(7);
    EXPECT_FALSE(queue.tryReserve(Queue::kBlock));
    EXPECT_EQ(drain(queue), std::vector<int>{7});
    ASSERT_TRUE(queue.tryReserve(Queue::kBlock - 1));
    for (std::size_t i = 1; i < Queue::kBlock; ++i) {
        queue.push(8);
    }
    EXPECT_EQ(queue.size(), Queue::kBlock);
    EXPECT_FALSE(queue.tryReserve(1));

    queue.reset(0);
    EXPECT_TRUE(queue.tryReserve(Queue::kBlock));
}

// Executors racing for too little room each keep whole rows or nothing, and
// with enough room none is refused.
TEST(WorkerBlockQueueTest, ParallelReservationsKeepWholeRows) {
    auto jobs = std::make_unique<IRJob::JobManager>(3);
    constexpr int kRows = 4000;
    const auto entriesOf = [](int row) { return 1 + row % 90; };
    std::size_t demand = 0;
    for (int row = 0; row < kRows; ++row) {
        demand += static_cast<std::size_t>(entriesOf(row));
    }
    for (const std::size_t population : {demand, demand / 2}) {
        Queue queue;
        queue.reset(population);
        std::vector<char> kept(kRows, 0);
        std::atomic<int> refused{0};
        IRJob::parallelFor(0, kRows, 16, [&](int rangeBegin, int rangeEnd) {
            for (int row = rangeBegin; row < rangeEnd; ++row) {
                if (!queue.tryReserve(static_cast<std::size_t>(entriesOf(row)))) {
                    refused.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                kept[static_cast<std::size_t>(row)] = 1;
                for (int i = 0; i < entriesOf(row); ++i) {
                    queue.push(row);
                }
            }
        });

        std::vector<int> seen(kRows, 0);
        queue.forEach([&seen](int row) { ++seen[static_cast<std::size_t>(row)]; });
        for (int row = 0; row < kRows; ++row) {
            const auto index = static_cast<std::size_t>(row);
            ASSERT_EQ(seen[index], kept[index] != 0 ? entriesOf(row) : 0) << "row " << row;
        }
        EXPECT_EQ(refused.load() > 0, population < demand);
    }
}

} // namespace
