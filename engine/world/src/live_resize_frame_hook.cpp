#include <irreden/world/live_resize_frame_hook.hpp>

#include <utility>

namespace IREngine {

namespace {

thread_local LiveResizeFrameHook *t_liveResizeFrameHook = nullptr;

void windowSizeCallback(GLFWwindow *, int width, int height) {
    if (t_liveResizeFrameHook != nullptr) {
        t_liveResizeFrameHook->handleWindowSize(width, height);
    }
}

} // namespace

bool shouldDrawLiveResizeFrames(
    IRPlatform::OperatingSystem operatingSystem,
    bool liveResize,
    bool captureRun,
    IRWindow::WindowMode windowMode
) {
    const bool platformBlocksDuringResize = operatingSystem == IRPlatform::OperatingSystem::MACOS ||
                                            operatingSystem == IRPlatform::OperatingSystem::WINDOWS;
    return platformBlocksDuringResize && liveResize && !captureRun &&
           windowMode == IRWindow::WindowMode::NORMAL;
}

LiveResizeFrameHook::LiveResizeFrameHook(
    IRWindow::IRGLFWWindow &window, std::function<void()> drawFrame
)
    : m_window{window}
    , m_drawFrame{std::move(drawFrame)} {}

LiveResizeFrameHook::~LiveResizeFrameHook() {
    disarm();
}

void LiveResizeFrameHook::arm() {
    if (m_armed) {
        return;
    }
    m_previousCallback = glfwSetWindowSizeCallback(m_window.getRawWindow(), windowSizeCallback);
    t_liveResizeFrameHook = this;
    m_armed = true;
}

void LiveResizeFrameHook::disarm() {
    if (!m_armed) {
        return;
    }
    glfwSetWindowSizeCallback(m_window.getRawWindow(), m_previousCallback);
    if (t_liveResizeFrameHook == this) {
        t_liveResizeFrameHook = nullptr;
    }
    m_armed = false;
}

std::size_t LiveResizeFrameHook::framesDrawn() const {
    return m_framesDrawn;
}

void LiveResizeFrameHook::handleWindowSize(int width, int height) {
    if (t_liveResizeFrameHook != this || width <= 0 || height <= 0) {
        return;
    }
    t_liveResizeFrameHook = nullptr;
    m_drawFrame();
    ++m_framesDrawn;
    if (m_armed) {
        t_liveResizeFrameHook = this;
    }
}

} // namespace IREngine
