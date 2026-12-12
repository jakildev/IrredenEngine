#ifndef AUTO_PROFILE_WINDOW_H
#define AUTO_PROFILE_WINDOW_H

#include <cstdint>

namespace IREngine {

struct AutoProfileFrameResult {
    bool profileComplete_ = false;
    bool exitAfterFramesComplete_ = false;

    bool shouldClose() const {
        return profileComplete_ || exitAfterFramesComplete_;
    }
};

/// Counts the engine-owned profile window independently from the run's
/// absolute render-frame cap. Creations may hold the profile count and restart
/// it without moving the cap.
class AutoProfileWindow {
  public:
    explicit AutoProfileWindow(std::uint32_t profileFrames = 0)
        : m_profileFrames(profileFrames) {}

    void configureProfileFrames(std::uint32_t profileFrames) {
        m_profileFrames = profileFrames;
        m_profileFramesRun = 0;
        m_held = false;
    }

    void setExitAfterFrames(std::uint32_t exitAfterFrames) {
        m_exitAfterFrames = exitAfterFrames;
        m_renderFramesRun = 0;
    }

    bool hold() {
        if (m_profileFrames == 0) {
            return false;
        }
        m_held = true;
        return true;
    }

    /// Restarts the profile count on the current loop frame. Returns that
    /// frame's one-based index, or zero when no profile window is configured.
    std::uint32_t restart() {
        if (m_profileFrames == 0) {
            return 0;
        }
        m_held = false;
        m_profileFramesRun = 0;
        return m_renderFramesRun + 1;
    }

    AutoProfileFrameResult onRenderedFrame() {
        ++m_renderFramesRun;
        const bool exitAfterFramesComplete =
            m_exitAfterFrames != 0 && m_renderFramesRun == m_exitAfterFrames;

        bool profileComplete = false;
        if (m_profileFrames != 0 && !m_held) {
            profileComplete = ++m_profileFramesRun == m_profileFrames;
        }
        return {profileComplete, exitAfterFramesComplete};
    }

  private:
    std::uint32_t m_profileFrames = 0;
    std::uint32_t m_profileFramesRun = 0;
    std::uint32_t m_exitAfterFrames = 0;
    std::uint32_t m_renderFramesRun = 0;
    bool m_held = false;
};

} // namespace IREngine

#endif /* AUTO_PROFILE_WINDOW_H */
