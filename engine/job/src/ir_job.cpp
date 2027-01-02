#include <irreden/ir_job.hpp>
#include <irreden/job/dispatch_order.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/job/worker_block_queue.hpp>

#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/math/random.hpp>

#include <TaskScheduler.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace IRJob {

namespace detail {
// Forward decl — defined in job_manager.cpp. The free functions need
// to call `registerSelf` from each task entry so the worker's
// thread_local state is initialized exactly once per OS thread.
void registerSelf(enki::TaskScheduler &scheduler);

extern thread_local int t_workerId;
extern thread_local bool t_registered;

void assertBlockWithinBound([[maybe_unused]] std::size_t end, [[maybe_unused]] std::size_t slots) {
    IR_ASSERT(end <= slots, "WorkerBlockQueue took more entries than its population bound");
}
} // namespace detail

namespace {

thread_local detail::DispatchOrder t_dispatchOrder{};
thread_local bool t_insideDispatch = false;
std::atomic<std::uint64_t> g_dispatchSequence{0};

/// Spans one dispatch and its join. A dispatch entered from a body, such as
/// a serial fallback reached on a worker, keeps the outer position and leaves
/// the counter alone: its work runs in place there.
class DispatchScope {
  public:
    DispatchScope()
        : m_nested(t_insideDispatch)
        , m_sequence(m_nested ? t_dispatchOrder.sequence_ : ++g_dispatchSequence) {}
    ~DispatchScope() {
        if (!m_nested) {
            t_dispatchOrder = {++g_dispatchSequence, 0};
        }
    }
    DispatchScope(const DispatchScope &) = delete;
    DispatchScope &operator=(const DispatchScope &) = delete;
    bool nested() const {
        return m_nested;
    }
    std::uint64_t sequence() const {
        return m_sequence;
    }

  private:
    bool m_nested;
    std::uint64_t m_sequence;
};

/// Gives the calling thread the position of one chunk while its body runs.
/// Restores the previous state on unwind, so a throwing body leaves the
/// thread outside the dispatch.
class BodyScope {
  public:
    BodyScope(std::uint64_t sequence, std::uint32_t begin)
        : m_order(t_dispatchOrder)
        , m_inside(t_insideDispatch) {
        t_dispatchOrder = {sequence, begin};
        t_insideDispatch = true;
    }
    ~BodyScope() {
        t_dispatchOrder = m_order;
        t_insideDispatch = m_inside;
    }
    BodyScope(const BodyScope &) = delete;
    BodyScope &operator=(const BodyScope &) = delete;

  private:
    detail::DispatchOrder m_order;
    bool m_inside;
};

/// Runs `fn` on the calling thread as a dispatch of one chunk.
template <typename Fn> void runInline(const Fn &fn) {
    const DispatchScope dispatch;
    if (dispatch.nested()) {
        fn();
        return;
    }
    const BodyScope body{dispatch.sequence(), 0};
    fn();
}

/// True when a dispatch can actually fan out: a manager exists and it
/// owns worker threads. The two "no" cases are a null manager (unit
/// tests, startup-error paths) and inline-serial mode (`--worker-threads
/// 0`), and every dispatch entry point treats them identically.
bool hasWorkerPool() {
    return g_jobManager != nullptr && !g_jobManager->isInlineSerial();
}

} // namespace

namespace detail {
DispatchOrder currentDispatchOrder() {
    return t_dispatchOrder;
}
bool isInsideDispatch() {
    return t_insideDispatch;
}
} // namespace detail

