#ifndef IR_VIDEO_H
#define IR_VIDEO_H

#include <irreden/video/auto_screenshot.hpp>
#include <irreden/video/ir_video_types.hpp>
#include <irreden/video/video_recorder.hpp>
#include <string>

namespace IRVideo {

/// @cond INTERNAL
extern VideoManager *g_videoManager;
VideoManager &getVideoManager();
/// @endcond

/// Start a recording when idle, stop it (async finalize) when recording. Uses the
/// capture settings stored by @c VideoManager::configureCapture.
void toggleRecording();

/// @{
/// @name Screenshot
/// Set the directory where PNG screenshots are written. Defaults to the working directory.
void configureScreenshotOutputDir(const std::string &outputDirPath);
/// Queue a full-screen (composite) screenshot to be written on the next render frame.
void requestScreenshot();
/// Queue a full-screen screenshot plus per-ROI sub-image PNGs derived from the
/// same framebuffer readback (no extra GPU work). Crop PNGs land next to the
/// full-frame at @c screenshot_<n>_<shotLabel>__crop_<crop.label_>.png. The
/// crop table is copied internally so the caller's storage is free to die
/// after the call.
void requestScreenshotWithCrops(
    const char *shotLabel,
    const RoiCrop *crops,
    int numCrops
);
/// Queue a screenshot of the voxel canvas only — no UI or overlay layers.
void requestCanvasScreenshot();
/// @}

/// Observe each frame a recording hands to its encoder; an empty function
/// stops observing. For harnesses that check what a take holds while it is
/// recorded.
void setEncodedFrameObserver(EncodedFrameObserver observer);

/// Notify the video manager that a fixed-update tick has elapsed. Call once per
/// fixed-step update so the encoder can align audio/video timestamps correctly.
void notifyFixedUpdate();

/// @{
/// @name Query
bool isRecording();
/// Recorder lifecycle read from atomics only, so it is safe to poll from
/// the main thread while a stop's async finalize is still running (the
/// window @c isRecording alone cannot distinguish from idle).
RecordingState recordingState();
/// False without a VideoManager, so capture pacing is answerable before one
/// exists.
bool isAudioInputArmed();
std::int64_t capturedUpdateTicks();
/// Main thread only. The reference lives as long as the manager. Only a
/// subsequent main-thread call can change its contents. During finalization
/// it shows the last main-thread result until the flush completes.
const std::string &getLastError();
/// @}

} // namespace IRVideo

#endif /* IR_VIDEO_H */
