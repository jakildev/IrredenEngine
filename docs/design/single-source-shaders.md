# Single-source shaders: GLSL as the one hand-written shader language

**Status:** direction approved by the repository owner on 2026-12-09: the
first slice, the spike with its capture prerequisite, the parity-objective
rewording and #5323. The route that produces the Metal side is selected: on
2026-12-11 the owner picked the row "(c) holds on all four" of
[§ The decision the spike must answer](#the-decision-the-spike-must-answer)
from the [spike's report](single-source-shaders-spike.md). The generator and
the first 12 migrated programs are in the build
([§ Generated Metal source](#generated-metal-source)); later batches continue
the migration.

Every shader in the engine exists twice: GLSL for OpenGL in
`engine/render/src/shaders/`, and Metal Shading Language (MSL) in its `metal/`
child. This document measures what the second copy costs, compares the ways to
stop writing it, and orders the work so the decision that carries most of the
benefit is made first.

Basis for every number: master `e94ff3913`, measured 2026-12-08. History
figures cover commits to the shader directory from 2026-06-01 to that commit.
Nothing was built or run for this document, so a claim about what a compiler
accepts or how fast a kernel runs is marked **unverified** where it stands.

## Recommendation

1. **GLSL becomes the only hand-written shader language.** Metal source is
   written by hand only where the backends differ on purpose.
2. **A spike, started now, decides how the Metal side is produced.** Two
   routes can remove the twin from kernels, kernel bodies, raster stages and
   resource-touching includes, which together are 86.9% of Metal churn since
   June: Metal compiling the GLSL text through a shared dialect (option b), or
   MSL generated from GLSL (option c). Neither is proven against the Metal
   runtime contract, so the spike tests both on compute kernels and on a
   raster bundle, and a route decides only the program classes it passed. See
   [§ The decision the spike must answer](#the-decision-the-spike-must-answer).
3. **In parallel, one small PR lands the shared-include mechanism and its
   ratchet** (option e). It is a mechanism, not a single source: carried to
   its limit it reaches 13.1% of Metal churn, and 10 of the 265 commits that
   edited both dialects since June would have needed no Metal edit. It earns
   its place by putting a ratchet on new resource-free twins, by being the
   first proof that Metal accepts GLSL-spelled text, and as phase one of
   option (b). Under (c) its shared files are already the generator's input.
4. **No slice that changes GLSL text lands before the spike reports**, nor
   before a validator compiles every Metal program. Under option (c) the
   dialect macros those slices add would be unnecessary.
5. **Issue #5323 proceeds and lands before the first slice.** It deletes the
   opt-in Metal AOT metallib build, which nothing loads and which is the only
   build that links Metal programs together, so sharing an include can then
   change no build's linkage ([§ Linkage, and why slice 1 waits on
   #5323](#linkage-and-why-slice-1-waits-on-5323)).

6. **A kernel migrates only if it stays as fast.** Each batch names the
   configurations (target, demo args, render variables and GPU stage row) that
   dispatch its kernels. `IRPerfGrid` remains the default target. A kernel no
   `IRPerfGrid` run dispatches is read in the creation that dispatches it; one
   no creation dispatches stays hand-written with item 7's `by-design` entry.
   The interleaved stage capture (`scripts/perf/stage_capture.py`) follows the
   [timing-capture contract](../agents/VALIDATION-PERF.md#timing-captures).
   A kernel whose stage reads moved slower stays hand-written. This gates
   each migration; the spike's reading does not stand in for it.
7. **Any kernel may opt out.** A kernel stays hand-written on Metal wherever
   a backend-specific implementation is wanted. The cost is a `by-design`
   entry with a one-line reason in the `twins` array of
   `engine/render/src/shaders/parity_allowlist.json`.

Items 6 and 7 are the owner's conditions on the approval. They keep
backend-specific tuning possible: thread-group sizes and dispatch shape live
in C++ and are untouched by every route, and a kernel that benefits from a
Metal-only implementation keeps one.

### The first slice (one PR)

No `.glsl` file changes, so the OpenGL side is byte-identical by construction.
That property is worth protecting: the tree records that growing a shared
include shifts floating-point scheduling enough to move SDF-edge pixels
(`engine/render/src/shaders/ir_per_axis_lighting.glsl:2`).

1. Add `engine/render/src/shaders/metal/ir_glsl_dialect.metal`: include
   guard, `metal_stdlib`, typedefs for `vec2..4`, `ivec2..4`, `uvec2..4`,
   `bvec2..4` and `mat2..4`, and inline scalar shims `floatBitsToUint` and
   `uintBitsToFloat` over `as_type` (the tree's 43 bit-cast sites differ in
   name only). No macros. It has an `ir_` prefix and no GLSL counterpart, so
   it takes a `by-design` entry in
   `engine/render/src/shaders/parity_allowlist.json`; without one the parity
   audit reports it (`scripts/shader_parity_audit.py:131`).
2. Delete the Metal twins of `ir_tonemap`, `ir_scatter_visibility` and
   `ir_receiver_face` (41 lines). Their `.glsl` files become the shared
   source, unchanged. Each matches its twin statement for statement once type
   names, `inline` and literal suffixes are folded.
3. In their seven Metal includers (one, four and two files), replace the
   include with the prelude followed by `../ir_<name>.glsl`. No loader
   changes: both runtime resolvers and the CMake closure walker resolve
   against the including file's directory
   (`engine/render/src/metal/metal_pipeline.cpp:264`,
   `engine/render/src/opengl/opengl_shader.cpp:37`,
   `cmake/run_metal_scratch_consumer_check.cmake:107`).
4. Extend `scripts/shader_parity_audit.py` with the ratchet below, and
   `scripts/tests/test_shader_parity_audit.py` with a failing fixture per rule.
5. Add `read_include(name, backend)` to
   `scripts/tests/shader_contract_helpers.py` and use it in the four suites
   that open these files, so each reads what its backend compiles.
6. Documentation: reword the shader bullets of `engine/render/CLAUDE.md` in
   place (201 lines against a class cap of 200,
   `scripts/lint_instruction_size.py:67`, so it must not grow) and the Shader
   counterpart parity row of `docs/agents/VALIDATION-RENDER.md`. The line in
   `.claude/skills/backend-parity/SKILL.md:182` that says to create a missing
   `ir_*.metal` is a human-cued follow-up: that path is gated self-config
   (`scripts/fleet/fleet-state-scout:2833`).

**The ratchet.** All of it lives in the Shader counterpart parity audit, and
none of it reads the Metal twin to classify a file, so the way a port happens
to be written cannot change the answer.

- *Shared is the default.* An `ir_X.glsl` with no Metal twin passes when a
  Metal file includes `../ir_X.glsl`, and is reported `shared`. A shared file
  fails if its twin reappears, if it includes a file that is not shared (its
  own includes resolve in the GLSL directory), or if any token outside a
  comment is in the MSL-only reserved set below. No `.glsl` file in the tree
  uses one today, shared candidate or not.
- *The prelude comes first, in the same file.* A `.metal` file that includes
  any `../*.glsl` fails unless it includes `ir_glsl_dialect.metal` on an
  earlier line of that file. A prelude reached only through another include
  does not count: the rule is lexical, so it holds however the includer is
  itself included, and the include guard makes the repeat free. Without it a
  shared file meets Metal with no GLSL type names, and before slice 2 nothing
  else compiles that program before merge.
- *The MSL-only reserved set* is every word Metal reserves that GLSL 4.60
  does not, so a GLSL compiler accepts it as an identifier and Metal rejects
  it. It is a named constant in `scripts/shader_parity_audit.py`, built from
  two lists:
  - MSL address-space and function qualifiers: `device`, `constant`,
    `thread`, `threadgroup`, `threadgroup_imageblock`, `ray_data`,
    `object_data`, `kernel`, `vertex`, `fragment`. The list is the union
    across MSL versions, so it needs no version switch: a word a given
    version does not reserve costs only a rename. Which version introduced
    the last three is **unverified**.
  - C++14 keywords and alternative tokens (MSL is based on C++14) that GLSL
    4.60 neither uses nor reserves, 45 words: `alignas`, `alignof`, `and`,
    `and_eq`, `auto`, `bitand`, `bitor`, `catch`, `char`, `char16_t`,
    `char32_t`, `compl`, `constexpr`, `const_cast`, `decltype`, `delete`,
    `dynamic_cast`, `explicit`, `export`, `friend`, `mutable`, `new`,
    `noexcept`, `not`, `not_eq`, `nullptr`, `operator`, `or`, `or_eq`,
    `private`, `protected`, `register`, `reinterpret_cast`, `signed`,
    `static_assert`, `static_cast`, `thread_local`, `throw`, `try`, `typeid`,
    `typename`, `virtual`, `wchar_t`, `xor`, `xor_eq`. C++ keywords GLSL
    does reserve (`class`, `inline`, `namespace` and the rest of
    `glsl_reserved_words`, `cmake/run_glsl_reserved_word_check.cmake:26`)
    fail the GLSL compile first and are not repeated.

  The suite holds a failing fixture for `threadgroup` and one word from each
  list, and asserts the constant contains both lists in full, so a word
  dropped from it fails. Names `metal_stdlib` declares in namespace `metal`
  (`access`, `coord`, `float3`, `texture2d`) are not in the set: they are
  not reserved, and a local or parameter of that name compiles under
  `using namespace metal`.
  A global declaration that collides with one is caught only by compiling;
  see [§ Risks](#risks).
- *A twin needs a reasoned entry.* A new `twins` array in
  `parity_allowlist.json` reuses the file's schema: `stem`, `kind`, `reason`,
  and `follow_up` for a deferral. It currently records 52 `ir_*` pairs: 3
  `by-design` and 49 `deferred`. A twin with no entry fails, as does a stale
  entry.
- *Growth is measured against the merge base.* A new `--against <ref>` mode,
  run by `shader-parity.yml` the way Comment refs and Instruction size run,
  reads the base tree's `twins`. An entry the base lacks fails unless it
  names a blocker the parity audit confirms in the GLSL text: a resource
  identifier the file uses, or a construct the prelude cannot spell yet (an
  `out` or `inout` parameter, a global `const`, a struct constructor). A
  confirmed addition is printed as a `twin added:` line for the PR's
  acceptance evidence. Each blocker is withdrawn by the slice that teaches
  the prelude its construct, so the admitted set only narrows.
- *No third spelling.* No `.metal` file other than the prelude may use a GLSL
  type name. None does today, so the baseline is zero.
- *Stated limit.* The ratchet governs files, not functions. A helper appended
  to an include that is already twinned is not caught.

**Validators and the reading each must show.** Names are first-column names
from the validation index; two readings have no index row and say so.

| Validator | Host | Reading |
|---|---|---|
| Shader counterpart parity | any; CI | `python3 scripts/shader_parity_audit.py --against origin/master` is clean and reports 3 shared, 55 twins, 0 added. Its suite fails a fixture for each of: a re-twinned shared file, a shared file including a twinned one, a Metal includer with no prelude, a Metal includer whose prelude follows the shared include, `threadgroup` and one word from each list of the MSL-only reserved set in a shared file, a reserved-set constant missing a word, a GLSL type name in a `.metal` file, a twin with no entry, an added entry with no confirmable blocker |
| (no index row) shader contract suites | any; CI `render-harness-tests.yml` | `bash scripts/tests/run_all.sh` prints `PASS` with a non-zero test count for `test_render_shape_surface_lighting.py`, `test_render_source_face_lighting.py`, `test_render_scatter_visibility.py` and `test_render_shape_receiver.py` |
| Header conventions | any; CI | `cmake -DPROJECT_ROOT=$PWD -P cmake/run_header_checks_standalone.cmake` passes; its scratch-consumer walker resolves the `../` includes |
| Instruction size, Instruction refs | any; CI | `engine/render/CLAUDE.md` does not grow and cites only paths that exist |
| Build, Render regression | macOS | `fleet-build --target IRShapeDebug` and `--target IRFogDemo`; then `python3 scripts/render-verify.py --all --against-control`: no row moves from its master control |
| Lighting regression | macOS | `python3 scripts/light-verify.py --if-changed` is green (`ir_tonemap` is on this path) |
| (no index row) no cross-program link | any | #5323 is merged into the slice's base: `rg -n 'IRREDEN_METAL_AOT_SHADERS\|MetalShaders' --glob '!docs/**' .` prints nothing |
| (no index row) scatter-visibility compile run | macOS | `fleet-run IRFogDemo --auto-screenshot <frames>` with `IR_PERAXIS_VISIBILITY_PREPASS=1` and `IR_PERAXIS_VISIBILITY_STATS=1` completes with no `Metal shader compile failed` line (`engine/render/src/metal/metal_pipeline.cpp:303`) |
| (no validator owed) OpenGL side | any | `git diff --stat origin/master -- 'engine/render/src/shaders/*.glsl'` prints nothing |

The extra run exists because Metal compiles a program only when its pipeline
is created, and the loader logs nothing on success. The slice changes the text
of 23 of the 95 top-level Metal programs. Two, the per-axis query-stats
programs, are created only when both variables are `1`
(`engine/prefabs/irreden/render/systems/system_trixel_to_framebuffer.hpp:1143`,
`:853`), and no committed harness sets the second
(`scripts/perf/surface_lighting_controls.py:66` pins it to `"0"`). Whether the
committed manifests create the other 21 is **unverified**, so the PR's
acceptance evidence names the run that created each of the 23.

Expected yield, stated in the issue as it is: this PR deletes 41 Metal lines.
With no GLSL change the mechanism reaches 14 pairs and 417 Metal lines (2.5%
of the Metal tree), 8 pairs and 217 lines of them with include chains already
closed. With GLSL edits it reaches 27 pairs, 1,786 lines and 4 of 265 commits.

#### Linkage, and why slice 1 waits on #5323

The four functions in `ir_scatter_visibility.metal` and
`ir_receiver_face.metal` are `inline` today; their GLSL definitions cannot be,
since `inline` is a reserved word in GLSL. At run time that changes nothing a
linker sees: each program is its own `newLibrary` translation unit
(`engine/render/src/metal/metal_pipeline.cpp:297`), and the include guard
emits each function once in it. The one build that links programs together is
the opt-in AOT target, which compiles each of the 95 top-level files to its
own AIR file and links them into one metallib
(`engine/render/CMakeLists.txt:163`, `:220`). There a non-`inline` function
that reaches several programs is defined in several AIR files, and whether
`metallib` accepts that is **unverified**. The hazard predates this design:
`ACESFilm` (`engine/render/src/shaders/metal/ir_tonemap.metal:4`) is already
non-`inline` in 19 programs.

Issue #5323 deletes that target. Nothing loads the metallib, and the owner
approved the removal on 2026-12-09. It lands before slice 1, so that no build
mode the tree supports links shared functions across programs, and the
slice's linkage reading is the ordering row in the table above. Keeping the
target only to
test a hazard that exists only in the target would hold slices 1, 3 and 4 on a
macOS host with full Xcode, which the fleet does not have: on the host this
document was measured on, `xcrun --find metal` fails.

Had the target stayed, slices 1, 3 and 4 would each carry a Metal AOT link
gate on a full-Xcode host. The gate is recorded here because a later offline
metallib inherits it. Configure with `-DIRREDEN_METAL_AOT_SHADERS=ON` in a
new, empty build
directory for each ref, never one reused from the other ref, and build
`MetalShaders` on master as the control, then on the slice. Each log must show
95 `Compiling Metal shader` lines and `Linking Metal shader library`,
`metal_aot/default.metallib` must exist, and the slice must add no failure the
control lacks; a duplicate-symbol failure on master is a pre-existing defect,
filed on its own. The reading comes from the log, not the exit code: without
the toolchain the option warns and skips the metallib
(`engine/render/CMakeLists.txt:229`) and the build still succeeds. The fresh
directory matters because an AIR file depends only on its top-level source
(`engine/render/CMakeLists.txt:212`), while slice 1 edits only files reached
through includes (`ir_receiver_face.metal` through
`c_compute_sun_shadow_body.metal` and `c_lighting_to_trixel_body.metal`,
`ir_tonemap.metal` through `ir_surface_lighting.metal`, and the shared
`../*.glsl` files): a tree reused from master relinks master's AIR files, and
the slice reads clean without being compiled. If the slice adds a
duplicate-symbol failure, each Metal includer wraps the shared include in an
unnamed namespace after the prelude, which gives every function in it
internal linkage, as `static` would, with no GLSL change. That MSL accepts an
unnamed namespace around an `#include` is **unverified**; if it does not, the
three pairs stay twinned and slice 1 lands the prelude and ratchet alone.

A later route that brings an offline metallib back, for example to cut the
cold-compile time the spike measures, reopens this question and inherits the
gate and remedy above.

### The decision the spike must answer

**Can a Metal kernel that is no longer written by hand keep the engine's Metal
runtime contract at hand-written speed, and by which route?**

The contract is the part no tool knows. GLSL `imageAtomicMin` (five sites) is
a scratch buffer and an explicit resolve on Metal, bound for the 16 kernels in
`functionUsesImageAtomicScratch`
(`engine/render/src/metal/metal_pipeline.cpp:197`). Thread-group sizes come
from a C++ table (`metal_pipeline.cpp:35`), with five voxel-stage kernels
tuned apart on purpose: `(2,3,8)` on OpenGL, `(2,3,32)` on Metal
(`metal_pipeline.cpp:56`, `engine/render/src/shaders/ir_constants.glsl:6`).
Metal buffer indices 0 to 30 are all occupied, and samplers and images share
one texture table (`engine/render/CLAUDE.md:95`, `:114`).

The spike runs on macOS, time-boxed, and merges nothing but its capture.

1. Prerequisite, filed with it: a Metal `perf_grid` capture of master recorded
   on the spike host with `scripts/perf/perf_grid_matrix.sh`. No macOS
   baseline exists for a head to be compared against
   (`docs/agents/FLEET.md:218`). The capture later gates slice 5.
2. Four programs, one per runtime contract a route must reproduce. Each
   contract below is one the Metal twin spells by hand today:

   | Program | Contract it exercises |
   |---|---|
   | a kernel with no scratch (for example `c_per_axis_cell_compact`) | entry point named after the file stem; buffer indices; thread-group size from the C++ table |
   | an image-atomic kernel on the hot path (for example `c_voxel_to_trixel_stage_1`) | the scratch-and-resolve store path of the 16 scratch kernels |
   | `c_light_overflow_faces` | the sampler/image slot remap: OpenGL sampler unit 5 and image unit 5 are both bound (`engine/render/src/shaders/c_light_overflow_faces.glsl:88`, `:92`), while Metal reads the images at textures 10 to 12 (`engine/render/src/shaders/metal/c_light_overflow_faces.metal:32`) as the bind site chooses (`engine/prefabs/irreden/render/systems/system_lighting_to_trixel.hpp:608`); an in-shader `constexpr sampler` (`engine/render/src/shaders/metal/c_light_overflow_faces.metal:154`) |
   | the raster bundle `v_framebuffer_to_screen` and `f_framebuffer_to_screen` | the vertex stage's `[[stage_in]]` layout against the C++ vertex descriptor; the clip-`y` negation and texture-coordinate flip (`engine/render/src/shaders/metal/framebuffer_to_screen.metal:27`, `:28`); an in-shader `constexpr sampler` in the fragment stage (`:37`); one file holding both entry points |

3. Each by both routes. Route (c): glslang and SPIRV-Cross, driven through the
   SPIRV-Cross C++ API from a scratch tool. Route (b): the Metal entry
   declaration kept and its body compiled from the GLSL body through the
   prelude, with resources reaching helpers through a context struct or macros.
   Under (b) the raster adapters stay in the hand-kept entry declaration, so
   the reading there is whether the shared body compiles under it.
4. Readings for each: whether Metal compiles it; whether
   `python3 scripts/render-verify.py --target IRPerfGrid` stays on its
   references (it presents through `framebuffer_to_screen`,
   `creations/demos/perf_grid/main.cpp:2142`; whether its manifests dispatch
   `c_light_overflow_faces` is **unverified**, so the report names the run
   that created each of the four); whether `scripts/perf/compare_perf_runs.py`
   shows the frame-time cells within noise of the recorded capture; cold
   compile time.

A route's verdict is per contract, so the table below is read per row of the
program table. A route that holds on the compute programs and fails the raster
bundle decides compute only.

| Spike result | What follows |
|---|---|
| (c) holds on all four | Generated MSL for entry points, compute and raster. The macro slices are cancelled; the prelude retires as programs migrate |
| (c) fails on atomics or speed, (b) holds | The shared dialect widens to bodies and kernels; the macro slices proceed |
| Only the kernel without scratch and the slot-remap kernel hold | The route that passed is used everywhere except the 16 scratch kernels, which stay hand-written on Metal |
| A route holds on compute and fails the raster bundle | That route covers compute only. The 29 raster bundles stay twinned, each with a `deferred` entry, and their removal waits on a separate raster decision with its own spike |
| A route fails the slot-remap kernel | Every kernel that binds a sampler and an image to the same OpenGL unit stays hand-written on Metal until the generator learns the remap; the spike report lists them |
| Neither holds | Stop at the shared includes. What stays twinned gets a content check (option a) |

## What the second copy costs today

| Measure | Value |
|---|---|
| GLSL files / lines | 178 / 17,257 |
| Metal files / lines | 164 / 16,671 |
| Pairs | 162: 58 `ir_*` includes, 9 `c_*_body`, 66 `c_*` kernels (32 of them Metal wrappers of twelve code lines or fewer), 29 raster bundles |
| Code lines in the pairs, comments and blanks removed | 11,577 GLSL; 12,574 Metal |
| Shader commits since 2026-06-01 | 283: 265 (94%) edit both dialects, 9 GLSL only, 8 Metal only, 1 only `parity_allowlist.json` |
| Lines written in those commits | GLSL +25,252 / -12,477; Metal +22,871 / -10,520 |

Three structural facts make the second copy expensive and not merely large.

1. **The twin an author cannot compile merges uncompiled.** Every CI job runs
   on Ubuntu, and cross-host smoke is "post-merge debt, never a merge gate"
   (`docs/agents/FLEET.md:207`). Shader cold compile covers all 108 top-level
   GLSL programs but runs on native Windows only
   (`scripts/shader-compile-verify.py:247`); in CI the Perf gate compiles,
   under Mesa, only the programs `IRPerfGrid` and `IRLuaPerfGrid` create.
   Metal compiles at run time on macOS. Commit 5ec6316f5 ("fix stage-2
   cardinal entity-id arg — uint→uvec2 breaks Windows GL compile") is that
   failure, repaired after merge.
2. **The drift detector is presence-only.** "It pairs files, it never compares
   their contents" (`scripts/shader_parity_audit.py:6`).
3. **Content drift is policed by hand-built comparators.**
   `normalizeShaderMath` folds MSL spellings onto GLSL with regexes and
   compares function bodies as strings
   (`test/render/fog_cross_section_test.cpp:146`); its own comment records a
   false pass in which both sides resolved to the same function (`:187`).
   34 C++ test names contain "parity", and 72 of the 140 Python suites under
   `scripts/tests/` (20.5k of 36.0k lines) name the `metal` side, folding the
   dialect inline (`scripts/tests/test_render_cardinal_voxel_receiver.py:374`).

Hidden state drifts too. Commit d9b6865ca changed two in-shader Metal samplers
to interpolate "to match GL parity" and re-blessed 23 `macos-debug` reference
images. `faceMicroPositionFixed` takes five parameters in GLSL and four in
Metal (`engine/render/src/shaders/ir_iso_common.glsl:481`,
`engine/render/src/shaders/metal/ir_iso_common.metal:437`).

### What differs between the twins

Each Metal statement is placed in the first tier it fits, after comments are
stripped and code is split into statements. The near-match threshold (0.72
token similarity) is a heuristic, so read the last two columns as estimates.

| Class | Pairs | Metal code lines | Token renames | + resource plumbing | + near match | Unmatched |
|---|---|---|---|---|---|---|
| `ir_*` include | 58 | 5,169 | 74.7% | 84.5% | 90.6% | 9.4% |
| `c_*_body` | 9 | 3,385 | 44.8% | 74.3% | 86.5% | 13.5% |
| `c_*` kernel | 66 | 3,188 | 53.7% | 69.5% | 86.9% | 13.1% |
| raster `v_` / `f_` | 29 | 832 | 40.1% | 49.1% | 60.1% | 39.9% |
| All | 162 | 12,574 | 59.7% | 75.6% | 86.5% | 13.5% |

"Token renames" folds type names, `const` against `constant`, `inline`,
literal suffixes, `out T x` against `T& x` and the include extension.
"Resource plumbing" adds uniform instance prefixes, resources threaded through
helper calls, and the spelling of image, atomic and built-in calls. Of the
8,224 Metal statements, 321 (3.9%) are logic written differently; the rest of
the unmatched 13.5% is declarations, entry points, resource access,
preprocessor lines and boilerplate.

What survives any tool is structural. GLSL resources are globals any helper
can name, while MSL resources are entry-point parameters that each helper
touching one takes as an argument: 158 Metal lines declare a `constant T&` and
232 mention `device`. `FrameDataVoxelToTrixel` is declared, hand-padded, in 13
GLSL files and once in Metal
(`engine/render/src/shaders/metal/ir_iso_common.metal:1090`). Metal negates
clip `y` in its quad stages (`engine/render/CLAUDE.md:63`) and samples through
six in-shader `constexpr sampler` declarations; raster stages match worst and
are the smallest class, 6.6% of Metal code.

### What sharing the includes reaches

| Metal churn since June (added + deleted lines) | Lines | Share |
|---|---|---|
| `c_*` kernels | 13,673 | 40.9% |
| `c_*_body` | 6,535 | 19.6% |
| `ir_*` includes that touch a resource | 5,709 | 17.1% |
| raster bundles | 3,112 | 9.3% |
| the 29 resource-free `ir_*` pairs | 2,224 | 6.7% |
| `ir_iso_common` | 2,138 | 6.4% |

| If these had been shared | Metal lines | Dual-dialect commits needing no Metal edit |
|---|---|---|
| The 14 pairs that need no GLSL change | 417 | 0 of 265 |
| All 27 shareable resource-free pairs | 1,786 | 4 of 265 |
| Those plus `ir_iso_common` | 3,200 | 10 of 265 |
| Every `ir_*` pair, beyond what option (e) can reach | 6,875 | 25 of 265 |

So option (e), carried through its hardest step, moves "94% of shader commits
edit both dialects" to about 90%. The 29 resource-free pairs (1,839 Metal
lines) divide by what blocks them:

| Group | Pairs | Metal lines |
|---|---|---|
| Shared in the first slice | 3 | 41 |
| No GLSL change, include chain closed | 5 | 176 |
| No GLSL change, but includes `ir_iso_common` | 3 | 148 |
| No GLSL change, but includes the SDF libraries | 3 | 52 |
| Needs an `out` parameter, a global constant or a struct constructor spelled for both compilers | 13 | 1,369 |
| Deliberate divergence (`ir_constants`, `ir_voxel_dispatch`) | 2 | 53 |

Ten of the 14 are identical once type names, `inline`, literal suffixes and
the include extension are folded. Three more differ only in an include guard,
line wrapping or the form of a local declaration, and `ir_source_face_depth`
needs the bit-cast shims. Under that narrow fold 75.2% of the 29 pairs' Metal
statements match their GLSL (779 of 1,036). "Closed" refers to a file's own
`#include` lines: `ir_receiver_face` and `ir_source_face_lighting` also use
names their includers bring in first from each backend's own `ir_iso_common`
(`faceOutwardNormal6`, `kSourceLightingHDR`), so neither is self-contained.

## How a shader reaches each compiler

Both backends compile source text at run time from `<exe>/shaders/`, a copy of
the source tree (`cmake/ir_functions.cmake:365`). Line numbers below are in
`engine/render/src/metal/metal_pipeline.cpp` and
`engine/render/src/opengl/opengl_shader.cpp`.

| Step | OpenGL | Metal |
|---|---|---|
| File | the path constant in `engine/render/include/irreden/render/shader_names.hpp`, as written | derived from it: `metal/`, the file name with a `v_` or `f_` prefix dropped, `.metal` (`metal_pipeline.cpp:18`) |
| Entry point | `void main()` | the function named after the GLSL file stem (`metal_pipeline.cpp:31`) |
| `#include` | engine resolver; relative to the including file; each path once (`opengl_shader.cpp:19`) | a second resolver with the same rule (`metal_pipeline.cpp:220`) |
| Compile | `glShaderSource`, compile and link when the program is created (`opengl_shader.cpp:89`) | `newLibrary(source, nullptr)` with default options when the pipeline is created (`metal_pipeline.cpp:297`); a failure logs and throws |
| Thread-group size | `layout(local_size_*)` in the shader | the C++ table `threadgroupSizeForFunctionName` (`metal_pipeline.cpp:35`), checked by Header conventions |
| Offline compile | none | opt-in `IRREDEN_METAL_AOT_SHADERS`, default off (`engine/render/CMakeLists.txt:156`); the metallib has no runtime consumer (`engine/render/CLAUDE.md:61`), and issue #5323 deletes it ahead of slice 1 |
| Compiled before merge | the perf demos' programs, under Mesa | only what the author's macOS run creates |

The textual `#include` rule is implemented at least eight times: the two
resolvers above, `scripts/shader-compile-verify.py:76`,
`cmake/run_metal_scratch_consumer_check.cmake:91`,
`test/render/fog_surface_composition_test.cpp:32`,
`scripts/tests/test_render_cardinal_surface_lighting.py:17`,
`scripts/tests/test_render_shape_receiver.py:446` and
`scripts/perf/sun_hierarchy_build_probe.py:243`, whose pattern (`:251`) cannot
match a `../` path. Collapsing them is adjacent work that no slice here needs.
The tree uses no SPIR-V (`engine/window/CLAUDE.md:27`), and no build file
names glslang, SPIRV-Cross or Slang.

## Options compared

| | (a) Status quo + content check | (b) Shared dialect, all files | (c) Generated MSL | (e) Shared includes |
|---|---|---|---|---|
| Hand-written Metal removed | none | not measured; 75.6% of Metal statements already match once renames and resource plumbing are folded | nearly all 16,671 lines | 417 lines with no GLSL change; 1,786 with GLSL edits; 3,200 with `ir_iso_common` |
| Dual-dialect commits spared, of 265 | 0 | all but entry-declaration changes (not measured) | all but deliberate per-backend code (not measured) | 0; 4; 10 |
| New dependencies | none | none | glslang, SPIRV-Cross, an in-repo generator | none |
| What Metal compiles | hand-written MSL | GLSL text through a prelude | generated MSL | GLSL includes through a prelude; hand-written MSL elsewhere |
| GLSL text | unchanged | gains dialect macros | gains backend-conditional blocks | unchanged until the macro slices |
| Errors and GPU captures | native, on hand-written code | native, through a house dialect | on generated code | native; shared files are plain GLSL |
| Compute speed risk | none | restructured kernels may inline differently (**unverified**) | the store path of the 16 scratch kernels changes; no Metal perf gate | none for identical statements; losing `inline` is **unverified** |
| Provable today | yes | no | no | the first slice, yes |

**(a) Status quo plus a content check.** A tree-wide statement comparator with
a per-pair count of unmatched statements that may only fall. It needs no new
tool and would have caught the signature drift above. It removes nothing, and
its heuristic normaliser invites false failures that get baselined away. It
is the right guard for whatever stays twinned, and not an answer.

**(b) Shared dialect for everything.** Feasible for pure code, as the tiers
show. The cost is the resource model: every resource-touching helper needs
macro-carried parameter lists, or a Metal context struct whose members see
resources as bare names. The measured tree kept textures and device pointers
in one struct (`GlitchFrame` in the hand-written `c_trixel_glitch` twin, since
replaced by generated MSL), but no Metal struct in it had a member function, so
that half is **unverified**.
It adds no tool and keeps both sides readable, at the price of a house
dialect every author must write correctly and a reshaped Metal kernel.

**(c) GLSL to SPIR-V to MSL.** The cleanest end state: authors write GLSL, a
tool writes MSL, and "regenerate and diff" is an exact ratchet. Its costs
(SPIRV-Cross facts are from `spirv_msl.hpp` on its main branch, read on the
measurement date):

- Two dependencies pinned by tag or hash (`CMakeLists.txt:11`), built on gcc,
  MinGW and AppleClang (**unverified**), plus a generator of our own. The
  engine needs entry points named after file stems, slot remaps where OpenGL's
  separate sampler and image units meet Metal's one table (units 4 to 6
  against textures 10 to 12,
  `engine/prefabs/irreden/render/systems/system_lighting_to_trixel.hpp:608`),
  and in-shader samplers (`remap_constexpr_sampler_by_binding` in the C++ API).
- Image atomics. The header describes emulating 2D image atomics through an
  auxiliary buffer. That is not the engine's scratch-and-resolve contract, so
  the store path of 16 kernels changes or the GLSL grows a Metal-only path.
  Which is cheaper is **unverified**.
- GLSL reads `sunDepthBuf.length()` at six sites where Metal reads a header
  word. Generated code needs a buffer-size buffer whose default index is 25,
  in a table with no free index.
- Every Metal program's code changes, so Metal references may move and need
  re-blessing, which weakens the validator that would prove the migration,
  and every suite that extracts a function from `.metal` text loses that half.

**(d) Slang.** Rejected. Its README, read the same day, lists Metal as
experimental and no OpenGL target; GLSL output is for Vulkan. The engine's
OpenGL path consumes GLSL 4.5 text, so the route misses one of two backends.

**(e) Shared `ir_*` includes.** The first slice. Its reach is limited by
constructs with no spelling valid in both compilers: global `const` against
`constant` (52 global constants in `ir_sun_face_query_layout.glsl`, 37 in
`ir_glitch_common.glsl`), `out` and `inout` parameters, and struct
construction, `T(a, b)` in GLSL and `T{a, b}` in MSL
(`engine/render/src/shaders/ir_sun_hierarchy_bounds.glsl:11`). Each needs a
macro in the GLSL text, which is why those slices wait for the spike.

**Fallback for (e).** If the macOS run shows that Metal rejects the shared
text, or a reference row moves, pure includes use a small in-repo generator
that writes the Metal twin from the GLSL file. Its output is committed and CI
checks that regeneration is byte-equal: two files, one author, an exact
ratchet, and Metal text a reviewer on any host can read.

## Migration path

Each row is one PR. A named validator is cited as indexed; "Metal shader
compile" is new and is added to the index by slice 2. A slice that changes
what a Metal kernel compiles also carries the per-kernel reading of
Recommendation 6 among its validators.

| # | Slice | Gate | Validators and reading |
|---|---|---|---|
| 1 | Prelude, three shared includes, ratchet | issue #5323 | [§ The first slice](#the-first-slice-one-pr) |
| S | Spike report and recorded Metal `perf_grid` capture (parallel; merges only the capture) | none | The decision table above, filled in with measured cells |
| L | Evaluate a strict GLSL front end as a CI-only lint over the 108 top-level programs, reusing `resolve_includes` (`scripts/shader-compile-verify.py:96`) (parallel) | none | Either a new index row that is green on master, or a recorded list of what the front end rejects. Whether it accepts the engine's GLSL is **unverified** |
| 2 | Metal shader compile: a headless run that loads all 95 top-level Metal programs through the runtime resolver and `newLibrary`, then exits. It needs a device, not a render; the loader is file-local today (`engine/render/src/metal/metal_pipeline.cpp:286`) | none | New row in `docs/agents/VALIDATION-RENDER.md` and its name on the area line of `docs/agents/VALIDATION.md` (Fleet tool tests, `--only validation_index`). Reads 95 of 95 on master; a deliberately broken include reads as a failure naming the program; zero programs found is an error |
| 3 | Share the five closed no-GLSL-change pairs: `ir_projected_face`, `ir_surface_lighting`, `ir_source_face_lighting`, `ir_canvas_image_command`, `ir_source_face_depth` (176 lines; changes the text of 71 Metal programs) | 2 | Metal shader compile 95 of 95; Render regression and Lighting regression on macOS as in slice 1; Source-face early depth; Shader counterpart parity reports 8 shared, 50 twins |
| 4 | Macro slices, only if the spike picks (b): `out`, `inout`, global-constant and struct-constructor spellings in a GLSL-side and a Metal-side prelude, then 12 of the 13 blocked pairs and the three behind the SDF libraries, a few files per PR. First change to GLSL text | S, 2 | Shader cold compile on native Windows, all 108 within budget; Render regression on an OpenGL host and on macOS; Metal shader compile; the withdrawn blocker now fails in the parity suite |
| 5 | `ir_iso_common`: move its two Metal-only structs out, reconcile the divergent functions, share it and the four includes behind it (`ir_glitch_common` is the 13th blocked pair) | 4, issue #1923, re-blessed OpenGL reference sets | As slice 4, plus the interleaved GPU-stage capture in Recommendation 6, and the Perf gate in CI for the GLSL side |
| 6 | Independent of the backend question: collapse the 13 hand-padded `FrameDataVoxelToTrixel` GLSL blocks into one included declaration | none | Shader cold compile on native Windows; Render regression on an OpenGL host |
| H | Human-cued: correct `.claude/skills/backend-parity/SKILL.md:182` | 1 | Instruction size, Instruction refs |

The spike picked (c), so slices 4 and 5 give way to this sequence: the
generator and one migrated program behind a loader that prefers the generated
file (`c_per_axis_cell_compact`), then programs in batches, with includes
deleted last because generation is whole-program and `ir_iso_common.metal` has
43 direct includers.

### Generated Metal source

- **What names a migrated program.**
  `engine/render/src/shaders/generated_metal.json`, one row per Metal file
  stem: `name`, and `stages`, each a `glsl` file with the generator `args`
  that program needs (the Metal texture of an image unit, the buffer of an
  image unit's atomic store, a `constexpr sampler`, a preprocessor definition,
  the vertex `y` flip). The build, Shader counterpart parity and the kernel
  registry check all read this file, and no second list exists. A migrated
  program has no file under `metal/`.
- **What remains deliberately twinned.** `parity_allowlist.json` accepts a
  `c_` stem in `twins` only while both dialect files exist and the stem has no
  generated-program row. These entries record backend-specific or deferred
  compute implementations without turning every ordinary compute pair into an
  exception. The current tree has 4 compute-twin entries, 52 `ir_` twins and
  30 generated programs. Both visibility compact kernels keep Metal writers.
  At one slice per voxel, Metal packs 32 voxels into each cardinal group.
  The GLSL writer schedules one group per voxel, so translating it alone
  overdispatches the Metal depth, election and colour passes.
- **Where the text lives.** In the build directory, never in the tree.
  `ir_glsl_to_msl` (`engine/render/tools/glsl_to_msl.cpp`: glslang, then
  SPIRV-Cross, both fetched and built only on a Metal configure) writes
  `<name>.metal` at build time, and `irreden_bundle_assets` replaces
  `shaders/metal/generated/` beside each executable with exactly the
  manifest's programs on every build. A target that stages the shader tree
  with its own copy gets no generated text, and a migrated program then fails
  to load there; it calls `irreden_stage_generated_metal`
  (`cmake/ir_functions.cmake`) on the target that does the copy. A program
  regenerates when the manifest, the tool or a GLSL file in its include
  closure changes. Committed
  text would conflict between any two PRs on one include closure: SPIRV-Cross
  names temporaries by SPIR-V id, and one statement added to `main` changed
  621 of 3,676 generated lines of `c_lighting_to_trixel`.
- **How the loader finds it.** `preferredMetalShaderPath`
  (`engine/render/src/metal/metal_library.hpp`) maps the hand-written path
  `shaders/metal/<name>.metal` to `shaders/metal/generated/<name>.metal` when
  that file exists. The pipeline loader and Metal shader compile both resolve
  through it, so a hand-written copy left staged in an old build directory is
  never the text that compiles.
- **What stays in C++.** The thread-group size
  (`threadgroupSizeForFunctionName`) and the image-atomic scratch registry
  (`functionUsesImageAtomicScratch`). The entry point is the GLSL file's stem.
- **What the generator refuses.** A program for which SPIRV-Cross needs a
  buffer-size buffer or a swizzle buffer, because the engine binds neither and
  Metal buffer indices 0 to 30 are occupied. Unmodified, 13 of the 66
  top-level compute programs need a buffer-size buffer (the sun-shadow,
  sun-bake, sun-hierarchy and lighting kernels and `c_light_overflow_faces`),
  so their batch changes GLSL text first.
- **What each batch owes.** The configurations of Recommendation 6: the
  batch names the `perf_grid` configurations that dispatch its kernels, the
  capture follows the [timing-capture contract](../agents/VALIDATION-PERF.md#timing-captures), and a kernel whose stage
  reads moved slower stays hand-written. The default perf matrix never
  rotates the camera and so never dispatches a per-axis kernel: such a
  kernel's configuration carries `--yaw 0.35` (`scripts/perf/README.md`).
  Bundling two raster stages into one Metal file,
  and the scratch-consumer check for a generated scratch kernel, belong to the
  batch that first needs them. So does a shader directory for the headless-GPU
  tests: they compile engine programs from the source tree
  (`IR_TEST_RENDER_SHADER_DIR`, `test/CMakeLists.txt`), which never holds
  generated text, so a program one of them compiles cannot migrate until that
  test reads a staged directory.

Slice 5 is the least provable step and is held to the standard applied to
option (c). Sharing `ir_iso_common` changes the text of 68 of the 95 Metal
programs and drops `inline` from 128 functions on their hot path, because
`inline` is a reserved word in GLSL
(`cmake/run_glsl_reserved_word_check.cmake:28`). It also changes GLSL text in
the one file the tree says moves SDF-edge pixels when it grows.

## Risks

| Risk | What limits it |
|---|---|
| Metal rejects the GLSL-spelled text, or a reference row moves (**unverified** until slice 1 runs on macOS). Unsuffixed literals already compile in `engine/render/src/shaders/metal/ir_scatter_visibility.metal:5`, and `ACESFilm` is already a non-`inline` function reaching 19 Metal programs | Slice 1 is three files and 41 lines. The fallback is the committed generator |
| A shared file is still compiled by one compiler before merge. A macOS author's shared GLSL is checked only by the Metal compiler, whose C++ rules for implicit conversions are not GLSL's; an OpenGL-host author can use a word Metal reserves, or declare a global that collides with a name in namespace `metal` | Reserved words: the MSL-only reserved set in the ratchet, from slice 1. Namespace collisions are not lexical, so nothing catches them before slice 2's Metal shader compile; until then they are no worse than today, since making a file shared means editing a Metal includer, which an OpenGL-host author already does blind. Slice L covers the other direction; cross-host smoke stays post-merge debt |
| Dropping `inline`, from slice 1 on. Of the function definitions in Metal includes, 332 are `inline`, 38 `static` and 3 neither; slice 1's three shared files define four functions that are `inline` today and reach several programs. The effect on speed is **unverified**, and in the opt-in AOT metallib each becomes a duplicate definition across programs | Speed: runtime compilation is one translation unit per program, and slice 5, which drops 128, is gated on the interleaved GPU-stage capture in Recommendation 6. Linkage: #5323 deletes the AOT build before slice 1, so no supported build links programs together; a later offline metallib inherits the Metal AOT link gate and the unnamed-namespace remedy ([§ Linkage, and why slice 1 waits on #5323](#linkage-and-why-slice-1-waits-on-5323)) |
| A Metal reference carries an address space. The tree spells 53 references `thread T&` and 9 `device T&`, helper parameters among them (`engine/render/src/shaders/metal/c_lighting_to_trixel_body.metal:34`); an `inout` macro can spell only one | Such helpers stay twinned on a resource blocker, or take and return by value |
| Test churn. 61 files under `test/` and `scripts/` name at least one of the 29 resource-free includes and 36 name `ir_iso_common`. A suite that opens `metal/ir_X.metal` breaks when the twin goes, and a parity comparison of a shared function compares a file with itself | `read_include` from slice 1; each sharing PR deletes the comparisons it makes vacuous |
| The claim gate infers a backend-symmetric task from a body citing both a `.glsl` and a `.metal` file name (`scripts/fleet/fleet-state-scout:2141`). A defect in a shared include cites only a `.glsl` | Such issues carry `fleet:backend-symmetric` explicitly |
| Open work as of the measurement date. The proof of slice 1 is a full macOS Render regression and Lighting regression run, on a GPU queue that issue #5267 reports as starving leases. The lighting epic #4961 makes edits near the first-slice files likely; PR #5135 edits `engine/render/CLAUDE.md`; issue #1923 consolidates the rounding and iso math that slice 5 reconciles; issues #5238, #3544 and #1969 are OpenGL reference sets awaiting re-bless | Slice 1 is small enough to rebase; slice 2 replaces most of the proof's cost for later slices; slice 5 is sequenced after #1923 and the re-blesses |

## Open questions

- **Metal compile settings.** The CMake build sets no macOS deployment target,
  and option (c)'s choices for image atomics depend on the MSL version. Metal
  compiles with default options; that the default enables fast math, and that
  shared text is byte-stable under it, is **unverified**.
- **Metal perf gate.** Each kernel migration is read by the stage capture
  under the [timing-capture contract](../agents/VALIDATION-PERF.md#timing-captures)
  (Recommendation 6). Whether option (c) needs a standing CI gate
  before its first migration is open.
- **A resource used but not declared.** Four includes declare no resource in
  GLSL while their Metal twins thread one (`ir_per_axis_shadow`,
  `ir_shape_data`, `ir_shape_shadow_receiver`, `ir_sun_geometry_storage`).
  Their seeded entries are legal by the merge-base rule. Whether a new include
  of that shape can always name a blocker the GLSL text confirms is open.
- **Function growth in `ir_iso_common`.** The ratchet does not stop it. A cap
  on its function count would, at the cost of constraining #1923.