void parallelFor(
    int begin, int end, int grainSize, const std::function<void(int rangeBegin, int rangeEnd)> &fn
) {
    IR_ASSERT(g_jobManager != nullptr, "IRJob::parallelFor: no active JobManager");
    IR_ASSERT(
        g_jobManager->isMainThread(),
        "IRJob::parallelFor: must be called from the main thread; nested worker dispatch is not "
        "supported in T-221"
    );
    if (begin >= end) {
        return;
    }
    if (g_jobManager->isInlineSerial()) {
        // No pool: the whole range is one chunk on the calling thread.
        runInline([&] { fn(begin, end); });
        return;
    }
    const int range = end - begin;
    const uint32_t grain = static_cast<uint32_t>(IRMath::max(1, grainSize));

    enki::TaskScheduler &scheduler = g_jobManager->scheduler();

    // Capture `fn` by reference — `parallelFor` is blocking, so the
    // caller's std::function outlives the task. begin/end go in by
    // value (cheap).
    const DispatchScope dispatch;
    enki::TaskSet task(
        static_cast<uint32_t>(range),
        [&fn,
         begin,
         sequence = dispatch.sequence()](enki::TaskSetPartition r, uint32_t /*threadnum*/) {
            // r.start / r.end are offsets into [0, range); shift back
            // into the caller's coordinate space.
            detail::registerSelf(g_jobManager->scheduler());
            const BodyScope body{sequence, r.start};
            fn(begin + static_cast<int>(r.start), begin + static_cast<int>(r.end));
        }
    );
    task.m_MinRange = grain;
    scheduler.AddTaskSetToPipe(&task);
    scheduler.WaitforTask(&task);
}

void parallelForAutoGrain(
    int totalItems, const std::function<void(int begin, int end)> &fn, const ParallelTuning &tuning
) {
    if (totalItems <= 0) {
        return;
    }
    // Serial when there's no pool, the pool is inline-serial, or the
    // work-set is too small to amortize dispatch overhead. Runs on the
    // calling (main) thread — matches the contract `parallelChunks` and
    // PROPAGATE_TRANSFORM use.
    const bool runParallel = hasWorkerPool() && totalItems >= tuning.minItemsToParallelize_;
    if (!runParallel) {
        runInline([&] { fn(0, totalItems); });
        return;
    }

    // Aim for ~tasksPerWorker_ tasks per worker, floored at minChunk_ rows,
    // and let enkiTS partition [0, totalItems) at that grain.
    const int workers = IRMath::max(1, workerCount());
    const int targetTasks = IRMath::max(1, workers * tuning.tasksPerWorker_);
    const int chunkRows = IRMath::max(
        tuning.minChunk_,
        static_cast<int>((static_cast<int64_t>(totalItems) + targetTasks - 1) / targetTasks)
    );
    parallelFor(0, totalItems, chunkRows, fn);
}

void parallelChunks(
    std::span<const int> nodeLengths,
    std::vector<RowChunk> &scratch,
    const std::function<void(int nodeIndex, int rowBegin, int rowEnd)> &fn,
    const ParallelTuning &tuning
) {
    const int n = static_cast<int>(nodeLengths.size());
    if (n == 0) {
        return;
    }

    int64_t totalRows = 0;
    for (int len : nodeLengths) {
        totalRows += len;
    }

    // Parallelize on either threshold: many nodes (the inter-node path)
    // OR enough total rows (the intra-node path — a single large node
    // still fans out). Below both, the level composes serially.
    const bool runParallel =
        hasWorkerPool() && (n >= tuning.minNodes_ || totalRows >= tuning.minItemsToParallelize_);

    if (!runParallel) {
        runInline([&] {
            for (int i = 0; i < n; ++i) {
                fn(i, 0, nodeLengths[i]);
            }
        });
        return;
    }

    const int workers = IRMath::max(1, workerCount());
    const int targetTasks = IRMath::max(1, workers * tuning.tasksPerWorker_);
    // Chunk size derived from total work: nodes below it stay whole
    // (preserving node-granularity for many-small-node levels); larger
    // nodes split into several row-range chunks so one dominant node
    // fans out across workers.
    const int chunkRows = IRMath::max(
        tuning.minChunk_,
        static_cast<int>((totalRows + targetTasks - 1) / targetTasks)
    );

    scratch.clear();
    for (int i = 0; i < n; ++i) {
        const int len = nodeLengths[i];
        for (int rowBegin = 0; rowBegin < len; rowBegin += chunkRows) {
            scratch.push_back({i, rowBegin, IRMath::min(rowBegin + chunkRows, len)});
        }
    }

    const int numChunks = static_cast<int>(scratch.size());
    const int chunkGrain = IRMath::max(1, (numChunks + targetTasks - 1) / targetTasks);
    parallelFor(0, numChunks, chunkGrain, [&scratch, &fn](int chunkBegin, int chunkEnd) {
        for (int c = chunkBegin; c < chunkEnd; ++c) {
            const RowChunk &chunk = scratch[c];
            fn(chunk.nodeIndex_, chunk.rowBegin_, chunk.rowEnd_);
        }
    });
}

