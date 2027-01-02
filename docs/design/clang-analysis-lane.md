# Clang checks for ECS allocations, locking and lifetimes

[Investigation #7044](https://github.com/jakildev/IrredenEngine/issues/7044) · macOS arm64 ·
[measured tree](https://github.com/jakildev/IrredenEngine/commit/aa55934f3490915fffa7c81be9db183cb18458c7)

Keep allocation review in place. Try thread-safety analysis on demand for
audio and video. None of the three checks qualifies for a CI gate.

| Analysis | Decision | Evidence against the predeclared rule | Reopen when |
| --- | --- | --- | --- |
| Function effects | **Drop** | Both compilers caught the planted allocation. After two rounds 38 of 55 hooks still warned (69.1%, limit 10%). We added 14 callee declarations, 0.25 per hook (limit 3). LLVM provides Clang 22 packages. | A compiler or a reviewed set of callee contracts brings the same sample down to at most 5 hooks with warnings in two rounds, still catches the allocation and stays within 3 declarations per hook. |
| Thread safety | **Local only** · [command](../agents/THREAD-SAFETY.md) · [#7076](https://github.com/jakildev/IrredenEngine/issues/7076) | Both found 2 real problems and 35 false positives at one annotation per member (11 total). One real finding suffices. With none, the rule would require zero false positives and at most one annotation per member. CI lacks annotated mutexes. | Reconsider CI when its standard library models mutexes and a positive and a locked negative control work there. Recheck local value after the recorder fixes. |
| Lifetime safety | **Drop** | No CI on an experimental frontend flag. Local use requires at least one true positive and no more false positives than true positives. LLVM had 0 true and 1 false. Apple missed the controls. | An installed upstream Clang accepts `-Wlifetime-safety` without an unknown-option warning. Repeat the controls and corpus then. |

The issue's plan fixed these thresholds before the runs. The
[combined pass cost](#wall-time) informs all three decisions. It has no
pass/fail threshold. All annotations, probes and propagation rounds stayed
on an unpublished scratch branch.

## Function effects

Both compilers emitted the **same 219 distinct positions** with
`-Wfunction-effects`. Of these, 217 pointed into 40 of the 55 marked hooks
and two came from CoreAudio callback conversions in miniaudio headers
included by first-party code. The latter are about `nonblocking`.
[Clang's effect analysis](https://clang.llvm.org/docs/FunctionEffectAnalysis.html)
checks the body of a marked function. It can infer effects of visible,
nonvirtual callees. A call it cannot prove safe gets a warning too.
`nonallocating` alone provides no general guarantee against blocking or locks.

### Controls and the dispatch boundary

Each cell counts `-Wfunction-effects` warnings from **one** translation unit.
All eight compiles exited 0. The two existing gravity warnings are the
singleton access in `beginTick` and `IRTime::deltaTime` in `tick`.

| Body | Apple 21 | LLVM 22.1.1 |
| --- | ---: | ---: |
| Marked gravity hooks, unchanged | 2 | 2 |
| Add an empty vector and `push_back` to `GRAVITY_3D::tick` | 4 (+2) | 4 (+2) |
| Same allocation in an unmarked lambda stored and called through the real `TickFn` | 0 | 0 |
| Mark the lambda itself, still stored in `TickFn` | 2 | 2 |

Both accept the lambda attribute. The two new sites are the push and the
vector destructor. The unmarked callback gets no contract from
`std::function<void(ArchetypeNode *)>`. Marking a named hook checks its body
even though registration wraps it. This leaves the wrapper, erased target
selection, ranged binder and worker closure, and any unmarked callbacks
outside the check. See [SystemManager](../../engine/system/include/irreden/system/system_manager.hpp)
and [the registration templates](../../engine/system/include/irreden/ir_system.hpp).
The same issue applies to the erased begin, end and relation hooks.

The coverage denominator is **source sites**, including overloads. It says
nothing about how many systems a particular creation runs. In the 146
`engine/prefabs/irreden/*/systems/*.hpp` files, strip C++ comments and count
`\bregisterSystem\s*<`, `\bcreateSystem\s*<` and
`\bvoid\s+(tick|beginTick|endTick|relationTick)\s*\(` across line breaks.

| Registration form | Reach of a definition-only policy |
| --- | --- |
| Typed C++ | 133 `registerSystem<` sites in 129 headers. There are 322 named hook bodies (144 tick, 115 begin, 62 end, 1 relation), including six inherited fog hooks. Four other camera headers inherit two registration templates and four hook bodies from [camera_drag_core.hpp](../../engine/prefabs/irreden/render/camera_drag_core.hpp). Those definitions are also markable. |
| Direct callbacks | 12 `createSystem<` lambda sites in 12 headers and 1 dynamic gamepad registration. All need separate treatment. A thirteenth apparent template call in `system_compute_light_volume.hpp` is a comment. |
| Lua | 74 literal registrations across 550 tracked Lua files (21 in creations, 53 in tests). The [interpreter](../../engine/script/src/lua_script.cpp) uses dynamic registration. The [generator](../../cmake/lua_codegen/system_dsl.cpp) emits C++ callbacks. Neither inherits a named hook's attribute. |

For Lua, count `\bIRSystem\s*\.\s*registerSystem\s*[(\{]` after stripping
comments and excluding the function declaration in `lua_definitions/IRSystem.lua`.
The count excludes generated output. It does not expand aliases, loops or
runtime strings.

### What the first 150 warnings mean

Sort distinct positions by checkout-relative path, numeric line, numeric
column, then warning flag. The plan caps classification at the first 150.
Both compilers give the same ordering. The remaining 69 are ungraded.
This prefix includes 61 positions in sun-shadow baking, so extrapolating its
precision to other systems would be misleading.

I traced the operation at the warned call through its implementation. A true
positive requires a reachable allocation, lock or throw in a per-entity hook
under the [hot-tick rule](../../.claude/rules/cpp-ecs.md#allocations-in-hot-tick-paths).
This includes a new high-water mark reached inside a row and typed hooks
that normally process a single entity. Sometimes Clang stopped at a getter
before the insertion that source inspection confirmed. I did not measure
allocation rates or frame times.

| Class | Count | One-based positions in the sorted prefix |
| --- | ---: | --- |
| True positive | 18 | 37, 73, 78, 83–84, 87–88, 95, 99, 120, 139–144, 149–150 |
| Spread | 28 | 13–14, 24–25, 39–40, 47, 72, 74–76, 79, 81–82, 90–91, 93, 96–98, 105, 110, 123–124, 132–133, 136, 145 |
| Debug-only | 18 | 6, 9, 69, 71, 77, 86, 102, 104, 106, 116–119, 125, 131, 137–138, 148 |
| Amortized | 0 | No flagged row growth had a sufficient prior reserve. Retaining capacity helps repeat frames but does not cover new cells, more listeners or a sweep with over 64 solids. |
| Other, outside the rule or safe for valid inputs | 33 | 1–5, 7, 80, 85, 89, 92, 94, 100–101, 103, 107–109, 111–115, 121–122, 126–130, 134–135, 146–147 |
| Other, unresolved graphics calls | 53 | 8, 10–12, 15–23, 26–36, 38, 41–46, 48–68, 70 |

For a gate enforcing the rule, **79** reports are false positives
(28 safe out-of-line paths such as time, camera or color math, 18 debug
assertions or profiler paths, and 33 others). The last group includes
non-hook diagnostics, begin/end or batch work, in-place `remove_if` and
numeric easing callbacks for registered curves. The **53** unresolved calls
include buffer uploads, restore guards, texture binds and virtual device
dispatch. There is insufficient evidence to call them either safe or defects.

The 18 positives reduce to 15 distinct problems. Repeated lookup sites share
one issue when they reach the same insertion.

| Position | Per-entity path and triggering case | Follow-up |
| --- | --- | --- |
| 37 | Sun bake creates world-placed resolve resources on first use or resize. The resource manager allocates and inserts the object. | [#7061](https://github.com/jakildev/IrredenEngine/issues/7061) |
| 73 | Light occlusion builds a fresh archetype query result per canvas, twice when lights qualify. | [#7062](https://github.com/jakildev/IrredenEngine/issues/7062) |
| 78 | Spatial indexing inserts a previously unseen cell into `m_cells` and grows a bucket. | [#7063](https://github.com/jakildev/IrredenEngine/issues/7063) |
| 83–84 | Action trigger and active-clip lookup both insert into the cleared `clipCache_`. | [#7064](https://github.com/jakildev/IrredenEngine/issues/7064) |
| 87, 95 | Active and final colors insert a track lookup into `m_colorTrackCache`, including missing tracks. | [#7065](https://github.com/jakildev/IrredenEngine/issues/7065) |
| 88 | Color animation inserts a clip into `m_clipCache`. Both color maps release nodes at end of tick. | [#7066](https://github.com/jakildev/IrredenEngine/issues/7066) |
| 99 | Recoloring disjoint voxel spans can grow the pending upload range vector. | [#7067](https://github.com/jakildev/IrredenEngine/issues/7067) |
| 120 | A non-default cadence listener entering or exiting can grow `m_edges_`. | [#7068](https://github.com/jakildev/IrredenEngine/issues/7068) |
| 139 | Indexed collision gathering can exceed the initial 64 hits or solids and append wake IDs. | [#7069](https://github.com/jakildev/IrredenEngine/issues/7069) |
| 140 | Opted-in bodies append per-worker batch rows and neighbors without prior space. | [#7070](https://github.com/jakildev/IrredenEngine/issues/7070) |
| 141 | A dense sweep can leave more than 64 candidates after narrow-phase filtering. | [#7071](https://github.com/jakildev/IrredenEngine/issues/7071) |
| 142 | Contact support IDs accumulate across bodies in a cleared vector. | [#7072](https://github.com/jakildev/IrredenEngine/issues/7072) |
| 143 | Even a contact-free body appends a sleep result without a matching reserve. | [#7073](https://github.com/jakildev/IrredenEngine/issues/7073) |
| 144 | Six contact records per worker can be exceeded by several bodies reporting both sides. | [#7074](https://github.com/jakildev/IrredenEngine/issues/7074) |
| 149–150 | Lua overlap dispatch reserves half the record count plus held pairs inside `tick`, then appends every record before deduplicating. | [#7075](https://github.com/jakildev/IrredenEngine/issues/7075) |

### How far the contract spread

I started with shared, nonvirtual accessors and math. I read their bodies,
marked both the declaration and matching definition, and checked the
implementation translation units too. I left GPU backends, allocating paths,
debug instrumentation and library internals alone. A different choice of callees
could yield a different count.

| Full pass, each compiler | Additional declarations so far | Distinct effect warnings | Marked hooks still warning |
| --- | ---: | ---: | ---: |
| Original annotations | 0 | 219 | 40/55 |
| Round 1 | 7 | 209 | 38/55 |
| Round 2 | 14 | 206 | 38/55 |

Each enclosing hook definition counts once, regardless of callers,
instantiations or the number of warnings. Callee bodies and dependencies
are excluded from the hook count.
Round 1 cleared just the acceleration and gravity `tick` bodies.
Round 2 cleared no more hooks. Both rounds left 199 hook positions.
The other seven positions in round 2 were the two miniaudio conversions
and five in callee bodies (two manager assertions, thread ID lookup,
thread-local worker ID and `glm::fract`). The 14 declarations also required
15 definition edits, or 0.53 placements per hook counting both sides.
Even at that cost, 38 hooks still warned against a maximum of 5.

[LLVM's Ubuntu package archive](https://apt.llvm.org/) lists
`llvm-toolchain-noble-22` for Ubuntu 24.04. A lane could pin `clang-22`
from that suite ([LLVM 22 diagnostic](https://releases.llvm.org/22.1.0/tools/clang/docs/DiagnosticsReference.html#wfunction-effects)).
This is a documented option, unmeasured on Linux. Had the control, residual
and spread thresholds all passed, the package source would have selected CI.
Without such a source the fallback would have been local Apple Clang.

## Thread safety

I ranked lock **constructions** in audio and video (`std::lock_guard` and
`std::unique_lock`, excluding parameters). For each of the top three
implementations I annotated the shared data at its declaration with
`#define IR_GUARDED(m) __attribute__((guarded_by(m)))`. Put the macro at
the top of each declaration file and `IR_GUARDED(mutexName)` immediately
after each member name, before any initializer. No lock wrappers were added.

| Implementation under `engine/` | Locks | Declaration file | Mutex and members |
| --- | ---: | --- | --- |
| `video/src/video_recorder.cpp` | 11 | Same file, `FFmpegState` | `queueMutex` guards `encoderHeld`, `frameQueue`, `audioQueue`, `freeFramePool`, `stopRequested`, `encodeFailed`, `workerError`, `droppedVideoFrames` |
| `audio/src/midi_out.cpp` | 7 | `audio/include/irreden/audio/midi_out.hpp` | `m_portsMutex` guards `m_ports`, `m_defaultHandle` |
| `video/src/video_manager.cpp` | 5 | `video/include/irreden/video/video_manager.hpp` | `m_recorderMutex` guards `m_videoRecorder` |

Both compilers emitted the same **37** `-Wthread-safety-analysis` warnings.
I checked each against the ownership and synchronization in the engine,
including the work that continues after the caller releases a lock.

| Count | Classification and evidence |
| ---: | --- |
| 1 | **True** · [#7059](https://github.com/jakildev/IrredenEngine/issues/7059). An audio callback admitted before stop can still use recorder state while finalization retires it. Turning off a flag does not drain that callback. |
| 1 | **True** · [#7060](https://github.com/jakildev/IrredenEngine/issues/7060). `getLastError` exposes a borrowed string while the finalize worker can assign an encoder error. Locking just the getter would still expose the returned reference. |
| 28 | **False**. The recorder holds `queueMutex` through `unique_lock` at 18 dequeue and 10 enqueue sites, including condition-variable predicates evaluated with the lock held. The analyzer lost that fact. |
| 4 | **False**. The encoder itself reads `encodeFailed`. It is the only writer during encoding. Other threads read under the lock or after join. |
| 2 | **False**. Manager status reads use atomic `isRecording`, one after joining the finalizer. The coarse guard covers the entire recorder. |
| 1 | **False for current callers**. `MidiOut::sendMessage(message)` reads the default handle before delegating to the locked overload. First open and default send run on main. The clock uses an explicit handle. Concurrent first open and default send would invalidate this classification. |

These are source-level interleavings. The experiment did not try to provoke
a crash. For [Clang thread-safety analysis](https://clang.llvm.org/docs/ThreadSafetyAnalysis.html)
the local libc++ mutex and `lock_guard` worked in the control below.
CI's GCC 13 [libstdc++ mutex implementation](https://github.com/gcc-mirror/gcc/blob/releases/gcc-13.4.0/libstdc%2B%2B-v3/include/bits/std_mutex.h)
has no Clang capability or lock annotations. That assessment is from source,
without a Linux run.

## Lifetime safety

Both compilers diagnosed the tested [documented options](https://clang.llvm.org/docs/LifetimeSafety.html)
as unknown. Both accepted `-Wexperimental-lifetime-safety`, but that
warning group alone produced zero lifetime reports on the controls.
Enabling the frontend experiment produced the following results.

| Compiler | Planted lifetime reports | Distinct reports in the checkout | True / false |
| --- | ---: | ---: | ---: |
| Apple 21 | 0 | 0 | 0 / 0 |
| LLVM 22.1.1 | 2 | 1 | 0 / 1 |

LLVM's sole `-Wexperimental-lifetime-safety-permissive` report was
[test/render/sun_source_face_probe_test.cpp:42](../../test/render/sun_source_face_probe_test.cpp#L42),
which LLVM diagnosed as returning stack memory. `SunProbeFixture::registerBake`
returns a reference to the object allocated by `make_unique`.
`setSystemParams` moves ownership into the system record before the return.
The fixture keeps the manager alive throughout each use. Only the moved-from
local owner goes out of scope. No production lifetime warning fired.

## Wall time

Seconds for the entire 1,198-entry pass. I ran the rows top to bottom
once for each column A, B and C. Each pass used at most ten compiler
processes, with the same inputs and annotations. “On” includes all three analyses together.
“Off” keeps `-fsyntax-only`. The range is maximum minus minimum.

| Compiler, flags | A | B | C | Median | Range |
| --- | ---: | ---: | ---: | ---: | ---: |
| Apple 21, on | 344.044 | 284.403 | 257.241 | 284.403 | 86.803 |
| LLVM 22.1.1, on | 348.022 | 282.832 | 328.742 | 328.742 | 65.190 |
| Apple 21, off | 307.145 | 256.482 | 306.460 | 306.460 | 50.663 |
| LLVM 22.1.1, off | 300.993 | 262.746 | 315.300 | 300.993 | 52.554 |

The on-minus-off median difference was −22.057 s on Apple and +27.749 s on
LLVM. Both differences are smaller than the run-to-run ranges. In particular,
the Apple result is insufficient evidence of a speedup. The clock covers
subprocesses, diagnostic capture and collection.

These are authoring-host observations. Other work, including the scratch
build and prefab validator during A, shared the machine. The differences
cannot isolate a single analysis's overhead or predict hosted CI time.

## Reproduce on macOS

Start from `aa55934f3490915fffa7c81be9db183cb18458c7` in a disposable
worktree. All paths below are relative to its root except toolchain paths.
The readings from `--version` were

```text
/usr/bin/clang++                    Apple clang version 21.0.0 (clang-2100.1.1.101)
/opt/homebrew/opt/llvm/bin/clang++  Homebrew clang version 22.1.1
Target: arm64-apple-darwin27.2.0
```

Use the [macOS build setup](../agents/BUILD.md) with Debug, Metal, libc++,
GNU C++23, EasyProfiler, FFmpeg and exported compile commands. No package
was upgraded. The format target still points at Homebrew LLVM's
`clang-format`. [#7042](https://github.com/jakildev/IrredenEngine/issues/7042)
was open at measurement time and no compile command set
`_LIBCPP_HARDENING_MODE`. There was no hardening define to remove.

### Scratch edits

Prepend this block to each selected header, before its guard. Append
`IR_NONALLOCATING` to the function type **after** the parameter list and any
`const`, immediately before `{`. For example,
`void tick(C_Velocity3D &velocity) IR_NONALLOCATING {`. A prefix before
`void` failed the initial build because this is a type attribute.

```cpp
#if __has_cpp_attribute(clang::nonallocating)
#define IR_NONALLOCATING [[clang::nonallocating]]
#else
#define IR_NONALLOCATING
#endif
```

Expand each stem as `engine/prefabs/irreden/<domain>/systems/system_<stem>.hpp`.
In update mark all `tick`, `beginTick`, `endTick` and `relationTick` definitions.
Elsewhere mark every `tick` overload. The five render selections are the
first files in path order with a component-reference tick.

| Domain | Hooks | File stems |
| --- | ---: | --- |
| update | 36 | `acceleration`, `action_animation`, `angular_velocity_damped`, `animation_color`, `auto_spin_local_transform`, `build_collider_index`, `collision_note_platform`, `collision_response`, `cycle_boundary_detect`, `dispatch_lua_overlap`, `goto_3d`, `gravity`, `periodic_idle`, `periodic_idle_position_offset`, `prefab_lod_parts`, `propagate_transform`, `rhythmic_launch`, `rotation_target_local_transform`, `sim_clock_advance`, `timer_fire`, `velocity`, `velocity_drag` |
| common | 4 | `global_modifier_decay`, `modifier_decay`, `modifier_resolve_exempt`, `modifier_resolve_global` |
| voxel | 7 | `rebuild_detached_voxels`, `rebuild_grid_voxels` (4), `seed_staged_voxels`, `update_voxel_set_children` |
| spatial | 1 | `build_spatial_index` |
| world | 2 | `assign_cadence_class`, `propagate_chunk_membership` |
| render | 5 | `actions_window`, `auto_yaw_rotate`, `bake_sun_shadow_map`, `build_distance_hiz`, `build_light_occlusion_grid` |

That makes 55 definitions in 38 files. The plan's count of 34 update hooks
missed two definitions split between `void` and `tick` in `action_animation` and
`animation_color`. Add the 11 guards listed above for the full experiment.

Build the annotated tree before replay. `fleet-build --target IrredenEngineTest`
(launched with `--detach`) exited 0 under Apple Clang. The prefab validator
also exited 0 (513 compiled, 14 baselined, 0 stale). Generate the Lua claims
for `IRLuaPerfGrid`, `IRLuaPerfGridEval`, `IRLuaSteering` and
`IRLuaCreationHostFixture` as well, via their build targets or their
generated `ir_lua_codegen` rules. Check that every selected input exists.

### Exact replay

Here is the command constructor and a single-file runner. Save as
`build/replay.py` and run from the checkout root. It preserves the SDK,
include paths, defines, language and source operand from each entry. There
were 1,485 entries, 287 dependency sources and **1,198** in scope, versus
1,255 of 1,542 at planning time. Keep generated sources, tests, creations,
Objective-C++ and all 527 standalone header probes.

```python
import json, shlex, subprocess, sys
from pathlib import Path

db = json.loads(Path("build/compile_commands.json").read_text())
rows = [r for r in db if "/build/_deps/" not in r["file"]]
flags = ("-Wfunction-effects -Wthread-safety -Xclang "
         "-fexperimental-lifetime-safety -Wexperimental-lifetime-safety").split()

def command(row, compiler, extra):
    args = shlex.split(row["command"])[1:]
    i = args.index("-o")
    del args[i:i+2]
    args.remove("-c")
    return [compiler, *args, "-fsyntax-only", *extra]

if __name__ == "__main__":
    cc, suffix, *extra = sys.argv[1:]
    row, = [r for r in rows if r["file"].endswith("/" + suffix)]
    sys.exit(subprocess.run(command(row, cc, extra), cwd=row["directory"]).returncode)
```

For a quick repeat, annotate just the gravity header as above. Run this
loop before and after adding `std::vector<int> v; v.push_back(7);` as the
first statement of `GRAVITY_3D::tick`. Remove the plant afterwards.

```sh
for cc in /usr/bin/clang++ /opt/homebrew/opt/llvm/bin/clang++; do
    python3 build/replay.py "$cc" test/update/gravity_test.cpp -Wfunction-effects
done
```

For the erased case, immediately after the private `using TickFn = ...;`
in `engine/system/include/irreden/system/system_manager.hpp`, insert

```cpp
static void probe() {
    TickFn f = [](ArchetypeNode *) { std::vector<int> v; v.push_back(7); };
    f(nullptr);
}
```

Repeat the loop with `engine/system/src/system_manager.cpp` in place of the
test path, first as written, then with `[[clang::nonallocating]]` between
the lambda parameter list and `{`. Remove the probe. I used Clang's
`-ivfsoverlay "$overlay"` after `-Wfunction-effects` for each control to
substitute temporary copies without touching the build. The on-disk edits
above give the same calls. To reproduce the overlay, set `src` and `copy` to
the absolute original and edited file paths and write this JSON from Python.

```python
Path(overlay).write_text(json.dumps({"version": 0, "roots": [
    {"type": "file", "name": str(src), "external-contents": str(copy)}
]}))
```

For the full runs, use this invocation for every entry, in database order,
with `ThreadPoolExecutor(max_workers=10)`. Set `extra = flags` for the on
passes and `extra = []` for off. Time each entire map with `time.monotonic()`.

```python
p = subprocess.run(command(row, cc, extra), cwd=row["directory"],
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
```

Collect warnings even on nonzero exits. Strip the checkout prefix and
deduplicate `(path, line, column, flag)` per pass. Match the three flag
families including subgroups. Ignore unrelated warnings such as
`-Wunused-value`. The 14 nonzero exits in each full pass were exactly the
[known standalone failures](../../cmake/prefab_header_compile_baseline.txt)
in `irreden_prefab_headers_baseline.dir`. Every counted position also
appeared in a successful translation unit.

For each propagation round start with the original scratch edits. Prepend
the same feature test and put the macro on the following declarations and
definitions. Use `["-Wfunction-effects", "-ivfsoverlay", str(overlay)]` for
`extra`, with one entry per edited file in `roots` and top-level
`"use-external-names": false`, or make those edits directly and omit the
overlay arguments.

1. In `engine/<module>/include/irreden/ir_<module>.hpp` and
   `engine/<module>/src/ir_<module>.cpp` mark `IREntity::getEntityManager`,
   `IRSystem::getSystemManager`, `IRTime::deltaTime(Events)`,
   `IRJob::workerId`, `IRJob::workerCount`, `IRJob::isMainThread` and
   `IRMath::applyHSVOffset`.
2. Keep round 1. In the same file pairs add `IRTime::getTimeManager`,
   `IRMath::colorToColorHSV`, `IRMath::colorHSVToColor` and
   `IRMath::fract(float)`. In
   `engine/time/include/irreden/time/time_manager.hpp` mark the
   `TimeManager::deltaTime` template and in `engine/time/src/time_manager.cpp`
   both `UPDATE` and `RENDER` definitions. In
   `engine/job/include/irreden/job/job_manager.hpp` and
   `engine/job/src/job_manager.cpp` mark the two `const` methods
   `JobManager::workerId` and `JobManager::isMainThread`.

### Standalone option and lock controls

Save as `build/options.cpp`. The attribute assertion passed on both compilers.
The first command diagnosed all three unknown options. The last diagnosed
the unguarded increment once and the locked increment zero times on each
compiler. Count lifetime flags separately from ordinary `-Wreturn-stack-address`.

```cpp
#include <mutex>
static_assert(__has_cpp_attribute(clang::nonallocating));
struct State {
    std::mutex mu;
    int data __attribute__((guarded_by(mu)));
    void bad() { ++data; }
    void good() { std::lock_guard lock(mu); ++data; }
};
int *probe() { int i = 4; return &i; }
int escaped() { int *p; { int n = 42; p = &n; } return *p; }
```

```sh
for cc in /usr/bin/clang++ /opt/homebrew/opt/llvm/bin/clang++; do
    "$cc" -std=gnu++23 -fsyntax-only build/options.cpp -Wlifetime-safety \
        -Wlifetime-safety-permissive -Wlifetime-safety-use-after-scope
    "$cc" -std=gnu++23 -fsyntax-only build/options.cpp -Wexperimental-lifetime-safety
    "$cc" -std=gnu++23 -fsyntax-only build/options.cpp -Wthread-safety \
        -Xclang -fexperimental-lifetime-safety -Wexperimental-lifetime-safety
done
```
