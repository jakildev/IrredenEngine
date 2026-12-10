# Module layering: a layer order the include graph can be held to

**Status:** design, awaiting the repository owner's decision. Nothing here is
implemented.

The engine's instructions name a low end and a high end for its modules
(`engine/CLAUDE.md:16-19`) and describe the prefabs as headers "compiled when
a creation includes them" (`docs/agents/AGENTS-ARCHITECTURE.md:89`). They give
the modules in between no order, and the include graph has none: modules the
prefabs are built on include prefab headers themselves, so 20 modules form one
cycle. This document states a layer order a script can read, gives the rule
for a prefab include, assigns every include that breaks the rule a remedy, and
orders the work as one-PR slices with the reading that proves each.

Basis for every number: master `8b80fec18`, measured 2026-12-09, over the
1,500 tracked `.hpp`, `.h`, `.cpp`, `.cc`, `.mm`, `.inl`, `.ipp` and `.tpp`
files under `engine/`, `creations/`, `test/` and `tools/` (`git ls-files`).
Comments are stripped before includes are read. An *edge line* is one
`#include` line whose target resolves to a tracked first-party file in a
different module. A quoted include resolves beside the including file first;
both forms then resolve against the include roots the build declares:
`engine/<module>/include`, `engine/prefabs`, `engine/include`, `engine/`
(`engine/world/CMakeLists.txt:35-37`) and `creations/editors`
(`test/CMakeLists.txt:484`). 8,130 lines resolve, none of them to two files,
and nine name a header that does not exist. 443 of the 8,130 are in 101
vendored files (the `metal-cpp` tree, `glad` and `gl_wrap`), which are not
counted as including files, leaving 7,687. A *module* is `engine/<dir>`, the
engine root (files directly in `engine/` and `engine/include`), each
`engine/prefabs/irreden/<domain>`, each creation directory, `test` and
`tools`: 67 in all. Nothing was built or run, so every statement that an
include can be deleted, that a moved header stays visible to its includers,
or about compile and link behaviour is **unverified** where it stands. Slice
sizes are read from the code, not from doing the work.

## Recommendation

### The layer order

Six layers. An include may target the same layer or a lower one, never a
higher one. In the three layers marked ordered, the list order is also the
include order: a module includes only modules listed before it.

| # | Layer | Modules | Ordered |
|---|---|---|---|
| 0 | foundation | `engine/platform`, `engine/profile`, `engine/utility`, `engine/math`, `engine/common` | yes |
| 1 | kernel | `engine/time`, `engine/job`, `engine/asset`, `engine/catalog`, `engine/entity`, `engine/system` | yes |
| 2 | service | `engine/window`, `engine/input`, `engine/audio`, `engine/render`, `engine/video`, `engine/command`, the chunk services of `engine/world` | yes |
| 3 | prefab | every `engine/prefabs/irreden/<domain>` | no |
| 4 | composition | `engine/script`, `engine/world`, the engine root, the glue headers | no |
| 5 | app | `creations/**`, `test`, `tools`, `engine/tools` | no |

The file the lint reads, proposed at `engine/layers.json`. An override gives
the files its globs name a module of their own. `engine/platform` holds no
file until slice 18 creates it; it is listed from the first slice so that the
moved `ir_platform.hpp` resolves to it, not to the `engine` entry of the
composition layer, and slice 18 edits only the baseline:

```json
{
  "layers": [
    {"name": "foundation", "ordered": true,
     "modules": ["engine/platform", "engine/profile", "engine/utility",
                 "engine/math", "engine/common"]},
    {"name": "kernel", "ordered": true,
     "modules": ["engine/time", "engine/job", "engine/asset", "engine/catalog",
                 "engine/entity", "engine/system"]},
    {"name": "service", "ordered": true,
     "modules": ["engine/window", "engine/input", "engine/audio", "engine/render",
                 "engine/video", "engine/command", "engine/world:chunks"]},
    {"name": "prefab", "ordered": false, "modules": ["engine/prefabs/irreden/*"]},
    {"name": "composition", "ordered": false,
     "modules": ["engine/script", "engine/world", "engine", "glue"]},
    {"name": "app", "ordered": false,
     "modules": ["creations/**", "test", "tools", "engine/tools"]}
  ],
  "overrides": [
    {"module": "glue", "globs": [
      "engine/prefabs/irreden/**/*_lua.hpp",
      "engine/prefabs/irreden/*/save_serializers_*.hpp",
      "engine/prefabs/irreden/voxel/voxel_set_serialize.hpp",
      "engine/prefabs/irreden/render/lua_sprite_namespace.hpp"]},
    {"module": "engine/world:chunks", "globs": [
      "engine/world/**/chunk_*", "engine/world/**/field_chunk_persistence.*"]}
  ]
}
```

**Glue headers** sit in the prefab tree and adapt a prefab type to a framework
above it. 52 `*_lua.hpp` headers specialize the Lua binding trait
(`engine/prefabs/CLAUDE.md:65-67`); seven `save_serializers_<domain>.hpp`
headers and `voxel_set_serialize.hpp` specialize the save trait;
`lua_sprite_namespace.hpp` defines a Lua binding function (`:23`) that one
creation includes (`creations/demos/sprite_demo/lua_bindings.cpp:7`). No other
prefab header and no lower file includes one. **Chunk services** are the
three chunk headers of `engine/world` and their three sources. They include
no composition file, and two prefab headers include them, which
`engine/prefabs/irreden/world/CLAUDE.md:3-6` sanctions.

