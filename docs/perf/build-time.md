# Build time: how long the engine takes to build

The readings every later build change is compared against, and the steps for
adding a comparison. `scripts/perf/build_time.py` takes them: it builds a
scratch worktree of one commit, so nothing in the caller's tree is reused or
changed, and times one scenario per benchmark hold.

| Scenario | What is timed |
|---|---|
| `configure` | `cmake --preset` on an empty tree. It fetches every dependency over the network, so it varies with the network |
| `full` | `cmake --build --target IrredenEngineTest` right after `configure`: every object, every archive and the link |
| `noop` | the same build command with nothing changed |
| `relink` | the same command with the test executable removed |
| `leaf` | the same command after a code edit to `test/render/utf8_test.cpp`, which is compiled into one object |
| `header` | the same command after a code edit to `engine/math/include/irreden/ir_math.hpp` |

A fresh worktree pays `configure` plus `full`.

"Wall" is the cmake call alone. "CPU" is user plus system time of every process
in the build, so it moves less than wall time does when something else uses the
machine. Both are in seconds. Two values in a cell are round 1 and round 2.

## macOS authoring host

| | |
|---|---|
| Host | `darwin-arm64-m4-max-m4-max`: Apple M4 Max, 14 cores, 36 GB |
| Commit | `d86505ca1` |
| Build | preset `macos-debug`, Unix Makefiles, `-j13` (the slots a benchmark hold takes), `IRREDEN_DEBUG_INFO=LINES`, no compiler launcher |
| Tools | Apple clang version 21.0.0 (clang-2100.1.1.101), cmake version 4.3.1 |
| Runs | label `baseline`, two per scenario, each `GUARDED`. Record: [`baseline/manifest.json`](build-time/darwin-arm64-m4-max-m4-max/baseline/manifest.json) |

| Scenario | Wall s | CPU s | Objects rebuilt | Largest process |
|---|---|---|---|---|
| `configure` | 50.1 / 41.6 | 21.2 / 22.0 | 0 | 0.10 GiB |
| `full` | 250.2 / 287.6 | 2087.8 / 2168.2 | 714 | 2.76 GiB |
| `noop` | 3.9 / 4.2 | 5.8 / 6.0 | 0 | 0.23 GiB |
| `relink` | 8.7 / 11.2 | 9.8 / 13.3 | 0 | 0.68 GiB |
| `leaf` | 9.2 / 11.2 | 10.3 / 12.8 | 1 | 0.68 GiB |
| `header` | 270.5 / 226.5 | 1994.8 / 1741.0 | 460 | 2.76 GiB |

The two `full` runs differ by 15% and the two `header` runs by 19%, on one commit and
a quiet machine. A change that saves less than that may not show under the rule
below.

One more `full` run took 292 s and is not in the table: another session woke
during its hold. It is under `set_aside` in the record.

These runs had the machine to themselves. A worktree that builds beside other
sessions gets fewer jobs and takes longer.

### Sharing ccache across macOS worktrees

Commit `7481bd0d1` used the same host, preset, generator, compiler and debug
level as above, with ccache 4.14.4. **No guarded timing is available yet.**
The [cold build](build-time/darwin-arm64-m4-max-m4-max/cache-cold.rejected-1/manifest.json)
finished during a quiet-window breach. The host refused the next hold.

Starting from an empty directory, `ccache --print-stats` reported 221,400 KiB
after 633 misses. The 5 GiB limit fits about 23 builds of that size,
leaving room for other configurations and revisions. The cleanup counter
read zero after the cold build and after the edit checks.

The following counts come from **untimed** builds in fresh worktrees using
that cache. Each build had its own `CCACHE_STATSLOG`. Object counts compare
modification times before and after each edit.

| Check | Result |
|---|---|
| Full build in a second worktree | 633 cacheable calls, 586 direct hits, 9 preprocessed hits and 38 misses |
| Edit `utf8_test.cpp` after a warm build | 1 object rebuilt, 1 miss |
| Edit `ir_math.hpp` | 460 objects rebuilt, matching the [cache-off check](build-time/darwin-arm64-m4-max-m4-max/cache-off-header/manifest.json) at the same commit |
| Change `IRREDEN_DEBUG_OPT` to `-O2` | 534 misses, zero hits |
| Substitute Homebrew clang++ 22.1.1 for Apple clang++ on `utf8_test.cpp` | 1 miss, zero hits |

All 38 misses in the second worktree listed `test_paths.hpp` in their
dependency files. The header embeds absolute fixture paths. The misses were
in `test/render` (25), `script` (8), `catalog` (2), `editors` (2) and `asset` (1).

For a guarded pair, export a fresh `CCACHE_DIR=$(mktemp -d)` outside the
repository. Run `full` twice at the same commit with labels `cache-cold` and
`cache-warm`, keeping that directory for the second run. Use `--attempts 1`
on the cold run and start with a new empty directory after a breach. Even
a rejected build populates the cache. Each record's `ccache` counters cover
only the timed command, excluding the preparation build for `leaf` or `header`.

## Linux, hosted CI

There is no Linux authoring host, so this is read from the `linux-build` job of
`engine-tests.yml` and not from the script. It is a single run on a shared
runner. It does not compare with the table above: the runner, the compiler and
the compiler cache all differ.

