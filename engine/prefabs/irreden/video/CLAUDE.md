# engine/prefabs/irreden/video/ — screenshot and recording commands

Thin wrapper around `engine/video/`: the module is three capture commands over
the global `IRVideo::` API. All capture is global, triggered via `IRVideo::`
free functions; there is no per-entity capture state machine.

## Commands

Three commands wrap `IRVideo::` free functions: take a screenshot, take a
canvas screenshot, and toggle recording. All three just enqueue requests that
are serviced on the next render frame.

## Gotchas

- **Commands only request.** The actual framebuffer readback and mp4
  muxing happens async in `VideoManager`. A command returning success
  just means the request was queued.
- **FFmpeg optional at compile time.** If `IR_VIDEO_HAS_FFMPEG=0`, the
  recording commands are silent no-ops. Check build logs before
  debugging "recording doesn't work".
- **No per-entity recording state machine.** Recording is a global
  flag. Two commands racing to `toggleRecording()` on the same frame
  can cancel each other out.
- **Screenshot numbering is global.** `IRVideo::` scans the output
  directory at startup to seed the next index. Deleting screenshots
  during a run can cause the next one to overwrite an old file.
