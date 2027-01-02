# creations/

Where executables live. Each subdirectory is one binary (or one family
of binaries) that links against the engine static libraries. The engine
knows nothing about any specific creation.

## Inherits from engine baseline

Applies the rules in [`docs/agents/CLAUDE-BASELINE.md`](../docs/agents/CLAUDE-BASELINE.md).
No opt-outs.
Before editing code here, read [`docs/agents/CODE-CONVENTIONS.md`](../docs/agents/CODE-CONVENTIONS.md).

## Two visibility tiers

`creations/demos/` and the editors `creations/editors/voxel_editor/` and
`creations/editors/font_maker/` are checked into the engine repo. All other
subdirectories under `creations/` (games, personal tools, experimental
editors) are gitignored and live only locally. The top-level `.gitignore`
tracks only these subtrees; see it for the exact allowlist. A private
creation may have its own repo, its own conventions, its own review criteria,
even its own CLAUDE.md hierarchy.

`creations/launcher/` (`IRLauncher`, the engine's own hub) is tracked too.

## Engine vs. creation separation

The engine skills (`.claude/skills/commit-and-push`, `review-pr`,
`start-next-task`) are written generically and apply to all engine-level
work. A private creation that wants different conventions should:

1. Add a `CLAUDE.md` (and optionally a `REVIEW.md`) at its root.
2. The engine's `review-pr` skill reads the nearest `CLAUDE.md`/
   `REVIEW.md` under the PR's changed paths and applies creation-
   specific checks on top of engine-level ones.
3. A private creation may ship its own commit/review/push skills in a
   local repo; the engine-level skills will still work for engine
   changes.

## What lives under each creation

Every tracked demo and editor ships a `creation.json` v1 manifest for the
launcher. The schema is [`docs/design/engine-launcher.md`](../docs/design/engine-launcher.md)
§D2. Declare `tier` and `source`, then run `python3 scripts/lint_creation_manifests.py`.

A creation with render references keeps them in
`test/references/<preset>/` beside a `manifest.json`. Its `sweep_backends`
list names the presets whose sets `render-verify --all` gates; it never
affects a direct `--target` run. Blessing a set for a new preset uses
`--target … --update-references`, and the same change adds that preset to
`sweep_backends`.

Every manifest target name is `IR` followed by PascalCase words; `UI` is
capitalized as an initialism. There are no exceptions. Every target also has
a non-empty `display` name for the launcher catalog. Its CMake calls
`irreden_args_descriptor(<target>)` after the asset and DLL staging
(`irreden_lua_creation` makes the call), so the launcher reads the target's
options from the build; the lint's `--build-dir` mode fails a target without it.

Keep the entry file focused on wiring the parts together. Give each concept
with a name of its own a file of its own. Reviewers should request a split
when a file mixes concepts. Aim to keep entry files at or below 2,000 lines.

Minimum for a C++-only creation:

- `CMakeLists.txt`
- `main.cpp`

Minimum for a Lua-only creation, which carries no C++: `CMakeLists.txt` calling
`irreden_lua_creation(<target> SCRIPTS ...)`, `config.lua` and `main.lua`. The
script surface is documented in `lua_creation_host.hpp` (`engine/script`);
`creations/demos/lua_pipeline_demo/` is the reference.

Minimum for a Lua-driven creation with its own C++ bindings:

- `CMakeLists.txt`
- `main_lua.cpp`
- `lua_bindings.hpp/.cpp` (or similar)
- `lua_component_pack.hpp` — picks which component `*_lua.hpp` headers
  are actually compiled in and bound.
- `scripts/*.lua` — loaded at runtime from the exe's cwd.
- `main.lua` — optional top-level entry script.

See `creations/demos/CLAUDE.md` for how this actually looks in practice
and `creations/template/` for a minimal starter (if present; template
is gitignored).

On-screen help text in every creation is terse by default: a label, then the
fact — [`demo-presentation-standard.md`](../docs/design/demo-presentation-standard.md) R13.

## CMake boilerplate

> **Stage assets with `irreden_bundle_assets(<target> SCRIPTS ...)` — never a
> hand-rolled `add_custom_target(*Assets ...)` / `add_custom_command(...
> copy_directory ...)` block.** The helper (`cmake/ir_functions.cmake`) stages
> the exe-relative asset layout, `creation.json`, and Windows DLLs;
> `irreden_package_target(<target>)` adds the one-command distributable bundle;
> a target that calls it sets `"package": true` in `creation.json`, which the
> manifest lint checks against the configured `<target>Package`.

Use `creations/demos/shape_debug/CMakeLists.txt` as the canonical reference.
See [`docs/agents/BUILD.md`](../docs/agents/BUILD.md) §"Packaging a
distributable bundle".

Note: MinGW runtime DLLs (`libgcc_s_seh-1.dll`, etc.) are not copied by
the Windows `$<TARGET_RUNTIME_DLLS:...>` POST_BUILD step — they come from
`C:\msys64\mingw64\bin` and must be on `PATH` at runtime.

## Gotchas

- **Gitignore is aggressive.** `creations/*` ignores everything. If you
  create a new demo under `creations/demos/`, it is auto-included, but
  a new private creation directly under `creations/` is not. Don't be
  surprised when `git status` shows nothing after creating a new
  subdirectory.
- **Runtime CWD matters.** Creations load `data/`, `shaders/`, and
  `scripts/` relative to the exe. Always launch from the exe's own
  directory (the `IR<Name>Run` target does this correctly).
- **Don't include private engine implementation headers.** Prefer the
  `ir_*.hpp` module umbrellas when they expose the required API. Public ECS
  component/system headers and their authoring/policy helpers under
  `engine/prefabs/irreden/`, and prefab-authoring APIs under
  `engine/script/include/irreden/`, may be included directly when no umbrella
  exports them; these are the creation-facing APIs used by the reference demos.
  Keep those imports narrow rather than expanding a global umbrella solely to
  include a demo's component set. Headers under engine source/private
  directories remain off limits to creations.
- **Private creations are on their own git.** A crash in a private
  creation's build does not fail engine CI. Engine-level changes must
  still be able to build and run the demos.