Against this file master has **73 violating lines in 22 module pairs**: 5
kernel to prefab, 65 service to prefab (61 from the six service modules, 4
from the chunk services), 2 prefab to composition, and one order violation
inside foundation (`engine/math/include/irreden/ir_math.hpp:11` includes
`ir_platform.hpp` from `engine/common`). Nothing else runs upward.

### The rule for a prefab include

**A module below the prefab layer includes no prefab header, in `include/` or
in `src/`.** There is no lower layer for "data components" and no exemption
for a `.cpp`. Every include that breaks the rule takes one of five remedies:

- **Move the type down.** A component or entity builder that a kernel or
  service module creates unconditionally, or that its own API is defined in
  terms of, is that module's type. The file moves under the include root of
  the lowest such module at the same relative path, so its include spelling
  does not change, no includer is edited and no forwarding header is left.
  The approved `chunk_coord.hpp` move (#5536) is written this way.
- **Move the code up.** Code that names opt-in prefab types on the engine's
  behalf is composition and is compiled there; its declaration may stay where
  callers include it.
- **Invert through a hook.** The lower module stores a factory or publishes a
  slot; the higher layer supplies the prefab-typed half.
- **Split the header**, so the part a lower layer needs has no upward include.
- **Drop** an include that names nothing the file uses.

### Where the hard cases go

| Case | Destination |
|---|---|
| Render manager's entity builders | Split three ways: [§ The render manager](#the-render-manager) |
| Command table | The runtime dispatch and its 18 command includes move to `engine/world/src/`. The three declarations stay in `ir_command.hpp`, so no caller changes |
| Save inventory | Stays in `engine/world`, already composition. Its trait specializations are glue headers |
| Lua binding traits | Glue headers. `engine/script` stays one module above the prefabs |
| Capture and recording (`engine/video`) | Three of its four lines become includes of `engine/render` once the camera and framebuffer types move down. The fourth is inverted: the screen passes publish the presented image through `engine/render` |
| Input manager's device entities | The button and scroll components and their builders move down into `engine/input`. The gamepad half leaves with #5522 |
| Chunk services a prefab uses | A service-layer entry in the layer file from the first slice |
| Prefab part-spawn runtime (`script-08`) | Next paragraph |

**A prefab system may not include `engine/script`.** It may hold and call a
Lua callable handed to it, as three prefab headers do through `<sol/sol.hpp>`
(`engine/prefabs/irreden/input/components/component_entity_event_handlers.hpp:7`,
`engine/prefabs/irreden/render/systems/system_widget_lua_dispatch.hpp:47`,
`engine/prefabs/irreden/update/systems/system_dispatch_lua_overlap.hpp:31`);
that is a hook and crosses no layer. `PREFAB_LOD_PARTS` is the one prefab
system that includes `engine/script`
(`engine/prefabs/irreden/update/systems/system_prefab_lod_parts.hpp:10`). The
three functions it calls (`:58`, `:69`, `:74`) are declared in namespace
`IRPrefab::Prefab` (`engine/script/include/irreden/script/prefab_api.hpp:31`,
`:125-133`) and defined in `engine/script/src/prefab_api.cpp`, because a
prefab service has no compiled home. The include is removed by splitting the
header: the three declarations move to a prefab header that `prefab_api.hpp`
includes. Where the bodies live is a separate question, and it is open.

### When the baseline reaches zero

- **The 66 kernel and service lines** reach zero when slices 3 to 9 and 11 to
  14 have merged, with slice 10 ahead of slice 11 so that the moves meet
  #5513. That needs the approved #5522 to land, which itself removes three of
  the lines, and four open pull requests to merge first, because they hold
  files those slices edit: #5542 (slice 4), #5135 and #5290 (slices 5, 12,
  13, 14), #5280 (slice 12). Slice 14 needs the owner to pick one of two
  routes; either reaches zero.
- **All 73** reach zero with #5536 (three chunk lines) and slices 15 to 18.
- **It reaches zero without an answer to where compiled code above the
  prefabs lives.** What that leaves is link-level and the include lint cannot
  see it: after slice 16, `PREFAB_LOD_PARTS` includes only prefab headers but
  still links three functions whose bodies are in `engine/script`.
- Slice 19 then turns the rule into a compile error. Two cycles remain, each
  inside one layer: six prefab domains (`common`, `input`, `render`,
  `spatial`, `update`, `voxel`), which this design leaves alone, and the
  composition group, which is cyclic by design.

### First slice

The first slice is the approved ratchet #5501 with four additions: the layer
file as its "documented layering", the two overrides, the starting baseline,
and a check that no include spelling resolves to two tracked files (none does
today; every move in this design depends on it). The additions widen an
approved issue, so #5501's acceptance criteria need an amendment before it is
planned; it carries `fleet:needs-plan` and has no plan yet. The slice changes
no source. If nothing after it is approved, the order is still written down
and held.

## Evidence

### One cycle of 20 modules

The module graph has two strongly connected components: `engine/common` with
`engine/math`, and one of 20 modules (the engine root, `audio`, `command`,
`entity`, `input`, `render`, `script`, `system`, `video`, `world`, and ten
prefab domains; `wip` is outside it).

| Direction | Edge lines | Notes |
|---|---:|---|
| Seven kernel and service modules to prefabs | 66 | `entity` 3, `system` 2, `input` 7, `audio` 5, `video` 4, `render` 24, `command` 21; 23 including files, 49 distinct prefab headers; 19 lines in `include/`, 47 in `src/` |
| `engine/script` to prefabs | 66 | Lua bindings of prefab services, and the part-spawn runtime (15 in `prefab_api.cpp`) |
| `engine/world` to prefabs | 195 | 177 in `save_component_inventory.hpp` |
| Prefabs to engine modules | 1,240 | 66 to `engine/script` (65 from glue headers), 21 to `engine/world` (19 from glue headers), 1 to the engine root |
| Prefab domain to prefab domain | 306 | 24 ordered domain pairs; 30 lines leave `common` |
| Engine module to engine module | 355 | acyclic except `common` and `math`, `script` and `world`, `world` and the root |

