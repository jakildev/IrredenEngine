#ifndef VIDEO_MANAGER_TEST_ACCESS_H
#define VIDEO_MANAGER_TEST_ACCESS_H

#include <irreden/video/video_manager.hpp>

#include <functional>
#include <string>
#include <utility>

namespace IRVideo {

struct VideoManagerTestAccess {
    static void enableTake(VideoManager &manager) {
        manager.m_captureEnabled = true;
        manager.setAudioTakeRecording(true);
    }

    static bool draining(const VideoManager &manager) {
        return manager.m_audioDeliveries.load() == VideoManager::kAudioClosed + 1;
    }

    static void joinFinalize(VideoManager &manager) {
        if (manager.m_finalizeThread.joinable()) {
            manager.m_finalizeThread.join();
        }
    }

    static void armCapture(
        VideoManager &manager,
        std::string (*failure)(void *),
        void *context,
        std::function<void()> afterStop
    ) {
        manager.m_videoRecorder.failEncoderOnStopForTesting(failure, context);
        manager.m_afterStopForTesting = std::move(afterStop);
        enableTake(manager);
    }
};

} // namespace IRVideo

#endif /* VIDEO_MANAGER_TEST_ACCESS_H */
