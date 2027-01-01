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

The guarded rounds are still being taken.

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

4. Check the records: `python3 scripts/perf/capture_evidence.py docs/perf/build-time`.

Base runs are taken again for every comparison. The baseline above shows the
size of things; it is not a base side, because the commit and the day differ.

A hold closes the fleet's dispatch while it lasts, so the plan for a capture
states its expected minutes
([Timing captures](../agents/VALIDATION-PERF.md#timing-captures)). The script
waits when the quiet budget is spent or a hold is refused, and it times a
breached run again. Without `--quiet-guard` it takes only CPU slots and marks
the record `DIAGNOSTIC`; do that once first when a scenario might outlast one
hold (1,200 s).