Nothing in the build stops an upward include: `engine/CMakeLists.txt:3-8` and
`CMakeLists.txt:98` put `engine/prefabs` and `engine/common/include` on every
target's include path by directory scope.

### The 66 lines, what each is for, and its remedy

Paths in this table are under `engine/<module>/include/irreden/` or
`engine/<module>/src/`.

| Module | Lines | Include sites | What it is for | Remedy |
|---|---:|---|---|---|
| `entity` | 3 | `ir_entity.hpp:10-12` | `createEntity` attaches the transform pair (`ir_entity.hpp:160-161`); `resetGameplay` spares `C_Persistent` (`ir_entity.cpp:28-29`) | Move the type down |
| `system` | 2 | `system/system_manager.hpp:13`, `system_manager.cpp:4` | `std::vector<C_Name>` used as a list of strings (`system_manager.hpp:465`, `:113`, `:355`) | Drop: store `std::string` (**unverified**; six other files then need the include, slice 4) |
| `input` | 3 | `input/input_manager.hpp:7`, `:8`, `:10` | the manager creates one entity per button (`input_manager.cpp:299`) and one per scroll event (`:283`) | Move the type down |
| `input` | 2 | `input_manager.cpp:9-10` | gamepad state and joystick entity (`:188`, `:310`) | Removed by #5522 |
| `input` | 2 | `input/input_manager.hpp:9`, `ir_input.cpp:8` | neither `C_MousePosition` nor the `INPUT_KEY_MOUSE` system is named in the module | Drop (**unverified**) |
| `audio` | 5 | `audio/audio_manager.hpp:12`, `audio/midi_in.hpp:10`, `audio/midi_input_frame_buffer.hpp:5`, `audio/midi_message_ring.hpp:4`, `ir_audio.hpp:7` | `C_MidiMessage` is the message type of the module's API (`ir_audio.hpp:68`, `:109`) | Move the type down |
| `video` | 3 | `auto_screenshot.cpp:9-10`, `video_manager.cpp:14` | shots drive the camera (`auto_screenshot.cpp:41-44`); the cull flags are namespace `IRRender` in a prefab file (`engine/prefabs/irreden/render/cull_viewport_state.hpp:8`); the recorder reads the main framebuffer (`video_manager.cpp:359`) | Move the type down, into `engine/render` |
| `video` | 1 | `video_manager.cpp:15` | the presented image (`:586`), which pulls the glitch and post-effect passes | Invert |
| `render` | 3 | `render_manager.cpp:14`, `:18`, `:19` | a commented-out block (`:142-153`); a type not named in the file; `IRInput` reached through a system header (`:263`) | Drop, `:19` becoming `ir_input.hpp` (**unverified**) |
| `render` | 13 | `render_manager.cpp:10-11`, `:13`, `:15-17`, `:26`; `ir_render.cpp:9-11`; `render/trixel_text.hpp:5`; `render/trixel_rect.hpp:4`; `render/mask_grid_painter.hpp:4` | the framebuffer, canvases and camera the manager creates and reads | Move the type down |
| `render` | 5 | `render_manager.cpp:21-25` | data those entities carry (`:68`, `:93`, `:96`, `:137-141`, `:167`) | Move the type down (`C_Persistent` into `engine/entity`, the rest into `engine/render`) |
| `render` | 2 | `render/render_manager.hpp:16`; `render/voxel_pool_allocation.hpp:5` | the allocation record holds a span of `C_Voxel` (`voxel_pool_allocation.hpp:60`) | Move the type down |
| `render` | 1 | `render_manager.cpp:9` | voxel-pool canvases and pool forwarding | Invert |
| `command` | 18 | `ir_command.cpp:10-29` | runtime dispatch from a `CommandNames` value to `Command<NAME>::create()` (`:38-65`, `:107`, `:136`) | Move the code up |
| `command` | 2 | `command/command_manager.hpp:11`; `command_manager.cpp:6` | no tag is named in the module; #5430 says `:6` serves only the MIDI path it deletes | Drop (**unverified**) |
| `command` | 1 | `command_manager.cpp:5` | the `INPUT_GAMEPAD` system header | Removed by #5522 |

By remedy: 34 lines move a type down, 18 move code up, 2 invert, 9 drop and 3
leave with #5522.

### The render manager

`engine/render` holds a device half and a scene half. 19 of the module's 24
lines are in two sources, `render_manager.cpp` (16) and `ir_render.cpp` (3);
23 of its 30 translation units reach no prefab header. The manager creates
five entities in its constructor (`render_manager.cpp:49`, `:56`, `:66`,
`:73`, `:90-102`) and reads them through `IRPrefab::Camera` for the life of
the process (`:370-499`). The split has three parts.

