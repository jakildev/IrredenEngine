## Irreden Engine: enkiTS

### Details:
-   **Found in modules:** IRJob
-   **Package type:** Static library
-   **Precompiled:** No
-   **Version:** v1.12 (SHA `0289cf6ffce86697e1f46cb4eeca1c946bffec71`)
-   **License:** zlib
-   **Url:** https://github.com/dougbinks/enkiTS
-   **Source:** https://github.com/dougbinks/enkiTS
-   **Docs:** https://github.com/dougbinks/enkiTS

### Used For:
-   Lock-free multi-producer multi-consumer task queue with work-stealing scheduler
-   `IRJob::parallelFor` — splits a range across worker threads and blocks until all chunks finish
-   `IRJob::run` — fires a single named task on a worker and blocks
-   `IRJob::pinTo` — pins a task to a specific worker thread by 1-based id

### Build Configuration
-   Fetched at configure time via CMake `FetchContent` from `engine/job/third_party/enkiTS/`.
-   Default is the pinned v1.12 commit `0289cf6f…`, fetched as a SHA256-checked GitHub source archive (no git history in `_deps`).
-   Override at configure time via `-DIR_ENKITS_GIT_REF=<branch-or-tag>`, which shallow-clones that ref instead.
-   Upstream's `enkiTS` target builds under the engine's C++23 standard and exports its public include path; the wrapper aliases it as `enkits`.

### Runtime Notes
-   Worker count comes from `WorldConfig::worker_thread_count`, overridable per run with `--worker-threads` (`-1` = auto: `max(1, hardware_concurrency() - 2)`, capped to P-core count on Apple Silicon).
-   `worker_thread_count = 0` is inline-serial: no `TaskScheduler` is constructed at all (the library documents `numTaskThreadsToCreate` as "must be > 0"), and every `IRJob` dispatch runs on the calling thread.
-   Workers register an easy_profiler thread name (`ir-worker-N`) on first task entry.

### Future Use:
