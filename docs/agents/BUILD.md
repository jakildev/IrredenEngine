# BUILD — environments, presets, run paths

The full build/run reference; the top-level [`CLAUDE.md`](../../CLAUDE.md)
keeps the one-screen quick-ref. Host setup (WSL2, macOS, native Windows):
`docs/AGENT_FLEET_SETUP.md`.

## Environments

| Preset          | Target                                | Role                           |
|-----------------|---------------------------------------|--------------------------------|
| `linux-debug`   | Linux / WSL2 Ubuntu, gcc-13+, OpenGL  | **Fleet environment**          |
| `windows-debug` | Windows native, MSYS2 mingw64, OpenGL | Original / ship-it environment |
| `macos-debug`   | macOS native, Metal backend           | Matured on demand              |
| `linux-release` / `windows-release` / `macos-release` | Matching optimized host build | Recordings and performance measurements |

Inside WSL (the fleet) use the Linux section — your Bash tool is real Linux,
no `cmd.exe` wrapping, no PATH fixes, working against `~/src/IrredenEngine`.
On the Windows-native clone use the Windows section; its PATH fix is
mandatory. On macOS: use `fleet-build --target <name>` once deps are
installed via Homebrew. A
Linux-only build break is fixed in a dedicated PR, not worked around.

In all three:

- **Each worktree has its own build tree.** `ir-build` (and the `fleet-build`
  shim) auto-detects the worktree root (`git rev-parse --show-toplevel`),
  uses `<worktree>/build/`, and runs `cmake --preset` itself on first use.
- **Release is a second tree, for recordings and perf controls.** Each
  `*-debug` preset has a `*-release` twin that configures into
  `<worktree>/build-release/`. Use `fleet-build --release --target <name>`
  and `fleet-run --release <name> [args]`; these are the supported commands
  for recordings and `docs/perf` measurements. The fleet builds and validates
  Debug by default.
- `CMAKE_CXX_STANDARD` is **23** (gcc ≥ 13 on Linux/WSL and MSYS2).
- **Doc snippets that cite a preset:** if the recipe's expected cwd is not
  the engine root, pass `-S <engine-root>` explicitly (`cmake --preset`
  alone fails without a `CMakePresets.json` in cwd), and a snippet naming
  one platform's preset carries a hint comment
  (`# or linux-debug / windows-debug for your platform`).

### Downstream-creation worktree builds

Downstream creations (gitignored repos under `creations/<name>/`) run their
own worktrees at `creations/<name>/.claude/worktrees/<agent>/` with no CMake
presets of their own. `ir-build` / `ir-run` route them automatically:

- **Detection** — the invoker's git toplevel lacks `CMakePresets.json` and
  sits under an engine root at `creations/<name>/…`.
