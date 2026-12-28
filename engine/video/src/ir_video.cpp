#include <irreden/ir_video.hpp>

#include <irreden/ir_profile.hpp>
#include <irreden/video/video_manager.hpp>

#include <utility>

namespace IRVideo {

VideoManager *g_videoManager = nullptr;
VideoManager &getVideoManager() {
    IR_ASSERT(g_videoManager != nullptr, "VideoManager not initialized");
    return *g_videoManager;
}

void configureScreenshotOutputDir(const std::string &outputDirPath) {
    getVideoManager().configureScreenshotOutputDir(outputDirPath);
}

void requestScreenshot() {
    getVideoManager().requestScreenshot();
}

void requestScreenshotWithCrops(
    const char *shotLabel,
    const RoiCrop *crops,
    int numCrops
) {
    getVideoManager().requestScreenshotWithCrops(shotLabel, crops, numCrops);
}

void requestCanvasScreenshot() {
    getVideoManager().requestCanvasScreenshot();
}

void toggleRecording() {
    getVideoManager().toggleRecording();
}

void notifyFixedUpdate() {
    getVideoManager().notifyFixedUpdate();
}

bool isRecording() {
    return getVideoManager().isRecording();
}

RecordingState recordingState() {
    return getVideoManager().recordingState();
}

bool isAudioInputArmed() {
    return g_videoManager != nullptr && g_videoManager->isAudioInputArmed();
}

void setEncodedFrameObserver(EncodedFrameObserver observer) {
    getVideoManager().setEncodedFrameObserver(std::move(observer));
}

std::int64_t capturedUpdateTicks() {
    return getVideoManager().capturedUpdateTicks();
}

const std::string &getLastError() {
    return getVideoManager().getLastError();
}

} // namespace IRVideo
