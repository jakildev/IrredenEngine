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
        m_restartPending = false;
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

    /// Restarts the profile count on the next loop frame. The frame that asks
    /// counts toward no window: it is already partly recorded, so opening the
    /// window inside it would start each per-frame series on a different
    /// frame. False when no profile window is configured.
    bool requestRestart() {
        if (m_profileFrames == 0) {
            return false;
        }
        m_restartPending = true;
        return true;
    }

    /// Runs at each loop-frame boundary, after the ending frame's series are
    /// recorded and before the next frame records anything. Applies a requested
    /// restart and returns the next frame's one-based index, or zero when no
    /// restart was requested.
    std::uint32_t beginFrame() {
        if (!m_restartPending) {
            return 0;
        }
        m_restartPending = false;
        m_held = false;
        m_profileFramesRun = 0;
        return m_renderFramesRun + 1;
    }

    AutoProfileFrameResult onRenderedFrame() {
        ++m_renderFramesRun;
        const bool exitAfterFramesComplete =
            m_exitAfterFrames != 0 && m_renderFramesRun == m_exitAfterFrames;

        bool profileComplete = false;
        if (m_profileFrames != 0 && !m_held && !m_restartPending) {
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
    bool m_restartPending = false;
};

} // namespace IREngine

#endif /* AUTO_PROFILE_WINDOW_H */
