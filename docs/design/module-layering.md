# Module layering: a layer order the include graph can be held to

**Status:** implemented by #5698. The repository owner decided its questions
on 2026-12-09 ([§ Decisions taken](#decisions-taken)); the counts and paths
below are the decision record measured on that date.

The engine's instructions name a low end and a high end for its modules
(`engine/CLAUDE.md:16-19`) and describe the prefabs as headers "compiled when
a creation includes them" (`docs/agents/AGENTS-ARCHITECTURE.md:89`). They give
the modules in between no order, and the include graph has none: modules the
prefabs are built on include prefab headers themselves, so 20 modules form one
cycle. This document states a layer order a script can read, gives the rule
for a prefab include, assigns every include that breaks the rule a remedy, and
orders the work as one-PR slices with the reading that proves each.

Basis for every number: master `8b80fec18`, measured 2026-12-09, over the
tracked `.hpp`, `.h`, `.cpp`, `.cc`, `.mm`, `.inl`, `.ipp` and `.tpp` files
under `engine/`, `creations/`, `test/` and `tools/`. Master has since moved to
`9a2d420d2` (two design documents, and #5470, which adds one creation header);
the file total, the resolved-line totals and two includer counts are restated
for that commit from the two files it changed, and no other figure moves.
There are 1,501 files. Comments are stripped before includes are read. An
*edge line* is one `#include` line whose target resolves to a tracked
first-party file in a different module; a quoted include resolves beside the
including file first, then both forms against the include roots the build
declares: `engine/<module>/include`, `engine/prefabs`, `engine/include`,
`engine/` (`engine/world/CMakeLists.txt:35-37`) and `creations/editors`
(`test/CMakeLists.txt:484`). 8,137 lines resolve, none to two files, and nine
name a header that does not exist; 443 come from 96 vendored or generated
files (`metal-cpp`, `glad`, `gl_wrap`), which are not counted as including
files, leaving 7,694. A *module* is `engine/<dir>`, the engine root, each
`engine/prefabs/irreden/<domain>`, each creation directory, `test` and
`tools`: 67 in all. "Open pull request" means the 15 open at the time of
writing. Nothing was built or run, so every statement that an include or a
`using` line can be deleted, that a moved header stays visible to its
includers, or about compile and link behaviour is **unverified** where it
stands. Slice sizes are read from the code, not from doing the work.

## Recommendation

### The layer order

Six layers, lowest first: foundation, kernel, service, prefab, composition,
app. An include may target the same layer or a lower one, never a higher one.
In the three layers marked ordered, the list order is also the include order:
a module includes only modules listed before it. The file the lint reads,
proposed at `engine/layers.json`, in which an override gives the files its
globs name a module of their own. `engine/platform` holds no file until slice
20 creates it; it is listed from the first slice so that the moved
`ir_platform.hpp` resolves to it, not to the `engine` entry of the
composition layer:

```json
{"layers": [
  {"name": "foundation", "ordered": true, "modules": ["engine/platform", "engine/profile", "engine/utility", "engine/math", "engine/common"]},
  {"name": "kernel", "ordered": true, "modules": ["engine/time", "engine/job", "engine/asset", "engine/catalog", "engine/entity", "engine/system"]},
  {"name": "service", "ordered": true, "modules": ["engine/window", "engine/input", "engine/audio", "engine/render", "engine/video", "engine/command", "engine/world:chunks"]},
  {"name": "prefab", "ordered": false, "modules": ["engine/prefabs/irreden/*"]},
  {"name": "composition", "ordered": false, "modules": ["engine/script", "engine/world", "engine", "glue"]},
  {"name": "app", "ordered": false, "modules": ["creations/**", "test", "tools", "engine/tools"]}],
 "overrides": [
  {"module": "glue", "contains": "kHasLuaBinding", "globs": ["engine/prefabs/irreden/*/components/component_*_lua.hpp"]},
  {"module": "glue", "contains": "SaveSerialize", "globs": ["engine/prefabs/irreden/*/save_serializers_*.hpp", "engine/prefabs/irreden/voxel/voxel_set_serialize.hpp"]},
  {"module": "glue", "globs": ["engine/prefabs/irreden/render/lua_sprite_namespace.hpp"]},
  {"module": "engine/world:chunks", "globs": ["engine/world/**/chunk_*", "engine/world/**/field_chunk_persistence.*"]}]}
```

**Glue headers** sit in the prefab tree and adapt a prefab type to a framework
above it: 52 `component_*_lua.hpp` headers specialize the Lua binding trait
(`engine/prefabs/CLAUDE.md:65-67`), seven `save_serializers_<domain>.hpp`
headers and `voxel_set_serialize.hpp` specialize the save trait, and
`lua_sprite_namespace.hpp` defines a Lua binding function (`:23`) for one
creation (`creations/demos/sprite_demo/lua_bindings.cpp:7`). The first two
overrides are pinned by location and content: all 52 and all 8 contain the
token today, and a file that matches the glob without it is not glue. No
other prefab header and no lower file includes a glue header. **Chunk
services** are the three chunk headers of `engine/world` and their sources;
they include no composition file. Two prefab headers include them:
`system_propagate_chunk_membership.hpp:47`, which
`engine/prefabs/irreden/world/CLAUDE.md:3-6` sanctions, and
`fog_world_field.hpp:41`, which no instruction names. The **composition**
layer is unordered because its members reference each other by design
(`engine/script/src/lua_script.cpp:10-33` includes all 23 binding headers;
the two libraries link each other, `engine/script/CMakeLists.txt:65-68`,
`engine/world/CMakeLists.txt:22`).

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
  terms of, is that module's type; its file moves under the include root of
  the lowest such module, and its include path names that module.
- **Move the code up.** Code that names opt-in prefab types on the engine's
  behalf is composition and is compiled there; its declaration may stay where
  callers include it.
- **Invert through a hook.** The lower module stores a factory or publishes a
  slot; the higher layer supplies the prefab-typed half.
- **Split the header**, so the part a lower layer needs has no upward include.
- **Drop** an include that names nothing the file uses.

### Decisions taken

| Question | Decision, 2026-12-09 | Where it lands |
|---|---|---|
| Is the ownership rule right? | Yes. A module owns the components it creates unconditionally or defines its API in terms of; 25 headers move down | slices 5, 6, 8, 10, 12 |
| Same spelling or new spelling? | New. A moved header's include path changes to match the module that now owns it | Eight of the 25 have a path that names another domain and change; forwarding headers keep the old paths working for a window. The other 17 already name their module |
| Which route for the six pool forwarders? | They move to `IRPrefab::VoxelPool`; the old `IRRender::` names stay for a deprecation period | slice 16 |
| Where does compiled code above the prefabs live? | `engine/world` for now. No new module. The part-spawn runtime bodies stay in `engine/script` until a second case forces the question | slices 7, 16, 18 |
| Scroll entities; chunk services; prefab domain order | `InputManager` destroys its own scroll entities; the chunk services are an entry in the layer file; the prefab domains are not ordered now | slice 8; the layer file |
| What ends the deprecation window? | The owner's cue, given once slice 14's sweep reads zero and code outside this tree has moved off the old paths. No date and no tag | slice 22 |

### Where the hard cases go

The render manager is split three ways ([§ The render manager](#the-render-manager)).
The command table's runtime dispatch and its 18 command includes move to
`engine/world/src/`, with the three declarations left in `ir_command.hpp` so
that no caller changes. The save inventory stays in `engine/world` and
`engine/script` stays whole; the trait specializations in the prefab tree are
glue headers. Three of `engine/video`'s four lines become includes of
`engine/render` once the camera and framebuffer types move down, and the
fourth is inverted: the screen passes publish the presented image.

**A prefab system may not include `engine/script`.** It may hold and call a
Lua callable handed to it, as three prefab headers do through `<sol/sol.hpp>`
(`engine/prefabs/irreden/input/components/component_entity_event_handlers.hpp:7`,
`engine/prefabs/irreden/render/systems/system_widget_lua_dispatch.hpp:47`,
`engine/prefabs/irreden/update/systems/system_dispatch_lua_overlap.hpp:31`);
that is a hook and crosses no layer. `PREFAB_LOD_PARTS` is the one prefab
system that includes it
(`engine/prefabs/irreden/update/systems/system_prefab_lod_parts.hpp:10`), for
three functions (`:58`, `:69`, `:74`) declared in namespace `IRPrefab::Prefab`
(`engine/script/include/irreden/script/prefab_api.hpp:31`, `:125-133`). Those
declarations move to a prefab header that `prefab_api.hpp` includes. By
decision the bodies stay in `engine/script`, a link-level reference the
include lint cannot see.

### When the baseline reaches zero

- **The 66 kernel and service lines** reach zero when slices 3 to 8, 10, 12,
  13, 15 and 16 have merged, with slice 9 ahead of the render moves and
  slices 10 and 11 ahead of slices 4 and 13. That needs the approved #5522 to
  land, which itself removes two of the lines, and #5491, which deletes the
  MIDI-in system header together with its only includer,
  `command_manager.cpp:6`. Three open pull requests merge first, because
  they hold files those slices edit: #5542 (slice 4), #5135 and #5290
  (slices 13 and 16).
- **They reach zero at slice 16, not when the deprecation window closes.**
  The deprecated pool functions keep their declarations in `engine/render`
  and their bodies move to `engine/world/src/`. A forwarding header does not
  hold the baseline up either: it is a prefab file including downward, and
  every lower-layer includer of an old path is repointed in slices 5, 10, 12
  and 13 or dropped in slice 4.
- **All 73** reach zero with #5536 (three chunk lines) and slices 17 to 20,
  which also wait for #5546 (slice 17) and #5548 (slice 20).
- Slice 21 turns the rule into a compile error and slice 22 closes the
  window. Two cycles remain, each inside one layer: six prefab domains, left
  alone by decision, and the composition group, cyclic by design.

## Evidence

### One cycle of 20 modules

The module graph has two strongly connected components: `engine/common` with
`engine/math`, and one of 20 modules (the engine root, `audio`, `command`,
`entity`, `input`, `render`, `script`, `system`, `video`, `world`, and ten
prefab domains). Seven kernel and service modules
include prefab headers 66 times: in 23 files, naming 49 prefab headers, 19
lines in `include/` and 47 in `src/`. Nothing in the build stops an upward
include: `engine/CMakeLists.txt:3-8` and `CMakeLists.txt:98` put
`engine/prefabs` and `engine/common/include` on every target's include path
by directory scope.

### The 66 lines, what each is for, and its remedy

Paths in this table are under `engine/<module>/include/irreden/` or
`engine/<module>/src/`.

| Module | Lines | Include sites | What it is for | Remedy |
|---|---:|---|---|---|
| `entity` | 3 | `ir_entity.hpp:10-12` | `createEntity` attaches the transform pair (`ir_entity.hpp:160-161`); `resetGameplay` spares `C_Persistent` (`ir_entity.cpp:28-29`) | Move the type down |
| `system` | 2 | `system/system_manager.hpp:13`, `system_manager.cpp:4` | `std::vector<C_Name>` used as a list of strings (`system_manager.hpp:465`, `:113`, `:355`) | Drop: store `std::string` (**unverified**; six other files then need the include, slice 4) |
| `input` | 3 | `input/input_manager.hpp:7`, `:8`, `:10` | the manager creates one entity per scroll event (`input_manager.cpp:283`) and, until #5489 deleted them, one per button | Move the type down |
| `input` | 2 | `input_manager.cpp:9-10` | gamepad state and joystick entity (`:188`, `:310`) | Removed by #5522 |
| `input` | 2 | `input/input_manager.hpp:9`, `ir_input.cpp:8` | an input-system header the module never named | Removed by #5489, which deleted the system |
| `audio` | 5 | `audio/audio_manager.hpp:12`, `audio/midi_in.hpp:10`, `audio/midi_input_frame_buffer.hpp:5`, `audio/midi_message_ring.hpp:4`, `ir_audio.hpp:7` | `C_MidiMessage` is the message type of the module's API (`ir_audio.hpp:68`, `:109`) | Move the type down |
| `video` | 3 | `auto_screenshot.cpp:9-10`, `video_manager.cpp:14` | shots drive the camera (`auto_screenshot.cpp:41-44`); the cull flags are namespace `IRRender` in a prefab file (`engine/prefabs/irreden/render/cull_viewport_state.hpp:8`); the recorder reads the main framebuffer (`video_manager.cpp:359`) | Move the type down, into `engine/render` |
| `video` | 1 | `video_manager.cpp:15` | the presented image (`:586`), which pulls the glitch and post-effect passes | Invert |
| `render` | 3 | `render_manager.cpp:14`, `:18`, `:19` | a commented-out block (`:142-153`); a type not named in the file; `IRInput` reached through a system header (`:263`) | Drop; `:19` became `ir_input.hpp` in #5489 |
| `render` | 13 | `render_manager.cpp:10-11`, `:13`, `:15-17`, `:26`; `ir_render.cpp:9-11`; `render/trixel_text.hpp:5`; `render/trixel_rect.hpp:4`; `render/mask_grid_painter.hpp:4` | the framebuffer, canvases and camera the manager creates and reads | Move the type down |
| `render` | 5 | `render_manager.cpp:21-25` | data those entities carry (`:68`, `:93`, `:96`, `:137-141`, `:167`) | Move the type down (`C_Persistent` into `engine/entity`, the rest into `engine/render`) |
| `render` | 2 | `render/render_manager.hpp:16`; `render/voxel_pool_allocation.hpp:5` | the allocation record holds a span of `C_Voxel` (`voxel_pool_allocation.hpp:60`) | Move the type down |
| `render` | 1 | `render_manager.cpp:9` | voxel-pool canvases and pool forwarding | Invert the builder; move the forwarding up |
| `command` | 18 | `command_prefab_dispatch.cpp:6-23` | runtime dispatch from a `CommandNames` value to `Command<NAME>::create()` (`:31-59`, `:99`, `:120`) | Move the code up |
| `command` | 2 | `command/command_manager.hpp:11`; `command_manager.cpp:6` | no tag is named in the module; `:6` is the only includer of the MIDI-in system header | Drop `command_manager.hpp:11` (slice 3); `:6` leaves with its header in #5491 |
| `command` | 1 | `command_manager.cpp:5` | the `INPUT_GAMEPAD` system header, not named in the file | Drop (slice 3) |

By remedy: 34 lines move a type down, 18 move code up, 2 invert, 9 drop, 2
leave with #5522 and 1 with #5491; `render_manager.cpp:9` is counted under the
inversion.

### The render manager

`engine/render` holds a device half and a scene half. 19 of the module's 24
lines are in two sources, `render_manager.cpp` (16) and `ir_render.cpp` (3);
24 of its 31 translation units reach no prefab header. The manager creates
five entities in its constructor (`render_manager.cpp:49`, `:56`, `:66`,
`:73`, `:90-102`) and reads them through `IRPrefab::Camera` (`:370-499`).

1. **Primitives every creation gets move down** (slices 9 to 13). 17 files,
   1,915 lines: 11 render-domain headers (1,508 lines: the camera service and
   its three components, the canvas-texture and framebuffer components with
   their two helpers, the render-behaviour component and the two builders),
   `cull_viewport_state.hpp` (151), and five small headers from other
   domains. `C_Name` is one of the five, and not `engine/entity`'s, because
   the builders create it
   (`engine/prefabs/irreden/render/entities/entity_framebuffer.hpp:24`,
   `entity_trixel_canvas.hpp:18`) while `engine/entity` names entities by
   string (`engine/entity/include/irreden/entity/entity_manager.hpp:201`).
   `C_Voxel` is another: the 12-byte GPU voxel record
   (`engine/prefabs/irreden/voxel/components/component_voxel.hpp:146-153`),
   which in `engine/render` keeps the allocation header where the chunk
   services include it
   (`engine/world/include/irreden/world/chunk_residency.hpp:36`). The camera
   service keeps its namespace `IRPrefab::Camera`
   (`engine/prefabs/irreden/render/camera.hpp:33`). `C_GuiCanvas`, one line
   of a 13-tag file
   (`engine/prefabs/irreden/common/components/component_tags_all.hpp:18`),
   gets a header of its own.
2. **The voxel pool stays a prefab.** Without the dead includes at `:14` and
   `:19`, `engine/render` reaches 38 prefab headers (6,606 lines); the 11 that
   arrive only through the voxel-pool builder are 3,781 lines and include
   `component_voxel_pool.hpp` (1,591) and `component_voxel_set.hpp` (1,163).
3. **Voxel-pool work leaves the manager's source** (slice 16), with no hook
   table. Two entry points build a voxel-pool canvas, the constructor (`:56`)
   and `RenderManager::createCanvas` (`:661-671`, behind
   `engine/render/include/irreden/ir_render.hpp:138-145`); `World` passes a
   canvas factory as a constructor argument
   (`engine/world/src/world.cpp:128-135`), so it exists before the first
   canvas does. Six `RenderManager` members read `C_VoxelPool` (`:329-335`,
   `:587-655`) behind six inline `IRRender::` forwarders
   (`ir_render.hpp:87-120`). By decision the work moves to
   `IRPrefab::VoxelPool`, whose by-name functions
   (`engine/prefabs/irreden/voxel/voxel_pool_api.hpp:48-90`) take the bodies:
   they look the canvas up with `IRRender::hasCanvas`, a find (`:673-675`),
   not with `getCanvas`, which inserts an entry for an unknown name
   (`:657-659`), and `allocate` keeps both of today's asserts (`:331`,
   `:333`). The six members keep their declarations
   (`engine/render/include/irreden/render/render_manager.hpp:176-186`) and
   are defined in `engine/world/src/` as calls to those functions, the shape
   slice 7 uses for the command table. The `IRRender::` forwarders change
   only by their deprecation markers, so a deprecated name behaves as today.

### The other violating lines

| Site | What it is for | Remedy |
|---|---|---|
| `engine/prefabs/irreden/update/systems/system_prefab_lod_parts.hpp:10` | part spawn, despawn and pin | Split the header |
| `engine/prefabs/irreden/render/actions_window.hpp:27` | reads `IREngine::args()` (`:93-94`), an inline accessor at `engine/include/irreden/ir_engine.hpp:87` | Split the header: the accessor joins `ir_args.hpp`, which includes only the standard library |
| `chunk_residency.hpp:37`, `chunk_persistence.hpp:30`, `chunk_persistence.cpp:6` in `engine/world` | `chunk_coord.hpp`, a prefab file today | Move the type down: #5536 |
| `engine/world/include/irreden/world/field_chunk_persistence.hpp:22` | two constants (`engine/prefabs/irreden/spatial/chunked_field.hpp:23`, `:26`) | Move the type down |
| `engine/math/include/irreden/ir_math.hpp:11` | `IRPlatform::kGfx` (`:1096`, `:1365`, `:1543`, `:1549`) and `kIsoToScreenSign` (`:1687`, `:1773`) | Split the header (slice 20) |

### What the documentation says today

Slice 2 corrects these statements, each contradicted or left incomplete by
the counts here: `engine/CLAUDE.md:16-19` (five modules named, the rest
unordered), `engine/math/CLAUDE.md:5`, `engine/prefabs/CLAUDE.md:4-6`,
`engine/world/CLAUDE.md:118`, `docs/agents/AGENTS-ARCHITECTURE.md:32-36`
(the manager order, which `engine/world/include/irreden/world.hpp:76-98` and
`engine/world/CLAUDE.md:19` state differently), `:40-42` and `:89`, and the
comment at `engine/entity/src/ir_entity.cpp:24-25`.

## Moved headers and their spellings

**Seventeen of the 25 already name the module that will own them** and keep
their spelling, as the approved `chunk_coord.hpp` move does (#5536): four
under `irreden/input/` (17 tracked include lines), one under `irreden/audio/`
(13) and twelve under `irreden/render/` (291). Of those 321 lines one is
edited, a quoted relative include
(`engine/prefabs/irreden/render/components/component_triangle_canvas_background.hpp:8`).
**Eight name another domain and get a new spelling**, under
`irreden/entity/components/` or `irreden/render/components/` with the file
name kept. Old paths are under `irreden/common/components/` except the last
two; the columns after "Lines" say where each include line is repointed.

| Type | Old include path | New home | Lines | In the move PR | In slices 12, 13 | In the sweep (slice 14) |
|---|---|---|---:|---|---|---:|
| `C_LocalTransform` | `component_local_transform.hpp` | `entity` | 94 | 1 (`ir_entity.hpp:10`) | 1 (`camera.hpp:25`, which moves in 12) | 92 |
| `C_WorldTransform` | `component_world_transform.hpp` | `entity` | 91 | 1 (`ir_entity.hpp:11`) | 0 | 90 |
| `C_Persistent` | `component_persistent.hpp` | `entity` | 8 | 1 (`ir_entity.hpp:12`) | 1 (`render_manager.cpp:23`) | 6 |
| `C_Position2DIso` | `component_position_2d_iso.hpp` | `render` | 6 | 0 | 1 (`render_manager.cpp:21`) | 5 |
| `C_SizeTriangles` | `component_size_triangles.hpp` | `render` | 16 | 0 | 2 (`entity_trixel_canvas.hpp:6`, `render_manager.cpp:22`) | 14 |
| `C_Name` | `component_name.hpp` | `render` | 23 | 0 | 2 (`entity_trixel_canvas.hpp:5`, `entity_framebuffer.hpp:4`); 2 more are dropped by slice 4 | 19 |
| `C_Velocity2DIso` | `irreden/update/components/component_velocity_2d_iso.hpp` | `render` | 4 | 0 | 1 (`render_manager.cpp:25`) | 3 |
| `C_Voxel` | `irreden/voxel/components/component_voxel.hpp` | `render` | 30 | 1 (`voxel_pool_allocation.hpp:5`) | 1 (`render_manager.hpp:16`) | 28 |
| **Total** | | | **272** | **4** | **9**, and 2 dropped | **257** |

The move PR repoints only the lower-layer includers it can reach, which is
what lowers the baseline. The other 257 lines are in 185 files, 13 of them
held by an open pull request (27 lines); they follow in slice 14. The six
includes slice 4 adds use the new `C_Name` path, so slice 4 follows slice 10.

### Forwarding headers

A forwarding header stays at each of the eight old paths, in the prefab tree
where the file was. It holds the two markers the conventions ask for
(`docs/agents/CODE-CONVENTIONS.md:140-155`) and one include, and nothing
else: no namespace, no `using` line, no include guard. The second marker
carries no issue number, which the comment lint forbids in code; the epic
number goes in the `## Deprecated` entries.

```cpp
// DEPRECATED — use <irreden/entity/components/component_local_transform.hpp> instead.
// Remove once the module-layering forwarding window closes.
#include <irreden/entity/components/component_local_transform.hpp>
```

- **No guard, on purpose.** The conventional guard is the file's basename
  (`docs/agents/CODE-CONVENTIONS.md:24`), which is the moved file's own macro:
  a forwarding header that defined it would make the include it forwards to
  expand to nothing. Slice 2 records the exception beside the marker rule.
- **Instruction rows.** A `## Deprecated` entry names old path, new path and
  the epic in the `CLAUDE.md` of the `common` (six paths), `update` and
  `voxel` prefab domains (`engine/prefabs/irreden/voxel/CLAUDE.md:182` has
  the section), and `engine/render/CLAUDE.md` gets one for the six
  `IRRender::` pool functions and the six manager members, which carry the
  same markers.
- **A skill teaches an old path.** `.claude/skills/create-creation/SKILL.md:72`
  includes `C_LocalTransform` by its old path, and a dispatched role may not
  edit a skill. Slice 5's PR names a human-cued edit of that line; until it
  lands, a scaffolded creation fails the amended #5501.
- **`C_GuiCanvas`** has no file of its own to forward from. For the window
  `component_tags_all.hpp` includes the new
  `<irreden/render/components/component_gui_canvas.hpp>` under the same two
  markers.
- **Removal.** Slice 22 deletes the eight files, the marked include, the
  twelve functions and the entries, on the owner's cue.
- **Code outside this tree** replaces the eight old include paths with the
  new ones, calls `IRPrefab::VoxelPool::` where it called the six
  `IRRender::` pool functions, and includes the `C_GuiCanvas` header where it
  names the tag.

## Options compared

The owner accepted the rule. A layer of data components under the service
modules is not there to be drawn: 35 of the 179 prefab component headers
include a service module directly (59 lines), and 16 of the 34 lines that
target a component header target one of seven that include the very module
including them, such as `component_midi_message.hpp:4` and
`component_triangle_canvas_textures.hpp:5`. Allowing prefab includes from
`src/` alone would keep 47 of the 66 for good. The ratchet alone would hold a
layering that is the cycle.

## The layer file and the approved ratchets

Four approved issues meet this design. Two need an amendment before they are
planned; two need none. #5501, the first slice, carries `fleet:needs-plan` and
has no plan yet, so its criteria can be amended before it is planned. It
changes no source and holds the order even if nothing after it lands.

**#5501** (module edges and orphan headers). Its acceptance criteria gain:

1. **The layering is `engine/layers.json`.** A file's module is its longest
   matching directory entry, unless an override names it by glob and, where
   the override has one, by content token. The lint fails an include whose
   target layer is higher and, in an ordered layer, one whose target module
   is listed later. A listed module that matches no file yet is not an
   error: `engine/platform` is empty until slice 20. This replaces the
   issue's sentence that `engine/script`,
   `engine/world` and the inventory are composition points: without the glue
   entries the lint records 84 more prefab-to-composition lines, and without
   the chunk entry #5536 adds a line
   (`system_propagate_chunk_membership.hpp:46`) to a baseline that may only
   shrink.
2. **One spelling, one file.** Every first-party include spelling resolves to
   exactly one tracked file; two is exit 1 naming both. It holds today and
   through the window, when an old path resolves only to its forwarding
   header and a new path only to the moved file. None of the eight new paths,
   nor `component_gui_canvas.hpp`, exists today.
3. **Forwarding headers are a recognised shape:** after comments and blank
   lines, exactly one `#include <irreden/...>` and no guard, under a first
   line `// DEPRECATED — use <that path> instead.`
   - Its include must resolve to a tracked file in a lower layer. A prefab
     file including a kernel or service header is a downward include, which
     the layer rule already allows.
   - The orphan half lists forwarding headers apart and does not count them,
     and the issue's criterion "a new header nothing includes (exit 1)" says
     so; otherwise each becomes an orphan when its last includer is repointed.
   - Their use only shrinks. Per file, the lint counts include lines whose
     spelling is a forwarding path *at the head*, on the head and on the
     `--against` base alike. Untouched lines are then inherited and new ones
     introduced in every change, the one that creates the header included,
     and `scripts/ratchet_against.py:24-37` needs no change.
4. **The baseline** is keyed by module pair: 22 pairs, 73 lines on this
   master. Into prefab domains: `entity` 3 and `system` 2 (`common`); `input`
   7; `audio` 5; `video` 4; `render` 16, 4, 2, 1 and 1 (`render`, `common`,
   `voxel`, `input`, `update`); `command` 11, 3, 2, 2, 1, 1 and 1 (`render`,
   `video`, `input`, `voxel`, `audio`, `common`, `update`); the chunk
   services 3 and 1 (`world`, `spatial`). Then prefab `update` to
   `engine/script` 1, prefab `render` to the engine root 1, and `math` to
   `common` 1 for order. If #5536 merges first: 70 lines in 21 pairs. A
   lower-layer file still on an old path includes a prefab file, so its pair
   keeps its count until the line is repointed. Orphans today: 49 engine
   headers (45 under `engine/prefabs`, 3,113 lines), none of the 25 moved.

**#5512** (`common/` may not gain an include of another prefab domain)
matches by spelling: any
`<irreden/(render|voxel|video|audio|input|update|spatial|world|asset)/...>`
from a file under `common/`. Three forwarding headers there and the marked
include in `component_tags_all.hpp` name `<irreden/render/components/...>`,
lines it forbids as written. The amendment: an include counts only when its
path exists under `engine/prefabs/irreden/` in another domain, a
path-existence test that needs no marker. That gives 30 lines in 5 files, not
the 34 in 7 the issue records: `command_suite_registry.hpp` and
`save_serializers_common.hpp` include four engine-module headers
(`irreden/input/`, `irreden/world/`, `irreden/asset/`). Slice 12 lowers
`rotation_mode.hpp` from 10 to 9, when `<irreden/render/camera.hpp>` (`:25`)
stops naming a prefab header. A path outside `engine/prefabs` reaches another
prefab domain only through a lower-layer header that includes a prefab
header, which #5501 fails, or through a composition header, which #5501 fails
unless the `common/` file is glue; `save_serializers_common.hpp` is, and that
is accepted. Its fixtures gain a `common/` header including a render path
that exists only under `engine/render/include` (exit 0), and its regex sweep
criterion is restated as a superset of the pass.

**#5513** (a header may not join the file-scope `using` baseline) needs no
amendment. A moved file is a new path and must carry no such line; a
forwarding header carries none. 17 lines sit in 14 of the 25 moved headers:
one in slice 6 (`component_midi_message.hpp:8`), three in slice 8
(`entity_key_mouse_button.hpp:14-15` and one in a button header #5489 has since
deleted) and 13 in the render set, which slice 9 removes in place first.

**#5502** (unresolved includes; every prefab header compiles alone) needs no
amendment, and loses coverage: its per-header target reads
`engine/prefabs/**/*.hpp`, so the 17 same-spelling headers leave standalone
compilation when they move and the other eight when slice 22 deletes their
forwarding headers. The loss is accepted here: each of the 25 is reached by a
kernel or service translation unit and so cannot rot unseen, which is what
the target exists to catch. Until slice 22 a forwarding header compiles alone
if its target does (**unverified** until that target exists).

## Migration order

Every slice is one PR unless it says otherwise. "Mechanical" means a file
move or an include edit with no changed statement. Each slice also runs
Format, Whitespace and Open-PR overlap; a slice that moves a header runs
Header conventions and Instruction refs. Pixel readings are from
`macos-debug`, the one fully blessed preset
(`docs/design/creation-harness.md:381-382`). "Build, both hosts" means
`fleet-build --target IrredenEngineTest` and every creation target green on
`macos-debug`, and `engine-tests.yml` green on Linux.

| # | Slice | Kind, size | Waits for | Proof (validator: reading) |
|---|---|---|---|---|
| 1 | #5501 as amended | mechanical, M | the amendment to #5501; #5542 and #5548, which also add rows to `docs/agents/VALIDATION.md` | Include layering (the row #5501 adds): `python3 scripts/lint_include_layering.py` exits 0 and prints the baselined pairs and lines. Fleet tool tests: `bash scripts/fleet/tests/run_all.sh --only include_layering` passes with fixtures that plant a kernel-to-prefab include, an out-of-order include inside a layer, one spelling with two files, a glue-named file without its token, a well-formed forwarding header, one that includes upward, and a new include of a forwarding header in the change that creates it |
| 2 | Instructions, in a human-cued session: `engine/CLAUDE.md:16-19` points at the layer file, the statements of [§ What the documentation says today](#what-the-documentation-says-today) are corrected, and the conventions record that a forwarding header has no guard | mechanical, S | 1; #5546 (`engine/CLAUDE.md`), #5290 (`engine/world/CLAUDE.md`) | Instruction refs and Instruction size pass |
| 3 | Drop includes in `input` and `command`: `ir_input.cpp:8`, `command_manager.hpp:11`, `command_manager.cpp:5`. The MIDI-in include at `command_manager.cpp:6` stays: it is that header's only includer, and it leaves with the header in #5491 | mechanical, S (3 lines) | 1 | Build, both hosts. Unit tests: unchanged test count. Include layering: baseline lowered by 3 |
| 4 | `system` stores names as `std::string` (six sites). Six files that reach `C_Name` only through `ir_system.hpp` gain an include of its new path: four systems under `engine/prefabs/irreden/render/systems/` (`system_framebuffer_glitch.hpp`, `system_framebuffer_post_effects.hpp`, `system_framebuffer_to_screen.hpp`, `system_perf_stats_overlay.hpp`), `test/render/prefab_system_probe_test.cpp` and `test/script/lua_pipeline_register_test.cpp` | mechanical, S (about 20 lines in 8 files) | 1, 10; #5542, which edits both `system_manager` files | Build, both hosts. Unit tests unchanged. Include layering: lowered by 2 |
| 5 | Kernel components: `C_LocalTransform`, `C_WorldTransform`, `C_Persistent` (3 files, 122 lines, no file-scope `using` line) move to `engine/entity/include/irreden/entity/components/`. Three forwarding headers; `ir_entity.hpp:10-12` repointed; 190 include lines left on the old paths. The PR names the human-cued skill edit | mechanical, S | 1 | Build, both hosts. Unit tests unchanged. Include layering: lowered by 3, three forwarding headers listed |
| 6 | `component_midi_message.hpp` (128 lines) moves under `engine/audio/include`, spelling kept, without its `using namespace IRAudio;` (`:8`); 13 includers | mechanical plus one dropped directive, S | 1 | Build, both hosts. Unit tests unchanged. Include layering: lowered by 5 |
| 7 | Command dispatch moves to `engine/world/src/`: the two dispatch templates, `registerBindings`, `bindPrefabCommand`, `fireByName` and the 18 includes; the private links `engine/command/CMakeLists.txt:28-42` keeps for the dispatch go | low risk, M (about 115 of the file's 147 lines move) | 1 | Unit tests: `ctest -R 'CommandRegistry\|DefaultBindingManifest\|CommandRandomizeVoxels\|LuaCommand\|CommandCatalog'` passes with the same 58 tests. Build: `engine-tests.yml` green proves the static link order on Linux. Include layering: lowered by 18 |
| 8 | Input device entities: the two button components (since deleted by #5489), `C_MouseScroll` and the builders (4 files, 108 lines) move under `engine/input/include`, spelling kept. Three file-scope `using` lines go; so do the unused tags include (`entity_key_mouse_button.hpp:8`) and `C_Lifetime` (`:12`): `InputManager` destroys the scroll entities it created | carries risk (when a scroll entity dies), M | 1; #5522 | Unit tests: `ctest -R 'LuaInputInjection\|LuaInputBindings'` passes its 23 tests, and a new case shows a scroll entity gone one frame later with no `LIFETIME` system registered. GUI behaviour: `IRUIWidgetsDemo` and `IRVoxelEditor` unchanged. Include layering: lowered by 3 |
| 9 | The render primitives lose their 13 file-scope `using` lines, in place (11 of the 17 files slices 10 and 12 move) | carries risk; 13 lines removed, size unknown until built: `component_triangle_canvas_textures.hpp:14-15` has 93 direct and 310 transitive includers, `component_voxel.hpp:9` 30 and 540 | nothing | Build, both hosts. Unit tests unchanged. Header conventions: the 11 files have left #5513's baseline, once that ratchet exists |
| 10 | Five small headers (256 lines) move to `engine/render/include/irreden/render/components/`: `C_Position2DIso`, `C_SizeTriangles`, `C_Name`, `C_Velocity2DIso`, `C_Voxel`. Five forwarding headers; `voxel_pool_allocation.hpp:5` repointed; 78 include lines left on the old paths. Path comments in four shader sources and `voxel_set_format.hpp:244` follow `component_voxel.hpp` | mechanical, S | 1, 9; the amended #5512, if that ratchet has landed | Build, both hosts. Unit tests unchanged. Include layering: lowered by 1, five forwarding headers listed |
| 11 | `C_GuiCanvas` moves to `irreden/render/components/component_gui_canvas.hpp`; `component_tags_all.hpp` includes it for the window | mechanical, S | 1; the amended #5512, if that ratchet has landed | Build, both hosts. Header conventions: the save inventory population check still finds `C_GuiCanvas`. Unit tests: `ctest -R GuiCanvasRouting` passes its 4 tests |
| 12 | Twelve render-domain headers (1,659 lines) move under `engine/render/include`, spelling kept; 290 of 291 include lines untouched. Five lines are respelled: the moved files' own four old paths and the relative include at `component_triangle_canvas_background.hpp:8`. `engine/math/CLAUDE.md:115` and `engine/prefabs/CLAUDE.md:92`, `:124-125` stop citing the moved files as prefabs, and #5512's entry for `rotation_mode.hpp` is lowered | mechanical, L by lines moved | 5, 9, 10 | Build, both hosts. Unit tests unchanged. Render regression: `python3 scripts/render-verify.py --target IRShapeDebug` with no moved row. Include layering: lowered by 16 (`render` 13, `video` 3) |
| 13 | `render_manager` include edits: the unused texture-scroll and per-axis headers dropped; the input include replaced; five component includes and `render_manager.hpp`'s voxel include repointed. The window-sized GUI layout decision moves up to `World`, which passes the value into `RenderManager::beginFrame` so the manager remains the canvas-layout writer | coordinated render/world change, O | 5, 10, 11; #5135, #5290 | Build, both hosts. Render regression as slice 12 plus `IRLauncher`. Include layering: lowered by the remaining lines at pickup |
| 14 | Repoint the eight old paths in the rest of the tree, three PRs: prefabs and composition (121 lines, 90 files), creations (55 lines, 40 files), tests (81 lines, 55 files) | mechanical, M each | 5, 10; the 27 lines in 13 held files wait for #5135, #5280, #5290, #5541 to #5544 and #5553 | Build, both hosts. Rules sweep, scoped to sources so that the deprecation entries, the skill and this document do not match: `fleet-rules-sweep --pattern '<the eight old paths>' --glob '*.{hpp,h,cpp,cc,mm,inl}' .` exits 1 with non-zero coverage once the last PR lands |
| 15 | Presented image published through `engine/render`; `IRPrefab::PresentedFrame::mainColor()` keeps its signature | carries risk (which pass presents), S | 12; #5135, #5290 if the slot is a `RenderManager` member | Unit tests: the presented-source cases of `test/render/prefab_system_probe_test.cpp` (`:467`, `:757`, `:921`, `:928`) pass unmodified. Render regression: `--target IRShapeDebug` with its 10 `--glitch-test` and 6 `--post-effects-test` runs unmoved (`creations/demos/shape_debug/test/references/manifest.json:277-361`, `:528-584`); the recorder probe (`creations/demos/shape_debug/recorder_frame_fixture.hpp:17`) reports as on master. Include layering: lowered by 1 |
| 16 | Voxel-pool work leaves `render_manager.cpp`: the canvas factory as a constructor argument; the six pool bodies in `IRPrefab::VoxelPool`; the six manager members defined in `engine/world/src/`; the `IRRender::` names deprecated; `creations/demos/chunk_streaming_smoke/main.cpp:124`, `:127` repointed | carries risk (construction order; a public API is deprecated), M | 12, 13; #5135, #5290 | Unit tests: `ctest -R 'VoxelPool\|ChunkResidency'` passes its 56 tests. Rules sweep: `fleet-rules-sweep --pattern 'IR_ASSERT' --glob 'engine/prefabs/irreden/voxel/voxel_pool_api.hpp' .` shows the two asserts the by-name `allocate` carries over (the file has none today). Render regression: `IRShapeDebug` and `IRPerfGrid` with no moved row. Perf gate green. Include layering: lowered by 1; kernel and service to prefab reads 0 |
| 17 | `IREngine::args()` declared from `ir_args.hpp`, with an override placing that header and `engine/ir_args.cpp` in foundation | mechanical, S | 1; #5546 | Build, both hosts. Include layering: lowered by 1 |
| 18 | The three part-runtime declarations move to a header in the prefab `update` domain that `prefab_api.hpp` includes; `system_prefab_lod_parts.hpp:10` includes it instead. The bodies stay where they are | mechanical, S | 1 | Unit tests: `ctest -R 'PrefabParts\|PrefabApi'` passes its 81 tests unmodified. Include layering: lowered by 1 |
| 19 | The two field-chunk constants move under `engine/world/include` | mechanical, S | 1 | Unit tests: `ctest -R 'FieldChunk'` passes its 14 tests. Include layering: lowered by 1 |
| 20 | Platform split: `kIsoToScreenSign` (`engine/common/include/irreden/ir_platform.hpp:97`), the header's one use of a math type, moves into `ir_math.hpp` with its namespace; `ir_platform.hpp:4` goes; the header moves, spelling kept, to a new module `engine/platform`, which the layer file has listed first in foundation since slice 1, and whose INTERFACE target carries the graphics-backend definition that four targets set one by one today (`engine/CMakeLists.txt:27`, `engine/render/CMakeLists.txt:74`, `engine/video/CMakeLists.txt:34`, `engine/window/CMakeLists.txt:50`) | carries risk (every target sees the Metal definition), M | 1; #5548 | Build, both hosts. Unit tests: the suites in the three test files that name `kIsoToScreenSign` pass unmodified. Render regression: `IRShapeDebug` unchanged on `macos-debug`. Include layering: the order violation is gone |
| 21 | The directory-scoped prefab include path (`engine/CMakeLists.txt:3-5`, `CMakeLists.txt:98`) becomes an `IrredenEnginePrefabs` INTERFACE target that only composition targets and `IrredenEngine` link. The `engine/common/include` path (`engine/CMakeLists.txt:6-8`) stays | carries risk (three hosts), S | 3 to 16; #5491 | Build on all three presets. A planted prefab include in an `engine/render` source fails to compile |
| 22 | The window closes: the eight forwarding headers, the marked include in `component_tags_all.hpp`, the six `IRRender::` pool functions with the six manager members, and the `## Deprecated` entries are deleted | mechanical, S | 14 reading zero; 16; the owner's cue | Build, both hosts. Rules sweep as slice 14. Include layering: no forwarding header listed |

Slices 3, 5 to 12, 18 and 19 touch no file that an open pull request changes.

## Build-time effect

Reasoning from the include graph, **unverified**. A clean build changes
little: 23 of the 92 translation units in the foundation, kernel and service
modules reach a prefab header (`entity` 4 of 5, `system` 2 of 2, `input` 2 of
2, `audio` 3 of 8, `render` 7 of 31, `video` 2 of 6, `command` 3 of 4), 87 of
the 561 prefab files and 11,265 of 84,941 lines, and most of those headers
move down with their includers and are parsed as before. An incremental build
narrows: today an edit to any of the 87 rebuilds part of a library below the
prefabs; afterwards a prefab edit rebuilds only composition units (5 in
`engine/script` reaching 169 prefab headers, 9 in `engine/world` reaching
220), creations and tests. The larger levers are decided elsewhere:
`ir_math.hpp` has 480 direct includers (#5539), `ir_render.hpp` 208 (#5537).

The measurement that would replace the reasoning, on one host with the fleet
quiet, before slice 3 and after slice 16. First, from the compiler dependency
files of a built tree, count the objects of the 16 lower libraries that list
a path under `engine/prefabs/`: the graph predicts 23 on an OpenGL host and 22
on Metal (one of the 23 is `opengl_render_impl.cpp`), then 0. Second, touch
`component_voxel_pool.hpp`, which stays a prefab, rebuild `IrredenEngine`,
and record which library archives are rewritten and the wall time, median of
three: the graph says two lower objects recompile today (`command_prefab_dispatch.cpp`,
`render_manager.cpp`) and none after. A clean build is the control.

## What is not worth doing

| Not done | Reason |
|---|---|
| Splitting `engine/script` and `engine/world` into framework and binding modules | It would order the composition layer and move more than a dozen headers, to forbid includes that only composition and app files make |
| Moving `C_VoxelPool` into `engine/render` | 3,781 lines arrive with it, including `C_VoxelSetNew` |
| A registration table for command dispatch, or a hook table for the pool functions | Three fixtures build a `CommandManager` with no `World` (`test/common/command_registry_test.cpp:36`, `test/command/default_binding_manifest_test.cpp:52`, `test/script/lua_command_test.cpp:34`), and a hook has an install point to get wrong; defining the same functions one layer up needs neither |
| Renaming include prefixes so a path tells a module from a prefab domain | Five names are shared (`audio`, `input`, `render`, `video`, `world`); the lint resolves files |
| The 29 `test` to creation lines | Both ends are in the app layer; #5534 regroups them |

## Risks

| Risk | Mitigation or cost |
|---|---|
| A repoint or a dropped `using` line breaks one host only, and Linux is the only host with CI (`docs/design/objectives/one-home-per-concept.md:80`) | The repoint is a text substitution over tracked files, the same on every host, and the sweep reading covers sources only one host compiles. What can differ by host is compilation, so every moving slice builds on `macos-debug` as well, and slice 9 is separate from the moves so that a break is one line to restore. Windows is not in any Build row |
| An open pull request green before a forwarding header existed merges a new include of an old path | Once merged the line is inherited, so #5501 no longer flags it. Slice 14's sweep reading does, and slice 22 cannot open until that reads zero; until then the line compiles through the forwarding header |
| Code outside this tree is still on a forwarding header when slice 22 deletes it | The failure is a missing include, never a silent change. The `## Deprecated` entries and the slice's PR body give the substitution; the owner's cue is the only signal this repository has about such code |
| A moved header is not on an includer's include path, or a definition moved one layer up changes static link order | Every tracked includer of the 25 is in the owning module, a higher engine module, a prefab, a creation or a test, apart from `system`'s two lines, which slice 4 drops; slices 7 and 16 move every definition of a set together, so the lower library keeps no upward reference. The Build rows prove both |
| The `## Deprecated` entries do not fit | Instruction files are capped at 200 lines (`scripts/lint_instruction_size.py:66-67`), and `engine/prefabs/irreden/update/CLAUDE.md` (202) and `engine/render/CLAUDE.md` (201) are over it today. Slices 10 and 16 trim as they add |
| "Module-owned" is stretched to pull opt-in types down | The test is narrow: created unconditionally by the module's manager, or the module's own API is defined in terms of it. The lint cannot check it; a reviewer does |
| The window never closes, because nothing forces the cue | It costs eight three-line files, one include line and twelve one-line functions, and nothing else waits on it. #5536 and #5537 say "one release", which has no reading in a tree with one tag; they follow the same cue |
