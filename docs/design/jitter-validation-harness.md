# Temporal-jitter rotation validation harness (#1922, epic #1881)

Engine-side procedure to **measure whether the rendered surface shimmers as the
camera turns** — the core artifact of epic #1881 (rotated-voxel correctness
under camera Z-yaw). The sibling solidity harness (`perf-grid-rotate-sweep`,
#1882) scores per-frame *coverage* of one rotated cube — it catches see-through
density loss but **not** temporal instability, and only on a single shape. This
harness sweeps every SDF shape across a fine continuous yaw rotation and scores
how much each pixel *crawls* frame-to-frame, so the epic's "no jitter" bar is a
measured number rather than an eyeball judgment.

The jitter children (#1920 round-to-cell depth bands, #1883 per-axis seams)
validate their fixes against this harness: a shape that FAILs the gate on
`origin/master` should pass once its fix lands. The historical per-shape readings
are in [Baseline](#baseline-macos--metal-25601440-originmaster-renderer).

## What the metric measures, and why curvature not speed

The artifact: under camera Z-yaw an interior pixel oscillates dark → light →
dark while the camera turns, instead of ramping smoothly. Two crawl modes
appear — per-axis trixel-scatter **seam crawl** on hard edges / flat faces at
grazing iso angles (box, wedge), and a concentric **band crawl** on curved SDF
surfaces, where a texel flips between the tones of adjacent face slots
([cause](#cause-of-the-curved-sdf-crawl)). On the pivot-pinned sweep below every
row passes its gate. The stated crux of the issue is separating either
crawl from the *expected* smooth sub-pixel motion every pixel undergoes as the
whole image rotates.

The discriminator is the **second temporal difference** of per-pixel luminance —
the discrete temporal Laplacian:

    d2[p,t] = | L[p,t-1] - 2·L[p,t] + L[p,t+1] |

A pixel whose luminance ramps *smoothly* with yaw has near-zero curvature
(`d2 ≈ 0`); a pixel that *oscillates* across an integer boundary spikes `d2`
every flip. The first difference `d1 = |L[p,t] - L[p,t-1]|` cannot tell them
apart — smooth motion drives `d1` just as hard — which is why the metric keys on
curvature. It is measured over the **interior** only (a pixel foreground in
*every* frame of the sweep), so the moving silhouette boundary and the
background don't contaminate the signal. Luminance curvature is the same
property on Metal and OpenGL, so one gate per render path is a shared
cross-backend oracle.

One kind of steady motion does score. When a hard-edged face with its own
brightness moves across a pixel, that pixel steps once, and a step has curvature
even though the face never changes. A smooth SDF surface has no such edges; a
curved voxel shape is made of them, so the two paths have separate
[gates](#gate).

`scripts/render-jitter-metric.py` implements the metric (pure stdlib, streaming
3-frame window); its header documents every reported field. The headline number
is `jitter_score` (mean interior `|d2|`); `flicker_p95` and `flicker_frac` catch
localized crawl that barely moves the mean.

## The automated sweep: `scripts/dev/shape-rotate-jitter-sweep`

```bash
bash scripts/dev/shape-rotate-jitter-sweep [build_dir] [shapes] [zoom] [steps]
#   build_dir  CMake build dir            (default: build)
#   shapes     space-separated subset     (default: all 8)
#   zoom       sweep zoom                 (default: 8)
#   steps      shots over one 360° turn   (default: 360 → 1°/step)
# Env: SPIN_RATE (deg/s, 30) · MAX_JITTER (gate for both paths; unset: sdf 4.0, voxel 5.0) · RENDER (sdf|voxel|both, sdf)
#      LOG_DIR (existing folder for the per-run logs and crop lists, /tmp)
```

It drives `IRShapeDebug --spin-shape <name> --pivot-origin`, which spawns a
**single** shape centred at the origin. The sweep depends on the Z-yaw pivot
being the world origin: the engine default is `RotationPivotMode::CAMERA_CENTER`
(`docs/design/camera-yaw-pivot.md`), about which an origin-placed subject orbits
out of the crop, so the script passes `--pivot-origin` on every run to pin
`RotationPivotMode::ORIGIN`. With the pivot pinned the shape stays
screen-centred, so one centred ROI crop tracks it across the whole sweep (the
default side-by-side fixture scene has shapes orbit off-centre, so no fixed
crop would track one). Without the flag the score measures silhouette motion,
not surface crawl: the interior collapses to a few hundred pixels or none.
Each sweep shot writes that centred crop and the metric scores the small crops —
a full-framebuffer 360-frame sweep is otherwise minutes of pure-Python PNG
decode. `--spin-shape-voxel` renders the voxel-pool twin instead of the SDF
solver so both render paths can be scored (`RENDER=both`).

**A fine sweep is mandatory.** At coarse yaw steps even a smoothly-shaded
surface aliases into a high second-difference (sphere reads ~1.2 at 1°/step but
climbs steeply by 2°/step), drowning the real crawl signal. 1°/step (the default
360 steps) is the #1922 spec and the regime where smooth shapes settle to
near-zero flicker.

## Baseline (macOS / Metal, 2560×1440, origin/master renderer)

These readings predate field normals at cardinal yaw. A passing aggregate score
can hide a single banded frame. The [crossing check](sdf-receiver-geometry.md#field-normals-through-cardinal-yaw)
grades that frame against its immediate neighbours.

Measured 2026-12-28 on macOS 27.2.1 (Apple M4 Max, Metal), on `origin/master`
`4d1ba0ab3` with the [field normal](sdf-receiver-geometry.md#field-normals-through-cardinal-yaw)
in the lighting kernel, with
`RENDER=both bash scripts/dev/shape-rotate-jitter-sweep`: default zoom 8, 360
steps (1°/step), 30 deg/s, `--pivot-origin`, ROI = centred half of the tracking
crop. Gates: SDF 4.0, voxel 5.0. The shapes ran in parallel, each on its own copy
of one build. Three runs gave the same digits in all sixteen rows. The same
command on `4d1ba0ab3` without the change fails ellipsoid and curved_panel and
gives the same voxel rows. Replaces the 2026-12-26 table, whose SDF column is the
"before" column [below](#cause-of-the-curved-sdf-crawl).

| shape         | path  | interior_px | jitter_score | flicker_p95 | flicker_frac | verdict |
|---------------|-------|-------------|--------------|-------------|--------------|---------|
| box           | SDF   | 86384       | 0.69         | 1.51        | 0.000        | PASS    |
| box           | voxel | 107692      | 0.69         | 1.51        | 0.000        | PASS    |
| sphere        | SDF   | 94032       | 1.01         | 1.78        | 0.000        | PASS    |
| sphere        | voxel | 109176      | 4.72         | 8.55        | 0.823        | PASS    |
| cylinder      | SDF   | 94480       | 0.62         | 1.69        | 0.000        | PASS    |
| cylinder      | voxel | 105184      | 2.83         | 5.20        | 0.572        | PASS    |
| ellipsoid     | SDF   | 43536       | 1.41         | 2.12        | 0.001        | PASS    |
| ellipsoid     | voxel | 61960       | 2.83         | 5.13        | 0.424        | PASS    |
| cone          | SDF   | 70912       | 0.37         | 1.28        | 0.000        | PASS    |
| cone          | voxel | 82188       | 2.54         | 7.95        | 0.447        | PASS    |
| torus         | SDF   | 114928      | 0.97         | 1.69        | 0.000        | PASS    |
| torus         | voxel | 125596      | 3.43         | 7.93        | 0.509        | PASS    |
| wedge         | SDF   | 81136       | 0.80         | 2.53        | 0.007        | PASS    |
| wedge         | voxel | 104596      | 0.84         | 1.78        | 0.001        | PASS    |
| curved_panel  | SDF   | 56096       | 1.89         | 3.16        | 0.084        | PASS    |
| curved_panel  | voxel | 76532       | 0.94         | 2.07        | 0.000        | PASS    |

The sweep exits 0: 16 of 16 runs pass.

### Voxel-path run-to-run spread (2026-12-26)

Three runs of the eight voxel rows at `e6c539a0e` with the settings above. The
voxel half of the table reads the same digits: the field normal does not reach
the voxel path. Every shape scored identically in all three
(`interior_px`, `jitter_score`, `flicker_p95` and `flicker_frac` match to the
printed digits), so the max spread is 0 on all eight shapes.

| shape         | run 1  | run 2  | run 3  | max spread | gate headroom (5.0 − score) |
|---------------|--------|--------|--------|------------|-----------------------------|
| box           | 0.6942 | 0.6942 | 0.6942 | 0.0000     | 4.31                        |
| sphere        | 4.718  | 4.718  | 4.718  | 0.0000     | 0.28                        |
| cylinder      | 2.8273 | 2.8273 | 2.8273 | 0.0000     | 2.17                        |
| ellipsoid     | 2.8266 | 2.8266 | 2.8266 | 0.0000     | 2.17                        |
| cone          | 2.5351 | 2.5351 | 2.5351 | 0.0000     | 2.46                        |
| torus         | 3.4293 | 3.4293 | 3.4293 | 0.0000     | 1.57                        |
| wedge         | 0.841  | 0.841  | 0.841  | 0.0000     | 4.16                        |
| curved_panel  | 0.9428 | 0.9428 | 0.9428 | 0.0000     | 4.06                        |

**Outcome.** No shape sits within its own spread of the gate (tightest: sphere,
0.28 headroom against a 0 spread), so the voxel rows are part of the standing
gate: under `RENDER=both` (or `voxel`) a voxel row over 5.0 fails the sweep.

Mutation control (sphere and torus, whose SDF rows then passed 0.5 at 0.42 and
0.23 but whose voxel rows score 4.72 and 3.43, so only a voxel row could fail them):
`RENDER=both MAX_JITTER=0.5 bash scripts/dev/shape-rotate-jitter-sweep build "sphere torus"`
exited non-zero; at the default gates those four rows all pass. With the SDF rows
at 1.01 and 0.97, the same control needs a gate between them and the voxel rows:
at `MAX_JITTER=2.0` both SDF rows pass, both voxel rows fail and the sweep exits 1.

The spread is zero because the pivot-pinned voxel scene is deterministic on one
host; it says nothing about cross-backend or cross-host differences (compare the
[OpenGL table](#opengl--windows)), and a renderer change will move the scores.

### Open work from this table

No row fails its gate. Closest to its gate, so the first to regress: **sphere
voxel** (4.72 against 5.0). The voxel path runs higher than SDF on the smooth
shapes (sphere 4.72 vs 1.01) while passing. The highest SDF row is curved_panel
at 1.89.

### Cause of the curved-SDF crawl

Before the field normal, ellipsoid and curved_panel failed the SDF gate at 7.88
and 14.25, with 72% and 90% of the interior flickering. The crawl was the **face
slot each texel displays**, not ambient occlusion, shadows or the light level
recovered from integer depth. The sweep's own argument list for each shape, run
four ways at `226777a63` (cells are `jitter_score` / `flicker_p95` /
`flicker_frac`):

| shape        | as swept             | `--no-ao`            | `--no-shadows`       | both                 |
|--------------|----------------------|----------------------|----------------------|----------------------|
| ellipsoid    | 7.88 / 17.69 / 0.720 | 7.81 / 17.59 / 0.720 | 8.11 / 18.63 / 0.720 | 8.05 / 18.55 / 0.720 |
| curved_panel | 14.25 / 22.82 / 0.896 | 14.35 / 23.03 / 0.894 | 14.57 / 23.39 / 0.896 | 14.68 / 23.57 / 0.894 |

No stage's removal brings either row to 4.0. Each shape sample writes one integer
depth under three face slots, and a texel displays the slot that wins among up to
six neighbouring samples. As the surface turns, the integer depths step and the
winner changes, and lighting by the slot's normal moved the texel between three
Lambert tones. Under `--debug-overlay normals` the scored region held exactly 3
colours at yaw 0 and at yaw 30 on both shapes.

The first fix used the field gradient only between cardinals. The
[current rule](sdf-receiver-geometry.md#field-normals-through-cardinal-yaw)
also uses it at the crossing. Both preserve the stored depth, slot, colour
and owner. This table compares SDF scores before and after the first fix.

| shape        | before | after | change |
|--------------|--------|-------|--------|
| box          | 0.69   | 0.69  | none: a box keeps its face slots |
| sphere       | 0.42   | 1.01  | rises  |
| cylinder     | 0.31   | 0.62  | rises  |
| ellipsoid    | 7.88   | 1.41  | passes |
| cone         | 0.11   | 0.37  | rises  |
| torus        | 0.23   | 0.97  | rises  |
| wedge        | 3.56   | 0.80  | falls  |
| curved_panel | 14.25  | 1.89  | passes |

The four revolved shapes rose and stayed at least 2.99 below the gate.
With three flat tones only texels on a slot boundary changed between frames.
With a field normal each lit texel could change tone as the camera turned.
The four cardinal frames still used slot normals in that measurement,
adding a step on each side of the crossing. The aggregate score includes
both contributions.

That the metric isolates crawl from *smooth* motion — the issue's stated crux — is
proven separately by the unittest: a synthetic gradient sliding 1px/frame has a
large first difference yet a near-zero second difference, so it scores ≈0 jitter.
It does not isolate crawl from hard edges in motion; the voxel [gate](#gate)
allows for those.

### Gate

Each path has its own default gate on `jitter_score`: **4.0 for SDF rows, 5.0 for
voxel rows**. Setting `MAX_JITTER` replaces both.

- **SDF, 4.0.** It was set between the clean SDF shapes and the two that crawled
  (ellipsoid at 7.88 and curved_panel at 14.25,
  [before their fix](#cause-of-the-curved-sdf-crawl)). The highest SDF row after
  the first fix was 1.89. The gate stayed at 4.0.
- **Voxel, 5.0.** The sphere scores 4.72 without flickering (4.70 at the commit of
  the readings below). A ball given one fixed colour per surface point for the whole
  turn scores 4.78, and halving the yaw step halves the sphere's score to 2.43, which
  motion does and per-frame flicker does not. The score is the ball's hard-edged
  faces crossing each pixel, and contact shading raises it by adding contrast between
  those faces (3.90 with `--no-ao`). A 4.0 gate would fail correct shading; 5.0 still
  sits well below the SDF ellipsoid while it crawled (7.88).

The voxel gate has a cost: a new voxel flicker that adds less than about 0.28 to
the sphere row passes. The measurements behind it are on #6587 (macOS / Metal,
`2113ac5d8`).

### Render-path coverage and deferred baselines

`shape_debug --spin-shape` exercises the two render paths where the epic's crawl
artifacts live: the **SDF analytical solver** (default) and the **voxel-pool**
raster (`--spin-shape-voxel` / `RENDER=voxel|both`), which under camera yaw is the
per-axis trixel-scatter path (#1883). Both are on the main canvas. The table above
covers both paths on Metal from the one `RENDER=both` command; the voxel rows are
gated at 5.0 (the three-run spread above is 0, so the table is stable).

The **detached / world-placed entity-canvas** path (SO(3) re-voxelize) is *not*
covered here: it carries its own round-to-cell sub-cell non-determinism (a few-
percent speckle that is not frame-to-frame stable even on a corrected renderer),
so a tight temporal-curvature gate would false-positive on it. That path is
validated by its own render-verify manifest; this harness deliberately scopes to
the deterministic single-shape main-canvas paths so the gate stays a hard oracle.

### OpenGL / Windows

Measured 2026-12-29 on Windows 10 19045 (NVIDIA GeForce RTX 3060 Ti, driver
581.80, OpenGL), `windows-debug` preset, on `origin/master` `9471fdd28`, with the
same command, settings and gates as the [Metal
table](#baseline-macos--metal-25601440-originmaster-renderer): `RENDER=both`,
zoom 8, 360 steps (1°/step), 30 deg/s, `--pivot-origin`, ROI = centred half of the
tracking crop. The framebuffer is 1280×720, a quarter of the pixels of the Metal
run, so `interior_px` is about a quarter of the Metal count. The script ran once
per shape, each on its own copy of one build; the captures took turns on the GPU.

| shape         | path  | interior_px | jitter_score | flicker_p95 | flicker_frac | verdict |
|---------------|-------|-------------|--------------|-------------|--------------|---------|
| box           | SDF   | 21596       | 0.69         | 1.51        | 0.000        | PASS    |
| box           | voxel | 26924       | 0.69         | 1.51        | 0.000        | PASS    |
| sphere        | SDF   | 23508       | 1.01         | 1.78        | 0.000        | PASS    |
| sphere        | voxel | 27294       | 4.72         | 8.55        | 0.823        | PASS    |
| cylinder      | SDF   | 23620       | 0.62         | 1.69        | 0.000        | PASS    |
| cylinder      | voxel | 26296       | 2.82         | 5.19        | 0.572        | PASS    |
| ellipsoid     | SDF   | 10884       | 1.41         | 2.12        | 0.001        | PASS    |
| ellipsoid     | voxel | 15490       | 2.83         | 5.13        | 0.424        | PASS    |
| cone          | SDF   | 17728       | 0.37         | 1.28        | 0.000        | PASS    |
| cone          | voxel | 20548       | 2.53         | 7.95        | 0.447        | PASS    |
| torus         | SDF   | 28732       | 0.97         | 1.69        | 0.000        | PASS    |
| torus         | voxel | 31400       | 3.43         | 7.93        | 0.509        | PASS    |
| wedge         | SDF   | 20284       | 0.80         | 2.53        | 0.007        | PASS    |
| wedge         | voxel | 26150       | 0.84         | 1.78        | 0.001        | PASS    |
| curved_panel  | SDF   | 14024       | 1.91         | 3.19        | 0.088        | PASS    |
| curved_panel  | voxel | 19134       | 0.94         | 2.07        | 0.000        | PASS    |

All eight sweeps exit 0: 16 of 16 runs pass. Every `jitter_score` is within 0.02
of its Metal row, the largest gap being curved_panel SDF. The row closest to its
gate is the same one, sphere voxel at 4.72 against 5.0.

### OpenGL / Linux

No Linux reading is recorded. The metric is backend-agnostic (luminance
curvature), so the same two gates apply; the table comes from the identical
command on a Linux host.

## Reproducing

1. `fleet-build --target IRShapeDebug`
2. `bash scripts/dev/shape-rotate-jitter-sweep` (all 8 shapes, SDF path; `RENDER=both` reproduces the baseline above)
   - one shape: `bash scripts/dev/shape-rotate-jitter-sweep build box`
   - voxel-pool twin: `RENDER=both bash scripts/dev/shape-rotate-jitter-sweep`
3. Per-frame crops land in
   `build/creations/demos/shape_debug/save_files/screenshots/`; per-shape run
   logs in `$LOG_DIR/jitter-sweep-<shape>-<path>.log` (`/tmp` by default). Two
   sweeps of one shape and path at once need their own `LOG_DIR` and their own
   copy of the demo folder. The script exits non-zero if any row exceeds its
   path's gate.
4. To see *where* a shape crawls, score its crops directly with a heatmap:
   ```bash
   python3 scripts/render-jitter-metric.py <crops...> --roi X,Y,W,H --diff-out heat.png
   ```
   `--image-list <file>` in place of the crops reads their paths from a file,
   one per line. The sweeps pass them that way, because a full sweep's paths
   are longer than the command line native Windows accepts.

The metric has a stdlib unittest (`scripts/tests/test_render_jitter_metric.py`)
that proves the discrimination on synthetic frames — smooth motion scores
near-zero, a crawling pattern scores an order of magnitude higher — so the
metric's core claim is guarded without a GL/Metal context. The sweep's gates have
their own (`scripts/tests/test_shape_rotate_jitter_sweep.py`), which drives the
real script on synthetic crops. That suite also tests how the canvas_stress sweep
below hands its frames to the metric.

## canvas_stress (mixed DETACHED + GRID): `scripts/dev/canvas-stress-rotate-jitter-sweep`

`shape-rotate-jitter-sweep` (above) scores a **single** centred shape on the main
canvas. The `canvas_stress` sibling extends the same metric to the **mixed
canvas-type** scene — detached re-voxelize SO(3) solids + GRID-spin cubes on the
screen-center column — under a fine continuous **camera Z-yaw** sweep. This is the
multi-canvas-type temporal coverage gap #1922 deferred (part of epic #1881), and the
re-scoped deliverable of #1954 (originally aimed at the #1942 DETACHED-vs-GRID
camera-yaw jitter, re-scoped to the general temporal-crawl family once #1942 was shown
to be a *spatial*-registration artifact owned by the #1944 render-verify gate, invisible
to this temporal metric by construction).

```bash
bash scripts/dev/canvas-stress-rotate-jitter-sweep [build_dir] [from_rad] [to_rad] [steps]
#   build_dir  CMake build dir                 (default: build)
#   from_rad   sweep start camera yaw, RADIANS (default: 0)
#   to_rad     sweep end camera yaw, RADIANS   (default: 0.2618 = 15°)
#   steps      sweep shots from→to             (default: 36 → ~0.42°/step)
# Env: WARMUP (settle frames, 60) · MAX_JITTER (gate, 4.0) · ROI_FRAC (central ROI, 0.5)
#      LOG_DIR (existing folder for the run log and frame list, /tmp)
```

It drives `IRCanvasStress --sweep-yaw <from> <to> <steps> --no-spin
--auto-screenshot <warmup>`, which emits `steps` full-frame captures
(`screenshot_NNNNNN.png`, capture order = yaw order) at a fixed zoom-1, camera-(0,0)
framing with only the camera yaw advancing. The metric ROI-scopes to the central
half — the screen-center column where the detached + GRID solids sit (derived from the
frame's IHDR, zoom/host robust) — and the whole foreground column fits inside it, so
the interior is stable across the whole sweep.

**`--no-spin` is mandatory, not optional.** Two flags gate rotation in this demo:
`--sweep-yaw` freezes the *camera* auto-yaw (`autoRotate_`), but the *per-entity*
self-spin is gated separately by `noSpin_`. Without `--no-spin` the detached + GRID
solids keep self-spinning ~30° between the 60-settle-frame shots, and the metric — which
needs a fine ≤~2°/step sweep — aliases that coarse self-rotation into a high
second-difference, reading **jitter_score ≈ 3.7–4.4**. That number is *not* a speckle
floor; it is the entity self-spin confounding the camera-yaw measurement. Freezing the
entities isolates the actual camera-yaw crawl — the #1944 surface, and the same variable
`shape-rotate-jitter-sweep` measures.

### Baseline (macOS / Metal, 2560×1440, origin/master renderer)

Camera-yaw sweep 0→0.2618 rad (15°) across 36 shots (~0.42°/step), entities frozen
(`--no-spin`), central-half ROI. Gate: `MAX_JITTER = 4.0`.

| scene                         | jitter_score | flicker_p95 | flicker_frac | interior_px | verdict |
|-------------------------------|--------------|-------------|--------------|-------------|---------|
| canvas_stress (DETACHED+GRID) | 1.19         | 7.29        | 0.134        | 227 864     | PASS    |

The clean floor (1.19) lands **inside the sibling's passing band** on both render paths
([Baseline](#baseline-macos--metal-25601440-originmaster-renderer)) — the mixed scene's camera-yaw crawl on master is clean. The capture is **byte-identical run-to-run** (fixed camera poses + frozen
entities + the deterministic re-voxelize bake), so 1.19 is a hard number, not a noisy
mean: the inherent round-to-cell scatter speckle is sub-cell and per-pose deterministic
here, so it does not lift the gate.

### Choosing the gate

`MAX_JITTER = 4.0` is this scene's own gate, and the sibling's per-path gates do not
change it. It gives a >3× margin above the measured 1.19 while staying below where a real
crawl regression lands (the sibling's two crawling SDF shapes read 7.9 and 14.2 on the identical metric before their fix). With
no live FAIL sample in the mixed scene (the #1942 spatial drift is a different artifact
class, gated elsewhere), the gate's teeth are demonstrated by tightening it below the
floor — `MAX_JITTER=1.0 bash scripts/dev/canvas-stress-rotate-jitter-sweep` exits
non-zero — confirming it *would* fail on a crawl regression that pushes the score above
the floor. Re-baseline and tighten once a future re-voxelize / per-axis change moves the
clean number.

### OpenGL / Linux

As with the shape_debug baseline, this table is the **Metal** baseline (the authoring
host). The metric is backend-agnostic (luminance curvature), so the same `MAX_JITTER`
gate applies on OpenGL; the Linux baseline is captured by running the identical command
on a Linux host (cross-host smoke or a Linux worker) and is a follow-up — the renderer
behaviour, not the harness, is what differs between backends.
