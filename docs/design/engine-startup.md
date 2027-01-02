# Engine startup

Interactive OpenGL and Metal creations show a loading screen by default. To opt out,
set `loading_screen = false` inside the creation’s Lua `config` table.
A `--config-preset` can override it for one run. Background, hidden,
offscreen, automatic capture and automatic profiling runs skip the screen.

The bar tracks initialization milestones and the resolved stages of the world
and presentation pipelines. Its position estimates work completed. A stage
can link several programs, so the shader name and program number can change
while the bar stays still. Quick links share an update. A synchronous driver
call can hold the current label until it returns.

The engine decodes its icon while loading configuration and creating the
window. It draws the icon and Irreden Mono into a small CPU buffer. OpenGL
blits that buffer to the window. Metal shows it on a Core Animation layer
while libraries compile. Every drawable registers for removal until one
reports a nonzero presentation time, so a skipped or discarded drawable leaves
the progress screen visible. After a cold shader compile the first few
drawables may never report a presentation at all; a later frame dismisses the
overlay.
Loading updates never advance the simulation, frame count or capture
sequence. Neither backend enforces a minimum display time.

## Measuring a launch

Set `IR_STARTUP_TIMING=1` before launching a creation. The engine writes
timings to stderr, including in Release builds.

- `STARTUP <milestone> <ms> ms` measures elapsed time from world construction.
  `loading-screen` marks the first loading update. `present` marks the return
  from the first regular frame presentation. Process launch, tool lock waits
  and work before world construction are outside this interval.
- `SHADER <path> <source_ms> <total_ms>` reports one OpenGL program
  or one Metal library compilation. The path identifies the last GL stage or
  the selected Metal source, including generated sources. Total time covers
  source preparation and compilation, plus linking on OpenGL. Metal pipeline
  state creation and loading-screen updates are outside this measurement.

Both backends share raw source files and canonical paths during initialization.
Each stage or library expands includes with its own visited set. The engine
releases the snapshot before the first frame. Metal keeps its separate
compiled library cache.

For cold-link measurements, use `scripts/shader-compile-verify.py` under
the GPU lock. Its per-run nonce forces recompilation without clearing the
user’s driver cache. Compare warm runs separately. NVIDIA’s compiler can
spend tens of seconds inlining the repeated analytic intersections in the
sun receiver shaders. The shared GLSL sampler limits that inlining on
drivers advertising `GL_NV_gpu_shader5`. When changing the limit, check all
lighting variants and compare real captures and steady frame times.

## Script failures

By default, `runScript` uses `ScriptErrorPolicy::FAIL_LOAD`. A load error before
the loop fails the run. Once updates begin, including the priming update, the
same error only logs. Use `LOG` for optional startup scripts and `FAIL_RUN`
to fail in either phase. Configuration loading keeps its fallback defaults.

A failed startup, including `IRRun.fail`, reports its reason on stderr.
A normal interactive window shows the first line in Irreden Mono until
Escape or window close, even with `loading_screen = false`. A message longer
than the screen scrolls with Up/Down, Page Up/Page Down and Home/End.
Scripted runs, positive frame caps, active captures and other window modes
skip the wait.
`IREngine::gameLoop()` shuts down without a frame and exits the process
with failure even if the creation would otherwise discard the return value.
