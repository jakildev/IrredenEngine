# One voxel receiver model across cardinal yaws: OpenGL readings

The OpenGL readings of #4965's criteria 1 to 3 for the receiver-model default,
taken on the arms #4965 names: head `aa3fd7ac8` (PR #5119's merge) and parent
`e230a0d2f` (its merge parent). The two arms differ only by PR #5119. The Metal
readings these compare with are in `docs/design/voxel-receiver-yaw-continuity.md`
§ "Correctness".

- **Host:** Windows 10 Pro 10.0.19045, MSYS2 mingw64, `windows-debug` (Debug).
- **GPU:** NVIDIA GeForce RTX 3060 Ti, driver 32.0.15.8180, OpenGL.
- **Configuration:** default on both arms (`IR_PERAXIS_SURFACE_LIGHTING` unset)
  unless a row names the switch.

The original measurements and frame hashes are in [results.json](results.json).
Criterion 3 gives the updated verdicts under #5195.
The original capture scripts include [run.py](run.py.txt) (captures and
grades every criterion), [cross2x.py](cross2x.py.txt) (the crossing capture at
output scale 2), [lone.py](lone.py.txt) (the lone-frame count) and
[collect.py](collect.py.txt) (writes `results.json`). Their absolute scratch
paths describe the executed runs and must be replaced for a replay.

## Criterion 1: lone-frame ratio

`fleet-run IRShapeDebug --spin-yaw --zoom 16 --auto-screenshot 720`, then
`python3 scripts/render-yaw-lone-frame-metric.py <shots> --yaws 0,90,180,270
--max-ratio 1.3`. The frames are 1280×720.

| Yaw | Parent | Head |
|---|---:|---:|
| 0° | 1.433 (fail) | 1.154 |
| 90° | 1.068 | 0.998 |
| 180° | 1.153 | 0.986 |
| 270° | 1.311 (fail) | 1.053 |
| Exit | 1 (`"pass": false`) | 0 (`"pass": true`) |

The head passes every cardinal, and every parent ratio is higher than the
head's. The script prints its verdict as the JSON `pass` field and its exit
code; it has no `RESULT=` line.

## Criterion 2: receiver-polygon oracle at 2560×1440

`scripts/render_receiver_shadow_polygon.py` is fixed to 2560×1440. On this host
a 2560×1440 offscreen request writes 2560×1421 frames while #4852 is open. Both
arms therefore ran with that issue's window commit `f4ac60d93` applied on top:
`engine/window`, `engine/render/src/opengl/opengl_render_impl.cpp` and
`creations/demos/shape_debug/main.cpp`, with no lighting or shader file. With
it, every run logs `OpenGL offscreen screen target attached (2560x1440)` and
writes a 2560×1440 PNG (IHDR checked per frame). The capture is the
evidence-directory command
(`docs/evidence/receiver-shadow-polygon/README.md`) with an
`init_window_width=2560, init_window_height=1440` window over a 1280×720 game
resolution. That is the shape of Metal's 1280×720-point retina frame. Every run
is `RESULT=CLEAN`.

| Yaw, radians | Parent, unset | Head, unset | Head, `0` | Head, `1` |
|---|---:|---:|---:|---:|
| 0.6 | 18 / 638 | 0 / 0 | | |
| π/2+0.6 | 32 / 650 | 0 / 0 | | |
| π+0.6 | 18 / 638 | 0 / 0 | | |
| 3π/2+0.6 | 32 / 650 | 0 / 0 | | |
| 0, π/2, π, 3π/2 | | | 0 / 0 each | 0 / 0 each |

Counts are missing / excess pixels outside the one-pixel band. Every case has
0 unknown-color pixels and valid coverage. The parent's intermediate counts are
the Metal parent's to the pixel, which shows the overlay does not move the
fixture.

## Criterion 3: crossing shadow mask

`python3 scripts/render-yaw-crossing-metric.py capture --output <dir>
--cardinal-deg <c>`, 1280×720 frames, output scale 1. The pairs are
−0.5°/−0.25°, −0.25°/0°, 0°/+0.25° and +0.25°/+0.5° around the cardinal. A
lone pixel is one where the cardinal frame differs from both neighbours while
the neighbours agree.

| Cardinal | Parent pairs (px) | Parent | Head pairs (px) | Head | Lone px, parent / head |
|---|---|---|---|---|---:|
| 0° | 0 / 224 / 224 / 0 | FAIL | 8 / 6 / 4 / 4 | PASS | 224 / 0 |
| 90° | 0 / 222 / 222 / 0 | FAIL | 4 / 2 / 6 / 3 | PASS | 222 / 0 |
| 180° | 0 / 224 / 224 / 0 | FAIL | 8 / 6 / 4 / 4 | PASS | 224 / 0 |
| 270° | 0 / 222 / 222 / 0 | FAIL | 4 / 2 / 6 / 3 | PASS | 222 / 0 |

All eight sets have valid coverage. The rule from #5195 requires valid
coverage and zero `lone_cardinal_px`. The head passes every crossing and the
parent fails all four. The shadow edge moves continuously on the head. At 90°
and 270° the larger central step is 6 pixels and the larger outer step is 4.
The old rule recorded a failure there even though no pixel changed only at
the cardinal.

For #5138, the grader at `d2b9c4fa2` read the retained 0° and 90° frames
from `crossing-0/<arm>` and `crossing-90/<arm>` with
`python3 scripts/render-yaw-crossing-metric.py grade <dir> --cardinal-deg <c>`.
For 180° and 270° we ran the capture command above with
`IRREDEN_BUILD_DIR` pointing to fresh builds of `IRCanvasStress` from each arm.
All 20 fresh frames match their SHA-256 hashes in `results.json`. The 270°
images differ from the 90° images even though their counts agree.

Two additional controls from #5185 help interpret the counts.

- At output scale 2 (`cross2x.py` with the window overlay), the head reads
  32 / 24 / 16 / 16 at 0°, matching PR #5119's Metal head, and
  16 / 8 / 24 / 12 at 90°. Each count is four times its scale-1 value.
  The scale-1 parent at 0° reads one quarter of Metal's 0 / 896 / 896 / 0.
- At 90°, the head and parent with `IR_PERAXIS_SURFACE_LIGHTING=1` and the
  head with it unset write byte-identical frames. The opt-in route already
  read 4 / 2 / 6 / 3 before PR #5119.

## Criterion 4: unit tests

`fleet-run IrredenEngineTest --gtest_filter='PerAxisSurfaceLighting*'` on the
head's GL build: 4 tests, `[  PASSED  ] 4 tests`, `RESULT=CLEAN`.
