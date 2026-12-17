# Launcher workspace

Select a creation and then a target. The launch panel shows a scrollable list,
one preset selector and one set of actions. Enter runs the selection and B
builds it. Build + Run always builds first. The target folder and project
editor buttons open the selected target's directory and the whole project,
respectively. VS Code is preferred when installed. Settings can override it.

## Run options

**Target options** come from the selected target's IRArgs declarations and
presets. **Engine options** come from the common IRArgs parser built into
the launcher. If the target overrides an engine flag, its own declaration
wins. Hover over a row for the flag and its help. Search by label or flag
name. Edits stay with the target and preset for this session. Reset restores
the preset.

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
- To link engine content, add `launcher.assets` beside the manifest. Put one
  exact checkout-relative path per line from the engine asset index, such as
  `assets/voxel/entities/example.vxs`. No wildcards or parent traversal.
  Invalid links appear in Activity. Links are references and do not copy data
  or change packaging.
- Both files allow blank lines and full-line comments starting with #.

Run `luajit creations/launcher/test/project_browser.lua` and
`luajit creations/launcher/test/catalog_scroll.lua` from the repository root.