1. **Primitives every creation gets move down** (slices 10 to 12). 17 files,
   1,915 lines: 11 render-domain headers (1,508 lines: the camera service and
   its three components, the canvas-texture and framebuffer components with
   their two helpers, the render-behaviour component and the framebuffer and
   trixel-canvas builders), `cull_viewport_state.hpp` (151), and five small
   headers from other domains: `C_Position2DIso`, `C_SizeTriangles`, `C_Name`,
   `C_Velocity2DIso` and `C_Voxel`. `C_Name` goes here, not to
   `engine/entity`, because the two builders create it
   (`engine/prefabs/irreden/render/entities/entity_framebuffer.hpp:24`,
   `entity_trixel_canvas.hpp:18`) and `engine/entity` names entities by
   string (`engine/entity/include/irreden/entity/entity_manager.hpp:201`).
   `C_Voxel` is the 12-byte GPU voxel record
   (`engine/prefabs/irreden/voxel/components/component_voxel.hpp:146-153`);
   it includes only `ir_math.hpp` (`:7`), and with it in `engine/render` the
   allocation header stays where the chunk services include it
   (`engine/world/include/irreden/world/chunk_residency.hpp:36`). The camera
   service keeps its namespace, `IRPrefab::Camera`
   (`engine/prefabs/irreden/render/camera.hpp:33`); renaming it would be an
   API change this design does not ask for. `C_GuiCanvas` is one line of a
   13-tag file (`engine/prefabs/irreden/common/components/component_tags_all.hpp:18`)
   and gets a header of its own.
2. **The voxel pool stays a prefab.** `engine/render` reaches 38 prefab
   headers (6,606 lines) once the dead includes at `:14` and `:19` are gone;
   the 11 that arrive only through the voxel-pool builder are 3,781 lines and
   include `component_voxel_pool.hpp` (1,591) and `component_voxel_set.hpp`
   (1,163).
3. **Voxel-pool canvases reach the manager through a stored factory** (slice
   14). Two entry points build one: the constructor (`:56`) and
   `RenderManager::createCanvas` (`:661-671`), behind `IRRender::createCanvas`
   (`engine/render/include/irreden/ir_render.hpp:138-145`). `World` passes
   the factory to the constructor (`engine/world/src/world.cpp:128-135`), the
   manager keeps it, and `createCanvas` keeps its signature. The manager also
   forwards six pool operations that read `C_VoxelPool` (`:332`, `:595`,
   `:606-613`) behind `ir_render.hpp:87-120`. They leave by one of two
   routes: they move to `IRPrefab::VoxelPool`, which already wraps each
   (`engine/prefabs/irreden/voxel/voxel_pool_api.hpp:48-90`), or they stay
   and call six more stored hooks. The first is recommended and is the
   owner's call, because it moves public functions.

### The other violating lines

| Site | What it is for | Remedy |
|---|---|---|
| `engine/prefabs/irreden/update/systems/system_prefab_lod_parts.hpp:10` | part spawn, despawn and pin | Split the header |
| `engine/prefabs/irreden/render/actions_window.hpp:27` | reads `IREngine::args()` (`:93-94`), an inline accessor at `engine/include/irreden/ir_engine.hpp:87` | Split the header: the accessor joins `ir_args.hpp`, which includes only the standard library |
| `chunk_residency.hpp:37`, `chunk_persistence.hpp:30`, `chunk_persistence.cpp:6` in `engine/world` | `chunk_coord.hpp`, a prefab file today | Move the type down: #5536 |
| `engine/world/include/irreden/world/field_chunk_persistence.hpp:22` | two constants (`engine/prefabs/irreden/spatial/chunked_field.hpp:23`, `:26`) | Move the type down |
| `engine/math/include/irreden/ir_math.hpp:11` | `IRPlatform::kGfx` (`:1096`, `:1365`, `:1543`, `:1549`) and `kIsoToScreenSign` (`:1687`, `:1773`) | Split the header (slice 18) |

### Two modules hold a framework and the list that names its users

`engine/script/include/irreden/script/lua_script.hpp` includes no prefab
header (`:5-27`) and 53 glue headers include it;
`engine/script/src/lua_script.cpp:10-33` then includes all 23
`lua_*_bindings.hpp`. Under `engine/world/include/irreden/world/`,
`save_serialize.hpp`, `save_serialize_common.hpp` and `save_migration.hpp`
reach no prefab header, and `save_component_inventory.hpp` includes 177. With
the glue headers classed as composition, both modules stay whole and the
layer is left unordered, because framework, specialization and list reference
each other by design. The two libraries already link each other
(`engine/script/CMakeLists.txt:65-68`, `engine/world/CMakeLists.txt:22`).

### What the documentation says today

| Statement | Where | On master |
|---|---|---|
| "low-level modules (`common/`, `math/`, `profile/`) do not depend on high-level ones (`render/`, `world/`)"; modules "may freely include each other's internal headers" | `engine/CLAUDE.md:16-19` | Holds for the three named. Names five modules, gives the rest no order and does not mention prefabs |
| `asset` "must remain below `world/`, `entity/`, and `prefabs/`"; `catalog` "depends only on `asset/`, `utility/`, and `common/`" | `engine/asset/CLAUDE.md:5-6`, `engine/catalog/CLAUDE.md:3-5` | Both hold, and agree with the kernel order |
| `math` is "dependency-free beyond GLM" | `engine/math/CLAUDE.md:5` | `ir_math.hpp:11` includes `ir_platform.hpp` of `engine/common` |
| `World` owns managers "in dependency order (`EntityManager`, `SystemManager`, `InputManager`, `CommandManager`, `RenderManager`, `RenderingResourceManager`, ..., `IRGLFWWindow`, `LuaScript`)" | `docs/agents/AGENTS-ARCHITECTURE.md:32-36` | `engine/world/include/irreden/world.hpp:76-98` declares the window, `LuaScript`, entity, system, job, input, command, rendering resources, render, audio, time, video. `engine/world/CLAUDE.md:19` has it right |
| Prefabs are "compiled by whoever includes it"; "heavy logic belongs in `engine/<module>/src/`"; "compiled when a creation includes them" | `engine/prefabs/CLAUDE.md:4-6`, `docs/agents/AGENTS-ARCHITECTURE.md:89` | 23 kernel and service translation units, and 13 of the 14 in `engine/script` and `engine/world`, compile prefab headers |
| Components live at `engine/prefabs/irreden/<domain>/components/` | `docs/agents/AGENTS-ARCHITECTURE.md:40-42` | True of every component today. The rule above makes module-owned components the exception |
| No "cross-domain includes inside a prefab header" | `engine/prefabs/CLAUDE.md:148` | 306 lines. The approved ratchet #5512 holds `common/` only |
| `engine/render` owns "device and pipeline primitives every creation needs"; opt-in feature state is prefab | `engine/render/CLAUDE.md:5-7` | The manager's own canvases and camera are in every creation, and their types are prefab headers |
| "Never add a feature setter/getter to `IRRender::` or a field to `RenderManager`" | `engine/prefabs/irreden/render/CLAUDE.md:111` | Six `IRRender::` pool functions forward to the manager (`ir_render.hpp:87-120`) |
| "`engine/world` does not depend on the voxel/render prefabs" | `engine/world/CLAUDE.md:118` | `engine/world` includes 84 prefab-render and 13 prefab-voxel lines; outside the inventory, `engine/world/src/world.cpp:9-10` includes two prefab-render services |
| The inventory is included only by "snapshot TUs and `test/world/save_trait_test.cpp`" | `engine/world/CLAUDE.md:140-142` | Also `creations/demos/persist_roundtrip/main.cpp:55` and three more tests |
| "so the low-level entity module stays free of the prefab-layer `C_Persistent` dependency" | `engine/entity/src/ir_entity.cpp:24-25` | `engine/entity/include/irreden/ir_entity.hpp:12` includes it |

## Options compared

| Option | What it permits | Of today's 66 | Verdict |
|---|---|---|---|
| A. Data components as a layer under the service modules | a kernel or service module includes `components/*.hpp` | 34 lines target a component header; 32 do not | Not a layer. 35 of the 179 prefab component headers include a service module directly (59 lines, 50 of them into `engine/render`). 16 of the 34 lines target one of seven component headers that include the service module including them, such as `component_midi_message.hpp:4` and `component_triangle_canvas_textures.hpp:5`; with the transform pair, which includes `engine/entity`, 18 lines and nine headers. Those headers are in their module or above it; they cannot be below it |
| B. No prefab include below the prefab layer (recommended) | nothing | 0 remain | Two-way pairs become one module. Code that composes prefabs is named composition |
| C. Public headers only | `src/` may include prefabs, `include/` may not | 47 stay for good | Keeps the module cycle: `RenderManager` and `InputManager` still cannot be built without prefab code |
| D. The ratchet alone | today's graph, frozen | 66 stay | Holds the count. The "documented layering" it holds would be the cycle |

## The layer file and the approved ratchets

What #5501 needs from this design:

1. **The file.** A file's module is its longest matching directory entry,
   unless an override's glob names it. The lint fails an include whose target
   layer is higher, and, between modules of an ordered layer, one whose
   target is listed later. A listed module that matches no file yet is not
   an error: `engine/platform` is empty until slice 18.
2. **The overrides.** Without the glue entry the lint must either record 84
   more prefab-to-composition lines (65 into `engine/script`, 19 into
   `engine/world`) or exempt those pairs whole, which would hide the two real
   ones. Without the chunk entry, #5536 would add a prefab-to-composition
   line (`system_propagate_chunk_membership.hpp:46`) to a baseline that may
   only shrink.
3. **The starting baseline**, keyed by module pair with a count:

| Pair | Lines | | Pair | Lines |
|---|---:|---|---|---:|
| `entity` to prefab `common` | 3 | | `command` to prefab `render` | 11 |
| `system` to prefab `common` | 2 | | `command` to prefab `video` | 3 |
| `input` to prefab `input` | 7 | | `command` to prefab `input`, `voxel` | 2 each |
| `audio` to prefab `audio` | 5 | | `command` to prefab `audio`, `common`, `update` | 1 each |
| `video` to prefab `render` | 4 | | chunk services to prefab `world` | 3 |
| `render` to prefab `render` | 16 | | chunk services to prefab `spatial` | 1 |
| `render` to prefab `common` | 4 | | prefab `update` to `engine/script` | 1 |
| `render` to prefab `voxel` | 2 | | prefab `render` to the engine root | 1 |
| `render` to prefab `input`, `update` | 1 each | | `math` to `common` (order) | 1 |
| | | | **Total, 22 pairs** | **73** |

   If #5536 merges before #5501, the chunk-to-`world` pair is already gone:
   70 lines in 21 pairs.
4. **Its second half.** 49 engine headers (45 under `engine/prefabs`, 3,113
   lines) are reached by no tracked translation unit; the issue's own count
   at the earlier master was 52. None of the 25 headers this design moves is
   among them.

How the moves meet the two other approved ratchets:

- **#5512** (`common/` may not gain an include of another prefab domain,
  matched by spelling). No move leaves a forwarding header in `common/`, and
  `component_tags_all.hpp` does not include the new `C_GuiCanvas` header: its
  four other users include it directly. #5512 sees no new line.
- **#5513** (a header may not join the file-scope `using` baseline). A moved
  file is a new path, so it must carry no file-scope `using` line when it
  moves. 17 such lines sit in 14 of the 25 moved headers: one in slice 7
  (`component_midi_message.hpp:8`), three in slice 9
  (`component_keyboard_key_status.hpp:6`, `entity_key_mouse_button.hpp:14-15`)
  and 13 in the render set, which slice 10 removes in place before slice 11
  moves anything. Removing one can break an includer that leaned on it; the
  widest, `component_triangle_canvas_textures.hpp:14-15`, has 92 includers.

## Migration order

