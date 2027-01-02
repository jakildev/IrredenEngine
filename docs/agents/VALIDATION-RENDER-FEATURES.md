# VALIDATION-RENDER-FEATURES.md — render feature validators

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Each row proves one render feature: a shader contract suite
or a metric over native captures. Open it for a change to that feature, or
when an issue or plan names one of its validators. A row added here also adds
its name to this page's line in the index's area table.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Finite sun face index coverage | every accepted receiver finds its caster or an incomplete tile; boundary, winding, arithmetic and capacity mutation controls | `python3 scripts/tests/test_render_source_face_index_coverage.py` (requires `c++`); [bound derivation](../design/sun-face-index-coverage.md) | render-harness-tests.yml |
| Grazing sun face envelopes | trig-derived cardinal box faces retain finite geometry without full-cascade population; independent binary64 witnesses, receiver-only contraction/reassociation and mutation controls | `python3 scripts/tests/test_render_grazing_face_index.py` (requires `c++`) | render-harness-tests.yml |
| Native query probe fixtures | production sampler inclusion, inline/spill population, timed/diagnostic outputs and corrupted-record/counter controls | `python3 scripts/tests/test_sun_query_probe.py` (requires `c++` for fixture execution); native measurement procedure in [perf tools](../../scripts/perf/README.md#native-finite-shadow-query-probe) | render-harness-tests.yml |
| Raster-only sun depth retention | GLSL/Metal primary writes, slab clear and receiver executed in associative and direct modes against a per-write oracle; direct collisions invalidate the whole texel before any candidate, sparse slots stay searchable, and direct dispatch bypasses cooperative construction/selection. Named min/max, collision, early-accept, gap, clear and cooperative mutations must fail. Zero-slot and independent finite/second-layer union controls remain covered. Native capture: `scripts/perf/sun_depth_slab_capture.py` (stdlib-only probe census: `scripts/perf/sun_depth_slab_census.py`); five-cell frozen-arm timing: `scripts/perf/sun_depth_slab_timing.py --pairs 5`. Both retain binary/shader hashes and raw evidence. | `python3 scripts/tests/test_render_legacy_shadow_bake.py`, `python3 scripts/tests/test_render_shadow_layer_union.py`, `python3 scripts/tests/test_render_sun_depth_slab.py` (need `c++`), `python3 scripts/tests/test_render_sun_depth_slab_tools.py`; `fleet-run IrredenEngineTest --gtest_filter='SunPrimaryDepthProbeRowTest.*'` (associative overflow, raw direct extrema/collision, sparse slots and disabled layout) | render-harness-tests.yml |
| Native Metal face index bounds | production query and producer bounds agree under runtime-default Metal compilation; raw-AABB mutation fails; does not test atomic publication | `ir-acquire gpu -- python3 scripts/render-source-face-coverage-metal.py --output /tmp/source-face-metal` | manual on macOS |
| SDF surface contract | GLSL and Metal box-interval helpers agree with a double-precision ray oracle across yaw and density; stored-depth and slot aliases remain distinct surfaces; at the four exact cardinals the box route of `findSurfaceDepth` returns an integer oracle's depth for every sample, silhouette ties included, and three solver-choice mutations fail | `python3 scripts/tests/test_render_sdf_surface_contract.py` (needs `c++`) | render-harness-tests.yml on `scripts/tests/**` and `engine/render/src/shaders/**` |
| Cardinal shape-shadow depth | both shader backends omit the cardinal lattice offset for the analytic caster pass and remove it from shape-owned finite-coverage receivers only | `python3 scripts/tests/test_render_cardinal_shape_shadow_depth.py` (needs `c++`) | render-harness-tests.yml; the workflow pins a non-skipped PASS line |
| Shape field normal | GLSL and Metal admit two of 256 yaw/store and route combinations. Check owner validity, both inverses, all four quarters and depth correction with and without finite coverage. Compare all eight fields to a double-precision gradient oracle, including rotated, translated and hollow shapes. Mutation controls cover the gate, reconstruction, gradient and fallbacks. | `python3 scripts/tests/test_render_shape_field_normal.py` (CPU adapter, requires `c++`), [contract](../design/sdf-receiver-geometry.md#field-normals-through-cardinal-yaw) | render-harness-tests.yml requires a non-skipped pass |
| Per-axis dispatch contract | both shader backends flatten multirow occupied-cell dispatches and decode row-major pixels consistently with CPU layout constants; lost-row/wrong-column mutations fail | `python3 scripts/tests/test_render_per_axis_cell_dispatch.py` (needs `c++`; integer adapter, not GPU compilation) | render-harness-tests.yml; also triggered by `gpu_indirect_dispatch.hpp` |
| Fog ceiling compact admission | both shader dialects retain phase-revived voxels and admit interior cut faces using each neighbour's cell; seven mutations reject broken envelopes, append gates, cell sampling, phase, and AA admission | `python3 scripts/tests/test_render_fog_ceiling_envelopes.py` (needs `c++`; CPU adapters, not native GPU bindings) | render-harness-tests.yml |
| Face over-brightness | pixels in a face-colour hue class stay at or below a named RGB lighting ceiling; a capture with no matching hue pixels is invalid | `python3 scripts/render-face-overbright-metric.py --ceiling <R,G,B> <captures...>`; the PASS reading is `overbright_px=0`, `hue_px` greater than zero for every file, and `RESULT=PASS` | render-harness-tests.yml tests the validator; native captures run manually |
| Floor continuity | the shape_debug floor's frame share moves by less than `--max-step-pp` (default 2.0) between consecutive shots of the deterministic zoom-16 yaw sweep, 290–336° by default: no cull or dispatch clip drops a band of floor | `fleet-run IRShapeDebug --spin-yaw --zoom 16 --auto-screenshot 720` into an emptied screenshot dir, then `python3 scripts/render-floor-continuity-metric.py <screenshot-dir>`; the PASS reading is `frames_examined` 93 and `max_step_pp` below the threshold; recipe in script help | render-harness-tests.yml tests the validator; native captures run manually |
| Yaw lone-frame continuity | Curved shapes keep field shading through cardinal crossings. All four cardinals and four diagonals must pass at the default ratio limit 1.3 and tolerance 8. | `fleet-run IRShapeDebug --spin-yaw --zoom 16 --auto-screenshot 720`, then `python3 scripts/render-yaw-lone-frame-metric.py <screenshot-dir>` | render-harness-tests.yml tests the validator. Run native captures manually. |
| Yaw crossing shadow mask | on a voxel receiver, the cardinal frame's receiver class agrees with its neighbours wherever they agree: no cardinal-only class change across the single route boundary | `python3 scripts/render-yaw-crossing-metric.py capture --output <dir>` (runs its own five `IRCanvasStress` captures; `grade <dir>` re-reads them; `--fog-reveal <radius>` is the fog-pass arm, which registers the fog pass and errors if the run logs none); the PASS reading is `RESULT=PASS` with `coverage_valid` true and `lone_cardinal_px` zero; `--env IR_PERAXIS_SURFACE_LIGHTING=0` is the failing control; [model and readings](../design/voxel-receiver-yaw-continuity.md) | render-harness-tests.yml tests the validator; native captures run manually |
| Rotated-view coverage | the rotated-view face store holds everything on screen: no background in any shot of the `IRZYawCoverage` sweep — a floor wider than the view, far from the world origin, from every yaw quadrant under each pivot; the tall preset extends the pillars 128 cells from the reference plane and also requires zero store drops in the profile witness | `fleet-run IRZYawCoverage --config-preset configs/coverage_portrait.lua --auto-screenshot 8` into an emptied screenshot dir, then `python3 scripts/render-view-coverage-metric.py <screenshot-dir>`; repeat with `configs/coverage_landscape.lua` and `configs/coverage_tall.lua`; the PASS reading is `frames_examined` 19 and `max_background_pct` 0.0; recipe in script help | render-harness-tests.yml tests the validator; native captures run manually |
| Visible box geometry | authored silhouette and centroid; optional placement-only check | `python3 scripts/render-visible-box-metric.py <capture.png> --yaw <degrees>`; fixed capture recipe in script help | none |
| Continuous-zoom placement | under the continuous camera zoom policy the `IRShapeDebug` calibration cube grows smoothly with zoom, and its near silhouette edge never steps backward under a zoom, a pan, or both, while landing on the column the logged placement predicts; the snapped policy fails the same width gate (the control), and its own rotated-view pan (zoom 4, yaw 45°) never steps that edge backward either | `python3 scripts/render-continuous-zoom-metric.py zoom`, `… pan` and `… jitter` (each runs its own captures; needs a GL/Metal host at output scale 2 or more — a scale-1 host adds `--config-preset configs/zoom_calibration_lowres.lua`); the PASS reading is `RESULT=PASS` with, for `zoom`, `frames` 21, `distinct_widths` 21, `max_backward_px` 0, `model_mismatches` 0 and `snapped_control_fails` true; for `pan`, four entries in `frames` (the fourth is the snapped rotated-view sweep), `max_backward_px` 0 and `model_mismatches` 0; offline `widths` / `edge` modes grade an existing capture directory against its log; [contract](../design/continuous-camera-zoom.md) | render-harness-tests.yml tests the validator; native captures run manually |
| Source-face fidelity | independent projected silhouette; single-voxel face ownership with `--normals` | `python3 scripts/render-source-face-metric.py <capture.png> --shape <voxel\|adjacent\|frame\|octahedron> --yaw <degrees>`; [contract and controls](../design/trixel-face-reconstruction-validation.md) | render-harness-tests.yml tests the validator; native captures run manually |
| Resampled-cell face ownership and sun visibility | revoxelized detached display against its own inverse-resampled cells: silhouette and per-pixel owner face on a normals overlay, or per-trixel lattice sun visibility on a shadow overlay (`--shadow-overlay`; false shadow on a trixel whose ray grazes an occluder within `--terminator-tolerance` cells is the sun map's texel floor, not a failure) | `python3 scripts/render-revox-face-metric.py <capture.png> --fixture <cube\|grounded\|lprism> --yaw <degrees>`; [contract and evidence](../design/revoxelized-display-fidelity.md) | render-harness-tests.yml tests the validator; native captures run manually |
| GRID destination cells | a rotated GRID set's display against its own destination occupancy from an independent double-precision inverse map: every exposed cell present (`missing_exposed_cells`), silhouette and per-pixel owner face on a normals overlay, silhouette only on a lit capture (`--view beauty`), or lattice sun visibility on a shadow overlay (`--view shadow`); or a parent/head pair differing only inside the gained cells' footprint (`--regression-parent`) | `python3 scripts/render-grid-cell-metric.py <capture.png> --fixture <plate\|cube> --yaw <0\|90\|180\|270> [--view beauty\|shadow] [--zoom 8] [--regression-parent <parent.png> --gained-from <parent-normals.png>]`; capture recipe in script help; [evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/claude/4760-grid-destination-capacity/README.md) | render-harness-tests.yml tests the validator; native captures run manually |
| Mixed private canvas lifecycle | a voxel producer and an SDF producer sharing one entity canvas: frame intact outside a marker guard, markers present and placed; `--control` for raster survival, `--strict` for the SDF footprint; `--fixture <revoxelized solid> --markers … --owner …` for the half-cell phase fixtures | `python3 scripts/render-mixed-canvas-metric.py <capture.png> --yaw <degrees> [--fixture parity --markers x y z …] [--control <marker-free.png>]`; [contract and evidence](../design/mixed-private-canvas-lifecycle.md) | render-harness-tests.yml tests the validator; native captures run manually |
| Shadow comparison presence | attached orange, detached cyan/purple and rainbow probe visibility | `python3 scripts/render-shadow-probes-metric.py <captures...>`; fixed capture recipe in script help | none |
| Authored LOD finite faces | paired yaw180 DENSE sphere material coverage and nearest occupied-cell face normals; zero missing, extra or wrong-normal pixels | `python3 scripts/render-lod-dense-face-metric.py --normals <normals.png> --material <no-shadow.png>`; [capture contract and controls](../evidence/authored-lod-scene/finite-face-proof/README.md) | render-harness-tests.yml tests the validator; paired native captures run manually |
| Voxel face shadows | analytic box projection, visible area and overlap; explicit surface geometry and continuous captured yaw for source boxes | `python3 scripts/render-shadow-box-metric.py <yaw0.png> <yaw90.png> <yaw180.png> <yaw270.png>`; `--camera-yaws` requires `--source --iso-scale`; capture and geometry contracts in script help | render-harness-tests.yml runs `test_render_shadow_box_edges.py` (needs the workflow's pinned Pillow) |
| Shape floor-shadow footprint | isolated torus/cone projected voxel occupancy or analytic field solid versus a matched no-shadow control; strict edges require zero missing/excess outside a one-pixel boundary band | `python3 scripts/render-shape-footprint-metric.py <shadow.png> <control.png> --shape <torus\|cone> --representation <voxel\|analytic> --yaw <radians> --iso-scale <x> <y> --subdivisions <n> --strict-edges`; fixed fixture recipe in script help | render-harness-tests.yml tests the oracle and failure controls; native captures run manually |
| Analytic sun rays | both shader backends intersect the rendered sphere/cylinder/cone/torus solids, including transformed typed records, thin caps, tangencies and torus holes; routing preserves lattice and hollow casters | `python3 scripts/tests/test_render_sdf_ray_roots.py` and `python3 scripts/tests/test_render_shape_sun_routing.py` (need `c++`) | render-harness-tests.yml; CPU adapters execute the shader math, native backend compilation remains separate |
| Spatial shape projection | both shader backends execute spatial-view box/sphere/cylinder/cone/torus depth queries against independent ray marches and reconstruct projected points at non-trivial rotations and subdivisions; dropped rotation and depth-scale mutations fail | `python3 scripts/tests/test_render_spatial_shape_projection.py` (needs `c++`) | render-harness-tests.yml; CPU adapters execute the shader math, native backend compilation remains separate |
| Torus sample ownership | actual retained shape owner/depth, native pre-upscale gather mapping, and a separate finite-face representation diagnostic; not a universal surface-correctness gate | `python3 scripts/tests/test_render_torus_surface_probe.py`; native `ShapeSampleProbe.*` tests and [single-pixel capture recipe](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/shape-shadow-sun-space/torus-surface-probe/README.md) | publisher adapters run in render-harness-tests.yml; opt-in native readbacks run manually |
| Sphere shadow receiver | retained-sample sphere intersection, unchanged display normals, finite shadow routing, and an isolated external-blocker interior check | `python3 scripts/tests/test_render_sphere_shadow_receiver.py`; [native capture recipe and limits](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/shape-shadow-sun-space/sphere-receiver/README.md) | shader adapters run in render-harness-tests.yml; native captures run manually |
| Shadow edge geometry | how straight a fully-shadowed rim is, independent of how much is shadowed: local deviation from a straight fit, tread runs, rim orientations | `python3 scripts/render-shadow-edge-metric.py <capture.png> --roi <x,y,w,h> [--window <px>]` on SHADOW debug-overlay captures | render-harness-tests.yml tests the validator |
| Shadow pan stability | a sampled sun-shadow mask stays on one world-space texel lattice during a whole-iso camera pan: after the known framebuffer translation, every shot has zero changed shadow pixels and zero edge displacement | `fleet-run IRCanvasStress --no-spin --no-auto-rotate --probe-particle-raster --debug-overlay shadow --zoom <1\|4> --sweep-pan 0 0 <256\|64> 0 17 --auto-screenshot 6`, then `python3 scripts/render-shadow-pan-stability-metric.py build/creations/demos/canvas_stress/save_files/screenshots --pan-to <256\|64> 0 --zoom <1\|4>`; `python3 scripts/tests/test_render_shadow_pan_stability_metric.py` runs hermetic pass, shifted-edge failure and blank-capture controls | native captures run manually; render-harness-tests.yml runs the validator controls |
| Shadow shade-only change | every changed pixel between paired parent/head captures moves all RGB channels in one direction; reports lighter/darker counts and the 3×3-erosion depth of the changed region; the [re-bless clause](#shade-factor-re-bless-clause) it grades | `python3 scripts/render-shadow-shade-metric.py [--keep-going] [--twin ROW.png=TWIN.png] <parent-root> <head-root> [<relative.png> ...]`. Repeat `--twin` to grade rows on same-pose effect-off pairs. `python3 scripts/tests/test_render_shadow_shade_metric.py` runs direct, twin and batch controls. | native captures run manually; render-harness-tests.yml runs the validator controls |
| Cardinal receiver edge speckles | one-trixel shadowed islands on the boundary between two lit faces of one albedo, sized in trixels measured from the capture so one ceiling grades every DPI scale, in lit presentation captures (debug overlays bypass the cardinal receiver path), against a per-row ceiling calibrated by a CPU shadow oracle (a true shadow tip can be one trixel wide); scoped to GRID cardinal receivers, not detached tumbling solids | `python3 scripts/render-shadow-speckle-metric.py <capture.png> [--roi <x,y,w,h>] [--max-edge-speckles <n>]`; `python3 scripts/render-verify.py --target IRCanvasStress` runs it as the `shadow-speckle` structural gate on the five GRID mode-switch, detach and impulse rows; [attribution, oracle and limits](../evidence/4763-canvas-stress-mismatch-attribution/README.md) | render-harness-tests.yml tests the validator and the manifest ceilings against the committed references and retained unlimited-receiver frames, at 2x and at rescaled 1x and 3x; native captures run manually |
| Detached lighting | world-sun face colors at four cardinal camera yaws | `python3 scripts/render-detached-lighting-metric.py <yaw0.png> <yaw90.png> <yaw180.png> <yaw270.png>`; capture recipe in script help | none |
| Rigid-cube receiver shadow | independently projected finite silhouette, geometric occlusion exclusion, alpha/palette/coverage controls and retained native pass/fail cases | `python3 scripts/tests/test_render_receiver_shadow_polygon.py`; [scope and evidence](../evidence/receiver-shadow-polygon/README.md) | render-harness-tests.yml |
| Source-face early depth | executed GLSL/Metal conservative eligibility, transformed-corner bounds, metadata/reset ABI, exclusive draw selection, the vertex-stage alpha cull, early-route-only forced early fragment tests with no fragment `discard`, and mutation controls | `python3 scripts/tests/test_render_source_face_early_depth.py` | render-harness-tests.yml |
| Sun overflow hierarchy | executed GLSL/Metal build, readiness, finite-geometry traversal, independent triangle rays and mutation controls | `python3 scripts/tests/test_render_sun_hierarchy.py` | render-harness-tests.yml |
| Sun record-pool capacity | executed GLSL/Metal producers, clear, two- and three-pass hierarchy build and receiver at grown record capacities (small, one step above the default, three-pass), capacity-minus-one/exact/plus-one, lost-tile policy, clear/reuse and mutation controls; the bake system's frame opening (growth, then the published word count, then the clear) compiled from source and on a GL context; the layout arithmetic, pass schedule and growth policy on the CPU; native capture matrix with growth, frozen ceiling and mid-run demand crossing | `python3 scripts/tests/test_render_sun_record_capacity.py`; `fleet-run IrredenEngineTest --gtest_filter='SunRecordPool*'`; `ir-acquire gpu -- python3 docs/pr-screenshots/claude/4759-sun-face-pool-exhaustion/capture.py --output <dir> --variants head` ([evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/claude/4759-sun-face-pool-exhaustion/README.md)) | render-harness-tests.yml; native captures run manually |

## Shade-factor re-bless clause

The pixel criterion a plan writes for a re-bless whose only intended change
re-samples a scalar shading factor (sun visibility, ambient occlusion, light
falloff), the third class beside whole-pixel translation and sub-pixel colour
locality in [`PLANNING-PROTOCOL.md`](PLANNING-PROTOCOL.md). The factor enters
the frame as `base + direct · factor`, so a pixel that differs only because the
factor moved has all three channels move one way; a pixel that differs because
geometry, albedo, fog or identity moved does not, in general. The premise that
only the factor changed comes from the change's source or design, not from the
captures.

- **Clause.** On every moved row, every pixel that differs between the
  same-session parent capture and the head capture has its three channels move
  in the same direction: exact compare, no tolerance, no window. The direction
  is per pixel, so one pixel may get lighter while another gets darker. A row
  identical to its parent is reported as not moved. The Shadow shade-only
  change row above exits 1 on the first failing verdict. Use `--keep-going`
  to print all selected rows and exit 1 if any verdict fails. Input errors
  stop the run with exit 2.
- **Parent.** The base branch's code built and captured in the same session as
  the head, at the same pose and presentation settings, with the harnesses' own
  command lines. A committed reference is never the parent for this class: it
  was captured in another session, and an exact compare grades its drift as
  change.
- **Post passes.** A row presented through a post pass that mixes neighbouring
  pixels or channels (bloom, blur, colour grade, a channel split) is graded on
  its effect-off twin at the same pose. Verify the pose and pass a repeatable
  `--twin ROW.png=TWIN.png` mapping with both paths relative to the parent
  and head roots. The table keeps the post-pass row's own counts and depth
  and names the twin with its verdict. The PR lists each row with its twin.

  ```sh
  python3 scripts/render-shadow-shade-metric.py \
    --twin post_effects_grade.png=post_effects_off.png \
    parent-captures head-captures post_effects_grade.png
  ```

- **What it proves.** Only the shading factor changed: the head re-shades and
  adds no new content. It does not prove placement, and it does not bound how
  far the change reaches. The change's own placement oracle carries placement.
  Reach is a recorded reading: the metric's per-row changed, lighter and darker
  counts and depth (the 3×3 erosions that empty the changed set), plus
  before/after crops of the deepest directly graded rows.

Two criteria were measured on a sun-texel lattice re-bless (115 moved rows,
Metal, 2560×1440) and rejected; the clause held there on all 110 directly
graded rows, and the only opposed-channel pixels were on five post-process rows
whose effect-off twins had none.

- **A window sized by the sun texel.** One texel covered about 3 capture pixels
  at zoom 1 before receiver slope, while zoom-1 rows changed 9 pixels deep. The
  deepest regions are self-shadow terminators on curved shapes, where one texel
  covers many pixels, so no fixed window holds.
- **Parent/head pairs of `--debug-overlay shadow` captures.** `resolveRoute` in
  `engine/prefabs/irreden/render/surface_lighting_route.hpp` keeps the compute
  lighting route while an overlay is on, so the overlay grades another route
  than the frame renders: four rows whose frames were pixel-identical between
  parent and head differed on 13,520 to 75,472 overlay pixels.

## Coverage re-bless clause

The pixel criterion a plan writes for a re-bless whose only intended change is
coverage: a stage draws raster samples it previously dropped or stops drawing
samples it wrongly drew. Every sample present in both images keeps its place and
colour. That premise comes from the change's source or its own coverage oracle,
not from the captures. A coverage change on an SDF silhouette takes this clause,
not the broader confinement rule in
[`sdf-receiver-geometry.md`](../design/sdf-receiver-geometry.md).

- **Sample width.** The plan states `w`, the width in screen pixels of one
  raster sample of the changed stage. A candidate capture must confirm it:
  every horizontal run of changed pixels is exactly `w` pixels wide. A run of
  another width is a finding, reported with its row and position; the window is
  not fitted to the furthest changed pixel.
- **Clause.** On every moved row, every pixel that differs between same-session
  parent and head captures has its new RGB colour present in the parent within
  a square `(2·w+1)²` screen-pixel window centred on that pixel. The compare is
  exact, with no tolerance. Ignore a `2·scale`-pixel frame border, matching the
  sub-pixel clause. A miss is a finding reported with its row and position; the
  window is never widened and no tolerance is added.
- **Parent.** The base branch's code built and captured in the same session as
  the head, at the same pose and presentation settings. A committed reference
  is never the parent for this class: an exact compare would also grade drift
  from another session.
- **What it proves.** The new pixels reuse a nearby colour at the changed
  stage's sample scale. It does not prove which samples were filled or removed,
  that none is still missing, or placement; the change's coverage oracle carries
  those claims. It does not prove a colour that vanished: record the reverse
  direction, old in new, but never grade it as this clause's gate.
- **Limit.** Exact colour locality assumes the surface colour is constant across
  neighbouring samples. A shaded gradient can miss on a correct coverage fix.
  OpenGL has been measured at output scale 1 only: on six `IRShapeDebug` rows at
  1280×720, where `w` is 2 and the window is 5×5, all 268 changed runs were 2
  pixels wide and all 536 changed pixels were found. Removal, output scales
  above 2, and stages whose samples are not axis-aligned screen blocks have not
  been measured.

The clause was measured over seven `IRShapeDebug` reference rows on Metal at
2560×1440 and output scale 2. The cardinal canvas sample is 2 framebuffer
pixels wide, so `w` is 4 screen pixels and the clause's window is 9×9. All
548 horizontal changed runs were 4 pixels wide. The 9×9 forward compare found
all 2,192 changed pixels; the sub-pixel class's 5×5 window found 1,932, so it
is half a sample here and rejects a correct fill. A narrower 9×5 window also
found all 2,192 pixels, but was not measured across the full capture scope and
is not the clause. The confinement rule's edge check found 240 of 256 pixels
on one row; its colour-range check found all pixels but permits blended colours
that exact comparison rejects.

| Row | Changed | 5×5 | 7×7 | 9×9 | Reverse 9×9 |
|---|---:|---:|---:|---:|---:|
| `zoom4_yaw90` | 320 | 280 | 310 | 320 | 320 |
| `zoom4_yaw180` | 328 | 280 | 314 | 328 | 320 |
| `zoom4_yaw270` | 256 | 240 | 256 | 256 | 248 |
| `zoom8_yaw180` | 608 | 544 | 608 | 608 | 584 |
| `zoom4_pan16_yaw90_pivot` | 320 | 280 | 310 | 320 | 320 |
| `zoom4_pan16_yaw180_pivot` | 328 | 280 | 314 | 328 | 320 |
| `lod_scene_return_yaw180` | 32 | 28 | 31 | 32 | 32 |
| **Total** | **2,192** | **1,932** | **2,143** | **2,192** | **2,144** |

The reverse direction failed on four rows (2,144 of 2,192 pixels), so it
cannot be a gate for a correct fill.