| | |
|---|---|
| Run | [53069865085](https://github.com/jakildev/IrredenEngine/actions/runs/53069865085), a push to master |
| Commit | `d86505ca1`, the commit measured on the authoring host |
| Build | preset `linux-debug`, gcc 13, `--parallel 2` on a 4-core runner, `ccache` as the compiler launcher |
| "Build tests" step, elapsed | 14 min 25 s (1,392 s user and 88 s system) |
| Cache hit rate | 464 of 608 calls, 76.3% |

The cache report comes at the end of the job, so its 608 calls include the
`IRShapeDebug` and OpenGL check builds that follow the timed step.

## Where the time goes, file by file

A diagnostic, not a timing: one unguarded build at `-j6` with clang's
`-ftime-trace` on, of the same commit. Use it to choose what to look at, never
as a before or after reading. The top 40 of each list are in
[`ranking/manifest.json`](build-time/darwin-arm64-m4-max-m4-max/ranking/manifest.json).

616 sources took 1,891 s of compiler time in all. The slowest:

| Source | Seconds |
|---|---|
| `engine/script/src/lua_script.cpp` | 41.5 |
| `engine/script/src/lua_creation_host.cpp` | 26.3 |
| `engine/world/src/world_default_registry.cpp` | 21.2 |
| `test/script/lua_system_codegen_test.cpp` | 20.9 |
| `test/editors/voxel_editor/lua_editor_session_bindings_test.cpp` | 16.3 |
| `test/script/prefab_api_test.cpp` | 15.8 |
| `test/update/collision_response_test.cpp` | 15.4 |
| `test/ecs/static_resident_world_test.cpp` | 14.8 |
| `test/script/lua_collision_bindings_test.cpp` | 14.4 |
| `test/script/lua_column_field_test.cpp` | 13.9 |
| `test/update/collision_cadence_class_test.cpp` | 13.3 |
| `test/render/pipeline_suite_test.cpp` | 12.9 |

Headers by seconds summed over every source that reads them. A header's seconds
include the headers it includes, so the rows overlap and do not add up.

| Header | Seconds, all sources | Sources |
|---|---|---|
| `_deps/googletest-src/googletest/include/gtest/gtest.h` | 203 | 417 |
| `engine/entity/include/irreden/ir_entity.hpp` | 140 | 339 |
| `engine/script/include/irreden/script/lua_script.hpp` | 115 | 114 |
| `engine/entity/include/irreden/entity/entity_manager.hpp` | 104 | 339 |
| `<toolchain>/usr/include/c++/v1/ostream` | 95 | 457 |
| `engine/math/include/irreden/ir_math.hpp` | 78 | 460 |
| `engine/profile/include/irreden/ir_profile.hpp` | 76 | 404 |
| `engine/script/include/irreden/script/lua_archetype_view.hpp` | 71 | 115 |
| `engine/script/include/irreden/script/lua_component_data.hpp` | 69 | 115 |
| `engine/profile/include/irreden/profile/logger_spd.hpp` | 66 | 405 |
| `_deps/glm-src/glm/glm.hpp` | 61 | 462 |
| `engine/math/include/irreden/math/ir_math_types.hpp` | 60 | 456 |
| `_deps/spdlog-src/include/spdlog/spdlog.h` | 53 | 407 |
| `<toolchain>/usr/include/c++/v1/__ostream/basic_ostream.h` | 49 | 541 |
| `_deps/spdlog-src/include/spdlog/common.h` | 44 | 411 |

## How to add a comparison

A change is measured on one host, as base, head, base, head, each run under the
quiet guard. Base and head are the same commit apart from the change. **A change
improves a scenario only when both head runs are below both base runs.** There
is no percentage threshold. Anything else is "not improved", and that verdict is
recorded here too.

1. Commit the change, so each side is a commit. A change that is only a
   configure argument needs one commit and `--cmake-arg=<arg>` on the head side.
2. Alternate the two labels, one round at a time:

   ```bash
   T="python3 scripts/perf/build_time.py --quiet-guard --output docs/perf/build-time"
   $T --label <change>-base --ref <base>
   $T --label <change>-head --ref <head>
   $T --label <change>-base --ref <base>
   $T --label <change>-head --ref <head>
   ```

   `--scenario <name>` (repeatable) limits a round to the scenarios the change
   can affect. Run `scripts/perf/build_time.py --help` for the rest.
3. Print the table, with its verdict column, and add it to this page under a
   heading that names the change:

   ```bash
   python3 scripts/perf/build_time.py --table <base-label-dir> <head-label-dir>
   ```

   It refuses a side that is `DIAGNOSTIC` or holds an unguarded run, and two
   sides that differ in host or `-j`.

4. Check the records: `python3 scripts/perf/capture_evidence.py docs/perf/build-time`.

Base runs are taken again for every comparison. The baseline above shows the
size of things; it is not a base side, because the commit and the day differ.

A hold closes the fleet's dispatch while it lasts, so the plan for a capture
states its expected minutes
([Timing captures](../agents/VALIDATION-PERF.md#timing-captures)). The script
waits when the quiet budget is spent or a hold is refused, and it times a
breached run again. Without `--quiet-guard` it takes only CPU slots and marks
the record `DIAGNOSTIC`; do that once first, under a label of its own, when a
scenario might outlast one hold (1,200 s).
