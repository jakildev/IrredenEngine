# THREAD-SAFETY.md — the audio and video lock contracts

An opt-in macOS check. Clang's
[thread-safety analysis](https://clang.llvm.org/docs/ThreadSafetyAnalysis.html)
reads which mutex guards which member and reports an access that does not
visibly hold it. Run it after changing a lock or a guarded member in
`engine/audio` or `engine/video`. No default build, CI job or other platform
uses it. Why it is local: [the analysis spike](../design/clang-analysis-lane.md#thread-safety).

## Run it

```bash
fleet-build --target IrredenEngineTest   # once, for build/compile_commands.json
python3 scripts/check_thread_safety.py   # from the checkout root, a few seconds
```

It needs the installed Apple Clang with its libc++, and a tree configured with
FFmpeg. `--build-dir <dir>` names another built tree of the same checkout. It
replays the recorded compile commands syntax-only and writes nothing to the
tree. The output lists the analyzed files, whether the FFmpeg queue was among
them, each unique finding and the elapsed time.

| Exit | Meaning |
|---|---|
| 0 | Analysis complete. Findings are advisory and do not change the status. |
| 2 | Analysis incomplete. Each `incomplete:` line names a cause: a missing or malformed compile database, a source with no entry, a command that compiles another source, an unsupported toolchain, flags that turn the analysis off, a failed compile, a guard with no effect, or a stub recorder built without FFmpeg. A short findings list proves nothing here. |

## Contracts

| Mutex | Guards |
|---|---|
| `MidiOut::m_portsMutex` | `m_ports`, `m_defaultHandle` |
| `VideoManager::m_recorderMutex` | `m_videoRecorder` |
| `VideoRecorder::FFmpegState::queueMutex` | `encoderHeld`, `frameQueue`, `audioQueue`, `freeFramePool`, `stopRequested`, `encodeFailed`, `workerError`, `droppedVideoFrames` |

The annotations come from `engine/common/include/irreden/ir_thread_safety.hpp`
and are empty outside this check.

- A guarded member takes `IR_GUARDED_BY(mutex)` after its name, before any
  initializer. `std::lock_guard` needs no change.
- A condition-variable wait takes `IRThreadSafety::UniqueLock`, which is
  `std::unique_lock<std::mutex>` in every ordinary build. Its predicate takes
  `IR_REQUIRES(mutex)` after the parameter list.

## Read a finding

A finding means the analyzer cannot see the lock, not that there is a race.
Decide which of these it is before changing code:

| Access | Why it reports |
|---|---|
| The encoder thread reads `encodeFailed` unlocked | Ownership. That thread is the only writer while it runs. Everyone else reads under the lock or after joining it. |
| `VideoManager` calls `m_videoRecorder.isRecording()` | Atomic state. The guard covers the whole recorder, but this reads one atomic, so a status query never waits for an encoder flush. |
| The audio callback calls `submitAudioInputSamples` | Admission count. `drainAudioDeliveries` waits out admitted callbacks before the recorder is retired. **Never take `m_recorderMutex` in that callback.** |
| `VideoManager::getLastError` copies the recorder's error | Ownership. It reads the recorder only once the finalizer reports idle, and only the main thread, which is the caller, can start another. |
| `MidiOut::sendMessage(message)` reads `m_defaultHandle` | Ownership. Port opening and default sends both run on the main thread. `MidiClock` passes an explicit handle. |

Any other finding needs the same kind of argument, or a fix. Do not silence one
with a blanket suppression, and do not widen a lock only to quiet the analyzer.

## What it cannot see

- Members without a guard, and every module but audio and video.
- Whether a callback has finished, or how long a returned reference stays valid.
- The standard library's side of a wait. `IR_REQUIRES` states that the
  predicate runs locked; Clang does not check that `wait` does so.

`scripts/tests/test_check_thread_safety.py` plants unlocked and locked accesses
and expects a finding only for the unlocked ones.