void run(std::string_view name, const std::function<void()> &fn) {
    IR_ASSERT(g_jobManager != nullptr, "IRJob::run: no active JobManager");
    IR_ASSERT(g_jobManager->isMainThread(), "IRJob::run: must be called from the main thread");
    if (g_jobManager->isInlineSerial()) {
        // Same profiler label as the pooled path, so a profile report is
        // comparable across the worker-count axis.
        const std::string label(name);
        IR_PROFILE_BLOCK(label.c_str(), IR_PROFILER_COLOR_SYSTEMS);
        runInline(fn);
        return;
    }
    enki::TaskScheduler &scheduler = g_jobManager->scheduler();

    // Capture name by value (small string copy is cheap; the task
    // outlives this stack frame only briefly under WaitforTask, but
    // copying keeps the semantics simple).
    std::string label(name);
    const DispatchScope dispatch;
    enki::TaskSet task(
        1u,
        [&fn,
         sequence = dispatch.sequence(),
         label = std::move(label)](enki::TaskSetPartition, uint32_t /*threadnum*/) {
            detail::registerSelf(g_jobManager->scheduler());
            IR_PROFILE_BLOCK(label.c_str(), IR_PROFILER_COLOR_SYSTEMS);
            const BodyScope body{sequence, 0};
            fn();
        }
    );
    task.m_MinRange = 1;
    scheduler.AddTaskSetToPipe(&task);
    scheduler.WaitforTask(&task);
}

void pinTo(int workerId, const std::function<void()> &fn) {
    IR_ASSERT(g_jobManager != nullptr, "IRJob::pinTo: no active JobManager");
    IR_ASSERT(g_jobManager->isMainThread(), "IRJob::pinTo: must be called from the main thread");
    IR_ASSERT(
        workerId >= 1 && workerId <= g_jobManager->workerCount(),
        "IRJob::pinTo: workerId out of range [1, workerCount()]"
    );
    enki::TaskScheduler &scheduler = g_jobManager->scheduler();

    const DispatchScope dispatch;
    enki::LambdaPinnedTask task(
        static_cast<uint32_t>(workerId),
        [&fn, sequence = dispatch.sequence()]() {
            detail::registerSelf(g_jobManager->scheduler());
            const BodyScope body{sequence, 0};
            fn();
        }
    );
    scheduler.AddPinnedTask(&task);
    scheduler.WaitforTask(&task);
}

bool isMainThread() {
    if (g_jobManager == nullptr) {
        // No pool exists — the calling thread IS the only thread,
        // and treating it as main matches the contract: callers
        // gating asserts on this should pass without a pool.
        return true;
    }
    return g_jobManager->isMainThread();
}

int workerId() {
    if (g_jobManager == nullptr) {
        return 0;
    }
    return g_jobManager->workerId();
}

int workerCount() {
    if (g_jobManager == nullptr) {
        return 0;
    }
    return g_jobManager->workerCount();
}

std::mt19937 &workerRng() {
    // Forwarder so existing callers keep working; the per-thread RNG
    // storage now lives in `engine/math/` (`IRMath::threadRng`) so
    // `IRMath::random*` callers share the same mt19937 state.
    return IRMath::threadRng();
}

} // namespace IRJob
