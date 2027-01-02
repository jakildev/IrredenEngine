# Engine launcher — the hub that builds, runs, and browses creations

The engine has 30 demos, 2 editors, private creations, and at least 16 more
executables inside one demo directory, and the only way to know what any of
them is, build it, or run it is the command line plus memory. The launcher is
an engine creation (`IRLauncher`) that lists every creation with a
description, grouped hierarchically, and builds, runs, and opens it in the
IDE from the trixel GUI, on all three hosts. A second panel browses the
assets the editor produces, with live previews.

Decisions locked with the owner on 2026-10-17 (interview in the
`opus-architect` pane). The epic that implements it is filed from this doc; the design PR names the umbrella.

## Survey — what exists and where the gaps are

### Already in the tree

| Need | What covers it today |
|---|---|
| Build a target in the right tree | `ir-build` (`engine/tools/bin/ir-build`): worktree-aware build dir, auto-configure, `IRREDEN_BUILD_DIR` override, cpu lock |
| Run a built exe from its own directory | `ir-run`: finds the exe anywhere under the build tree, `--build-dir`, window modes, gpu lock, `RESULT=` verdicts |
| Enumerate runnables | `ir-run --targets --built` / `--plan`, grouped by directory |
| One creation launching another | `IREngine.handOff` ([`engine-hand-off.md`](engine-hand-off.md)): drain, lend the gpu lease, block in `ir-run`, resume |
| Durable background jobs | `fleet-jobs` (Python supervisor, `meta.json` + `job.log`) |
| GUI widgets from Lua | `IRGui.*` over `engine/prefabs/irreden/render/widgets.hpp`: panel, label, button, list, dropdown, radio, text input, scroll, checkbox, slider, color swatch and hit region. The C++ prefab layer also has the `ui_dockspace` layout, but it is not part of `IRGui`. |
| Live 3D preview in a panel | secondary viewports ([`secondary-viewport.md`](secondary-viewport.md)), `IRRender.createViewport` |
| Pixel images on screen | the sprite layer ([`sprites.md`](sprites.md)), composited below the GUI canvas |
| Thumbnails already rendered | render-verify references under `creations/*/test/references/<preset>/*.png`; `--auto-screenshot` output under `save_files/screenshots/` |
| Asset metadata | `.vxs.json` sidecars (bounds, mode, frame count), prefab v2 manifests, `author.json` |
| Per-creation settings persistence | `.irkv` through `IRSave` |
| Distributable | `irreden_package_target` → `<target>Package` zip |

### Gaps

1. **No creation metadata.** No demo or editor carries a description, group,
   tags, or run presets; `creations/CMakeLists.txt` is the only registry; the
   lighting directory owns 16 executables that nothing groups; implementation-
   oriented target names such as `IRCreationDefault` double as display labels.
2. **No catalog.** Nothing joins source-level creations (including gitignored
   private ones) with build-tree state: built or not, last `RESULT=`, where its
   screenshots landed.
3. **No OS surface for a GUI launcher inside the engine.** `IRFile` is
   run-dir-relative with `io` / `os` closed; there is no directory listing, no
   non-blocking child process with streamed output, no open-in-editor.
   `handOff` runs only `ir-run` children and blocks the main loop.
4. **No JSON reader.** `engine/asset` has a write-only sidecar emitter by
   design; nothing in the engine parses JSON.
5. **No image widget.** The GUI canvas is iso-shaped texels; a PNG thumbnail
   has no widget to land in.
6. **No asset index.** Assets sit in `assets/`, per-creation `data/`,
   `test/references/`, and `save_files/`, with no preview field anywhere.
7. **`RESULT=` is stdout-only.** A parent cannot read the child's verdict;
   `handOff` returns the exit code alone.

Prior art the design follows: Godot's project manager (a manifest at the
project root is the source of truth; the manager scans roots; the external
editor is a setting) and O3DE's Project Manager (build from the UI with a
streamed log, then launch).

## Decisions

### D1 — The launcher is an engine creation on the trixel GUI

`creations/launcher/` is the third tracked subtree under `creations/`
(`.gitignore` allowlist), target `IRLauncher`, Lua-driven (`main_lua.cpp`
registers the engine's widget, layout, viewport and catalog bindings;
`main.lua` builds the UI). It dogfoods `IRGui`, needs no second toolchain,
and runs where the engine runs.

Rejected: a standalone app (Python server + browser page, Tauri, Qt) — rich
lists and log streaming for free, survives a broken engine build, but a
second toolchain and no trixel dogfooding; a terminal UI — keeps the terminal.

### D2 — `creation.json` at each creation root is the source of truth

One file per creation directory, scanned by the launcher; CMake does not
declare catalog data. A creation is a directory; it may own several runnable
targets (the lighting family). Schema v1:

```json
{
  "version": 1,
  "name": "Shape debug",
  "description": "SDF primitives, LOD swaps and yaw pivots; the render-verify smoke target.",
  "group": "render/shapes",
  "tags": ["reference", "render-verify"],
  "kind": "demo",
  "tier": "showcase",
  "source": [
    { "path": "creations/demos/shape_debug/main.cpp", "note": "Scene entry point" },
    { "path": "engine/prefabs/irreden/render/pipeline_suite_registry.hpp", "note": "Render stages" }
  ],
  "thumbnail": "test/references/macos-debug/zoom4_origin.png",
  "docs": ["docs/design/voxel-and-sdf-rendering.md"],
  "targets": [
    {
      "name": "IRShapeDebug",
      "display": "Shape debug",
      "description": "The reference scene.",
      "presets": [
        { "name": "Interactive", "args": [] },
        { "name": "Load composite proof", "args": ["--load-prefab", "assets/voxel/entities/composite_proof"] },
        { "name": "Screenshot sweep", "args": ["--auto-screenshot", "5"] }
      ]
    }
  ]
}
```

- `group` is a slash path; the tree is built from it. `kind` is one of
  `demo | editor | game | tool | test`. `tags` are free strings for filters.
- `targets[].name` is the CMake / `ir-run` name; `display` decouples the
  shown name from the target name, so the inconsistent target names are a
  separate cleanup, not a launcher blocker.
- `tier` is one of `showcase | example | fixture | tool`. It is optional to
  the reader for forward compatibility with private manifests and required by
  the tracked-manifest lint. A target may override it.
- `source` is an optional list of one to three `{path, note}` objects. Each
  path is relative to the tool root and names a tracked file; the note tells a
  viewer why to read it. A target's list replaces the creation-level list.
- `presets[].args` are the exe's own arguments; the first preset is the Run
  button's default.
- `targets[].package` (optional boolean, default `false`) says the creation
  calls `irreden_package_target` for that target, so a `<name>Package` build
  target exists. It is declared, not inferred, so an unconfigured tree still
  knows it. `lint_creation_manifests.py --build-dir` requires the flag and the
  configured `<name>Package` target to agree in both directions. It is an
  additive v1 key: an older reader ignores it.
- The two path keys have different bases. `thumbnail` (optional) is
  relative to the **creation directory**: a manifest need not know its own
  location, and thumbnails live under the creation's `test/references/`.
  Each `docs` entry is relative to the **tool root** (D4), the checkout:
  docs are repo-level files outside creation directories by convention,
  `..` is banned, and the root is the one base that names both
  `docs/design/x.md` and `creations/demos/x/README.md`. The example above
  resolves to the real `docs/design/voxel-and-sdf-rendering.md`.
- `shared` (optional array) names single files outside the creation's own
  tree that its project browser lists: a voxel set under `assets/`, another
  creation's data file. Each entry is relative to the **tool root**, like
  `docs`, and names one file: no globs, no directories. It is an additive v1
  key. The parser applies the D4 lexical rules to each entry, the scan
  resolves it against its root (an escape invalidates the manifest, a missing
  file does not), and `lint_creation_manifests.py` requires a tracked file
  outside the creation's own directory, listed once across `shared` and
  `docs`.
- **Ownership.** A creation owns every regular file under its directory and
  stops at a nested creation (a subdirectory holding `creation.json`), a
  nested checkout (one holding `.git`), a hidden or symlinked entry, the
  generated and test trees (`build`, `build-*`, `save_files`,
  `node_modules`, `test`, `tests`, `vendor`, `generated`) and depth 12.
  Everything else it lists comes through `docs` or `shared`.
  `IRCatalog::CatalogService::inventory(root, dir)` returns both sets,
  classified into the project browser's kinds, with refused links (missing,
  escaping, unclassified, duplicate) reported as issues instead of failing.
  Links resolve inside the creation's own worktree root (D7-v2); a link into
  another root reads as missing.
  The launcher's project browser lists exactly this result and logs each issue
  to Activity.
- Nothing reads a per-creation `launcher.assets` sidecar; `shared` is the only
  way to link a file. The lint fails any tracked sidecar and prints the
  `shared` array that replaces it.
- Unknown keys are ignored (forward compatible); a missing required key
  (`version`, `name`, `targets[].name`) fails the manifest, and the launcher
  lists the directory as "invalid manifest" rather than hiding it.
- **`parseCreationManifest` checks every value that later reaches a
  process or a path, for every manifest it reads.** Tracked or private, linted
  or not, the parser is the gate, because the scan reads gitignored
  directories no lint sees.
  - `targets[].name` must pass `IRAsset::isTargetName`: the D4 pattern
    `^[A-Za-z0-9_][A-Za-z0-9_.+-]*$`, and no reserved Windows device
    **stem**. After the pattern matches, the stem is the name up to its
    first `.`; a case-insensitive match against `CON`, `PRN`, `AUX`, `NUL`,
    `COM0`–`COM9` or `LPT0`–`LPT9` rejects. Win32 applies the device test to
    that stem, so `NUL.txt`, `con.log.bak` and `nul.` all name the device
    and could not be the stem of a result file. `COM0` and `LPT0` are in the
    set because Microsoft lists them. Still accepted: `COM10`, `LPT10`,
    `CONSOLE`, `NULL`, `nul_x`, `x.nul` (stem `x`). The name becomes `ir-run`'s first argument, where a leading `-` would be
    read as an `ir-run` option. `ir-run` then hands it to `find -name` as a
    pattern, where `*`, `?` and `[` select other binaries. It is also the
    stem of the D5 result file, where `/` or `\` would leave
    `ir-run-results/`.
  - `thumbnail`, each `source[].path` and each `docs` entry go through the D4
    path model, each
    against its own base. The parser sees only the text, so it rejects the
    lexical cases on both keys (empty, a NUL byte, absolute, any `..`
    component). The D3 scan knows both bases: it resolves symlinks, and an
    escape invalidates the manifest the same way.
  - A value that fails marks the whole manifest invalid, with the key and
    the reason, so a bad target is never offered for Build or Run.

Rejected: extending each demo's `config.lua` — mixes runtime config with
catalog data and needs a Lua reader in the scanner; `irreden_creation(...)`
in CMake — no catalog in an unconfigured or broken tree; a README with
front matter — structured fields need a parser anyway.

### D3 — A stdlib JSON reader in `engine/asset`, a catalog module above it

`engine/asset/include/irreden/asset/json_reader.hpp` gains a minimal
stdlib-only reader (objects, arrays, strings, numbers, booleans, null; line
and column on error) beside the existing writer. The sidecar rule — asset
sidecars are write-only, the binary asset is the truth — is untouched and
still governs `.vxs.json` and the rest: `creation.json` is a manifest, not a
sidecar. The reader has two client classes. One is hand-authored manifests.
The other is **build-tree records**: files a build or a run writes about an
executable, which the catalog reads beside it. There are two: the ir-run
verdict `ir-run-results/<exe>.last.json` (D5) and the launch descriptor
`<target>.irargs.json` (below). The catalog trusts a build-tree record only
when it validates in full against its schema **and** against the binary it
describes; anything else is discarded, never repaired.
`creation_manifest.hpp` in the same module owns the schema above and its
parse (`parseCreationManifest(text) → CreationManifest | error`).

A new low-level module `engine/catalog/` (`ir_catalog.hpp`, depends on
`asset/`, `utility/` and `common/` only) owns the scan: walk `creations/**`
of a root to depth 3 for `creation.json` (gitignored directories included),
parse each, and join it with build-tree state from a build dir: which
targets have a built executable (the same basename search `ir-run` does),
its mtime, and the last run verdict (D5). The C++ calls take paths:
`IRCatalog::scan(root, buildDir)` and `IRCatalog::assets(root)`, so tests
pass a fixture tree. Lua: `IRCatalog.scan{ root = ..., buildDir = ... }`
returns an array of creations with their targets and state;
`IRCatalog.assets{ root = ... }` returns the asset index (D9).

The catalog reads only under the tool root (D4), and it receives that root
at bind time; it never reads `IREngine::toolRoot()`.
`LuaScript::bindLuaCatalog(const std::filesystem::path &toolRoot)` installs
the `IRCatalog` table with the root captured, the shape of
`bindFiles(script, runDirectory)`. A process that never binds it has no
`IRCatalog` table at all. `root` and `buildDir` are optional root-relative
paths, checked by the D4 path model against the captured root, and default
to `.` and `build`. A refused path raises before anything is read.

The scan resolves each manifest path against its D2 base, through
`resolveContainedPath` (D4): `thumbnail` against the creation directory,
each `docs` entry against the tool root. An escape marks the manifest
invalid. Existence is not a scan concern: a renamed doc is the lint's catch
(Validators), and the `editor` tool fails visibly on a missing file. Every
path the catalog returns (a thumbnail, a reference, a screenshot, a docs
file) is relative to the tool root, so it passes unchanged to `makeImage`
(D9) and to the `editor` and `open-folder` tools.

Rejected: scanning in Lua over a generic `IRFile.listDir` — spreads
filesystem policy into scripts; a Python catalog generator — a second
toolchain the trixel host cannot call back into.

#### Launch descriptor

A target's launch options come from the executable itself, never from a
source scan alone: registrations can be dynamic, or shared through a header
that several targets include. `IRArgs::Parser` registers a builtin
`--describe-args` beside `--help`. `parse()` checks for it in a second
whole-line pass after the `--help` pass, before any value is parsed, so
`--help` wins in either order. It prints `describe()` to stdout and exits 0,
before any window, graphics, audio or simulation work.

`irreden_args_descriptor(<target>)` (`cmake/ir_functions.cmake`, called after
the target's asset and DLL staging) adds a last POST_BUILD step
that writes the last non-empty stdout line to
`<exe dir>/<target>.irargs.json` through a temp file and a rename
(`cmake/run_args_descriptor.cmake`). The line must be JSON with
`format: "irargs"`; a run that fails or produces another shape warns, removes
the old file and never fails the build. Descriptor launches and Windows DLL
staging share a runtime-directory lock. The launcher never runs a target to
ask for its options.

Every target a `creation.json` lists makes that call; `irreden_lua_creation`
makes it for its target. Each call records its target, and the configure
writes the recorded names to `<build dir>/irargs_descriptor_targets.txt`.
`lint_creation_manifests.py --build-dir` fails a manifest target that the
file does not name, and fails a build directory that has no such file. A
target without the call still runs: the launcher logs
`launch options from source scan (descriptor missing)` and scans its source.

The descriptor reports the parser state at `parse()`. An option registered
before `IREngine::init(argc, argv)` appears with `scope: "target"` regardless
of which language registered it. Lua runs after `parse()` and has no IRArgs
binding, so Lua-registered options cannot be launch options and do not appear
in the descriptor.

Schema v1:

- Top level: `{"format":"irargs","version":1,"description","options":[…],"positionals":[…]}`.
  No program name: the file name and the catalog target are the identity.
- Each option: `name`, `alias` (string or `null`), `type`
  (`flag|int|float|string|optional_int|float_list|enum`), `scope`
  (`builtin` for `--help` / `--describe-args`, `engine` for an unshadowed
  engine-common arg, `target` for everything else, including a shadowing
  re-declaration), `help`, and `default` typed by the **registration**
  default (bool, integer, number, string, string, an array of `count`
  numbers; absent for `optional_int`). `optional_int` adds `bareDefault`,
  `float_list` adds `count` (≥ 1), `enum` adds `choices` (non-empty, holding
  `default`), and a shadowing re-declaration adds `"shadows":true`.
  `INT_MIN` sentinels (`--worker-threads`, `--base-subdivisions`) are plain
  integers that mean "unset".
- Each positional: `name`, `help`, `variadic`, `minCount`.
- Options follow declaration order, not `--help`'s name sort; a shadowing
  re-declaration keeps the engine slot.
- The output is a pure function of the registrations: no argv-derived field,
  and `parse()` never changes it.
- A breaking change bumps `version`; a new optional key does not. A reader
  rejects any other `version` and ignores unknown keys.

`scan()` fills `TargetState::launchDescriptor_` through
`IRCatalog::readLaunchDescriptor`. It is `FRESH` only when the file parses,
every schema-v1 field above has its required type, and its mtime is at least
the executable's. Otherwise it is `MISSING`, `STALE`, `INVALID` or
`UNSUPPORTED_VERSION`, with no options. Lua sees
`target.launchOptions = {status, options}`. The details pane builds its
target and engine option groups from a fresh descriptor, and otherwise from
the source scan plus `IRLauncher.engineOptions`, logging the fallback. A
cached model is rebuilt when the target's descriptor status or executable
mtime changes, so a build and rescan adopt the new descriptor; the rebuilt
model restores the saved overrides.

### D4 — Build runs through a new tool-spawn service, not `handOff`

`handOff` blocks the main loop, which is right for a run (D5) and wrong for a
build. `IREngine.spawnTool{ tool = "ir-build", target = "IRShapeDebug" }`
starts a child from a fixed tool table and returns a handle;
`handle:poll()` returns the lines written since the last poll, `handle:exit()`
the exit code once it has one, `handle:kill()` stops it. One tool runs at a
time; a RENDER-phase Lua system polls the handle into the log panel.
Ownership and shutdown are covered below the table.

**Lua names no program, directory, or environment.** Each table entry fixes
its argv shape, working directory and environment, and takes only the typed
fields listed below; any other key raises, and so does a field that fails
its check. Every failure happens before a child is started.

| Tool | Shape | Lua fields | Child |
|---|---|---|---|
| `ir-build` | work | `target` | `ir-build --target <target>`, cwd `<active>`, `IRREDEN_BUILD_DIR=<active>/build` |
| `editor` | hand-off | `path`, `editor` (optional, a name from the fixed list) | `<editor> <resolved path>`, cwd `<active>` (D8) |
| `open-folder` | hand-off | `path` | `open` / `explorer` / `xdg-open` `<resolved path>`, cwd `<active>` |

`<root>` below is the base, and `<active>` is the active root, the base
until the launcher selects a worktree (D7-v2). A `path` is base-relative and
must also resolve inside `<active>`.

- **The root is trusted state, never a Lua value.** `<root>` is the checkout
  the launcher was built from (D7). CMake defines `IR_LAUNCHER_ROOT` on the
  `IRLauncher` target as `CMAKE_SOURCE_DIR`. Before any script runs,
  `main_lua.cpp` calls `IREngine::setToolRoot(IR_LAUNCHER_ROOT)`. That C++
  call canonicalizes the path, requires an existing directory, and may run
  only once: a second call raises. Lua can read the root
  (`IREngine.toolRoot()`) but has no call that changes it; the active root
  moves only to a discovered worktree, through the launcher-local selector
  (D7-v2). `spawnTool` raises
  in any process that never set a root, so no other creation gets the
  service. The service class takes the root as a constructor argument, so
  tests can point it at a fixture tree.
- **The tool root has one owner and no other engine reader.**
  `IREngine::setToolRoot` / `toolRoot()` live on `World` in `engine/world`,
  the owner `cpp-globals.md` sanctions; only the tool service and
  `handOff` read it there. The catalog (D3) and the image binding (D9) take
  their base as a bind-time parameter instead, so neither depends on this
  surface. `IRLauncher`'s `main_lua.cpp` calls `setToolRoot` first, then
  passes `IREngine::toolRoot()` to `bindLuaCatalog` and to the
  `bindWidgets` overload: one compile-time constant, one setter, two
  bind-time reads.
- **`target`** must pass `IRAsset::isTargetName` (D2): a CMake target
  name, which cannot start with `-`. `ir-build` forwards everything else to
  `cmake --build`, and anything after `--` to the native tool (for example
  `-- -C <dir>` under Ninja). So free-form `args` would be a second way out
  of the root, and the entry takes none.
- **`path` is root-relative and must resolve inside the root.** These are
  rejected:
  - an empty string or a NUL byte;
  - an absolute path, including a Windows drive (`C:`), a root-relative path
    (`\x`), and UNC (`\\host`);
  - any `..` component.

  The survivor is joined to `<root>`, and every existing component is
  resolved, following symlinks and Windows junctions
  (`std::filesystem::weakly_canonical`). The result must equal `<root>` or
  lie beneath it, compared component by component, never as a string prefix
  (`/src/IrredenEngine2` is not under `/src/IrredenEngine`). The child gets
  the resolved path, never the Lua string. Lua has no call that creates a
  symlink (`io` / `os` stay closed), so a check-then-spawn race needs another
  host process. That is outside this boundary.
- **The check is one function with one home.**
  `IRUtility::resolveContainedPath` in
  `engine/utility/include/irreden/utility/path_utils.hpp`:
  `std::optional<std::filesystem::path> resolveContainedPath(const
  std::filesystem::path &canonicalBase, std::string_view path)`. It returns
  `nullopt` for every rejection above. The base arrives already canonical,
  as `bindFiles` canonicalizes the run directory today. `engine/utility` is
  the file-and-path helper module: `IrredenEngineAsset` links it `PUBLIC`,
  scripting reaches it through `asset`, and `IrredenEngineWorld` links it
  directly. So the catalog (D3), `spawnTool`, the image binding (D9) and
  `IRFile` all reach it with no new CMake edge.
  It does not go in `common/` (compile-time constants only) or `asset/`
  (formats; a filesystem rule is not a format). The first engine child
  lands it beside `isTargetName` and retargets
  `IRScript::detail::resolveRunPath` to call it, so the tree holds one copy
  of the rule and the existing `IRFile` tests prove no behaviour change.
- **No caller-chosen cwd.** `ir-build` resolves its tree from
  `git rev-parse --show-toplevel` of its cwd. A cwd that is merely contained
  could still name a nested checkout under the root, such as the private
  `creations/game` clone. Building one runs that checkout's CMake. So the cwd
  is always `<active>`: the base, or a worktree that discovery reported and
  the launcher selected (D7-v2), never a Lua-chosen directory.
- **No caller-chosen build dir.** A configured build dir carries its own
  source dir in `CMakeCache.txt`, so `cmake --build` on another checkout's
  tree builds that checkout. The service therefore sets `IRREDEN_BUILD_DIR`
  to `<root>/build`, replacing the inherited value. `ir-build` honours that
  variable before worktree detection. `ir-run` exports it to its child, so
  the launcher (D6) inherits `build-launcher/installed/<id>/`, and without the
  override a launcher Build would compile the demo into the launcher's own
  tree. For
  every other tool the service removes `IRREDEN_BUILD_DIR` from the child's
  environment. Lua sets no environment variable. Run uses the same tree
  (D5): containment alone cannot tell `<active>/build` from a nested
  checkout's build tree, so neither service takes a build dir from Lua.

**Ownership and shutdown.** The service owns exactly what it must be able
to stop. A tool table entry has one of two shapes:

- **Work** (`ir-build`) is tree-contained. Its descendants (`cmake`, Ninja,
  the compilers) are the run, so `kill()` and teardown take the whole tree,
  and no work child outlives the engine.
- **Hand-off** (`editor`, `open-folder`) runs a launcher CLI (`cursor` /
  `code`, `open`, `explorer`, `xdg-open`) whose job is to pass the path to a
  desktop application and exit. The service owns the direct child only: it
  holds the tool slot until that child exits, drains and reaps it like any
  run, and `kill()` or teardown stop that child alone. Its descendants
  belong to the desktop session and outlive the call. There is no process
  group on POSIX and no job on Windows.

In both shapes the service holds the same handle, pipe, reap and slot for
the direct child. Only the kill set differs.

- **The service owns everything a run holds:** the child, its process tree,
  the output pipe and the line buffer. `ToolService` is a member of `World`.
  - The Lua handle is a value naming one run (an id plus a generation); it
    owns nothing. Garbage-collecting a handle does not stop the child.
  - A handle from an earlier run raises on `poll`, `exit` and `kill`.
  - Every handle method raises off the main thread, as `spawnTool` does.
- **There is no reader thread.** The service drains the pipe without
  blocking, on the main thread: on every `poll()`, and once per frame from
  the world loop while a run is live. On POSIX the read end is
  `O_NONBLOCK`; on Windows the service reads only what `PeekNamedPipe`
  reports. Lines wait in a bounded buffer whose oldest lines are dropped and
  counted. A script that stops polling cannot stall the child on a full
  pipe, and there is never a thread to join.
- **A work kill takes the whole tree.** `ir-build` runs `cmake`, which runs
  Ninja and the compilers, so killing the wrapper alone would leave them
  running. A hand-off kill signals the direct child only.
  - On POSIX the child starts as the leader of a new process group, with
    stdin on `/dev/null` so a read cannot stop it with `SIGTTIN`. `kill()`
    sends `SIGTERM` to the group, waits up to 2 s for the child to be reaped
    and the group to empty, then sends `SIGKILL` to the group, and reaps the
    child with `waitpid`. A member that ignores `SIGTERM` dies at the
    `SIGKILL` even when the child exited on the first signal.
  - On Windows the child starts suspended. It is assigned to a job object
    with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` before it resumes, and
    `kill()` is `TerminateJobObject` followed by the wait.
  - `exit()` after a kill reports the signal (or the job's exit code).
- **Teardown kills a live run.** `World::end()` destroys the service before
  any manager it could reach. A live run gets the same kill for its shape,
  the child is reaped, and the pipe and job handles close. The bound is the
  2 s grace plus one `SIGKILL` round trip. Nothing is detached or abandoned
  from the service's view of its direct child.
- **One child at a time, across both services.** `handOff` raises while a
  tool run is live. Run would otherwise block the main loop with a build
  still writing into the pipe, or start an executable the build is about to
  relink.
- **Stated limit.** If the launcher process itself crashes on POSIX, no
  destructor runs. The orphaned group finishes its build under the init
  process, and `ir-acquire` releases the cpu lock when the build ends. On
  Windows the job handle closes with the process, which kills the tree. A
  hand-off child has no group or job and keeps running.
- **Stated limit: an opener that execs.** An opener that execs the
  application instead of forking it (an `xdg-open` fallback with no desktop
  opener) makes the window the direct child. That window closes with the
  launcher, because the direct child is the one thing a hand-off kill stops.
- **Stated limit: a descendant on the pipe.** A hand-off descendant may keep
  the pipe's write end open. That is harmless: nothing waits on end of file,
  and the slot frees when the direct child exits.

The launcher's own update is not a tool run (D6); it happens after the
engine has exited.

A tool name outside the table raises; argv is never joined into a shell
command; on native Windows the extensionless wrappers run through
`IR_RUN_BASH` exactly as `handOff` does. The spawn, pipe and wait
primitives are factored out of `engine/hand_off_process.cpp` into one
platform file both services use.

Rejected: arbitrary `IREngine.spawn(argv)` — reopens what closing `io` / `os`
in Lua deliberately closed; `fleet-jobs` as the backend — the engine would
tail Python job logs through absolute paths `IRFile` refuses.

### D5 — Run is `handOff`; the launcher freezes while the demo runs

Run builds the child argv from the manifest preset (`--window-mode normal`
appended: a human is watching) and calls `IREngine.handOff`. The last frame
stays on screen, the gpu lease is lent, and the launcher resumes with the
result. This is identical on all three hosts today and needs no new
lifecycle; on native Windows a live launcher could not render anyway while a
child owns the gpu lock.

Three extensions to the hand-off contract:

- **`argv[0]` is a target name.** `runHandOff` refuses an `argv[0]` that
  fails `IRAsset::isTargetName` (D2), before the drain and before any child
  starts. It also places `--` ahead of `argv[0]` in the `ir-run` command, so
  `ir-run` stops reading options there. Today `handOff` accepts any first
  string. A Lua caller could pass `{ "--build-dir", "/elsewhere", "x" }`
  and choose the tree itself, defeating the fixed tree below. The check
  also keeps the result file name below to a single safe path component.
- **In a process with a tool root, the hand-off runs from `<active>/build`.**
  `runHandOff` passes `ir-run --build-dir <active>/build`, built from the
  active root (D4, D7-v2), never from a Lua value. A selected worktree that
  is gone refuses before the drain and launches nothing. Without it the child inherits the
  launcher's own `IRREDEN_BUILD_DIR` (`build-launcher/installed/<id>/`, D6)
  and looks for the demo in the wrong tree. Lua has no `buildDir` key, and
  `handOff` raises on any key other than `argv` and `resume`, so a passed
  directory fails at the call instead of being ignored. The reason:
  `ir-run` searches the directory it is given and executes a matching
  binary, and a root-contained directory can still be a nested checkout's
  build tree (`.claude/worktrees/pool-1/build`, `creations/game/build`).
  That is the boundary D4 fixes Build's tree to keep, so Run keeps it the
  same way. In a process with no tool root, `handOff` is unchanged: no
  `--build-dir`, and the child inherits the parent's `IRREDEN_BUILD_DIR`.
- `ir-run --result-file <path>` writes the `RESULT=` verdict it prints as
  JSON (`verdict`, `exe`, `exit`, `signal`, `argv`, `at`, and `reason` /
  `library` when the dynamic loader stopped the program). With a tool root,
  `handOff` passes `<active>/build/ir-run-results/<exe>.last.json` and surfaces
  the parsed verdict as `HandOffResult::verdict_` (Lua `r.verdict`); without
  one it passes no result file and `r.verdict` is absent. The catalog
  (D3) reads the same file for "last run" on every target, so a run from the
  shell shows up too.
- **Run builds what it knows is out of date.** A target the catalog marks
  Rebuild (D3) builds before the hand-off, and a failed build cancels the run.
  The mark is a timestamp estimate, and a wrong one costs a build with nothing
  to do on every Run. The scan does not read what an executable links: that is
  per-platform work on every browse.
- **A loader stop names its library.** When the result file carries
  `reason: missing-library`, `r.error` is `missing library <file name>`, and
  the launcher's result label puts it before the verdict.

Rejected: a detached child with the launcher live — a new spawn-and-reacquire
mechanism, and it blanks on Windows regardless; exit-and-relaunch — loses
in-memory state and needs a file handoff for the verdict.

### D6 — The launcher builds into its own tree and updates on demand

`engine/tools/bin/ir-launcher` configures `<checkout>/build-launcher/` with
the host's preset (`-B` override) on first use and builds `IRLauncher` there.
The launcher itself builds and runs creations in `<checkout>/build`, so a
broken worktree build never takes the launcher down.

**The launcher runs from an installed copy.** The build output is never the
running program.
- After a successful build, the script copies the executable's directory
  into a versioned directory `build-launcher/installed/<id>/`, where `<id>`
  is a UTC stamp and the script's pid (`20261018T071500Z-48213`), so two
  updates in the same second never share a name. It holds the executable and its
  staged `data/`, `shaders/`, `scripts/` and runtime DLLs.
- `build-launcher/installed/current` is a one-line file naming the live
  `<id>`.
- The launcher runs as `ir-run --build-dir build-launcher/installed/<id>
  IRLauncher --window-mode normal --supervised`. `ir-run` needs only an
  existing directory and finds the executable by name beneath it, so no
  `CMakeCache.txt` is involved.
- The copy is needed because `<target>Assets` stages scripts and shaders
  before the link. A build that fails to compile can still leave new
  `scripts/` beside the old executable.

**`ir-launcher` is the supervisor, and an update is committed after the
engine exits.** It loops:
1. It runs the installed launcher and waits for it. `ir-run`'s interactive
   path `exec`s the executable, so the exit code reaches the script
   unchanged.
2. If the exit code is `kUpdateRequestedExit`, it installs an update and goes
   back to step 1. The value is chosen apart from 0, 1, 2, `ir-run`'s 75 and
   76, and the signal range from 128 up.
3. Any other exit code ends the loop, and the script exits with that code.

After a commit it releases the lock and `exec`s itself, so the supervisor and
the copy it opens come from one source.

**A Dock launch opens first and updates behind the window.** The installed
copy starts before any network or build step. A background worker then
refreshes the source (below), builds, and stops at a complete
`installed/<id>.staging/` named by `build-launcher/staged`. It never writes
`current`: the commit (steps 3–5 below, with the live `save_files/` carried
then) waits until the launcher has closed, so settings changed during the
session are kept. How a session ends:

| The launcher | The update | What happens |
|---|---|---|
| exits 86 | staged | commit and reopen, no build |
| exits 86 | running | finish it under the notice, commit, reopen |
| exits 86 | ended with nothing staged, or with a build that matches | a foreground build under the notice |
| exits 0 | staged | commit; the next launch is new |
| exits 0 | running | cancel; compiled objects stay |
| fails | staged or running | finish, commit, reopen once |
| exits 0 or fails | ended with a build that matches | drop that build; nothing reopens |
| exits 87 with a request | any | cancel a running update, commit a staged one, switch the branch, reopen |

**A build that matches the installed copy is no update.** Most commits change
nothing the launcher holds, and their build comes out as the installed copy
already is. The worker compares the staged copy with the live one, leaving out
the two things only an installed copy has (`irreden-source-revision` and
`save_files/`). A live copy `ir-run` would not start, because its executable
lacks the owner's execute bit, never matches. When the two match, the worker
moves the live copy's revision to the source it built and writes `current`, so
the header asks for no restart and the next launch builds nothing. It names the
copy in `build-launcher/matched`, which only the supervisor of that session
reads. When it has been waiting under the notice since the launcher closed, as
the "running" rows for 86 and for a failure say, it installs and opens that
copy with no second build. Any other end of the session drops it. When the two
differ the worker names the copy in `build-launcher/staged`. Neither file is
written before the comparison ends: a session that quits during it installs
nothing, and recovery drops the copy, as it drops a matching one. Only the
background update compares: an update asked for from the window or by
`--update` is installed whatever it holds. The revision is therefore the newest
source the copy is known to equal a build of, and no longer always the one it
was compiled from.

The "fails" row is how a broken installed copy is replaced from the Dock. "Once"
survives the `exec` as an internal flag. A staged copy whose supervisor was
interrupted is kept by recovery and committed by the next launch.

With no window to show, the script shows an `osascript` notice with a Stop
button: on first use, and for any build that runs after the launcher has
closed. It activates itself, because a dialog from an app that is not in
front waits unseen.

**One status file is the contract between script and window.** The launcher
finds its name in `IR_SUPERVISOR_STATUS`
(`build-launcher/launch-status`): `key=value` lines
`state` (`checking`, `current`, `updating`, `ready`, `skipped`, `failed`),
`installed`, `source`, `reason` and `log`, written before the launcher starts
and replaced atomically. While its build runs the worker adds `percent`, the
last progress the build printed, and `elapsed` seconds, and writes the file
again when the percent or the minute changes. The percent never falls and
stops at 99, because the last build steps all print 100 and `ready` is what
says the build is done. The header shows both after "Updating" and redraws
only that text, so an open worktree picker stays open. The worker writes them
only for a live copy whose `scripts/update_status.lua` reads them: an older
copy takes every rewrite for a new status, logs it and builds its header
again. The launcher polls the file at most once a second and ignores unknown
keys. When the installed revision differs from the source or
is unknown, the header says so with the state; `ready` turns "Update" into
"Restart". `failed` shows at an unchanged revision too, since an update can be
requested for local work. The name is an environment variable and not an
argument because an older copy exits on an unknown argument and ignores an
unknown variable. A copy that is behind also gets `--update-failed` with the
launch log, the one message an older copy can show; a copy that reads the
status file shows that instead.

**A nested checkout follows the branch it is on, and the supervisor is the
only process that runs git in it.** A nested checkout is a `creations/<name>`
that is a real directory holding a real `.git` directory: a private creation
with a repository of its own, which the engine checkout ignores. That rule is
the only source of a name; a worktree (whose `.git` is a file), a symlink and
a deeper path are not nested checkouts. Neither is one whose `.git` git
cannot use as that directory's own repository: empty or damaged, with its
files elsewhere, or sharing another repository's branches. Every git command
in a nested checkout names its `.git`, because git left to look for a
repository climbs to the engine checkout; one that breaks while the launcher
runs makes the command fail. After the engine's own refresh, the
Dock worker fetches each one and fast-forwards it to origin's branch of the
same name. No pin is stored: the branch that is checked out is the branch
followed. The checkout is left exactly as it was, with the reason reported,
when it has a modified or untracked file, is on no branch and follows none,
has an unfinished merge, rebase, pick, revert or bisect, is on a branch
origin lacks, has commits origin lacks, has history that is not a
fast-forward, or cannot be fetched. A fetch that succeeds is not proof that it
saw the branch: a narrowed refspec leaves it out and keeps the old
remote-tracking ref. So the branch and its commit must be in the `FETCH_HEAD`
that fetch wrote, or the checkout is skipped. The fetch prunes, so a branch
origin has deleted counts as one origin lacks and is no longer offered. git's status
hides an ignored file, and a merge or a switch would replace one the incoming
revision tracks; both run with `--no-overwrite-ignore`, so they stop instead
and the file stays. None of those changes the engine refresh or the launch.
The engine checkout keeps its own default-branch rule and is never switched.
Branches are compared by full ref name, so a tag that shares a branch's name
changes nothing.

**A branch another worktree holds is followed from origin.** git allows one
checkout of a local branch, so the nested checkout takes the commit of origin's
branch with a detached HEAD, and the supervisor writes
`.git/irreden-launcher-follow` there: `branch=<name>`, `commit=<HEAD>` and
`move=<hash of the branch, HEAD's newest reflog entry and the number of entries
equal to it>`. Later Dock launches fast-forward that HEAD to origin's branch
under the same rules as above, and rewrite the record. This is safe for these reasons:

- The other worktree has its own HEAD, index and files, and the switches here
  write none of them. They write no local branch either, so the branch it holds
  stays where its owner left it, with its unpushed commits.
  Only the shared objects and origin's remote-tracking refs change, as in any
  fetch.
- Work that is only in that worktree is not shown. The launcher says so: the
  header reads `<branch> (origin)` and the notice names origin.
- The record is untrusted. It counts only when it is, byte for byte, the one
  the supervisor would write for HEAD as it is now, and a symlink never counts.
  A commit, switch or reset by hand in the checkout changes the newest reflog
  entry and ends the following, also when HEAD comes back to the same commit;
  the next launch drops the record. A reflog entry's time is in seconds, so a
  move by hand can write the same entry again; the number of equal entries then
  differs. A lost or cut-short record does the same,
  and so does one with another branch's name in it, since `move` covers the name.
  The checkout is then on no branch, and nothing moves it.
- Without evidence of the move there is no following. The newest reflog entry
  must exist and be for the commit HEAD is on. In a repository that keeps no
  reflog the switch still shows origin's commit, and the notice says that it
  will not follow.
- Following only moves forward. When origin rewrites the branch, the checkout
  stays and the branch can be chosen again, which takes the new history.
- A signal waits until the switch and its record are both written.

**A change by hand during a refresh.** git has no move that takes the state of a
checkout as a condition, so a change is seen up to a named point and not after it.

- *What git's own command keeps, at any moment.* The moves are
  `merge --ff-only --no-overwrite-ignore` for a checkout on a branch and
  `switch --detach --no-overwrite-ignore` for a followed one, never with force,
  stash, reset or discard. The merge also names `--no-autostash` and
  `--no-squash`, since `merge.autoStash` or a branch's `mergeOptions` would turn
  them on. A changed, untracked or ignored file that the move
  would overwrite stops it. A branch moves only forward, and the move of a
  followed checkout writes no branch. Another worktree's HEAD, index, files and
  branch are not written.
- *What the supervisor reads.* Three things: whether the tree is clean, whether a
  merge, rebase, pick, revert or bisect is unfinished, and how HEAD stands (on
  which branch, or following origin's by which recorded move, and at which
  commit; a branch and a follow of its namesake at one commit are different). The
  tree and HEAD are read before the fetch. All three are read after it, and again
  as the last thing before the move. A difference from the standing before the
  fetch, a tree that is no longer clean, or an operation begun after the second
  read skips the checkout with "checkout changed during fetch"; an operation that
  the second read finds is named as unfinished. The commit to move to is fixed
  after the fetch, so it cannot change under the move.
- *After the last read* only what git keeps still holds. A change made then, before
  git itself starts, has these outcomes:

  | Checkout | Change by hand | Result |
  |---|---|---|
  | on a branch | put on another branch at the same commit | that branch is moved forward to origin's commit of the first one; the first stays |
  | on a branch | put on a branch with a commit origin lacks, or a commit made | nothing moves |
  | on a branch | detached at the same commit | HEAD goes to origin's commit, detached; the branch stays |
  | follows origin's | put on the local branch | HEAD goes to origin's commit, detached; no branch is written |
  | follows origin's | a commit on the detached HEAD | HEAD goes to origin's commit; the commit is on no branch and only the reflog names it |
  | either | an edit to a file origin's commit changes | nothing moves; the edit stays |
  | either | a new file that is not in the way | the checkout advances; the file stays |

  Where nothing moves the reason is "fast-forward failed"; the others report
  `advanced`. #7236 holds the question of closing the first row and the commit
  left to the reflog.

A switch request is judged again in full when it is applied, and the same limit
applies between that check and its `git switch`.

The launcher reads the result from the file `IR_SUPERVISOR_CHECKOUTS` names
(`build-launcher/checkouts`), in the status file's `key=value` form and
replaced atomically. A `checkout=<name>` line opens a record, followed by
`branch`, `revision`, `state` (`unknown`, `current`, `advanced`, `skipped`),
`reason`, `follows=origin` when HEAD is detached on origin's branch, `blocked`
(why it can be switched to no branch now, or empty), and one `option=<branch>`
line per branch it offers. The options are the names of local branches and
origin's together, once each, dated by the newer of the two tips, newest first,
ties by name, 24 at most; so the cap drops the oldest. After each option come
its own fields: `option_time` (committer time), `option_tip` (`local` or
`origin`, the tip a switch uses), and when they apply `option_held=1` (another
worktree has it checked out or is rebasing it), `option_differs=1` (the two
tips differ), `option_moved=1` (the followed branch can be chosen again) and
`option_refusal` (why it cannot be chosen). `default=<branch>` with the same
`default_` fields names origin's default branch, read from
`refs/remotes/origin/HEAD`, also when it is past the cap. Without that ref no
default is guessed. When the ref names a branch origin no longer has, `default`
carries that as its refusal, also when a local branch of the name is left; that
branch keeps its own `option` line. A reader ignores unknown keys, so an older
copy still reads the names. A `notice=` line ahead of the first record is the
outcome of the last switch request and is written for one session.

Each record is a button in a row below the window header, `<name>: <branch>`;
the row is absent, and takes no space, without a record. The button opens the
chooser page for that checkout in one click. The buttons wrap to three rows at
most, with whole captions while they fit; past that long captions are cut, then
the buttons are split into pages that two buttons at the end of the third row
turn, so every checkout keeps a button with its name and branch. In a window too
short for both, the Launch panel leaves out its option controls. Settings opens
the same page from its title row. The page shows one record at a time, with its
state, the branches as rows with their age and remarks, Switch, and Default
branch, the one control that returns to origin's default. With more than one record a
dropdown above them picks which. A branch that cannot be chosen is dimmed,
the reason shows when it is selected, and the button it applies to is off, so
a refusal shows before the window closes. The page has the whole panel, and
its rows take the space that is left, so its controls fit every panel in which
the Save button does, at each text scale. A skip, an advance and a notice are
also logged in the window. When a record's revision or branch changes after
the first read, the launcher scans the catalog again, since the checkout now
holds other manifests.

**Switching a branch is a request the launcher writes and the supervisor
checks.** `IRLauncher.requestCheckoutSwitch(name, branch)` writes two lines,
`checkout=<name>` and `branch=<branch>`, to the file `IR_SUPERVISOR_REQUEST`
names (`build-launcher/checkout-request`), closes the window, and `main`
returns `kCheckoutSwitchExit` (87). The supervisor treats the file as
untrusted text. It must be those two lines byte for byte, at most 1024 bytes,
and it only selects: the name must equal one this script discovers and the
branch one it offers for that checkout, the 24 the launcher shows or origin's
default and no other, and the script's own copy of each is what reaches git and
the log. The reasons in the report only inform; each is read again before the
switch. The switch is `git switch --no-guess`, with `--create … --track` only
for a branch origin has and the checkout lacks, and `--detach` with origin's
commit for a branch another worktree holds. Nothing is forced, stashed or
discarded. A switch is refused when the checkout has local changes, an
unfinished merge, rebase, pick, revert or bisect, or a detached HEAD with
commits that are on no branch; when another worktree holds the branch and
origin has no copy; and when the branch tracks a file where the checkout has an
ignored one. Every refusal becomes the next session's notice. Exit 87 with no
request file is an ordinary failed exit, so a copy that returns 87 for
another reason cannot reopen without end. A terminal `ir-launcher` writes the
checkouts file and honours a switch but fetches nothing.

**The launcher build takes a fixed share.** It asks for 4 CPU slots, at most
half the budget and at least 1, unless `IR_BUILD_JOBS` or `per_build_max` is
set. Four is the measured size: it was granted beside live fleet builds and
rebuilt a two-month-old tree in about three minutes. The supervisor passes
the share as an explicit `-j`, so `ir-build` waits for exactly that many
slots. A Dock launcher's environment caps its own Builds at the rest of the
budget, or a Build pressed in the window would wait for the background
update. Such a Build names no `-j`, so `ir-build` starts it with the slots
that are free, never under 2, when other builds hold part of that rest.

**Nothing outlives the supervisor.** The launcher, the worker, each build and
the notice run in process groups of their own. On SIGINT, SIGTERM and cancel
the script collects the group of every descendant, a Build the launcher
started included, sends SIGTERM, waits a bounded time, then sends SIGKILL.
The fast-forward is the exception: a signal during `git merge` leaves the
user's checkout half updated, so it always finishes first. Native Windows has
no Dock mode and forwards the signal to its one child.

`build-launcher/launch.log` records each launch: the time, the refresh result
and reason, both revisions, the update decision, the outcome, and a launch
refused because another holds the lock. It is cut to its newest half at
256 KiB.

The in-app "Update" button calls `IRLauncher.requestUpdate()`. This
is a launcher-local binding that `main_lua.cpp` registers; it is not part of
the engine-wide `IREngine` table. The call sets a flag and closes the
window. `main` returns `kUpdateRequestedExit` after `IREngine::gameLoop()`
returns, so every manager has already been torn down. That includes the D4
`ToolService` and any build it was running. The binding exists only under
`--supervised`, which only `ir-launcher` passes. Without that flag the
button is hidden, because nothing would act on the exit code.

**One writer per checkout.** Two invocations can reach `installed/`: the
supervisor loop and a shell `ir-launcher --update`. Unserialized, they
break the invariant below. Updater A finishes step 3 with `installed/<a>/`
complete. Updater B's recovery then sees `current` still naming the old
copy and removes `<a>`. A's step 4 then points `current` at a directory
that no longer exists. So every write to `installed/` happens under one
lock.
- **The lock** is `build-launcher/lock/`, scoped to the checkout's launcher
  tree. It uses the primitive `ir-acquire` uses
  (`engine/tools/lib/concurrency_helpers.sh`), once #4546 lands, and
  reaches it only through the helper's functions: `_ir_try_lock` to acquire
  or seed, `_ir_lock_holder` to read the holder, and the helper's release.
  The record layout inside `lock/` belongs to the helper; neither the
  launcher nor its suite names a file there. What the helper guarantees:
  - Ownership is an exclusive record (pid, the native-Windows two-runtime
    token, and a generation nonce); exactly one contender creates it.
  - A dead holder's lock is transferred, never removed. Only the contender
    that claims that generation's reap marker may replace the record, and
    only while the record is unchanged.
  - Release renames the directory away before deleting it.
- **Exclusion holds for stale holders too.** Both double-win paths in
  today's `_ir_try_lock` are reproduced in #4546:
  - two contenders reclaim the same dead holder, and the second `rm -rf`
    removes the first one's new lock;
  - a contender reads a live creator's lock between its `mkdir` and its
    `pid` stamp, takes the empty record as stale, and removes it.

  Either one is the two-writer interleaving above, so the launcher
  creation slice is blocked by #4546 and does not ship a launcher lock on
  the current primitive.
- **The supervisor holds it for its whole life:** recovery, every launch,
  and every update, until the script exits. `--update` holds it from
  recovery through step 5. Nothing reads or writes `installed/` before
  taking it. So one launcher runs per checkout, matching D7's single root.
- **Contention fails fast.** A second invocation (a second `ir-launcher`,
  or `--update` while a launcher runs) does not wait. It prints the
  holder's pid and exits non-zero, having touched nothing under
  `installed/`. While a launcher runs, the in-app button is the update
  path.

**The update step** commits with one atomic file replace:
1. The script reads `HEAD`, builds `IRLauncher` in `build-launcher/` and
   writes the output to `build-launcher/update.log`.
2. It copies the new executable directory into `installed/<id>.staging/` with
   the revision read in step 1, and names it in `build-launcher/staged` (a
   background build that matches the live copy is named elsewhere, above). A
   checkout that moved during the build then reads as ahead of the copy.
3. It copies the live installation's `save_files/` (which holds
   `launcher.irkv`, D8) into it and renames `installed/<id>.staging/` to `installed/<id>/`. The directory
   is now complete.
4. It writes `installed/current.tmp` and replaces `installed/current` with
   it in one rename (`mv -f`: `rename(2)` on POSIX; MSYS2's `mv` is
   `MoveFileEx(MOVEFILE_REPLACE_EXISTING)`, atomic for a file on NTFS).
5. It removes, best effort, every `installed/*/` that `current` does not
   name.

First use is steps 1–4 with nothing to carry. `ir-launcher --update` from a
shell runs recovery and the update step without the loop, and exits
non-zero on failure.

**macOS has one persistent LaunchServices identity.** `ir-launcher
--install-app` creates `$HOME/Applications/Irreden.app` with bundle identifier
`dev.jakil.irreden.launcher`. Its small executable wrapper records the
checkout's absolute supervisor path and safely quotes paths containing spaces.
The bundle path and identifier never point into `build-launcher/` and remain
stable while the installed launcher changes. The checked-in Irreden logo is
converted with macOS `sips` and `iconutil` during installation; launching the
app needs no packaging tool.

**Windows has a Start menu shortcut with the same identifier.** `Irreden.cmd
--install` compiles `creations/launcher/windows-starter.cs` with the .NET
Framework compiler that Windows includes, into `%LOCALAPPDATA%\Irreden`, and
points `Irreden.lnk` at the result. That starter runs the checkout's
`Irreden.cmd` with no console window and logs its output beside itself. It
shows a notice with the newest line while no window of the start is on screen,
and the end of the log when the start fails. The shortcut, the starter and the
launcher (config key `application_id`) carry `dev.jakil.irreden.launcher`, which
is what lets the taskbar keep them on one button. The icon is
`creations/launcher/irreden.ico`, written from the logo by
`scripts/launcher-icon.py`.

The worker of an app launch offers the checkout a conservative source update. It
fetches `origin` and fast-forwards only when the worktree is completely clean,
the checked-out branch is `origin`'s symbolic default branch, and the remote
tip descends from the current commit. It rechecks the worktree, branch and HEAD
after the fetch. Dirty and untracked work, another branch, detached HEAD,
missing default-branch metadata, divergence, and fetch failure leave the
checkout unchanged and continue with the selected installation. A clean
checkout advanced locally can still refresh the launcher while offline.

Installation and removal fail closed around a foreign app at the managed path.
The ownership marker binds the bundle to its checkout, and uninstall verifies
both that marker and the bundle identifier. It removes only the app;
`build-launcher/`, its logs, installed runtime and settings remain available
for recovery or reinstall.

**Invariant.** `current` is written only by the lock holder, only after the
directory it names is complete, and only by an atomic replace. At every
instant `current` names a runnable launcher, and the previous launcher is
never removed before the new one is live.

**Recovery** runs under the lock, first in every loop pass, in `--update`,
and on first use:
- Remove every `installed/*.staging/` but the complete one
  `build-launcher/staged` names, which still waits for its commit.
- If `current` names a directory holding the executable, remove every other
  `installed/*/`: the orphan of a crash between steps 3 and 5, or of a
  failed step 4.
- If `current` is missing or dangling, the launcher is not installed, and
  the script runs first use. That path deletes nothing but `.staging`
  directories.

**Failure arms.** A failure in steps 1–4 relaunches the copy `current`
still names, and the status file says `state=failed` with the root-relative
log of the step that failed. A background build that fails reports the same to
the open window. The launcher shows a banner and a button that opens that log;
the relaunch also gets `--update-failed build-launcher/update.log`, for a copy
too old for the status file. An interrupted script leaves the same states,
cleared by recovery at the next start.
- Step 1 fails: nothing changes.
- Step 2 or 3 fails or is interrupted: the `.staging` directory goes at
  recovery.
- Step 4 fails: `current` still names the old copy. The new directory is an
  orphan, removed in step 5 of the same pass or at the next recovery.
- Step 5 fails (a handle held open on Windows): logged, retried at the next
  recovery, never fatal.

An interrupt anywhere leaves at most one `.staging` directory and one
orphan. No process waits for its parent, and no child outlives the script.
Nothing has an installed executable open while the update runs, which
matters on Windows, where a running `.exe` cannot be overwritten or
removed.

**Stated limit.** A supervisor killed with `SIGKILL` leaves its launcher
running under a dead holder pid. The next invocation takes the lock over,
and a later update can remove the directory that orphan runs from.

Rejected:
- Locking only around the update step. Recovery and step 5 in a shell
  update would still remove the copy a running launcher executes from.
- Waiting on a held lock. A shell `--update` would block until a GUI
  session ends.
- A kernel advisory lock (`flock`). It needs no stale reclaim, but macOS
  ships no `flock(1)`, and on native Windows MSYS2 and Git for Windows each
  emulate it inside their own runtime: the two-runtime gap the primitive's
  Windows token exists to close.
- Swapping `installed.next/` → `installed/` → `installed.prev/` with two
  directory renames. Between the first rename and the second, no
  `installed/` exists. A failed second rename, or an interrupt in that
  window, strands the launcher even though the previous copy survives, and
  recovering it needs a bespoke three-name state machine.
- Another target in `build/`: any engine compile break kills the launcher.
- A packaged zip: isolated, but updating is manual.
- A detached `ir-launcher --update --relaunch` child spawned by the
  launcher, which waits for its parent to exit. A spawned tool belongs to
  `ToolService`, which kills it at teardown (D4). Exempting this one child
  would need a second, detached launch path with its own handle and reaping
  rules on each OS.

### D7 — Roots: the base checkout, then its worktrees

**The v1 invariant, kept.** The *base* is the checkout `IRLauncher` was
compiled from (`IR_LAUNCHER_ROOT`, D4). It is set once and never moves. There
is no `--root` flag, because a command-line root would let any `handOff`
parent aim a launcher at another tree and build it. `--catalog-root <path>`
names only the source of a read-only catalog scan. It is base-relative and
goes through the same check, so the fixture tree that the v1 GUI sessions and
render-verify show lives inside the checkout. Its rows run in the base: the
launcher gives every one of them the root `.`, and the path never joins the
root list or the picker, so `--catalog-root` grants no execution authority.
Unit tests point the C++ services at a fixture tree through their
constructors.

#### D7-v2 — Worktree roots and the picker

- **The root universe.** A root is named by an id, never a path. The ids are
  `.` (the base) and `.claude/worktrees/<name>`, where `<name>` is exactly
  one component that is not empty, `.` or `..`. A worktree id is live when
  `<base>/.claude/worktrees/<name>` is a real directory (no symlink on the way
  down), its `.git` is a regular file, not a symlink (the marker
  `git worktree add` writes), and its `creations/` is a real directory.
  Discovery reads only that; it never runs Git, and a missing, malformed,
  symlinked or broken entry is skipped. Nested checkouts are not roots:
  `creations/game`, a worktree under a worktree, `~/src`. The check has one
  home, `IRUtility::resolveWorktreeRoot` / `discoverWorktreeRoots`
  (`engine/utility`), which the catalog, the tool service and the launcher
  binding all call.
- **Configured roots live in settings (D8) as data, never authority.**
  `launcher.irkv` holds a sorted `roots` list and `active_root`. Load keeps
  only the stored ids that fresh discovery reports, always adds `.`, and
  falls back to `.` when the stored active root is gone. The base cannot be
  removed. The settings panel lists each discovered worktree with ADD or
  DROP; there is no free-form path field.
- **One base, one active root.** `ToolService` holds the immutable base
  (`setRoot`, one-shot, D4) and an active root, initially `.`.
  `selectRoot(id)` resolves the id under the base and refuses an id that is
  not a live worktree, or another root while a tool run is live (re-selecting
  the active root only re-checks it). Every request re-resolves the active
  root, so a worktree deleted after it was selected starts nothing. Lua
  reaches selection only through the launcher-local
  `IRLauncher.selectRoot(id)`, which first checks the id against fresh
  discovery; there is no general `IREngine` Lua setter.
- **Process state follows the active root; paths stay base-relative.**
  `ir-build` runs the fixed wrapper resolved beside `IR_RUN_WRAPPER` or on
  `PATH`, never a script from the selected checkout, with cwd `<active>` and
  `IRREDEN_BUILD_DIR=<active>/build`. `ir-build` builds the tree its cwd and
  that variable name, so this is per-root routing. `handOff` passes
  `--build-dir <active>/build` and its result file below it (D5). Every
  catalog, image and tool path stays relative to the base: creation
  directories, thumbnails, docs, executables, verdicts and archives. An
  `editor` / `open-folder` path must also resolve inside the active root.
  The launcher's own files (its log, the update log) open through
  `IRLauncher.spawnBaseTool`, a base-scoped `editor` / `open-folder` that
  cannot build, cannot hand off, and leaves the active root alone.
- **The catalog aggregates configured roots.** `IRCatalog.roots()` is
  discovery, and `IRCatalog.scanRoots{ roots }` scans each listed root once,
  in id order, against its own `<root>/build`. It raises for an id not
  spelled as a root id and skips one that is no longer live. `creation.root`
  is the root id. Manifest docs resolve inside the scanned root, then are
  expressed base-relative, so two worktrees naming `docs/x.md` open their
  own copies. `scan` and `assets` are unchanged.
- **Selection and actions re-confirm the root.** Selecting a creation selects
  its root. Build, Run, Package, Open in IDE, Open folder and docs actions
  each select the creation's root immediately before they dispatch, and Run
  does it again just before the hand-off. A refused or vanished root logs the
  reason and launches nothing, so no action inherits a stale picker choice.
- **The picker switches without a restart.** A picker change selects the
  root, clears the creation selection and closes the settings panel, and
  re-indexes the asset panel for that root. It does not rescan the catalog.
- **One configured root looks like v1.** With one configured root the tree
  has no root tier and the header has no picker. Scripted runs start from
  empty settings, so every v1 session and the render-verify reference stay
  single-root on every host. With two or more, each root is a top-level
  group holding its own groups and Unsorted, and the header picker lists the
  roots.
- **Identities are root-qualified.** Favourites stay keyed by the
  base-relative `creation.dir`, which is already unique across roots.
  Presets are keyed `<creation.dir>|<target>`, and tree folds by
  `<root>`-qualified group paths. A preset stored under a bare target name
  applies once to the base-root creation with a target of exactly that name;
  a name no base-root target carries is dropped, never guessed from a display
  name. The next save writes only qualified keys.
- **The validator-only exception.** The `multi_root` GUI session needs a
  deterministic two-worktree tree, and git drops a nested `.git` from a
  commit. So, chosen only by the compiled `--gui-session` enum and never by a
  Lua value, the launcher copies `creations/launcher/test/multi_root/` to a
  fresh tree under its run directory, writes the worktree's `.git` marker
  and the invalid candidates, and makes that tree the base for the catalog,
  the image binding and the tool service. It also points `IR_RUN_WRAPPER` at
  the committed stub `ir-run`, with the stub `ir-build` beside it. The
  `run_freshness` session does the same with one root, copied from
  `test/run_freshness/`, because its file times must be set. Every other run
  uses `IR_LAUNCHER_ROOT`.

Rejected: a free-form root path or `--root` (D4's reason); trusting a stored
root as a path; arbitrary nested checkouts as roots (D6 refreshes and switches
the ones under `creations/`, which the base catalog already lists);
auto-scanning `~/src`; catalog paths relative to the active root (they would
break thumbnails, favourites and cross-root identity); rebinding the catalog
or the widgets on every switch; a root passed with each Lua tool request.

### D8 — Settings in `.irkv`; the IDE is a per-host setting

Launcher settings live in the launcher's own run dir through `IRSave`
(`save_files/launcher.irkv`): editor command, favourites, root-qualified
collapsed groups, last preset per creation target (`<creation.dir>|<target>`),
panel layout (the dockspace serializer), and the configured `roots` and
`active_root` (D7-v2, revalidated against discovery on every load). Closing the
window stores the panel layout alone; the other panel edits wait for Save. The `editor`
tool (D4) runs one entry of a fixed C++ list (`cursor`, `code`) resolved on
`PATH`. The settings panel stores the entry's name, and a stored value
outside the list falls back to the first entry found. A stored string is
never run as a command, because `.irkv` is writable from Lua. `open-folder`
runs the host's `open` / `explorer` / `xdg-open`. Both take one D4-checked
`path`: the creation directory or a docs file. Both are hand-offs (D4): the
editor window outlives the call, so Open in IDE followed by Build, and
closing the launcher, leave it open.

### D9 — Previews: live viewports for voxels, a trixelized image widget for PNGs

- A selected `.vxs` or prefab is loaded into a hidden entity
  (`IRAsset.loadVoxelSet`, `Prefab.spawn`) and shown through
  `IRRender.createViewport` in the asset panel with yaw drag; nothing is
  pre-rendered.
- `IRGui.makeImage(x, y, w, h, path)` is a new widget (`WidgetKind::IMAGE`,
  `C_WidgetImage`, `WIDGET_RENDER_IMAGE`): the PNG is box-filtered into the
  widget's trixel rectangle (a texel is two pixels wide, one tall) and
  written into the GUI canvas like any fill. Thumbnails read on-brand; the
  rendering is exact enough to recognise a scene, not to inspect pixels.
- **The image `path` follows the D4 path model.** It is relative to the
  *image base*, a bind-time parameter with the `bindFiles` shape:
  `IRScript::detail::bindWidgets(LuaScript &, const std::filesystem::path
  &imageBase)`, plus the existing `bindWidgets(script)` overload, which
  defaults the base to the run directory, the tree `IRFile` is already
  confined to. The launcher passes its tool root; every other creation
  keeps the run directory. The widget never reads `IREngine::toolRoot()`,
  so there is no runtime branch on it. `IRGui` is an engine-wide table, so
  the widget must not become a host-file read for an arbitrary creation.
  The check runs once, in the Lua binding, through `resolveContainedPath`
  (D4), before the prefab call. `IRPrefab::Widgets::makeImage` and
  `C_WidgetImage` take the resolved path, trusting their C++ callers as
  `IRFile`'s internals do. `IRGui.makeImage` and `IRGui.setImagePath` raise
  before the file is opened or decoded when the path:
  - is empty or holds a NUL byte;
  - is absolute;
  - has a `..` component;
  - resolves outside the base, through a symlink or as a sibling that has
    the base as a string prefix.

  An in-base path that is missing or is not a PNG draws the placeholder and
  logs once, because a thumbnail can vanish between the scan and the draw.
  The catalog's paths are tool-root-relative (D3), so the launcher passes
  them through unchanged. `IRUIWidgetsDemo` stages its test PNG into its run
  directory.
- A creation's thumbnail is `thumbnail` from its manifest, else the first
  render-verify reference for the current preset, else its newest
  `save_files/screenshots/*.png`, else a placeholder.

Rejected: cached PNG thumbnails for voxels — needs a thumbnail job before
anything shows; the sprite layer for thumbnails — pixel-exact, but it
composites under GUI panels, so the layout would have to leave holes.

### D10 — Asset browser v1: voxel entities, prefabs, screenshots

`IRCatalog.assets` indexes `assets/voxel/entities/**` (`.vxs` with the mode,
bounds and frame count read from its binary header, prefab manifests with
their parts), every creation's `data/`, and the PNGs under
`test/references/` and `save_files/screenshots/`. The panel lists them by
kind with those fields (mode, bounds and frame count from the `.vxs` binary
header; parts from the prefab manifest) and previews on select (D9). Writing, renaming and tagging assets are not in
scope; the asset's own tool is.

### D11 — Non-goals

No fleet integration (jobs, PRs, claims); no export button, and the Package
button (see UI) builds the archive only: the clean-box smoke stays with the
cross-host-shippability objective; no target renaming; no root outside the
base and its immediate `.claude/worktrees/*` (D7-v2); no embedding a running
demo in the launcher window.

## UI

A four-zone dockspace (`ui_dockspace` layout API, serialized to settings):

- **Header.** Title, the worktree picker (only with two or more configured
  roots, D7-v2), the fixtures filter, Settings, and the supervised-only Update.
  Below it, only with nested checkouts, a row of buttons names each one and its
  branch and opens its branches (D6). Past three rows, two buttons page through
  them.
- **Left — catalog tree.** Groups from `group` paths, collapsible, with a
  filter text input over name, tags, description and tier. Favourites float to
  a pinned group. Invalid manifests and manifest-less directories show in a
  trailing "Unsorted" group. Each row carries its first target's tier, marked
  `+` when its targets differ. A creation whose every target is a fixture is
  listed by default in the `perf` group. Other fixtures appear when Fixtures is
  on or a typed filter matches them. The Fixtures setting starts off, persists,
  and its button counts what it hides.
  With two or more configured roots each root is a top-level group over its own
  groups and Unsorted.
- **Center — details.** Thumbnail, name, description, docs links (open in
  editor), tags, the creation's root when two or more are configured, and
  one row per target: display name, built state and mtime,
  last verdict with time, preset dropdown, Build, Run, Open in IDE, Open
  folder. A target with `package` also gets Package, which builds
  `<name>Package` through the same `ir-build` tool slot as Build, and a
  "latest package" line. That path is the newest `<name>-<os>-<arch>.zip`
  directly under the build directory, as `IRCatalog.scan` finds it
  (`packagePath`); it may predate the last run, whose own result is its exit
  line in the log. Above the targets, one row per effective `source` entry of
  the selected target (at most three): the path, which opens in the editor, and
  its note. A creation with fixture and other targets lists the fixture ones
  only while the fixtures filter is on or while one is selected.
- **Bottom — log.** The live `ir-build` stream (scroll list over a line
  ring; tail follows unless scrolled up), the last hand-off result, and
  "Open log in IDE" for the full file.
- **Right — assets.** Kind tabs, list, the mode, bounds and frame count
  read from the `.vxs` binary header, and the viewport or image preview.

Keyboard: `/` focuses the filter, `Enter` runs the selected target's current
preset, `B` builds, `Escape` clears. Every surface is reachable by the GUI
harness (`--gui-session`), the way the voxel editor's sessions are.

## Lua surface added

| Table | Call | Owner |
|---|---|---|
| `IRCatalog` | `scan{ root, buildDir }`, `assets{ root }` (relative to the bound tool root); `roots()` (discovery, D7-v2), `scanRoots{ roots }` (each root against its own build tree); `inventory{ root, dir }` → `{ files = { path, name, kind, origin, linked }…, issues = { path, message }… }` (D2 ownership); installed only by `bindLuaCatalog(toolRoot)` | `engine/catalog` |
| `IREngine` | `spawnTool{ tool, target \| path [, editor] }` → handle (`poll`, `exit`, `kill`; `editor` is the optional editor name a `tool = "editor"` request launches; runs in the active root); `toolEditors()` → `{ name, found }` entries; `toolRoot()` (the base); `handOff{ argv }` → `r.verdict` (runs from `<active>/build` when a tool root is set, D5) | `engine/world` |
| `IRGui` | `makeImage(x, y, w, h, path)`, `setImagePath(id, path)` (`path` relative to the image base bound by `bindWidgets`, D9); `isPressed(id)` | `engine/prefabs/irreden/render` |
| `IRRender` | `viewportSubjectOversize(id)` | `engine/script` |
| `IRGui` | `focus(id)` queues keyboard focus for a live value widget at the next widget-input frame | `engine/prefabs/irreden/render` |
| `IRLayout` | `SizeMode`, `makeRow`, `makeColumn`, `makeLeaf`, `buildSplitters`, `setRoot`, `leafRect`, `revision`, `serialize`, `deserialize` | `engine/prefabs/irreden/render` |
| `IRLauncher` | `requestUpdate()` (launcher-local, `--supervised` only, D6); `supervisorFile(checkouts)` → the status file's text, or with `true` the checkouts file's, or nil; `requestCheckoutSwitch(name, branch)` → `""` or why it could not (`--supervised` only, D6); `selectRoot(id)` → nil or the refusal, `spawnBaseTool{ tool, path [, editor] }` (D7-v2) | `creations/launcher` |

## Validators

- `ctest -R 'ContainedPath'` (`test/utility/`) — `resolveContainedPath`
  over a fixture base, once, for the whole D4 rejection list: empty, a NUL
  byte, absolute (`/etc`, `C:\x`, `\x`, `\\host\s`), any `..` component, a
  symlink escaping the base, and a `<base>2` sibling with the base as a
  string prefix. An in-base symlink resolves. The catalog, tool-service,
  hand-off and widget suites keep their binding-level refusal rows (zero
  reads, zero launches, zero decodes) but do not re-test the helper. The
  existing `IRFile` tests pass unchanged once `resolveRunPath` calls it.
- `ctest -R 'JsonReader|CreationManifest|CatalogScan'` — the reader over a
  conformance corpus (valid, each error class with line/column), the schema
  (required keys, unknown keys ignored, every `kind`), and a scan over a
  fixture tree with a valid, an invalid, and a missing manifest plus a fake
  build dir with one built target and one result file. A manifest is
  invalid, with the key named, when a `targets[].name` starts with `-`
  (`-x`, `--build-dir`), holds `/`, `\`, whitespace or a glob character
  (`IR*`, `IR?`, `IR[ab]`), is empty, or has a reserved device stem
  (`NUL`, `com1`, `NUL.txt`, `CON.log`, `con.log.bak`, `Aux.cpp`, `COM1.x`,
  `lpt0`). `NULL`, `LPT10`, `nul_x` and `x.nul` are accepted. A manifest is
  also invalid when a `thumbnail` or `docs` path is absolute or holds `..`,
  when a `thumbnail` escapes the creation directory, or when a `docs` entry
  escapes the tool root. `CatalogScanTest.DocsResolve`: the fixture root
  carries `docs/design/x.md`, and a manifest with
  `"docs": ["docs/design/x.md"]` yields a creation whose docs entry is
  `std::filesystem::equivalent` to that file and whose `thumbnail`
  resolves under the creation directory. `IRCatalog` raises, having read
  nothing, for a `root` or `buildDir` that is absolute, holds `..`, or
  escapes through a symlink. A Lua state that never called
  `bindLuaCatalog` has no `IRCatalog` table. Every returned path is
  relative to the tool root.
- Launch descriptor: `IrredenEngineTest --gtest_filter='IRArgsDescribe*:LaunchDescriptorTest.*:CatalogLaunchDescriptorScanTest.*:LuaCatalogTest.*'`
  (the descriptor's fields, order and argv invariance; the freshness and
  per-field validation matrix; the scan and Lua seam), and
  `fleet-luajit creations/launcher/test/launch_descriptor.lua` (the details model's
  descriptor source, its fallback, and the rebuild after a build and rescan).
- `ctest -R 'WidgetImage'` — the image path check over a fixture base, with
  a stub decoder that records each call. These raise from both `makeImage`
  and `setImagePath`, and the decoder records zero calls:
  - an absolute path (`/etc/x.png`, `C:\x.png`, `\\host\s\x.png`);
  - a `..` path (`../x.png`);
  - a fixture symlink that points at a PNG outside the base;
  - a fixture symlink into a `<base>2` sibling, whose path has the base as
    a string prefix.

  An in-base symlink to an in-base PNG decodes once, with the resolved path.
  A missing in-base file draws the placeholder. `bindWidgets(script,
  imageBase)` confines paths to `imageBase`; `bindWidgets(script)` confines
  them to the run directory.
- `ctest -R 'SpawnTool|HandOff'`. The service runs over a fixture root.
  Every refusal case asserts that the stub spawn primitive recorded zero
  launches:
  - **Lua-input refusals.** These all raise:
    - an unknown tool, or an unknown key (`cwd`, `buildDir`, `args`);
    - a NUL byte;
    - a `target` that fails `isTargetName` (the manifest cases above),
      including `spawnTool{ tool = "ir-build", target = "CON.log" }`;
    - a `handOff` whose `argv[0]` fails `isTargetName`, including
      `{ "--build-dir", "<elsewhere>", "x" }` and `{ "NUL.txt" }`. The
      drain also records zero calls;
    - a `handOff` while a tool run is live;
    - a `path` that is absolute (`/etc`, `C:\x`, `\\host\s`) or holds `..`
      (`creations/../..`);
    - a fixture symlink `creations/escape` pointing outside the root, plus a
      file beneath it (on native Windows, a junction stands in when the host
      cannot create symlinks);
    - a sibling directory whose name has the root as a string prefix
      (`<root>2`);
    - a `handOff` carrying `buildDir` or any other key outside `argv` and
      `resume`. That includes a contained nested-checkout tree,
      `buildDir = ".claude/worktrees/pool-1/build"`, where the fixture holds
      a stub binary named like `argv[0]`. The drain also records zero
      calls;
    - `spawnTool` in a process with no tool root;
    - a second `setToolRoot` call.
  - **Accepted requests.** A symlink that stays inside the root is accepted
    and passed resolved. A stub that prints its cwd and `IRREDEN_BUILD_DIR`
    reports `<root>` and `<root>/build` for `ir-build`, while the parent's
    `IRREDEN_BUILD_DIR` points elsewhere. It reports the variable unset for
    every other tool.
  - **Argv.** The `ir-build` argv is exactly `ir-build --target <T>`. The
    hand-off command has `--` immediately before `argv[0]`.
  - **Hand-off.** With a tool root, the child argv carries
    `--build-dir <root>/build` while the parent's `IRREDEN_BUILD_DIR`
    points elsewhere. With no tool root it carries no `--build-dir` and no
    result file. The verdict parses from the result file and is absent
    without one. For a valid name, the result path is exactly
    `<root>/build/ir-run-results/<name>.last.json`, a single component
    below that directory.
  - **Lifecycle, with real children, on Linux, macOS and native Windows.**
    The stub tool starts a sleeping grandchild, prints both process ids and
    keeps writing.
    - Poll returns lines across chunk boundaries.
    - A child that writes past the pipe capacity while nothing calls
      `poll()` still runs to exit as the test steps frames, because of the
      per-frame drain. The buffer reports the dropped-line count.
    - Garbage-collecting the handle leaves the child running. A handle from
      the earlier run raises after a second spawn.
    - `kill()`, and separately destroying the service with a run still live,
      each return within the 2 s grace plus one second. Afterwards neither
      process id is alive, and the child has been reaped (POSIX `waitpid`
      reports `ECHILD`; on Windows the job reports zero active processes).
- `bash scripts/fleet/tests/run_all.sh --only ir_launcher`, on every
  host that runs the suite, native Windows included. Stub `cmake` and
  `ir-run` sit on `PATH`, and a stub installed `IRLauncher` logs each step
  with a timestamp and its pid.
  - **Update.** The stub exits with `kUpdateRequestedExit`. The log shows
    its exit before the build starts. The second launch runs the new
    installed copy with `save_files/launcher.irkv` carried over, and the
    script exits with the second launch's code. Afterwards `installed/`
    holds exactly one directory, and `current` names it.
  - **Failed update.** The stub build fails after staging a new
    `scripts/` file. `current` and the directory it names are
    byte-identical before and after (a hashed tree listing), the relaunch
    finds `state=failed` and `build-launcher/update.log` in the status file,
    and no `.staging` directory remains.
  - **Commit failure.** A `mv` stub on the suite's `PATH` makes step 4's
    replace fail, the same seam as the stub `cmake` and `ir-run`; the
    shipped script has no runtime env seam. The old `<id>` runs
    with `state=failed`, and the new directory is gone after the pass.
  - **Interrupted swap.** Three pre-seeded states, each followed by one
    pass: (a) an `installed/<x>.staging/`; (b) a complete orphan
    `installed/<y>/` while `current` names `<z>`; (c) no `current`, with an
    orphan present. After (a) and (b) only `<z>` remains, and it ran. (c)
    runs first use and writes `current`.
  - **Overlapping writers.** The `mv` stub is the barrier: on step 4's
    replace it touches a ready file and waits for a release file. Updater A
    (`--update`) parks there with `installed/<a>/` complete and `current`
    still naming the old copy. While A is parked, a second `--update` and a
    plain `ir-launcher` each exit non-zero within one second and print A's
    pid. The stub `cmake` logs no call from either, and the hashed tree
    listing of `installed/` is identical before and after them. After the
    release, `current` names `<a>`, `<a>` holds the executable, and no
    other directory remains.
  - **Running launcher.** While a supervisor's stub launcher is still
    running, `--update` refuses the same way, and `installed/` is
    unchanged.
  - **Stale lock.** `build-launcher/lock/` is pre-seeded through the helper
    (`_ir_try_lock build-launcher/lock <dead-pid> ""`) with a record whose
    pid is not alive. `--update` takes it over and completes.
  - **Two stale reclaimers.** Over the same pre-seeded dead record, two
    `--update` runs start together, for 20 rounds. In every round the
    winner parks on the step-4 `mv` barrier. While it is parked, the other
    run has exited non-zero through the contention path with zero
    stub-`cmake` calls, and `_ir_lock_holder build-launcher/lock` still
    names the winner.
    After the release, exactly one new `<id>` exists. The barrier-ordered
    proof that exactly one contender wins lives in #4546's
    `ir_lock_transfer` suite, which can park the liveness probe; the
    shipped script has no seam for it.
  - **Unique ids.** A `date` stub returns one fixed stamp. Two sequential
    `--update` runs still produce two different `<id>`s.
  - **Dock sessions** (POSIX). The launcher starts within 5 s while another
    process holds the CPU slots or the remote hangs, and before any build.
    Each row of the session table ends as it says. SIGTERM and SIGINT in the
    refresh, the lock wait, the build and a running launcher with a live
    Build leave no process and no lock. A signal during the fast-forward
    leaves `git status` clean. `launch.log` and `launch-status` hold the
    fields above for a skipped refresh, an update and a failed update.
  - **Nested checkouts** (POSIX). A clean nested checkout behind origin is
    fast-forwarded, on origin's default branch and on another branch, with
    both revisions in `launch.log` and `state=advanced` in the checkouts
    file. A modified file, an untracked file, a branch origin lacks, a
    detached HEAD and diverged history each leave it byte-identical and
    `skipped` with the reason. A nested fetch that fails leaves the engine
    refresh and the launcher update as they were. Exit 87 with a valid
    request switches the branch and reopens once; a branch only origin has
    becomes a tracking branch. A name that is not discovered, a path, an
    unlisted branch, a real branch past the 24 offered, an option, a
    malformed or oversized request, a third line (blank, unterminated or
    followed by more), a NUL byte and a checkout with local changes change
    nothing and leave a notice. A tag with the name of a branch changes
    neither the refresh nor the switch. A branch deleted at origin is
    neither followed nor offered. An ignored file the incoming revision
    tracks survives a refresh and a switch with the file, index, HEAD and
    branches as they were, and the same refresh advances once it is gone. A
    terminal launch switches but does not fetch. With no nested checkout the
    file is empty. With the engine checkout on another branch and behind
    origin, a nested directory whose `.git` is empty, damaged, pointed at the
    engine's files or sharing its branches is not listed, and neither a
    refresh nor a switch request for it moves the engine checkout; nor does a
    nested `.git` emptied just before the fast-forward or the switch.
  - **A held branch** (`test_ir_launcher_nested_held.sh`). With a linked
    worktree on the branch, one commit ahead and with staged, unstaged and
    untracked changes, the switch puts the checkout on origin's commit and two
    later launches advance it, while that worktree's HEAD, branch, index bytes
    and files stay identical. The checkout stays byte-identical when offline,
    edited, fetched with a refspec that leaves the branch out, in a bisect,
    moved away and back by hand, also within one second, with a record that is damaged, names another
    branch or is a symlink, with a reflog that is missing, empty or lacks the
    move, and when origin rewrote or deleted the branch.
  - **A change by hand during the refresh** (`test_ir_launcher_nested_moved.sh`).
    A followed checkout is put on the local branch at the followed commit, or
    away and back, at the fetch and after the first check: it stays where it was
    put and the window says it changed. After the last check it goes to origin's
    commit. The local branch stays in every case. The same for a checkout on a
    branch that is moved to a new branch at one commit, after the first check.
    Between the first check and the last, a new file in a followed checkout and in
    one on a branch, and a bisect started in a followed one, each leave HEAD,
    every branch and every file as they are, and the window says it changed.
    After the last check, an edit to a file origin's commit changes, in both kinds
    of checkout, and a move onto a branch with a commit origin lacks do the same
    with "fast-forward failed". With `merge.autoStash` set the edit still stays and
    no stash is made, and with `--squash` in the branch's merge options the branch
    itself advances. The stated limit is a row too: a checkout put on a
    new branch at the same commit then has that branch moved to origin's commit,
    and no other.
  - **The offers** (`test_ir_launcher_nested_offers.sh`). Order, ties, a name on
    both sides, the cap with more than 24 local branches, the default past the
    cap, a default only a local copy is left of, and each refusal in the report
    followed by the same refusal of a request. Fourteen collisions between an
    ignored file or directory and a tracked one match what git refuses, eight of
    them with names git prints quoted. Five changes made while the window is
    open, between the offer and the request for it, are each judged again: an
    edit, a new ignored file, a deleted branch, and a worktree that takes a
    branch with and without a copy at origin.
  - **No leftovers.** After the script exits, no pid it logged is alive.
  - **Pass-through.** Any other exit code ends the loop with that code and no
    build. `--update` alone runs one update and exits non-zero on a failed
    build.
- `bash scripts/fleet/tests/run_all.sh --only ir_run_result_file` — `ir-run
  --result-file` writes every verdict class the stdout line reports.
- `bash scripts/fleet/tests/run_all.sh --only ir_run_loader_stop` — a run the
  dynamic loader stopped names its library in both, and no other failure does.
- `python3 scripts/lint_creation_manifests.py` — every directory under
  `creations/demos` and `creations/editors` has a valid manifest and every
  `targets[].name` is a target the configured tree knows (CI runs it after
  configure). With `--build-dir`, every one of those targets also calls
  `irreden_args_descriptor` (§"Launch descriptor"). It applies the same value
  checks as `parseCreationManifest`.
  Its test and the `CreationManifest` ctest read one shared corpus of
  invalid manifests, so the lint and the launcher cannot disagree about
  what is invalid. It also checks existence, which the scan does not: every
  `thumbnail` is a tracked file under its creation directory, and every
  `docs` entry is a tracked file under the checkout root. Each `shared`
  entry is a tracked file outside the creation's own directory, listed once
  across `shared` and `docs`. No tracked `launcher.assets` remains, and no
  target name is declared by two manifests. Its unittest suite runs in the
  same CI step.
- `ctest -R CatalogInventory` — the D2 ownership rule: kinds, the stop
  directories, `shared` / `docs` links, missing, duplicate, escaping and
  cross-root links reported as issues, and the refused root and directory
  arguments.
- `python3 scripts/gui-verify.py IRLauncher -- --gui-session <name>` —
  `catalog_tree` (groups fold and filter), `details_build` (Build streams a
  stub tool's lines into the log and reports its exit), `run_hand_off`
  (Run hands off to `IRLuaWidgetsDemo --auto-screenshot 3` and shows its
  verdict), `run_freshness` (Run builds an out-of-date target first and a
  current one not at all, and the result label names a missing library),
  `asset_preview` (selecting a `.vxs` shows a viewport whose
  entity-id readback names the loaded entity), `image_widget` (a known PNG
  resamples to the expected texel colours at four probe points),
  `checkout_switch` (over a committed file of four checkouts, the header names
  each and its branch and one click opens its branches; a refused choice shows
  its reason and asks for nothing; the fourth checkout and another branch, and
  the default past the listed branches, each ask for exactly that; Settings
  opens the same page), `checkout_overflow` (over a committed file of 45
  checkouts, the first and the last page of the header name their checkouts and
  branches, and one click on a name there opens its branches), `checkout_follow` (no `--catalog-root`: when the report
  moves to another branch, that branch's creation replaces the old row, and
  Build and Run name its target in the checkout's root).
- `fleet-luajit creations/launcher/test/checkouts.lua` — the checkouts file
  parser (unknown keys, older reports, several records, no file), the state text,
  ages, which option is a switch and why another is not, the default past the
  options, which names fit a request, and one catalog rescan per moved revision
  or branch and none on the first read.
- D7-v2, direct: `IrredenEngineTest --gtest_filter='CatalogScanTest.*:LuaCatalogTest.*'`
  over a temporary base with one live worktree and a symlinked worktree, a
  marker-less one, a symlinked marker, one without `creations/`, and one
  nested inside the live worktree. Discovery reports `.` and the live
  worktree only; `scanRoots` reads the same target name and the same docs
  path from each root's own tree and rejects non-root ids.
  `--gtest_filter='ToolSpawnTest.*:HandOffTest.*:LuaEngineHandOffTest.*'`:
  a selected worktree is the fixed `ir-build` wrapper's cwd and
  `IRREDEN_BUILD_DIR`, and the hand-off's `--build-dir` and result file; a
  switch while a tool is live, escaping or non-root ids, a nested checkout
  and a deleted worktree start zero children and drain nothing; a base-scoped
  `editor` still opens a base file after a switch.
- D7-v2, end to end: `python3 scripts/gui-verify.py IRLauncher --
  --gui-session multi_root` (no `--catalog-root`) over the generated tree.
  Discovery skips the invalid candidates, ADD shows the root tier and the
  picker, a picker switch changes the active root and its asset index in the
  same process, Build, Run and Package record each root's own cwd,
  `IRREDEN_BUILD_DIR`, `--build-dir` and archive, presets, roots and folds
  survive a save and revert, and once the worktree is deleted its stale
  selection launches nothing and reload falls back to `.`.
- `python3 scripts/render-verify.py --target IRLauncher` — the main screen
  over the fixture catalog, and `--target IRUIWidgetsDemo` for the image
  widget's reference.

## Consumers and follow-ups

- **Landing order.** The JSON reader and manifest slice lands
  `IRAsset::isTargetName` and `IRUtility::resolveContainedPath` together,
  and every later engine slice depends on it alone. Catalog, tool service
  and image widget each need only those two functions, so they land in any
  order. The launcher creation follows the catalog, the tool service and
  the lock-primitive fix (#4546, D6), and previews follow the launcher and
  the image widget. The catalog and
  the image widget take their base at bind time (D3, D9), so neither waits
  on the tool service for the tool root. The dockspace follows previews, so
  every final catalog, details, assets and log control reflows from its leaf.
- `creations/CLAUDE.md` and `creations/demos/CLAUDE.md` gain "every creation
  ships `creation.json`" with the schema pointer; `create-creation` scaffolds
  one.
- Target-name normalisation is a separate sonnet task once `display` carries
  the shown names.
- The `<target>Package` button has landed (UI, details). The clean-box smoke
  row belongs to `docs/design/objectives/cross-host-shippability.md`.
- Worktree roots and the picker (D7-v2) are the first v2 slice; a fleet
  status panel is deliberately not planned.
