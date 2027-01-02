# Metal frame overlap

The [complete measurement record](../perf/metal-frame-overlap/README.md)
retains the failed experiments and the final passing 30-run matrix. The
verified continuation passes the throughput, bounded-queue, latency,
resource-lifetime, capture and render gates and supports the enabled default.

## Mechanism

`MetalRenderDevice` uses a late join. `present()` submits and retains one
command buffer; the CPU can record the following frame while it executes.
Before any subsequent commit, the device waits for that submitted buffer.
The admission bound is one executing submission, independent of drawables.
`finish()` joins it, commits the current recording buffer, and waits for both.

The runtime retains its recording command buffer independently of the
[frame scope](#frame-object-lifetime) that created it. Replacing that buffer retains the new one
before releasing the old one, and shutdown releases the final recording
buffer. This matters during native macOS resize tracking: AppKit can drain an
autorelease pool between frames drawn from inside `glfwPollEvents`.

Live-resize frames enter through `prepareCpuFrame` just like ordinary loop
frames, so time blocked in the native event poll is outside their CPU sample.
For only that frame, the Metal layer enables `presentsWithTransaction`; after
the command buffer is committed and scheduled, the drawable is presented in
the active Core Animation resize transaction. Ordinary frames continue to
encode `presentDrawable` on the command buffer. The world clears the mode
after every nested present and restarts frame preparation once event polling
returns. A drag deliberately does not call `resumeAfterSuspend`: RENDER keeps
moving during the drag, while the existing update-lag clamp bounds catch-up.

Completion polling, serial advancement, GPU frame timing and
`FrameCompletionQueue::finished` run on the main thread. Completion callbacks
were ruled out: they would require a synchronized handoff to the main thread,
while command-buffer status already supplies the needed completion witness.
No render state is touched by a Metal completion handler.

Command-buffer failures retain the submitted frame's number when collected
during a later CPU frame. Shutdown collects the final submission and folds any
late error into the profile's final counter sample before writing the report.

`WorldConfig::metal_frame_overlap` defaults to true. False restores the
blocking present in the same binary. The PerfGrid blocking presets load the
same scene and change only that field.

Frame-start scheduling is one policy with two consumers, and each device owns
its admission rule. OpenGL and Metal both delegate `prepareCpuFrame` and
`prepareInput` to `IRRender::detail::FrameStartPacing` and feed it their CPU
and submit-to-completion samples. A value that differs between them is a
`FrameStartPacingParameters` field: Metal passes `kMetalFrameStartPacing`, which
keeps the default ratios and controller steps, and OpenGL passes
`kOpenGLFrameStartPacing`.

OpenGL continues to throttle at the end of `present()`, after swapping
or flushing the offscreen target. A retired fence supplies its GPU end
timestamp and the matching CPU submission time. The scheduler polls fence
availability and reads the timestamp once retirement establishes completion.

`WorldConfig::opengl_frame_pacing` defaults to true at the one-frame
bound. PerfGrid's `frames-in-flight-1-unpaced` presets disable scheduling
for comparison. The serialized and bound-two controls use their existing
admission settings. The steady report counts frames for which the scheduler
had a live GPU-bound predecessor, measures time spent preparing those frames
(including zero delay for other steady frames), and counts all profiled
presentation submissions.

## Input scheduling and measurement

Before input or fixed-update accounting, `prepareCpuFrame` delays the next CPU
frame toward predicted completion. Exponential means track CPU encoding and
submit-to-completion durations. The CPU estimate ends before the admission
wait. It still contains each presented frame's `nextDrawable()` call; a
subtraction of that call was tested and rejected
([drawable-wait record](../perf/metal-frame-overlap/drawable-wait/README.md)).
Sleeping covers the long part of the delay; an active wait of at most
two milliseconds avoids sleeping through a short CPU frame.

The sleep slice is a per-backend parameter, and completion is polled between
slices. OpenGL sleeps in slices of at most 1 ms, so an early completion releases
the frame within one slice. Metal does not slice. On an M4 Max at the million 0°
scene, 1 ms slices raised the `input_to_present_ms` mean by 0.557 ms (standard
error 0.078, 30 interleaved pairs). A probe of the same build read +0.496 ms at
1 ms, +0.385 ms at 4 ms and +0.002 ms with one sleep
([measurement](https://github.com/jakildev/IrredenEngine/issues/4997#issuecomment-7709264414)).
The cost is that completion does not bound Metal's wait, so the estimate that
sets the wait has to be bounded instead ([GPU sample limit](#gpu-sample-limit)).
A frame that has already finished when the policy looks is not paced on either
backend.

The profile report times that call as `presented_drawable_wait_ms`, over every
steady frame that acquired a drawable, and derives `frame_cpu_work_ms` per
frame as `frame_start_to_submit_ms` less the same frame's wait, over the steady
frames that both acquired and ended. An OFFSCREEN run acquires no drawable and
writes neither row; absence is not a zero reading. `frame_cpu_work_ms` is an
elapsed interval, not on-CPU execution time. It is not the predictor's sample
either: the predictor's clock starts in `prepareCpuFrame` and samples before
`present()` joins the preceding submission, while the profile frame starts in
`World::gameLoop` and ends at the submission event, after that join.

With frame timing on, each device also records its frames' overlap
scheduling, and the report prints it per frame under `--- Frame overlap
records ---` (`scripts/perf/frame_overlap_records.py` reads it). A record
carries the start mode (joined, unpaced, short or long lead), the estimates
that start read, the pacing wait, the input holds, the predictor's raw CPU
sample beside the main thread's on-CPU time over the same interval
(`CLOCK_THREAD_CPUTIME_ID`), the joins in `present()`, the CPU-bound
classification, and the logical CPU (`pthread_cpu_number_np`) the frame
started and presented on. It also carries how far the CPU start fell after the
GPU end of the frame it waited on (negative when it overlapped that frame), and
whether that frame's GPU sample was limited; both are absent on a joined start,
which waited on none. Frame time, update ticks, staged bytes, frames in
flight, the drawable wait and the latency endpoints join by frame index; an
absent field prints `-`. The index join holds because a profile window opens
at the top of a loop frame, so every series starts on the same frame; a report
with fewer latency records than timed frames writes no rows.

OpenGL fills the same record from `FrameStartPacing`, in the paced, unpaced
and serialized arms alike, and leaves the on-CPU time and core fields absent.
Its admission join follows the commit, so `submit_join_ms` is the wait for the
preceding frame after this one was submitted. The last three columns compare
a frame with its predecessor on the GPU: `submit_to_end_ms`,
`submit_after_prior_end_ms` (positive when the GPU had nothing submitted,
negative when the frame queued) and `begin_after_prior_end_ms`, from a
timestamp query issued as the frame's first command while timing is on. Metal
leaves the last one absent. The driver can flush that query well before the
rest of the frame, so a begin close to the predecessor's end does not show
that the GPU stayed busy; only a late begin is evidence, of a deferred start.

The measurement-only
`WorldConfig::metal_overlap_start_spin_only` (default false, set only by perf
presets) replaces the pacing sleep before a frame's CPU start with an active
wait, so an experimental arm can hold the schedule while changing how the
main thread waits. `WorldConfig::metal_overlap_start_sleep_slice_ms` (default
zero, also preset-only) splits that sleep into bounded slices to measure the
effect of repeated wakeups. `WorldConfig::metal_overlap_test_lead_mode`
(default empty, also preset-only) pins the lead to `"short"` or `"long"` while
the predictor keeps sampling and recording its estimates, so an arm can hold
the mode while the work and the waits stay free.
`WorldConfig::metal_test_gpu_delay_ms` (default zero, also preset-only) holds
back the GPU work of chosen frames, so they read as long GPU frames; its
first-frame and interval keys count in rows of these records. Repeated 1 ms sleeps, not
lead mode, make efficiency-core starts common on the measured M4 Max. The
work there is about three times slower, and an inflated sample can then hold
the long lead
([presented-diagnosis record](../perf/metal-frame-overlap/presented-diagnosis/README.md)).
The [core-placement record](../perf/main-thread-core-placement/README.md)
separates wake count from lead mode across offscreen and presented runs.

The short-CPU mode begins with a 19% CPU lead. Metal's bounded controller adds 5 μs
after a frame misses the overlap start and removes 0.5 μs after a hit, which
converges just above the 90% positive-fire requirement instead of paying a
fixed worst-case lead. Immediately before polling events, `prepareInput`
delays short-mode input until 20 μs before predicted GPU completion. That
separates the CPU admission point needed for throughput from the later input
sample needed for latency.

On Metal, longer GPU-bound CPU work enters a hysteretic long-lead mode at a 7% CPU/GPU
ratio and leaves it below 5%. Its lead is 55% of predicted CPU work. The
hysteresis keeps transient short-frame spikes from changing modes while the
45° control retains enough overlap to satisfy the longer-half gate. Fixed
updates still consume input through the same `runMainLoopFrame` sequence.

On Metal both thresholds read two CPU values: the smoothed estimate and the latest
frame's own sample. Long lead starts only when both reach the entry ratio and
continues only while both stay at the exit ratio, so an estimate that is still
high from earlier frames cannot hold the mode by itself. A missing CPU or GPU
sample never justifies long lead. The latest sample decides the mode and
nothing else: the smoothed estimate still sizes the lead and feeds CPU-bound
admission, with the drawable wait left in, and a preset's lead override
bypasses the check. The policy applies the check through
`longLeadNeedsLatestSample_`, which only Metal sets; OpenGL's thresholds read the
smoothed estimate alone.

The qualifier is a bounded improvement
([presented-correction record](../perf/metal-frame-overlap/presented-correction/README.md)).
In the presented million scene a slow run spent 69 to 82 of 225 steady frames
in long lead against 193 to 225 without it, and cost less latency. It has two
limits:

- A run can still be slow and in long lead after the warm-up. An
  efficiency-core frame's own sample is above the threshold too, so the check
  releases the mode only once a frame's CPU time falls again. One offscreen run
  held long lead for all 225 steady frames.
- Against blocking, the all-frame `input_to_present_ms` mean reads
  +0.123 ± 0.036 ms at 60 rounds, 0.005 ms over its 0.118 ms bound. Without
  the qualifier it reads +0.176 ± 0.048 ms. The p99 is within its bound.

That gate grades two populations. All frames is the contract's row. Fresh-input
frames, which ran a fixed update and present their own poll, separate input
delay from cadence: faster rendering makes more frames reuse an earlier poll,
which raises the all-frame mean without making any frame wait longer.

OpenGL uses 15% entry and 12% exit thresholds for long-lead mode. Its
short-lead controller adds 0.38 ms on a miss and removes 0.02 ms on a hit,
up to a 4 ms adjustment. The 19:1 step ratio targets a 95% hit rate when
the controller operates within its bounds. Both devices use the same 19%
and 55% lead fractions and 20 μs short-mode input deadline.

The CPU work outside the 55% long-lead share runs after the predicted GPU end
and delays the next submission by as much. On an RTX 3060 Ti with OpenGL and CPU
work at half the GPU frame, a paced frame therefore takes 2.064 ms longer than an
unpaced one. That cost is accepted: two larger OpenGL shares were measured, and
neither met the limit on added mean input latency. At 74% the frame cost was
0.955 ms and latency rose 0.273 ms over the serialized arm, against a 0.173 ms
limit. At 70% they were 1.016 ms and 0.486 ms, against 0.093 ms. The mean time
from submission to GPU end was 13.393 ms serialized and 13.663 ms paced at 74%,
and 14.211 and 14.452 ms at 70%. The two captures are not comparable with each
other: unguarded runs after the 70% one read 55% over the limit too, although it
had met it in its own matrix. The cause of the added latency is not established
([record](../perf/input-latency/README.md#half-cpu-load-2026-12-30)).

On OpenGL the CPU construction estimate excludes the intentional waits
before event polls. Metal's estimate keeps them, along with the
`nextDrawable()` wait of a presented frame. The profiler still records the full
interval from CPU start to submission and reports the cumulative input hold for
each frame.
The timestamp overlap row compares the same CPU start with the preceding
frame's GPU end. Its numerator counts only starts earlier than the lower
bound of that end timestamp. The denominator includes all pairs with usable
timestamps, including the separately counted ambiguous pairs.

When the CPU estimate reaches the submit-to-completion estimate, the policy
returns immediately from both scheduling hooks on either backend. OpenGL's
admission rule still allows one executing submission. Metal classifies the
frame with `FrameStartPacing::cpuBound()`: a GPU estimate exists and the CPU
estimate is at least that long, so the first overlapped frame, which has no
GPU estimate, stays in flight. A CPU-bound frame keeps the blocking present
by default. Always overlapping the CPU-bound fixture reduced
updates per rendered frame and made more renders reuse the preceding update's
input poll. In five guarded pairs that increased mean input latency by 1.638 ms,
outside the 0.140 ms bound. The CPU-bound fallback preserves the serialized
cadence; overlap targets frames whose GPU half is longer. Its measurements
must still pass the same latency gate. The measurement-only
`WorldConfig::metal_cpu_bound_overlap` (default false, set only by perf
presets) skips that join in `present()`, so a preset arm can measure
CPU-bound frames kept overlapped. The scheduling hooks add no delay to those
frames under either setting.

The frame-time series includes this delay. The input probe's CPU interval
starts after it, and its GPU interval ends at the command buffer's GPU end,
mapped to the steady clock. `commandBufferSpans` remains actual GPU execution
time. The report counts steady frames that started with unfinished GPU work.

The pick ring still drains by completed submission serial. Each producer
retains its cursor sample time. Profiled INPUT ticks sample the served record
once after input state advances, reporting age relative to that tick's poll.
The pick-age row covers all profiled INPUT ticks, including warmup; the frame
latency rows exclude their first quarter. Stale picks remain counted once per
INPUT tick.

## GPU sample limit

One long GPU frame would otherwise raise the running mean for dozens of frames,
and Metal's single sleep would hold each of their starts past the end of its
GPU work. A GPU sample therefore enters the mean as

    min(sample, max(1.5 * estimate, previous raw sample))

The first sample seeds the estimate. One long frame moves it by at most 5%, which
the 2 ms active tail absorbs for estimates up to about 40 ms, since that tail
polls completion. Two long samples in a row count as a load change, and the
second enters in full, so a rise in load is followed about as fast as without
the limit. A sample inside the limit leaves the arithmetic untouched. The ratio is
`FrameStartPacingParameters::gpuSampleLimitRatio_`; only Metal sets it. OpenGL's
sliced sleep already ends within one slice of completion.

With a 200 ms GPU frame injected into the offscreen million 0° scene (Release,
M4 Max), the worst later start fell 15.8 to 16.7 ms past GPU completion without
the limit, and none fell past it with the limit. Uninjected runs limited no
steady sample
([gpu-spike record](../perf/metal-frame-overlap/gpu-spike/README.md)).

- **No slices.** They bound the wait, but the extra wakes cost more latency on
  every frame than the bound allows ([scheduling](#input-scheduling-and-measurement)).
- **No semaphore.** A wait that completion interrupts bounds the stall and leaves
  the estimate inflated. In a probe its starts were later than this rule's, and
  it adds a completion handler and a cross-thread signal to every frame.
- **Consecutive long frames still stall.** The second enters in full by design.
  A model of two 200 ms frames in a row reads 17.3 ms worst, against 33.8 ms
  without the limit.
- **The readings are offscreen.** A presented frame can also block in
  `nextDrawable()`, which is inside Metal's CPU sample and which this rule does not
  limit. The effect of a GPU spike there is unmeasured.

## Frame timing observation boundaries

All input-latency timestamps use the steady clock. A Metal frame's predictor
clock starts in `MetalRenderDevice::prepareCpuFrame`, before the main-loop
clock and before `prepareInput` may wait. The sequence then begins the main
loop and its `InputLatencyAccumulator` frame, runs `prepareInput`, polls
events, records that poll, updates, and enters `World::render`. Rendering opens
the latency record, acquires the drawable in `beginFrame`, records its wait,
encodes the frame, and enters `present`. `present` samples the CPU interval
before joining the preceding submission, then commits the current submission.
The profile interval instead begins in `World::gameLoop` and ends at that
submission, after the join. Thus both an input wait and that join can remain in
a profile interval.

Four quantities must remain distinct. `presented_drawable_wait_ms` is the
duration of one presented frame's drawable acquisition. `frame_cpu_work_ms`
is the elapsed `frame_start_to_submit_ms` less that same frame's acquisition;
it excludes the acquisition but is not on-CPU work. On-CPU work has no report
row. The policy's predictor input is its own EMA-smoothed CPU interval and
submit-to-completion estimate; no report row equals it. Its hysteresis acts on
those frame-by-frame smoothed estimates, so a run-average ratio cannot identify
the mode transitions.

`recordRender` owns a record for each RENDER frame, and `recordDrawableWait`
attaches a wait only to the last opened record. An OFFSCREEN frame or a null
drawable has no acquisition sample, not a zero-valued one. The pending
completion ring holds eight entries. `addCompletion` drops older pending
records, and ignores an unmatched or invalid completion; either case leaves no
latency sample rather than fabricating zero. Report rows discard the first
quarter of recorded frames as warmup. The predictor has no corresponding
warmup window: its first usable sample seeds the EMA.

The device reports `FrameEndEvent::GPU_COMPLETE` on both backends. For Metal,
`reportFrameEnd` maps `GPUEndTime()` from the host clock to the steady clock
with a bracketed host/steady offset; half that bracket is the reported mapping
error. `PRESENTED` exists as an enum value, but no device emits it. Therefore
the `input_to_present` and `submit_to_present` row names end at GPU completion,
not measured display presentation.

The drawable-wait subtraction was a rejected experiment, not an estimator
change: see the [drawable-wait record](../perf/metal-frame-overlap/drawable-wait/README.md),
the [architect direction](https://github.com/jakildev/IrredenEngine/pull/5859#issuecomment-7663729008),
and [#5734](https://github.com/jakildev/IrredenEngine/issues/5734). The
presented-window latency gate is still 0.005 ms short in the million scene. The
one-executing-submission bound, backend-specific admission, CPU-bound fallback,
and measurement-only `metal_cpu_bound_overlap` are unchanged.

## Resource ownership

`MetalRuntimeState` has two submission resource sets: recording and submitted.
Each owns its staging arena, retired buffer backings and encoded-buffer set.
A submit exchanges them only after the preceding submission completes.
Completion recycles only the submitted set, preserving slices already written
for the frame the CPU is recording. Buffer writes consult both encoded sets.
Each buffer upload polls completion before deciding which rule applies.
Whole writes replace backings; aligned partial writes use bounded blits or one
scatter dispatch from packed payload and destination-index staging slices;
unaligned writes deliberately drain before writing. The scatter encoder binds
its resources directly and leaves the engine's sticky bind tables and active
pipeline untouched. Every staged path marks the destination backing encoded,
so a later CPU write cannot pass queued GPU work.

Texture clears and 2D/3D uploads use ordered blits while a command buffer is
open. A buffer remains open between overlapped frames, including a frame with
no drawable, so no upload or pick copy mistakes that interval for idle startup.
Immutable clear patterns are replaced rather than modified. Command buffers
retain their encoded resources, so destroying a wrapper does not free memory
still used by its commands. Apple's [command-buffer contract](https://developer.apple.com/documentation/metal/mtlcommandqueue/makecommandbuffer%28%29)
sets `retainedReferences` for this creation API.

CPU readbacks remain completion-gated or explicitly drained. `mapRange`
drains if its backing is encoded. A stage timestamp pair stays pending until
its command buffer completes; the timing observer skips a busy slot instead
of reusing it. One pair per stage avoids exhausting the device's counter-buffer
quota; skipped invocations produce no fabricated timing sample.

## Frame object lifetime

Metal returns drawables, command buffers and encoders autoreleased. They are
freed when the enclosing autorelease pool drains, and a plain C++ main loop has
no pool, so without one every frame's objects live until the process exits.

`IRRender::FrameObjectScope` is that pool. `World::gameLoop` opens one as the
first statement of each iteration, before `prepareCpuFrame`, which already
creates a command buffer. A live-resize frame opens its own, because one drag
draws many frames inside a single event poll. The scope closes on every way out
of the iteration, a lost lease and an exception included. It does nothing on
OpenGL.

The rule for device code: **an object that outlives the iteration that created
it is retained by its owner.** The owners are the recording command buffer, the
open render encoder and the drawable (`metal_runtime.cpp`), and the submitted
frame and a timestamp pair's completion buffer (`metal_render_impl.cpp`).
The drawable is cleared in `present()`; a frame that never presents keeps it
until the next `beginFrame()` or shutdown. An overlapped loop therefore holds two
command buffers between iterations, the submitted one and the recording one.
Release only what `alloc`, `new...`, `copy` or `retain` returned. A convenience
constructor such as `texture2DDescriptor(...)` returns an autoreleased object,
and releasing it crashes when the scope drains.

`MetalFrameObjectScopeTest` checks the rule with weak references. To check a
running program, take `heap <pid>` twice a few seconds apart: the
`CAMetalDrawable` and command buffer counts must not grow.

### Shared event supply

Each frame presented to a window uses one `IOSurfaceSharedEvent` for as long as
its drawable lives. macOS has one supply of 65535 for the whole host, so a
program that keeps its drawables uses it up after about 18 minutes at 60 Hz, and
every other program then fails too.

- **Symptom:** `newSharedEvent()` returns null in every process, including ones
  without engine code. Other Metal objects still work. In the test suite, the
  `MetalFrameOverlapTest` cases that gate a frame fail and name this section.
- **Check:** `ioclasscount IOSurfaceSharedEvent` reads 65535.
- **Find the holder:** `top -l 1 -n 1000 -stats pid,ports,mem,command` lists
  the ports of each process; the holder has one for each event it keeps.
- **Remedy:** quit the holder. Only its exit returns the events. An engine
  program built before the frame scope existed fills the supply again, so
  rebuild or update it before restarting it.

## Deliberate drains

Every `finish()` that submits a recording buffer increments the profile's
mid-frame GPU drain counter. Deliberate callers are unaligned buffer writes,
mapping encoded buffers, framebuffer screenshots/video, composite-depth reads
at a camera gesture, legacy stage timing, child-process handoff, and debug
probes. Normal frame admission and final collection of an already submitted
frame are not mid-frame drains. A profiling-mode transition joins the preceding
submission before resetting its measurement window. The million control must
show zero drains during that window.

Capture keeps its existing fixed-step setup and screenshot/video readback
boundary. Offscreen pacing remains enabled. All captures, the headless
resource tests and the same-binary latency comparisons are required before
this implementation is ready.
