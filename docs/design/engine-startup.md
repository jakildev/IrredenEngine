# Engine startup

Interactive OpenGL creations show a loading screen by default. To opt out,
set `loading_screen = false` inside the creation’s Lua `config` table.
A `--config-preset` can override it for one run. Background, hidden,
offscreen, automatic capture and automatic profiling runs skip the screen.
Metal retains its existing presentation path.

The bar tracks initialization milestones and the resolved stages of the world
and presentation pipelines. Its position estimates work completed. A stage
can link several programs, so the shader name and program number can change
while the bar stays still. Quick links share an update. A synchronous driver
call can hold the current label until it returns.

The engine decodes its icon while loading configuration and creating the
window. It draws the icon and Irreden Mono into a small CPU buffer and blits
that buffer directly to the OpenGL window. Loading updates never advance the
simulation, frame count or capture sequence. The first creation frame
replaces the last loading update without a minimum display time.

## Measuring a launch

Set `IR_STARTUP_TIMING=1` before launching a creation. The engine writes
timings to stderr, including in Release builds.

- `STARTUP <milestone> <ms> ms` measures elapsed time from world construction.
  `loading-screen` marks the first loading update. `present` marks the return
  from the first regular frame presentation. Process launch, tool lock waits
  and work before world construction are outside this interval.
- `SHADER <path> <source_ms> <total_ms>` reports one OpenGL program. The path
  identifies its last stage. Total time includes reading and expanding all
  stages, compilation and linking. Timings exclude drawing progress updates.

OpenGL shares raw source files and canonical paths during initialization.
Each stage expands includes with its own visited set. The engine releases
the snapshot before the first frame so later shader loads see edits.

For cold-link measurements, use `scripts/shader-compile-verify.py` under
the GPU lock. Its per-run nonce forces recompilation without clearing the
user’s driver cache. Compare warm runs separately. NVIDIA’s compiler can
spend tens of seconds inlining the repeated analytic intersections in the
sun receiver shaders. The shared GLSL sampler limits that inlining on
drivers advertising `GL_NV_gpu_shader5`. When changing the limit, check all
lighting variants and compare real captures and steady frame times.