Every slice is one PR. "Mechanical" means a file move or an include edit with
no changed statement. Each slice also runs Format, Whitespace and Open-PR
overlap; a slice that moves a header runs Header conventions and Instruction
refs. Pixel readings are cited from `macos-debug`, the one fully blessed
preset (`docs/design/creation-harness.md:381-382`). "Build, both hosts" means
`fleet-build --target IrredenEngineTest` and every creation target green on
`macos-debug`, and `engine-tests.yml` green on Linux.

| # | Slice | Kind, size | Waits for | Proof (validator: reading) |
|---|---|---|---|---|
| 1 | [First slice](#first-slice): #5501 with the layer file, both overrides, the baseline and the spelling check | mechanical, M | this decision; the amendment to #5501; #5542, which also adds a row to `docs/agents/VALIDATION.md` | Include layering (the row #5501 adds): `python3 scripts/lint_include_layering.py` exits 0 and prints the baselined pairs and lines. Fleet tool tests: `bash scripts/fleet/tests/run_all.sh --only include_layering` passes with fixtures that plant a kernel-to-prefab include, an out-of-order include inside a layer and one spelling with two files |
| 2 | Instructions state the layer file: `engine/CLAUDE.md:16-19` points at it, and the rows of [§ What the documentation says today](#what-the-documentation-says-today) are corrected, in a human-cued session | mechanical, S | 1; #5290, which holds `engine/world/CLAUDE.md` | Instruction refs and Instruction size pass |
| 3 | Drop includes in `input` and `command`: `input_manager.hpp:9`, `ir_input.cpp:8`, `command_manager.hpp:11`, `command_manager.cpp:6` | mechanical, S (4 lines) | 1; ordered with #5430, which edits `command_manager.cpp` and removes `:6` itself if it lands first | Build, both hosts. Unit tests: unchanged test count. Include layering: baseline lowered by 4 |
| 4 | `system` stores names as `std::string` (six sites). Six files that reach `C_Name` only through `ir_system.hpp` gain the include: four systems under `engine/prefabs/irreden/render/systems/` (`system_framebuffer_glitch.hpp`, `system_framebuffer_post_effects.hpp`, `system_framebuffer_to_screen.hpp`, `system_perf_stats_overlay.hpp`), `test/render/prefab_system_probe_test.cpp` and `test/script/lua_pipeline_register_test.cpp` | mechanical, S (about 20 lines in 8 files) | 1; #5542, which edits both `system_manager` files | Build, both hosts. Unit tests unchanged. Include layering: lowered by 2 |
| 5 | Drop includes in `render_manager.cpp`: `:14`, `:18`, `:19` (to `ir_input.hpp`) | mechanical, S | 1; #5135, #5290, which edit the file | Build, both hosts. Render regression: `python3 scripts/render-verify.py --target IRShapeDebug` with no moved row. Include layering: lowered by 3 |
| 6 | Kernel components: `C_LocalTransform`, `C_WorldTransform`, `C_Persistent` (3 files, 122 lines, no file-scope `using` line) move under `engine/entity/include`, spelling unchanged; 193 include lines untouched | mechanical, S | 1 | Build, both hosts. Unit tests unchanged. Include layering: lowered by 4 (`entity` 3, `render_manager.cpp:23`) |
| 7 | `component_midi_message.hpp` (128 lines) moves under `engine/audio/include`, spelling unchanged, without its `using namespace IRAudio;` (`:8`); 13 includers | mechanical plus one dropped directive, S | 1 | Build, both hosts. Unit tests unchanged. Include layering: lowered by 5 |
| 8 | Command dispatch moves to `engine/world/src/`: the two dispatch templates, `registerBindings`, `bindPrefabCommand`, `fireByName` and the 18 includes; the private links `engine/command/CMakeLists.txt:28-42` keeps for the dispatch go | low risk, M (about 115 of the file's 147 lines move) | 1 | Unit tests: `ctest -R 'CommandRegistry\|DefaultBindingManifest\|CommandRandomizeVoxels\|LuaCommand\|CommandCatalog'` passes with the same 58 tests. Build: `engine-tests.yml` green proves the static link order on Linux. Include layering: lowered by 18 |
| 9 | Input device entities: `C_KeyStatus`, `C_KeyMouseButton`, `C_MouseScroll` and the builders (4 files, 108 lines) move under `engine/input/include`, spelling unchanged. Three file-scope `using` lines go; so do the unused tags include (`entity_key_mouse_button.hpp:8`) and `C_Lifetime` (`:12`): `InputManager` destroys the scroll entities it created | carries risk (when a scroll entity dies), M | 1; #5522 | Unit tests: `ctest -R 'LuaInputInjection\|LuaInputBindings'` passes its 23 tests, and a new case shows a scroll entity gone one frame later with no `LIFETIME` system registered. GUI behaviour: `IRUIWidgetsDemo` and `IRVoxelEditor` unchanged. Include layering: lowered by 3 |
| 10 | The render primitives lose their 13 file-scope `using` lines, in place (11 of the 17 files slice 11 moves) | carries risk (includers that leaned on a line), M | nothing | Build, both hosts. Unit tests unchanged. Header conventions: the 11 files have left #5513's baseline, once that ratchet exists |
| 11 | The 17 render primitives of [§ The render manager](#the-render-manager) move under `engine/render/include`, spelling unchanged (1,915 lines; 370 include lines untouched). Path comments in five shader sources and `voxel_set_format.hpp:244` follow `component_voxel.hpp` | mechanical, L by lines moved | 4 (or `system` would include a service header), 6, 10 | Build, both hosts. Unit tests unchanged. Render regression: `--target IRShapeDebug` with no moved row. Include layering: lowered by 21 (`render` 18, `video` 3) |
| 12 | `C_GuiCanvas` moves to a header of its own in `engine/render`; its four other users include it (`system_gui_canvas_to_screen.hpp`, `save_component_inventory.hpp`, `creations/demos/shape_debug/main.cpp`, `test/render/gui_canvas_routing_test.cpp`) | mechanical, S | 11; #5135, #5280, #5290 | Build, both hosts. Header conventions: the save inventory population check still finds `C_GuiCanvas`. Unit tests: `ctest -R GuiCanvasRouting` passes its 4 tests. Include layering: lowered by 1 |
| 13 | Presented image published through `engine/render`; `IRPrefab::PresentedFrame::mainColor()` keeps its signature | carries risk (which pass presents), S | 11; #5135, #5290 if the slot is a `RenderManager` member | Unit tests: the presented-source cases of `test/render/prefab_system_probe_test.cpp` (`:467`, `:757`, `:921`, `:928`) pass unmodified. Render regression: `--target IRShapeDebug` with its 10 `--glitch-test` and 6 `--post-effects-test` runs unmoved (`creations/demos/shape_debug/test/references/manifest.json:277-361`, `:528-584`); the recorder probe (`creations/demos/shape_debug/recorder_frame_fixture.hpp:17`) reports as on master. Include layering: lowered by 1 |
| 14 | Voxel-pool canvases through a stored factory, and the six pool forwarders by the route the owner picks | carries risk (construction order; a public API moves on the recommended route), M | 11; #5135, #5290; the owner's choice | Unit tests: `ctest -R 'VoxelPool\|ChunkResidency'` passes its 56 tests. Render regression: `IRShapeDebug` and `IRPerfGrid` with no moved row. Perf gate green. Include layering: lowered by 1; kernel and service to prefab reads 0 |
| 15 | `IREngine::args()` declared from `ir_args.hpp`, with an override placing that header and `engine/ir_args.cpp` in foundation | mechanical, S | 1 | Build, both hosts. Include layering: lowered by 1 |
| 16 | The three part-runtime declarations move to a header in the prefab `update` domain that `prefab_api.hpp` includes; `system_prefab_lod_parts.hpp:10` includes it instead. The bodies stay where they are | mechanical, S | 1 | Unit tests: `ctest -R 'PrefabParts\|PrefabApi'` passes its 81 tests unmodified. Include layering: lowered by 1 |
| 17 | The two field-chunk constants move under `engine/world/include` | mechanical, S | 1 | Unit tests: `ctest -R 'FieldChunk'` passes its 14 tests. Include layering: lowered by 1 |
| 18 | Platform split: `kIsoToScreenSign` (`engine/common/include/irreden/ir_platform.hpp:97`), the header's one use of a math type, moves into `ir_math.hpp` with its namespace; `ir_platform.hpp:4` goes; the header moves, spelling unchanged, to a new module `engine/platform`, which the layer file has listed first in foundation since slice 1, and whose INTERFACE target carries the graphics-backend definition that four targets set one by one today (`engine/CMakeLists.txt:27`, `engine/render/CMakeLists.txt:74`, `engine/video/CMakeLists.txt:34`, `engine/window/CMakeLists.txt:50`) | carries risk (every target sees the Metal definition), M | 1 | Build, both hosts. Unit tests: the suites in the three test files that name `kIsoToScreenSign` pass unmodified. Render regression: `IRShapeDebug` unchanged on `macos-debug`. Include layering: the moved header resolves to `engine/platform`, not to the composition entry `engine`; the `math` to `common` order pair leaves the baseline (lowered by 1) and no new pair enters, with `engine/layers.json` itself unedited |
| 19 | The directory-scoped prefab include path (`engine/CMakeLists.txt:3-5`, `CMakeLists.txt:98`) becomes an `IrredenEnginePrefabs` INTERFACE target that only composition targets and `IrredenEngine` link. The `engine/common/include` path (`engine/CMakeLists.txt:6-8`) stays | carries risk (three hosts), S | 3 to 14 | Build on all three presets. A planted prefab include in an `engine/render` source fails to compile |

Slices 3, 6, 7, 8, 15, 16 and 17 touch no file that one of the ten open pull
requests changes, and need only slice 1. Slice 10 needs nothing, but what its
dropped lines break in includers is unknown until it is built, so its overlap
is too. The part-runtime bodies move in a later change that waits for the
answer on a compiled home; no slice here depends on it.

## Build-time effect

Reasoning from the include graph, **unverified**:

- **Clean build: about nothing.** 23 of the 91 tracked translation units in
  the foundation, kernel and service modules reach a prefab header (`entity`
  4 of 5, `system` 2 of 2, `input` 2 of 2, `audio` 3 of 8, `render` 7 of 30,
  `video` 2 of 6, `command` 3 of 4). Together they reach 87 of the 561 prefab
  files (11,265 of 84,941 lines). Most of those headers move down with their
  includers and are parsed as before; the dispatch unit is compiled elsewhere.
- **Incremental build: narrower.** Today an edit to any of those 87 headers
  rebuilds part of a library below the prefabs. Afterwards a prefab edit
  rebuilds only composition units (5 in `engine/script` reaching 169 prefab
  headers, 9 in `engine/world` reaching 220), creations and tests.
- **The larger levers are decided elsewhere:** `ir_math.hpp` has 479 direct
  includers (#5539) and `ir_render.hpp` 207 (#5537). `ir_entity.hpp` has 413
  and keeps including the transform pair.

The measurement that would replace the reasoning, on one host with the fleet
quiet, before slice 3 and after slice 14:

1. **Dependency census.** From the compiler dependency files of a built
   tree, count the objects of the 16 lower libraries that list a path under
   `engine/prefabs/`. The include graph predicts 23 on an OpenGL host and 22
   on Metal (one of the 23 is `opengl_render_impl.cpp`), then 0.
2. **Touch probe.** Touch `component_voxel_pool.hpp`, which stays a prefab,
   and rebuild `IrredenEngine`; record which library archives are rewritten
   and the wall time, median of three. Today the graph says two lower
   objects recompile (`ir_command.cpp`, `render_manager.cpp`); afterwards none.
3. **Control.** A clean build of `IrredenEngine`, median of three, expected
   unchanged within noise.

## What is not worth doing

| Not done | Reason |
|---|---|
| Splitting `engine/script` and `engine/world` into framework and binding modules | It would order the composition layer and move more than a dozen headers, to forbid includes that only composition and app files make |
| Moving `C_VoxelPool` into `engine/render` | 3,781 lines arrive with it, including `C_VoxelSetNew`; the stored factory costs one constructor parameter and one member |
| A registration table for command dispatch | Three fixtures build a `CommandManager` with no `World` (`test/common/command_registry_test.cpp:36`, `test/command/default_binding_manifest_test.cpp:52`, `test/script/lua_command_test.cpp:34`); defining the same three functions one layer up needs no install step |
| Forwarding headers at the old paths | A same-spelling move needs none, and one in `common/` that includes a render header is a line #5512 forbids |
| Ordering the prefab domains here | `render` and `voxel` include each other 66 and 7 times. #5512 starts with `common`; the rest is its own question |
| Renaming include prefixes so a path tells a module from a prefab domain | Five names are shared (`audio`, `input`, `render`, `video`, `world`). The lint resolves files, and the same-spelling moves use the sharing |
| The 29 `test` to creation lines | Both ends are in the app layer; #5534 regroups them |

## Risks and open questions

| Risk | Mitigation or cost |
|---|---|
| A moved header is not on an includer's include path | Every tracked includer of the 25 moved headers is in the owning module, a higher engine module, a prefab, a creation or a test, apart from `system`'s two lines, which slice 4 removes first. Whether each target's include path agrees is what the Build rows prove |
| Out-of-tree code calls a function that moves | Only slice 14's recommended route moves functions; that route is the owner's choice. No include spelling changes anywhere |
| A dropped `using` line breaks an includer on one host only, and Linux is the only host with CI (`docs/design/objectives/one-home-per-concept.md:80`) | Slices 7, 9 and 10 build on both hosts; slice 10 is separate from the moves so that a break is one line to restore |
| A same-spelling move puts a header where its spelling does not point: `irreden/common/components/...` under `engine/entity` or `engine/render` | One line in each module's `CLAUDE.md`; the spelling check in slice 1 keeps the spelling unique. The alternative is the second question below |
| "Module-owned" is stretched to pull opt-in types down | The test is narrow: created unconditionally by the module's manager, or the module's own API is defined in terms of it. The lint cannot check it; a reviewer does |
| A definition moved one layer up changes static link order | Slice 8 moves all three definitions together, so `engine/command` keeps no upward reference; Linux CI links it |

| Open question for the owner | What bears on it |
|---|---|
| Is the rule right: a module owns the components it creates unconditionally or defines its API in terms of? | It adds an exception to `docs/agents/AGENTS-ARCHITECTURE.md:40-42` and moves 25 headers (slices 6, 7, 9 and 11). `engine/render/CLAUDE.md:5-7` already states it for render. Option A is the alternative and fails for the headers that matter most |
| Same spelling for every moved header, or a new spelling for the eight whose first directory is not their new module? | Same spelling edits no includer and leaves nothing for #5512 to see, at the price of the fourth risk above. A new spelling repoints 272 tracked include lines (193 of them for the transform pair and `C_Persistent`) and needs forwarding headers for out-of-tree includers; those in `common/` that include a render header need an allowance in #5512 |
| Which route for the six pool forwarders: move them to `IRPrefab::VoxelPool`, or keep them on `IRRender::` behind stored hooks? | The seven entry points are `IRRender::allocateVoxels`, `deallocateVoxels`, `markVoxelPoolRangeActive`, `markVoxelPoolRangeInactive`, `markVoxelPoolVoxelActive`, `resyncVoxelPoolRangeFromColors` and `createCanvas`; `createCanvas` stays on either route. Moving the six follows `engine/prefabs/irreden/render/CLAUDE.md:111`; the one tracked caller outside the engine is `creations/demos/chunk_streaming_smoke/main.cpp:124`, `:127`. The engine API removal rule (`docs/agents/CLAUDE-BASELINE.md:179-185`) names systems, components and entities, not functions. Keeping them changes no API and adds six function pointers |
| Where does compiled code above the prefabs live: `engine/world`, or a module of its own? | Slice 8 uses `engine/world`, which `engine/world/CLAUDE.md:27` describes as owning managers, not game state. The part-runtime bodies need such a home, or they become a header whose voxel cache the header-global ban does not allow as a static. No design for it exists yet |
| May `InputManager` destroy its own scroll entities (slice 9)? | Today the scroll entity carries `C_Lifetime{1}` and a creation's `LIFETIME` system destroys it (`engine/input/CLAUDE.md:153-158`). The alternative is to move `C_Lifetime` down as a fourth kernel component |
| Chunk services: an entry in the layer file, or a module of their own? | An entry costs nothing to move; a module would be the first split of `engine/world` |
| Should the prefab domains be ordered next? | Six of them form a cycle that this design leaves alone; 306 lines cross domains against the rule at `engine/prefabs/CLAUDE.md:148` |