- **Build dir** — `<engine>/build-<creation>-<agent>/` (covered by the
  engine `.gitignore`'s `build-*/`); nothing lands in the creation repo.
- **Auto-configure** (first build) — the host preset against the enclosing
  engine source with `-DIRREDEN_BUILD_CREATIONS=OFF` (so the creation's main
  checkout can't collide with the worktree's identically named targets) and
  `-DIRREDEN_USER_PROJECTS=<worktree>`.
- **Routing** — every later `fleet-build --target X` / `fleet-run X` from
  that cwd resolves the same dir; `ir-run --targets` lists from it.

The engine source for that tree is the enclosing clone at whatever state it
is checked out — keep it on `master` on fleet hosts. The creation's main
checkout (`creations/<name>/` itself) builds through `<engine>/build/` via
the engine root's nested-checkout include. `IRREDEN_BUILD_DIR` overrides
the build dir everywhere.

### Dedicated game build dir against a specific engine worktree (`build-game`)

A fleet worker building a game PR (a game-side semantic conflict,
role-worker step 1c) builds against **its own engine worktree**, not the
enclosing main clone. This is the manual-configure exception named by the
hard rule: a dedicated dir reused via `IRREDEN_BUILD_DIR`:

```bash
ENG=<your-engine-worktree-abs-path>
GAME_WT=~/src/IrredenEngine/creations/game/.claude/worktrees/<your-worktree-name>
# one-time configure (skip if $ENG/build-game/CMakeCache.txt exists):
cmake -S "$ENG" --preset <host>-debug -B "$ENG/build-game" -DIRREDEN_USER_PROJECTS="$GAME_WT"
# build the affected project's target via ir-build, pointed at that dir:
IRREDEN_BUILD_DIR="$ENG/build-game" fleet-build --target IRIrredenAll
```

`<host>-debug` is your host preset. `-S "$ENG"` is required because the
game-PR flow runs from the game worktree, where a bare `--preset` fails with
`Could not read presets from <game-worktree>: File not found`. `ir-build`
never auto-configures a dir bound to a specific engine worktree, and there
is no `--build-dir` flag — `IRREDEN_BUILD_DIR` is the knob. Pick the
`IR<Project>All` target matching what the PR touches; never build
`IRGameAll` (its midi dependency is broken).

**Stale cache.** `CMakeCache.txt` records `CMAKE_CACHEFILE_DIR` and
`CMAKE_HOME_DIRECTORY` as absolute paths:

- Same worktree, only `IRREDEN_USER_PROJECTS` or the preset changed →
  reconfigure in place with the full command above, **including
  `--preset`** (without it only the one variable is patched and a preset
  switch is silently not applied). A generator switch (`windows-debug` is
  `MinGW Makefiles`; the others `Unix Makefiles`) cannot happen in place —
  it errors `generator : X Does not match the generator used previously`
  and takes the next bullet.
- Worktree renamed or migrated → CMake refuses (`The current CMakeCache.txt
  directory … is different than the directory … where CMakeCache.txt was
  created`). Remove and reconfigure:
  `rm -rf "$ENG/build-game" && cmake -S "$ENG" --preset <host>-debug -B "$ENG/build-game" -DIRREDEN_USER_PROJECTS="$GAME_WT"`.
  If removal is blocked by a permission layer, use a fresh sibling dir
  (`$ENG/build-game-<agent>`) and point `IRREDEN_BUILD_DIR` at it.

### `ir-build` / `ir-run` (canonical) vs `fleet-build` / `fleet-run` (aliases)

`engine/tools/bin/ir-build` and `ir-run` are canonical (shared by the fleet,
a solo dev, and CI); `scripts/fleet/fleet-build` and `fleet-run` are
one-line shims that `exec` them. `ir-build` wraps `cmake --build` in
`ir-acquire cpu N`; `ir-run` wraps `--auto-screenshot` / `--auto-record` runs
in `ir-acquire gpu` and `--auto-profile` in `ir-acquire benchmark` (`gpu`,
unguarded for timing, under `ir-run --counts-only`), so parallel
workers serialize on the CPU budget or split it (`IR_FLEET_WORKERS=2` → each
build caps at `budget/2`). On native Windows `ir-run` takes the gpu lock for
**every** engine executable, tests and interactive runs included
(`IR_RUN_GL_EXCLUSIVE=0` opts out): the NVIDIA GL driver parks a process in
`glLinkProgram` for minutes while another engine process holds a live GL
context, so an unwrapped test suite or a scratch launch stalls every smoke run
on the host. A run nested under an `ir-acquire` that still holds its verb
(`ir-perf-grid`'s matrix cells) runs inside that hold instead of queueing on
it. Either name works. On a build failure `ir-build`
runs CMake's own `cmake_check_build_system` check and retries once if it
regenerated the tree — the case where `--target` names a target added since
the last configure — so a target-added branch switch never needs a manual
`cmake -S`/`-B` reconfigure.

**Undefined symbols from a library whose sources did not change.** An
interrupted or raced `ar` can leave a static archive holding only its symbol
table (96 bytes on macOS, `__.SYMDEF SORTED`). Its mtime is newer than its
objects, so `make` treats it as up to date and every target that links it
fails to link with errors that read like a source regression. Check with
`ar t build/engine/libIrredenEngine.a`: a healthy archive lists `.o` members.
`ir-build` / `fleet-build` run this check on every build, delete each
member-less `*.a` under the build dir and log
`fleet-build: removed member-less archive <path>` (`ir-build:` when invoked
directly) so the build regenerates it. Building with raw `cmake --build`
skips the check; `rm` the archive by hand.

## Linux / WSL build (fleet environment)

```bash
fleet-build --target IRShapeDebug
```

Run it from the worktree root; it configures the tree on first use.
`fleet-build` wraps `cmake --build build --target <T> -j$(nproc)`, whose
`$(nproc)` trips Claude Code's `command_substitution` gate. Swap `--target`
for any executable or library (`IRCreationDefault`, `IrredenEngineTest`, a
creation target). `gcc-13`, `cmake`, `ninja`, `make` are on the normal PATH.
First-time Linux issues: `docs/AGENT_FLEET_SETUP.md` §10.

Utility targets:

```bash
fleet-build --target format          # whole tree
fleet-build --target format-changed  # current-branch diff lines only
fleet-build --target format-check    # check only
fleet-build --target lint            # clang-tidy
fleet-build --target header-checks   # header-global / namespace bans
```

`format-changed` rewrites only the lines your branch modified (commits since it
left its merge target, plus the working tree), so a touched file's pre-existing
drift stays out of your diff; brand-new files are formatted in full. Bare
`format` is for intentional cleanup PRs only.

**Which base it diffs against.** The summary line names it and how it was
chosen:

1. `override`: `-DFORMAT_DIFF_BASE=<ref>`, then the `FORMAT_DIFF_BASE`
   environment variable.
2. `base of pull request #N`: the open PR whose head is this branch on a GitHub
   `origin`, looked up with `gh`.
3. `default`: `origin/HEAD`, else `origin/master`, when there is no such PR.

The tracking branch plays no part. Set the variable for a stacked branch with no
PR yet, a detached checkout of a stacked PR, a PR opened from a fork, or
offline work: `FORMAT_DIFF_BASE=origin/<base> fleet-build --target
format-changed`. A failed or ambiguous lookup, or a base this clone lacks, stops
the run before any file is rewritten.

**Which tree it diffs.** `format-changed` diffs the tree the build was
configured *against*: on a downstream-creation build
([§ Downstream-creation worktree builds](#downstream-creation-worktree-builds))
that is the creation worktree, announced as `-- format-changed diff root:
<path> (user project)`. A run rooted at an unedited tree exits 0 like a clean
one, so read the root and the count in `no diff vs <base> in <root> (0 changed
file(s) examined)` / `<N> changed file(s) examined, 0 on the quality list`.

### Pinned development tools

Root `requirements-dev.txt` pins clang-format, ruff and Pillow; CI installs it,
and every format target refuses another clang-format version (naming the
selected path and both versions) before touching a file. One-time setup:

```bash
python3 -m venv ~/.venvs/irreden-dev && ~/.venvs/irreden-dev/bin/python -m pip install -r requirements-dev.txt
py -3 -m venv --clear ~/.venvs/irreden-dev && ~/.venvs/irreden-dev/Scripts/python.exe -m pip install -r requirements-dev.txt  # native Windows; no `py`, and which ruff: that file's header
```

Each run uses `CLANG_FORMAT_BIN` if set, else that venv's clang-format, else
the build cache's. A wrong version at the first one present fails.

**LuaJIT.** `fleet-luajit <script.lua>` runs the `luajit` on PATH, else (the
macOS case) the newest `build*/_deps/luajit_src-src/src/luajit` in your checkout.

Python under `scripts/` is linted with that ruff (`ruff check [--fix]
scripts/`; CI: `python-lint.yml`); `ruff.toml` pins the rules and enumerates
the extension-less Python executables (the largest `fleet-*` scripts are bash).

## Windows-native build (original environment)

`build/` is configured with `windows-debug` (MinGW Makefiles, MSYS2 GCC at
`C:\msys64\mingw64\bin\c++.exe`); do not reconfigure unless asked.

`fleet-build` / `fleet-run` internalize the PATH fix below and resolve the
`.exe` plus runtime DLLs:

```bash
fleet-build --target IRShapeDebug
fleet-run IRShapeDebug --auto-screenshot 10
```

A green `fleet-run IrredenEngineTest` on this host means every test passes.

The raw form they run, for debugging the wrappers themselves:

```bash
cmd.exe /c "set PATH=C:\\msys64\\mingw64\\bin;%PATH% && \"C:/Program Files/CMake/bin/cmake.EXE\" --build <engine-clone>/build --target IRShapeDebug -- -j4" 2>&1
```

### `cc1plus` silent crash (Windows only)

The Bash tool inherits a `PATH` with Git-for-Windows'
`C:\Program Files\Git\mingw64\bin` **before** `C:\msys64\mingw64\bin`, so
`cc1plus` loads Git's older mingw runtime DLLs and dies **silently with no
output**: `gcc --version` works, compiling exits 1 with nothing on any
stream. Every compiler / `cmake --build` invocation from the Bash tool
prepends MSYS2 inside `cmd /c`:

```bash
cmd.exe /c "set PATH=C:\\msys64\\mingw64\\bin;%PATH% && <your build command>" 2>&1
```

`PATH=/c/msys64/mingw64/bin:$PATH` in bash alone is not enough — MSYS path
translation re-injects Git's mingw64 when the Win32 child spawns.

> **Interactive terminal:** in a real MSYS2 / Git-Bash terminal POSIX path
> conversion rewrites a standalone `/c` to `C:/`, opening `cmd`
> interactively. Type `//c` by hand (it collapses back to `/c`); `ir-build`
> uses `//c` internally. Don't wrap a no-space path in `"…"` inside the
> `//c` string — the quotes leak into the argument.

Not applicable in WSL. The workspace's default integrated terminal is the
Git Bash login profile in `.vscode/settings.json`, whose PATH puts
`C:\msys64\mingw64\bin` ahead of Git's mingw64, so builds work there
unconditionally — a Bash-tool-only failure on Windows-native is checked
with the PATH prefix before anything else is blamed.

### Debugging under gdb (Windows only)

A process under `gdb` runs with the Windows debug heap. A mingw
emutls-shaped crash (a `thread_local` destructor faulting during
`DLL_THREAD_DETACH`) that appears only under the debugger: pass
`_NO_DEBUG_HEAP=1` in the debuggee's environment to reach the bug you were
chasing. It is a diagnostic workaround, not a fix — the use-after-free is
real and surfaces in a non-debugger run once the freed block is reused.

Fleet build dirs are `-g1 -O3` (`IRREDEN_DEBUG_INFO=LINES`, `IRREDEN_DEBUG_OPT`, root `CMakeLists.txt`):
`bt` keeps `file:line` but no locals; reconfigure `-DIRREDEN_DEBUG_INFO=FULL -DIRREDEN_DEBUG_OPT=-O0`.

### Running the fleet on native Windows

The bash+tmux fleet runs natively (host key `windows`): orchestration from
an **MSYS2 bash** shell (`pacman -S tmux jq`), agent panes run `claude`
whose Bash tool is Git Bash; both share `$HOME`, so `~/.fleet` is common.

```bash
bash scripts/fleet/setup-windows.sh        # FLEET_CLONE / FLEET_CPU_BUDGET overridable
```

Idempotent: clones a dedicated fleet checkout, writes
`~/.fleet/fleet-up.conf` + `~/.config/irreden/host.toml`, puts the tool dirs
on PATH, creates the worktrees (no Developer Mode needed, unlike
`install.sh`'s symlinks). Then `fleet-up dry-run` from the clone,
`tmux attach -t fleet`, `fleet-up live`. See FLEET.md "Cross-platform
parity".

`fleet-pr-overlap` needs git >= 2.38 (`git merge-tree --write-tree`); a
Git for Windows install can lag this (measured 2.34.1 on one fleet host).
`setup-windows.sh` refuses such a host before installing or writing
anything: it asks a
Git Bash login shell which git a pane runs (MSYS2's own `git` is a different
install) and grades it with `fleet-pr-overlap --check-git-version`, the one
owner of the floor. `setup-windows.sh --check` runs only that prerequisite
pass and installs nothing; a full run installs the soft dependencies (ruff,
clang-format) after it. Below the floor, `fleet-pr-overlap` itself also names both versions
instead of a raw `git merge-tree` usage error.

## Build-hygiene canary (both environments)

`[100%] Built target` does not prove anything compiled — `make` prints it
with nothing dirty. When investigating a build-breaking edit, look for a
`[xx%] Building CXX object …` line; if none, `touch` the translation unit to
force a real compile.

**Windows only:** `cc1plus` diagnostics sometimes stream through the Bash
tool heavily buffered. If output looks empty after the PATH fix, redirect
inside the `cmd /c` argument string, not as a Bash-tool shell redirect
(`> <temp-dir>\build.log 2>&1`), and `cat` the file.

## Running an executable

`fleet-run` finds the executable in the build tree (same worktree detection
as `fleet-build`), cd's into its directory so sibling `data/`, `shaders/`,
`scripts/` are on cwd, and runs it — `cd <dir> && ./<exe>` trips the
compound-command gate:

```bash
fleet-run IRShapeDebug
fleet-run IrredenEngineTest --gtest_brief=1
```

### Timeout choices

Two modes; never mix them:

- **`--auto-screenshot` / `--auto-record` demos** — omit `--timeout`:
  `fleet-run <demo> --auto-screenshot 10`. Both call `closeWindow()` when
  the shot sequence / clip is done; a `--timeout` would report "alive at
  deadline" as success and mask a hang.
- **Everything else** (interactive demos, test binaries, profiling runs) —
  `fleet-run --timeout 15 <exe>`; omitting it blocks indefinitely.

`fleet-run --targets` lists runnable names (add `--plan` for CMake demo/test
targets); `fleet-help` indexes every `fleet-*` tool and
`fleet-help <command>` opens per-tool help.

### On Linux / WSL (fleet)

ELF binaries resolve deps through `rpath` (set by CMake for targets in
`build/`). WSLg routes GLFW/OpenGL windows to the Windows host on Windows 11
and recent Windows 10; audio via PulseAudio passthrough. **MIDI** hardware
does not forward into WSL's ALSA — run MIDI-controller demos from the
Windows-native clone. WSLg caveats: `docs/AGENT_FLEET_SETUP.md` §11.

### On Windows native

Each `add_executable` has a POST_BUILD step that copies CMake-tracked
runtime DLLs next to the `.exe`. The MinGW runtime (`libgcc_s_seh-1.dll`,
`libstdc++-6.dll`, `libwinpthread-1.dll`) and FFmpeg DLLs (`avcodec-*`,
`avformat-*`, `avutil-*`, `swscale-*`) are toolchain-supplied from
`C:\msys64\mingw64\bin` and are **not** copied — that directory must be on
`PATH`. Each creation typically defines an `IR<Name>Run` target that builds
and launches with the correct working directory.

## Launcher

`ir-launcher` builds and runs `IRLauncher`, the GUI hub for this checkout
(`--update` rebuilds and reinstalls without launching; non-zero on failure).
- It builds into `build-launcher/` and runs the copy `installed/current` names there.
- "Update" exits the app; the script rebuilds and relaunches. A failed update
  relaunches the old copy with a banner and `build-launcher/update.log`. The build
  takes 4 CPU slots, at most half the budget; `IR_BUILD_JOBS` or `per_build_max` overrides it.
- One launcher per checkout: a second `ir-launcher` prints the holder's pid and
  exits 1. Design: [`engine-launcher.md`](../design/engine-launcher.md) §D6.
- Settings → WORKTREES adds this checkout's `.claude/worktrees/*`; the header
  picker switches between them, and a worktree creation builds and runs in
  that worktree's own `build/` (§D7-v2).

### Persistent macOS Dock app

Install from the engine checkout the app should follow, then keep it in the Dock:
```bash
engine/tools/bin/ir-launcher --install-app
open "$HOME/Applications/Irreden.app"
```
`--install-app` records the caller's `PATH`: run it from the terminal whose tools the app should use, and again after changing that `PATH`. The stable path is `$HOME/Applications/Irreden.app` and the identifier is `dev.jakil.irreden.launcher`.
A Dock launch opens the installed copy at once, then fast-forwards a clean default-branch checkout and builds the update behind the window; "Restart" or the next launch opens it. It also fast-forwards each clean nested checkout (a `creations/<name>` with its own `.git` directory) on the branch it is on; Settings → Nested checkouts shows the result and switches that branch (§D6). Local work is preserved. Diagnose a launch that shows nothing in `build-launcher/launch.log`: source refresh, revisions, update decision and outcome.
Use `engine/tools/bin/ir-launcher --update` to refresh only the launcher, or `--uninstall-app` to remove only the managed app. Uninstall retains the checkout and `build-launcher/` (logs and settings included); remove that directory separately to discard state.
Install and uninstall refuse a foreign app at the stable path.

## Packaging a distributable bundle

A creation wired with `irreden_package_target(<target> ...)`
(`cmake/ir_functions.cmake`) gains a `<target>Package` target:

```bash
cmake --build <build-dir> --target <target>Package
# -> <build-dir>/<target>-<platform>-<arch>.zip
```

The archive holds one `<target>/` folder — the executable, its `data/`,
`shaders/`, `scripts/` (the exe-relative layout `IREngine::init` resolves
via `current_path(exeDir)`), and the platform runtime libraries — so it
runs by double-click on a clean box. `IRShapeDebug` is the reference.
**These archives are internal:** each bundles GPL and LGPL libraries without
their source or an offer of it, so none leaves the project. Before a first public
release the owner must choose: publish the source with each release, ship a written
offer, or bundle an LGPL-only FFmpeg (no x264/x265; needs another H.264 encoder).

- **Linux** — `cmake/linux_bundle_so.cmake` copies the exe's transitive ELF
  closure (FFmpeg, its codecs) next to it with `RUNPATH=$ORIGIN`, except the
  platform runtime in `cmake/linux_system_library_allowlist.txt`. A listed
  library is copied too when anything it needs is: a host library never looks
  in the bundle. `licenses/` holds the Debian copyright files, the common
  license texts they name, and `manifest.tsv` (each library's source package
  and version). Needs `patchelf` and a Debian-family host; an unresolved or
  conflicting dependency or a missing notice fails with no archive. The
  `IRShapeDebug` debug zip is ~158 MiB (~460 MiB extracted, 140 libraries).
- **Windows** — `cmake/windows_bundle_dlls.cmake` walks the exe's PE imports
  transitively (`file(GET_RUNTIME_DEPENDENCIES)` with the toolchain's
  `objdump`) and copies every DLL resolved outside `%SystemRoot%` next to the
  exe: the CMake-built DLLs, the MinGW runtime, FFmpeg, and FFmpeg's codec
  closure (x264/x265/vpx/aom/…). It searches the exe's build dir,
  `IRREDEN_FFMPEG_ROOT/bin`, then the compiler's `bin/` — never `PATH`. An
  unresolved import or one DLL name resolving to two files fails the target,
  and the previous zip is deleted first, so a failed run leaves no archive.
  The FFmpeg closure dominates the DLL payload: the `IRShapeDebug`
  debug-preset bundle is ~104 DLLs / ~168 MiB uncompressed (~59 MiB
  compressed) beside a ~278 MiB debug exe, a ~124 MiB zip.
- **macOS** — Fetched libraries link statically. [Scan and rebuild legacy
  creations](VALIDATION-PACKAGING.md#macos-build-tree) once. Packaging uses
  `cmake/macos_bundle_dylibs.cmake` to stage the non-system closure, rewrite
  load edges and install IDs to `@loader_path/<leaf>`, remove package-manager
  rpaths and ad-hoc sign libraries before the exe. Unresolved dependencies
  and conflicting leaf names fail before archive creation.

**Closure check.** After packaging, `python3 scripts/package-verify.py
[--target <target>]` probes the resolver over the built exe and audits the
extracted archive's closure. `linux-package.yml` runs it in hosted CI.

**Clean-box smoke.** After `fleet-build --target <target>Package`, run
`python3 scripts/package-smoke.py --target <target> --build-dir build`. It
unzips the archive into an empty directory and launches it via `fleet-run
--build-dir`, passing each host's restriction as `ir-run` child options so it
reaches only the packaged exe (wrapping `fleet-run` breaks its bash chain);
the per-host restrictions and exit codes are in the script's docstring. A pass
prints `ir-run: RESULT=CLEAN`, then `package-smoke: RESULT=PASS`; another
verdict prints `RESULT=FAIL`. macOS also prints `isolation=applied` (Homebrew
reads denied) or `isolation=skipped`, which is not clean-box evidence: run it
from a normal shell, as a sandboxed process cannot nest `sandbox-exec`. The
macOS and Windows arms are measured on fleet hosts; the Linux arm runs under
Xvfb in `linux-package.yml` and has no fleet-host run yet.

Packaging never runs as part of a normal `--target <exe>` build.
