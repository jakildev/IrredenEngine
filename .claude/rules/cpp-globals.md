---
paths:
  - "engine/**/*.{hpp,h,inl,cpp,cc,cxx,c}"
  - "creations/**/*.{hpp,h,inl,cpp,cc,cxx,c}"
  - "test/**/*.{hpp,h,inl,cpp,cc,cxx,c}"
  - "tools/**/*.{hpp,h,inl,cpp,cc,cxx,c}"
  - "cmake/run_header_convention_checks.cmake"
  - "cmake/run_header_function_static_check.cmake"
  - "cmake/run_header_checks_standalone.cmake"
  - "cmake/ir_quality_tools.cmake"
---

> **Sweeping for violations?** `paths:` is an injection scope, not a search
> root. `rg`/`Grep` rooted at `creations/` reads a **false clean** (#2739) —
> run detectors through `fleet-rules-sweep`. See [`README.md`](README.md).

# Global state: sanctioned patterns and the header-global ban

Rule:

> **Never** introduce a new mutable namespace-scope variable in a header
> (`inline` or `extern`). Every process- or world-scoped mutable object lives
> behind one of the sanctioned patterns below — each has an **owner**, a
> **lifecycle**, and an **accessor**.

The same ban applies to mutable function-local `static` variables in headers.
`static constexpr` and non-pointer `static const` values are constants;
`static thread_local` scratch is allowed only when its owner resets it on
entry. `static const T *p` remains mutable because the pointer is reseatable.
Headers named `system_*.hpp` are governed by `cpp-systems.md` instead.

Allowed at namespace scope in headers: `constexpr` / `const` compile-time
constants. On a pointer declaration `const` must appear on **both** ends —
`inline const T *const p` is a constant; `inline const T *p` (reseatable) and
`inline T *const p` (frozen handle to mutable data) are state and banned. A
`*` inside a template argument (`std::array<const char *, N>`) belongs to the
type argument and does not make the object a pointer.

## Sanctioned patterns

| State kind | Pattern | Owner / lifecycle |
|---|---|---|
| Module manager (process-singular subsystem) | `extern Manager *g_<x>` declared in the module's `ir_<module>.hpp` entry point, defined in the module `.cpp`; the manager's own ctor stamps `this`, its dtor clears-if-self; access via the asserting free function (`IREntity::getEntityManager()`) | `World` owns every manager as a member in dependency order — member order IS the set/clear order |
| Engine process context | `inline` variables in `engine/include/irreden/ir_engine.hpp` (`g_world`, `g_scriptsDir`, ...), set once in `IREngine::init()`, wrapped by accessors | `IREngine` entry points |
| Process infrastructure (logger, profiler, CLI args, GL dispatch table, Metal runtime) | Meyers singleton (`static X x; return x;`) admitted by full site key in `function_static_sanctioned`, or intentionally-leaked `instance()` where shutdown-order robustness demands it (leak documented at the site) | lazy first-use → process lifetime |
| World-scoped settings / game state (mutate-once config, per-world globals) | singleton component via `IREntity::singleton<T>()` | ECS-owned; preserved across `resetGameplay`, torn down with the world — see `engine/entity/CLAUDE.md` §"Singleton components" |
| System wiring (find a registered system by name) | the `SystemManager` `SystemName -> SystemId` registry (`IRSystem::findSystem`) | dies with `World` |
| Per-thread identity | `thread_local` in a `.cpp` behind an accessor (`IRJob::workerId()`) | thread lifetime |
| Module-internal state | anonymous-namespace variable in a `.cpp` | translation unit; never a header |

Naming: `g_` prefix at namespace/file scope, `t_` for `thread_local`. This
file is the canonical home for those two prefixes; the general naming table
is `docs/agents/CLAUDE-BASELINE.md` §"Naming".

The manager-global pattern is deliberate: the globals are private
implementation detail behind free-function module APIs, so the storage
mechanism can change inside `ir_<module>.cpp` without touching call sites. A
header global plus a "creation must call `setX(id)` once at init" contract is
the delegated bookkeeping `cpp-ecs.md` §"System-owned invariants" bans, and
spelling it as an `inline` variable relocates the unowned state without
giving it an owner.

## Detection

Executed, not hand-grepped: `cmake/run_header_convention_checks.cmake` runs
the namespace-scope ban together with the anonymous-namespace and
`*Detail`-namespace bans. `cmake/run_header_function_static_check.cmake`
runs the function-local arm and its site-keyed ratchet. Both run tree-wide,
over every first-party header — including the generated GL
wrapper (`engine/render/include/irreden/render/gl_wrap/`) and the Metal
backend, which the style tools skip. Every consumer that feeds the executor
passes `irreden_collect_quality_files(... INCLUDE_RENDER_BACKENDS)`; the three
style-tool lists — `format*` / clang-tidy, the `format-check` CI shim
`cmake/run_clang_format_changed_standalone.cmake`, and the `ROOT`-form list
`format-changed` sweeps when a downstream-creation build roots the diff at the
creation worktree instead of the engine tree — are the legitimate narrow calls
(clang-format is a style tool, not a correctness gate). Only vendored code
(`engine/render/third_party/metal-cpp/`, `build/`, `_deps/`, `third_party/`)
is excluded.

Injection scope (`paths:` above) is a superset of this executor's file set —
keep it that way when the collector's roots change.

```
cmake --build <build-dir> --target header-checks                              # pure CMake
cmake --build <build-dir> --target lint                                       # + clang-tidy (no CI path)
cmake -DPROJECT_ROOT=<repo-root> -P cmake/run_header_checks_standalone.cmake  # the CI gate
```

Namespace-scope matcher contract: `constexpr` / `const` (including `inline static const`)
are judged on the **declaration head** — everything before `=` / `;` / `{`,
with a declaration whose terminator wraps onto a continuation line joined
first — never on the whole line; line and block comments (both `/* ... */`
shapes) are stripped before matching, so a commented-out declaration is dead
code, not a violation; `extern "C"` blocks and function declarations pass;
the module entry points `engine/*/include/irreden/ir_*.hpp` and
`engine/include/irreden/ir_engine.hpp` are allowlisted. Keep the executor
and this file in sync.

Function-local matcher contract: braces are tracked after comments and
string, character, and raw-string literals are blanked without changing
offsets. Type and body scopes carry stable labels, including subscript keys
for assigned lambdas. Each mutable site consumes one
`<path>:<scope-chain>:<name>` entry from `function_static_sanctioned` or
`function_static_baseline`; an unconsumed entry is stale and an unmatched
site is new. Repeated keys are a multiset, so duplicates consume separate
entries. A brace-stack desynchronization fails the check.

## Live deviations

Function-local mutable statics awaiting explicit owners ([#5627](https://github.com/jakildev/IrredenEngine/issues/5627)):

- `engine/prefabs/irreden/render/cull_viewport_state.hpp` (4) —
  `cullingFreezeFlag:frozen`, `cullingMinimapEnabledFlag:enabled`,
  `lightAnchorFreezeState:s`, `cullViewportState:s`; world/frame state.
- `engine/prefabs/irreden/render/debug_overlay_draws.hpp` (5) —
  `getLines:lines`, `getCircles:circles`, `getTriangles:triangles`,
  `getScreenLines:lines`, `getScreenTriangles:triangles`; debug-frame state.
- `engine/script/include/irreden/script/lua_modifier_bindings.hpp` (3) —
  `bindModifierFramework::registerField:names`,
  `bindModifierFramework::registerFieldVec3:names`,
  `bindModifierFramework::registerFieldQuat:names`; registry storage.
- `engine/prefabs/irreden/common/modifier_field_registry.hpp` —
  `globalFieldRegistry:registry`; registry state.
- `engine/prefabs/irreden/common/modifier.hpp` —
  `registerResolverPipeline:registered`; registration latch.
- `engine/prefabs/irreden/render/widgets.hpp` — `imageDecoder:decoder`;
  injectable decoder seam.
- `creations/demos/lighting/common/lighting_demo_scene.hpp` —
  `sceneState:state`; demo world state.

Add an entry — with its tracking issue — when a sweep finds a violation that
cannot be migrated on the spot; drop it when the issue closes. Namespace-scope
entries mirror `header_global_baseline` in
`cmake/run_header_convention_checks.cmake`; function-local entries mirror
`function_static_baseline` in `cmake/run_header_function_static_check.cmake`.
Update each pair together. Both baselines are ratchets: an entry may leave,
never join. Don't migrate a deviation in an unrelated PR — the issue carries
the plan.

The sibling anonymous-namespace ban (`cpp-ecs.md` §"Naming") has its own
ratchet, `anonymous_namespace_baseline`, with one entry:

- `engine/render/include/irreden/render/gl_wrap/GLAPITrace.h` — generated by
  `GetGLAPI.py`; its file-scope `namespace { GL4API apiHook; }` is included
  by exactly one TU (`engine/render/src/gl_wrap/GLAPITrace.cpp`), so it is
  not a live ODR hazard.
