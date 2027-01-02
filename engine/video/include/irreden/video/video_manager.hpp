#ifndef VIDEO_MANAGER_H
#define VIDEO_MANAGER_H

#include <irreden/video/auto_screenshot.hpp>
#include <irreden/video/ir_video_types.hpp>
#include <irreden/video/video_recorder.hpp>
#include <irreden/ir_thread_safety.hpp>

#include <cstdint>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace IRRender {
class Texture2D;
}
namespace IRComponents {
struct C_TrixelCanvasFramebuffer;
}

namespace IRAudio {
class IAudioCaptureSource;
} // namespace IRAudio

namespace IRVideo {

class VideoManager {
  public:
    VideoManager();
    ~VideoManager();

    void configureCapture(
        const std::string &outputFilePath,
        int targetFps,
        int videoBitrate,
        bool captureAudioInput,
        const std::string &audioInputDeviceName,
        bool audioMonitorEnabled,
        const std::string &audioMonitorDeviceName,
        int audioSampleRate,
        int audioChannels,
        int audioBitrate = 320'000,
        bool audioMuxEnabled = true,
        bool audioWavEnabled = true,
        double audioSyncOffsetMs = 0.0,
        IRAudio::IAudioCaptureSource *audioCaptureSource = nullptr
    );
    /// Encoded frame size for the next recording. A value `<= 0` is unset.
    /// Both unset keeps following the render output resolution (the
    /// default); exactly one set derives the other from the render output's
    /// aspect at recording start; both set replaces the render output
    /// resolution outright. Stores what it is given — see
    /// `resolveCaptureOutputResolution` for the even/floor-of-2 rounding
    /// applied at recording start.
    void configureCaptureOutputResolution(int width, int height);
    /// Whether a recording reads the presented image (the glitch and
    /// post-effects passes included) or the raw composite. Default true; false
    /// is announced at every recording start, since the clip then differs
    /// from the screen.
    void configureCapturePostEffects(bool enabled);
    void configureScreenshotOutputDir(const std::string &outputDirPath);
    /// Replaces the observer of encoded frames; an empty function removes it.
    void setEncodedFrameObserver(EncodedFrameObserver observer);

    void toggleRecording();
    void requestScreenshot();
    void requestScreenshotWithCrops(const char *shotLabel, const RoiCrop *crops, int numCrops);
    void requestCanvasScreenshot();
    void notifyFixedUpdate();
    void render();
    void shutdown();

    bool startRecording(const VideoRecorderConfig &config);
    void stopRecording();

    [[nodiscard]] bool isRecording() const;
    [[nodiscard]] RecordingState recordingState() const;
    [[nodiscard]] bool isAudioInputArmed() const;
    [[nodiscard]] int recordingAudioSampleRate() const;
    /// The capture input's delivered channel count once armed (it can exceed
    /// the configured count when the recorder shares an armed input), else
    /// the configured count.
    [[nodiscard]] int recordingAudioChannels() const;
    [[nodiscard]] std::int64_t capturedUpdateTicks() const;
    /// Main thread only. The reference lives as long as the manager. Only a
    /// subsequent main-thread call can change its contents. During finalization
    /// it shows the last main-thread result until the flush completes.
    [[nodiscard]] const std::string &getLastError() const;

  private:
    friend struct VideoManagerTestAccess;
    // The same atomic operation registers a delivery and observes its take's admission.
    static constexpr unsigned kAudioClosed = 1U << 31;
    std::atomic<unsigned> m_audioDeliveries = kAudioClosed;
    void drainAudioDeliveries();

    const IRRender::Texture2D &
    presentedMainColor(const IRComponents::C_TrixelCanvasFramebuffer &framebuffer) const;
    std::atomic<bool> m_captureEnabled = false;
    bool m_toggleRequested = false;
    int m_targetFps = 60;
    int m_videoBitrate = 10'000'000;
    bool m_capturePostEffects = true;
    int m_outputWidthOverride = 0;
    int m_outputHeightOverride = 0;
    bool m_captureAudioInput = false;
    std::string m_audioInputDeviceName;
    bool m_audioMonitorEnabled = false;
    std::string m_audioMonitorDeviceName;
    int m_audioSampleRate = 48'000;
    int m_audioChannels = 2;
    int m_audioBitrate = 320'000;
    bool m_audioMuxEnabled = true;
    bool m_audioWavEnabled = true;
    double m_audioSyncOffsetMs = 0.0;
    std::string m_outputFilePath = "capture.mp4";
    std::string m_screenshotOutputDirPath = "save_files/screenshots";
    std::uint64_t m_nextScreenshotIndex = 1;
    bool m_screenshotRequested = false;
    bool m_canvasScreenshotRequested = false;
    /// Per-screenshot ROI crop metadata. Labels live as @c std::string here
    /// so the caller's storage can die between request and capture.
    struct PendingCrop {
        int x_ = 0;
        int y_ = 0;
        int w_ = 0;
        int h_ = 0;
        std::string label_;
    };
    std::string m_pendingScreenshotShotLabel;
    std::vector<PendingCrop> m_pendingScreenshotCrops;
    int m_sourceFrameWidth = 0;
    int m_sourceFrameHeight = 0;
    int64_t m_totalFixedUpdates = 0;
    int64_t m_totalCapturedFrames = 0;
    std::size_t m_sourceFrameBytes = 0;
    int m_pboWriteIndex = 0;
    int m_pboPrimingFrames = 0;
    std::vector<unsigned int> m_readbackPbos;
    std::vector<std::uint8_t> m_rawFrameBuffer;
    EncodedFrameObserver m_encodedFrameObserver;
    enum class FinalizePhase { IDLE, STOPPING, STOPPED };
    std::atomic<FinalizePhase> m_finalizePhase = FinalizePhase::IDLE;
    std::thread m_finalizeThread;
    std::mutex m_recorderMutex;
    const std::thread::id m_mainThread = std::this_thread::get_id();
    mutable std::string m_publishedError;
    std::function<void()> m_afterStopForTesting;

    IRAudio::IAudioCaptureSource &audioCaptureSource() const;
    void armAudioInput();
    void adoptAudioInputFormat();
    void setAudioTakeRecording(bool recording);
    void toggleCapture();
    bool captureScreenshot();
    bool captureCanvasScreenshot();
    std::uint64_t reserveNextScreenshotIndex();
    std::string screenshotFilePathForIndex(std::uint64_t index) const;
    void writePendingRoiCrops(
        const std::uint8_t *frameData, int frameWidth, int frameHeight, std::uint64_t shotIndex
    );
    bool captureFrame();
    void initReadbackPbos();
    void drainReadbackRing();
    void releaseReadbackPbos();
    bool encodeCurrentRawFrame();
    void beginAsyncFinalize();
    void joinFinalizeThreadIfDone();

    IRAudio::IAudioCaptureSource *m_audioCaptureSource = nullptr;
    bool m_audioInputArmed = false;
    VideoRecorder m_videoRecorder IR_GUARDED_BY(m_recorderMutex);
};

} // namespace IRVideo

#endif /* VIDEO_MANAGER_H */
