# Launcher workspace

Select a creation and then a target. The launch panel shows a scrollable list,
one preset selector and one set of actions. Enter runs the selection and B
builds it. Build + Run always builds first. The target folder and project
editor buttons open the selected target's directory and the whole project,
respectively. VS Code is preferred when installed. Settings can override it.

## Updates and rebuilds

The Windows shortcut checks for source updates at startup. Use **Pull updates**
to check again and reopen the launcher. The check can fast-forward a clean
checkout on the remote's default branch. The Activity panel shows the result
after reopening. Launching with `Irreden.cmd --offline` skips the fetch.

**Rebuild** marks a target when a native source, header or CMake input is newer
than its executable, or when a newer Lua script differs from its staged copy.
The check includes shared native engine inputs and the target's source
directory when it mirrors its build output directory. This is a timestamp
estimate for the build shown by the catalog. Press F5 to refresh
after editing or building outside the launcher.

**Run** builds a target marked **Rebuild** first, says so in the Activity
panel, and starts it only when that build succeeds. An unmarked target starts
at once; **Build + Run** builds either kind. The mark can be wrong: a newer
header the target never includes sets it, and a build that relinks nothing
leaves the executable's time unchanged, so each Run repeats a build with
nothing to do.

When a program cannot start because a library it links is gone, **Last run**
names the library. Building the target links it to the installed one. macOS and
Linux report the name; Windows shows its own dialog and the launcher shows only
the exit code.

## Run options

**Target options** come from the selected target's IRArgs declarations and
presets. **Engine options** come from the common IRArgs parser built into
the launcher. If the target overrides an engine flag, its own declaration
wins. Hover over a row for the flag and its help. Search by label or flag
name. On Windows the desktop window appears at its restored size with a
painted frame. The launcher scans for projects in the background.

Teal borders mark entered values that pass validation. A red border and
the explanation above Run identify an invalid entry. Run and Build + Run
reveal the first error even on a different tab or outside a filter. Build
alone still works. Integer and float inputs use the engine parser. Fixed
choices must match the current declaration. Custom paths are free text.

The interactive launcher remembers the last target, preset and edits,
including unfinished drafts. Overrides are stored locally in
`save_files/launcher_options.irkv` by root, creation, target and preset name.
Reset clears this preset's edits on both tabs. Scripted captures use
the original presets without touching these drafts.

- Config preset lists the target's Lua config overlays from `configs/`,
  preset folders under `scripts/` and declared launch presets. Choose Custom
  path to supply another runtime path. Project config omits the override.
- Screenshot warmup, Record video and Profile run offer Off, the engine's
  bare-switch default, common frame counts and Custom. Off removes the flag.
- Enums list accepted values. Other suggestions, including names from a
  scene state enum in `main.lua`, keep a Custom field. Numeric tuples take
  spaces or commas. Paths containing spaces need no extra quotes.

Source discovery works without launching the application. It recognizes
literal names and simple named constants. Computed registrations, indirect
sources and values generated at runtime can require explicit preset arguments.
Inspection reads the first 512 KiB of a file.

## Project files

Use Docs for guides, Lua for scripts, Cfg for settings and presets, Code for
sources, VOX for voxel sets, PFB for prefabs, PNG for images and Data for
other supported formats. Find filters the current group. Wheel over the list
to browse files or over a text preview to read it. The file button opens the
exact selection in the configured editor. Drag voxel previews to rotate them.

- The directory with `creation.json` owns its files. Nested manifests start
  another project. Build output, test trees, saved runs and hidden folders
  are excluded. A project thumbnail and explicitly declared docs may also
  appear. Do not list the same executable again in a parent dispatcher.
- Direct CMake `add_executable` declarations scope files to a target. For a
  CMake helper, put a `launcher.targets` file beside the manifest. Each
  whitespace-separated row names a target, its project-relative directory
  containing CMakeLists.txt and any shared option declaration files.
  For example, `IRExample demos/example include/common_args.hpp`.
  Blank lines and full-line comments starting with # are allowed.
- To link a file outside the project, list it in the `shared` array of
  `creation.json`: `"shared": ["assets/voxel/entities/example.vxs"]`. Each
  entry is one exact checkout-relative path to a file of any kind above. No
  wildcards, directories or parent traversal. `docs` links guides the same
  way. Invalid links appear in Activity. Links are references and do not copy
  data or change packaging.

Run `fleet-luajit creations/launcher/test/project_browser.lua`,
`fleet-luajit creations/launcher/test/catalog_scroll.lua`,
`fleet-luajit creations/launcher/test/update_status.lua` and
`fleet-luajit creations/launcher/test/launch_descriptor.lua` from the repository root.
