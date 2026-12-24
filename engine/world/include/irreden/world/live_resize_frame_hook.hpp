#pragma once

#include <irreden/ir_platform.hpp>
#include <irreden/window/ir_glfw_window.hpp>

#include <cstddef>
#include <functional>

namespace IREngine {

bool shouldDrawLiveResizeFrames(
    IRPlatform::OperatingSystem operatingSystem,
    bool liveResize,
    bool captureRun,
    IRWindow::WindowMode windowMode
);

class LiveResizeFrameHook {
  public:
    LiveResizeFrameHook(IRWindow::IRGLFWWindow &window, std::function<void()> drawFrame);
    ~LiveResizeFrameHook();

    LiveResizeFrameHook(const LiveResizeFrameHook &) = delete;
    LiveResizeFrameHook &operator=(const LiveResizeFrameHook &) = delete;

    void arm();
    void disarm();
    std::size_t framesDrawn() const;

    void handleWindowSize(int width, int height);

  private:
    IRWindow::IRGLFWWindow &m_window;
    std::function<void()> m_drawFrame;
    GLFWwindowsizefun m_previousCallback = nullptr;
    std::size_t m_framesDrawn = 0;
    bool m_armed = false;
};

} // namespace IREngine
