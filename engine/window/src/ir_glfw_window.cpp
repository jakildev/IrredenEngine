#include <irreden/ir_window.hpp>

#include <irreden/ir_platform.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/window/ir_glfw_window.hpp>
#include <irreden/window/ir_window_platform.hpp>

#include <cstddef>
#include <string_view>
#include <utility>

namespace IRWindow {

const char *windowModeName(WindowMode mode) {
    switch (mode) {
    case WindowMode::NORMAL:
        return "normal";
    case WindowMode::BACKGROUND:
        return "background";
    case WindowMode::HIDDEN:
        return "hidden";
    case WindowMode::OFFSCREEN:
        return "offscreen";
    }
    return "normal";
}

std::optional<WindowMode> parseWindowMode(std::string_view name) {
    for (WindowMode mode :
         {WindowMode::NORMAL, WindowMode::BACKGROUND, WindowMode::HIDDEN, WindowMode::OFFSCREEN}) {
        if (name == windowModeName(mode)) {
            return mode;
        }
    }
    return std::nullopt;
}

vec2 measureFramebufferScale(ivec2 windowSize, ivec2 framebufferSize) {
    const auto axisScale = [](int window, int framebuffer) {
        if (window <= 0 || framebuffer <= 0) {
            return 1.0f;
        }
        return static_cast<float>(framebuffer) / static_cast<float>(window);
    };
    return vec2(
        axisScale(windowSize.x, framebufferSize.x),
        axisScale(windowSize.y, framebufferSize.y)
    );
}

ivec2 framebufferSizeForExtent(ivec2 extentPoints, vec2 framebufferScale) {
    const vec2 pixels = vec2(extentPoints) * framebufferScale;
    return ivec2(IRMath::roundHalfUp(pixels.x), IRMath::roundHalfUp(pixels.y));
}

dvec2 cursorPositionForMode(WindowMode mode, dvec2 livePoints) {
    return mode == WindowMode::OFFSCREEN ? kOffscreenCursorPoints : livePoints;
}

namespace {
// GLFW's defaults focus a new window at creation (GLFW_FOCUSED) and again
// whenever it is shown (GLFW_FOCUS_ON_SHOW). Each platform's focus path is
// the screen steal: activateIgnoringOtherApps on macOS, SetForegroundWindow on
// Windows, _NET_ACTIVE_WINDOW on X11. Both hints off is what BACKGROUND means;
// HIDDEN additionally never maps the window, which is the pattern the GPU
// unit tests already rely on for a real context with no surface. OFFSCREEN is
// HIDDEN at the window level; the render backend adds the screen target.
void applyWindowModeHints(WindowMode mode) {
    switch (mode) {
    case WindowMode::NORMAL:
        return;
    case WindowMode::BACKGROUND:
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        return;
    case WindowMode::HIDDEN:
    case WindowMode::OFFSCREEN:
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        return;
    }
}

// Set before glfwInit. With its menu bar on, GLFW's Cocoa backend promotes an
// unbundled process to a regular Dock application, during init or during
// window creation depending on the GLFW version. A process demoted after that
// leaves a Dock tile behind that outlives it. No other platform reads the
// hint. Init hints persist across glfwTerminate, so both values are written.
void applyWindowModeInitHints(WindowMode mode) {
    glfwInitHint(GLFW_COCOA_MENUBAR, mode == WindowMode::NORMAL ? GLFW_TRUE : GLFW_FALSE);
}

void logMonitors(const std::vector<GLFWmonitor *> &monitors) {
    IRE_LOG_INFO("Discovered {} display monitors", monitors.size());
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        GLFWmonitor *monitor = monitors[i];
        const char *name = glfwGetMonitorName(monitor);
        const GLFWvidmode *mode = glfwGetVideoMode(monitor);
        int monitorX = 0;
        int monitorY = 0;
        glfwGetMonitorPos(monitor, &monitorX, &monitorY);

        IRE_LOG_INFO(
            "Monitor {}: '{}' @ ({}, {}), mode={}x{} {}Hz",
            i,
            name != nullptr ? name : "<unnamed>",
            monitorX,
            monitorY,
            mode != nullptr ? mode->width : 0,
            mode != nullptr ? mode->height : 0,
            mode != nullptr ? mode->refreshRate : 0
        );
    }
}

GLFWmonitor *getPreferredMonitor(
    const std::vector<GLFWmonitor *> &monitors, int monitorIndex, const std::string &monitorName
) {
    if (monitors.empty()) {
        return nullptr;
    }

    if (!monitorName.empty()) {
        for (GLFWmonitor *monitor : monitors) {
            const char *name = glfwGetMonitorName(monitor);
            if (name != nullptr && monitorName == name) {
                return monitor;
            }
        }
        IRE_LOG_WARN(
            "Monitor name '{}' not found. Falling back to index/default monitor.",
            monitorName
        );
    }

    if (monitorIndex >= 0 && monitorIndex < static_cast<int>(monitors.size())) {
        return monitors[monitorIndex];
    }
    if (monitorIndex >= 0) {
        IRE_LOG_WARN(
            "Monitor index {} is out of range [0, {}). Falling back to primary monitor.",
            monitorIndex,
            monitors.size()
        );
    }

    return monitors[0];
}
} // namespace

// TODO: implement multiple sub-windows if necessary
IRGLFWWindow::IRGLFWWindow(
    ivec2 windowSize,
    bool fullscreen,
    int monitorIndex,
    std::string monitorName,
    WindowMode mode,
    bool showOnFirstPresent,
    std::string_view applicationId
)
    : m_initWindowSize{windowSize}
    , m_isFullscreen{fullscreen}
    , m_monitorIndex{monitorIndex}
    , m_monitorName{std::move(monitorName)}
    , m_windowMode{mode}
    , m_showOnFirstPresent{showOnFirstPresent && mode == WindowMode::NORMAL && !fullscreen}
    , m_offscreenExtentPoints{windowSize} {
    setCallbackError(irglfwCallback_error);

    applyWindowModeInitHints(m_windowMode);
    int status = glfwInit();
    IR_ASSERT(status, "Failed to initalize glfw.");
    platformPrepareWindowMode(m_windowMode);
    if (IRPlatform::kIsWindows && !applicationId.empty()) {
        const std::string reported = platformApplyApplicationId(applicationId);
        if (reported.empty()) {
            IRE_LOG_WARN("The OS refused the application id '{}'", applicationId);
        } else {
            IRE_LOG_INFO("Application id: {}", reported);
        }
    }

    if (m_isFullscreen && m_windowMode != WindowMode::NORMAL) {
        IRE_LOG_WARN(
            "Window mode '{}' ignores config fullscreen = true; a fullscreen surface would "
            "take the whole screen it is meant to stay off. Using a {}x{} window.",
            windowModeName(m_windowMode),
            windowSize.x,
            windowSize.y
        );
        m_isFullscreen = false;
    }

    for (int i = 0; i < kNumWindowHints; ++i) {
        const auto &[hint, value] = getWindowHint(i);
        glfwWindowHint(hint, value);
    }
    applyWindowModeHints(m_windowMode);
    if (m_showOnFirstPresent) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }

    int numMonitors;
    GLFWmonitor **monitors = glfwGetMonitors(&numMonitors);
    for (int i = 0; i < numMonitors; i++) {
        m_monitors.push_back(monitors[i]);
    }
    logMonitors(m_monitors);

    GLFWmonitor *selectedMonitor =
        m_isFullscreen ? getPreferredMonitor(m_monitors, m_monitorIndex, m_monitorName) : nullptr;
    m_window = glfwCreateWindow(
        windowSize.x,
        windowSize.y,
        "IRREDEN GAME ENGINE",
        m_isFullscreen ? selectedMonitor : NULL, // Cant do this in debug mode with breakpoints
        NULL
    );

    IR_ASSERT(m_window != nullptr, "Failed to create window: glfwCreateWindow returned null");

    if constexpr (IRPlatform::kIsOpenGL) {
        glfwMakeContextCurrent(m_window);
    }

    setWindowMonitor();
    measureSurface();

    if constexpr (IRPlatform::kIsOpenGL) {
        glfwSwapInterval(0); // Remove for vsync?
    }

    setWindowUserPointer(this);
    setCallbackKey(irglfwCallback_key);
    setCallbackMouseButton(irglfwCallback_mouseButton);
    setCallbackScroll(irglfwCallback_scroll);
    setCallbackDrop(irglfwCallback_drop);
    m_pointerGestureMonitor = platformInstallPointerGestures(*this);
    platformApplyWindowMode(m_window, m_windowMode);

    g_irglfwWindow = this;
    IRE_LOG_INFO("Created IRGLFWWindow (window mode: {}).", windowModeName(m_windowMode));
}

IRGLFWWindow::~IRGLFWWindow() {
    platformRemovePointerGestures(m_pointerGestureMonitor);
    glfwDestroyWindow(m_window);
    IRE_LOG_INFO("Destroyed GLFW Window");

    glfwTerminate();
    IRE_LOG_INFO("Terminated GLFW");
    if (g_irglfwWindow == this) {
        g_irglfwWindow = nullptr;
    }
}

int IRGLFWWindow::shouldClose() {
    const bool requested = isCloseRequested();
    const bool accepted = m_closeGuard.accepts(requested);
    if (requested && !accepted)
        glfwSetWindowShouldClose(m_window, false);
    return accepted;
}

bool IRGLFWWindow::isCloseRequested() const {
    return glfwWindowShouldClose(m_window) != 0;
}

void IRGLFWWindow::setCloseGuard(std::function<bool()> guard) {
    m_closeGuard.set(std::move(guard));
}

void IRGLFWWindow::setShouldClose() {
    glfwSetWindowShouldClose(m_window, true);
}

WindowMode IRGLFWWindow::getWindowMode() const {
    return m_windowMode;
}

void IRGLFWWindow::setWindowMonitor() {
    if (m_windowMode != WindowMode::NORMAL) {
        // Creation already applied the size. Placing the window on the
        // preferred monitor is what parks it over the human's work; an
        // unattended launch keeps wherever the OS put it (or nowhere).
        return;
    }
    GLFWmonitor *monitor = getPreferredMonitor(m_monitors, m_monitorIndex, m_monitorName);
    if (monitor == nullptr) {
        IRE_LOG_WARN("No monitors detected, skipping monitor placement.");
        return;
    }

    if (m_isFullscreen) {
        const GLFWvidmode *mode = glfwGetVideoMode(monitor);
        IR_ASSERT(mode != nullptr, "Failed to get video mode for selected monitor.");
        glfwSetWindowMonitor(m_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        return;
    }

    int monitorX = 0;
    int monitorY = 0;
    glfwGetMonitorPos(monitor, &monitorX, &monitorY);
    glfwSetWindowPos(m_window, monitorX + 50, monitorY + 50);
    glfwSetWindowSize(m_window, m_initWindowSize.x, m_initWindowSize.y);
}

void IRGLFWWindow::measureSurface() {
    ivec2 osWindowSize{0};
    ivec2 osFramebufferSize{0};
    glfwGetWindowSize(m_window, &osWindowSize.x, &osWindowSize.y);
    glfwGetFramebufferSize(m_window, &osFramebufferSize.x, &osFramebufferSize.y);
    m_framebufferScale = measureFramebufferScale(osWindowSize, osFramebufferSize);

    // A fullscreen window replaces the request with the monitor's mode.
    const bool osClamped = !m_isFullscreen && (osWindowSize.x < m_initWindowSize.x ||
                                               osWindowSize.y < m_initWindowSize.y);
    if (!osClamped) {
        return;
    }
    if (m_windowMode == WindowMode::OFFSCREEN) {
        IRE_LOG_INFO(
            "The OS clamped the hidden window to {}x{}; the offscreen surface keeps the "
            "requested {}x{}.",
            osWindowSize.x,
            osWindowSize.y,
            m_initWindowSize.x,
            m_initWindowSize.y
        );
        return;
    }
    IRE_LOG_WARN(
        "Requested a {}x{} window but the OS gave {}x{}; the framebuffer and every capture "
        "are the smaller size. Use --window-mode offscreen for a capture at the requested "
        "size.",
        m_initWindowSize.x,
        m_initWindowSize.y,
        osWindowSize.x,
        osWindowSize.y
    );
}

void IRGLFWWindow::setWindowUserPointer(void *pointer) {
    glfwSetWindowUserPointer(m_window, pointer);
}

GLFWwindow *IRGLFWWindow::getRawWindow() const {
    return m_window;
}

void IRGLFWWindow::setWindowTitle(std::string_view title) {
    if (m_windowMode == WindowMode::OFFSCREEN) {
        return;
    }
    const std::string ownedTitle{title};
    glfwSetWindowTitle(m_window, ownedTitle.c_str());
}

void IRGLFWWindow::swapBuffers() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);
    if constexpr (IRPlatform::kIsOpenGL) {
        glfwSwapBuffers(m_window);
    }
    if (m_showOnFirstPresent) {
        // The GL back buffer or Cocoa loading layer must be ready before
        // the window manager exposes the client area.
        m_showOnFirstPresent = false;
        glfwShowWindow(m_window);
    }
}

void IRGLFWWindow::pollEvents() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);
    glfwPollEvents();
}

void IRGLFWWindow::getWindowSize(int &width, int &height) {
    if (m_windowMode == WindowMode::OFFSCREEN) {
        width = m_offscreenExtentPoints.x;
        height = m_offscreenExtentPoints.y;
        return;
    }
    glfwGetWindowSize(m_window, &width, &height);
}

void IRGLFWWindow::getFramebufferSize(int &width, int &height) {
    if (m_windowMode == WindowMode::OFFSCREEN) {
        const ivec2 size = framebufferSizeForExtent(m_offscreenExtentPoints, m_framebufferScale);
        width = size.x;
        height = size.y;
        return;
    }
    glfwGetFramebufferSize(m_window, &width, &height);
}

void IRGLFWWindow::setWindowSize(ivec2 sizePoints) {
    IR_ASSERT(
        sizePoints.x > 0 && sizePoints.y > 0,
        "Window size must be positive, got {}x{}",
        sizePoints.x,
        sizePoints.y
    );
    if (m_windowMode != WindowMode::OFFSCREEN) {
        glfwSetWindowSize(m_window, sizePoints.x, sizePoints.y);
        return;
    }
    m_offscreenExtentPoints = sizePoints;
    if (m_framebufferSizeCallback != nullptr) {
        const ivec2 size = framebufferSizeForExtent(m_offscreenExtentPoints, m_framebufferScale);
        m_framebufferSizeCallback(m_window, size.x, size.y);
    }
}

void IRGLFWWindow::getCursorPosition(double &posX, double &posY) {
    dvec2 live{0.0, 0.0};
    if (m_windowMode != WindowMode::OFFSCREEN) {
        glfwGetCursorPos(m_window, &live.x, &live.y);
    }
    const dvec2 reported = cursorPositionForMode(m_windowMode, live);
    posX = reported.x;
    posY = reported.y;
}

int IRGLFWWindow::getKeyStatus(int key) {
    return glfwGetKey(m_window, key);
}

GLFWgamepadstate IRGLFWWindow::getGamepadState(int gamepad) {
    GLFWgamepadstate state;
    IR_ASSERT(tryGetGamepadState(gamepad, state), "Error getting gamepad state!");
    return state;
}

bool IRGLFWWindow::tryGetGamepadState(int gamepad, GLFWgamepadstate &state) {
    return glfwGetGamepadState(gamepad, &state) == GLFW_TRUE;
}

void IRGLFWWindow::addKeyPressedToProcess(int key) {
    m_keysPressedToProcess.push(key);
}

void IRGLFWWindow::addKeyReleasedToProcess(int key) {
    m_keysReleasedToProcess.push(key);
}

void IRGLFWWindow::addScrollToProcess(double xoffset, double yoffset) {
    PointerGestureEvent event;
    event.scroll_ = {xoffset, yoffset};
    getCursorPosition(event.windowPoint_.x, event.windowPoint_.y);
    const auto down = [this](int left, int right) {
        return getKeyStatus(left) == GLFW_PRESS || getKeyStatus(right) == GLFW_PRESS;
    };
    event.modifiers_ =
        (down(GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT) ? GLFW_MOD_SHIFT : 0) |
        (down(GLFW_KEY_LEFT_CONTROL, GLFW_KEY_RIGHT_CONTROL) ? GLFW_MOD_CONTROL : 0) |
        (down(GLFW_KEY_LEFT_ALT, GLFW_KEY_RIGHT_ALT) ? GLFW_MOD_ALT : 0) |
        (down(GLFW_KEY_LEFT_SUPER, GLFW_KEY_RIGHT_SUPER) ? GLFW_MOD_SUPER : 0);
    addPointerGestureToProcess(event);
}

void IRGLFWWindow::addPointerGestureToProcess(const PointerGestureEvent &event) {
    m_pointerGesturesToProcess.push(event);
    if (event.kind_ == PointerGestureKind::SCROLL &&
        (event.scroll_.x != 0.0 || event.scroll_.y != 0.0))
        m_scrollsToProcess.push({event.scroll_.x, event.scroll_.y});
}

void IRGLFWWindow::addFileDropToProcess(std::vector<std::string> paths) {
    FileDropEvent event;
    event.paths_ = std::move(paths);
    getCursorPosition(event.windowPoint_.x, event.windowPoint_.y);
    m_fileDropsToProcess.push(std::move(event));
}

void IRGLFWWindow::addMouseButtonPressedToProcess(int button) {
    m_mouseButtonsPressedToProcess.push(button);
}
void IRGLFWWindow::addMouseButtonReleasedToProcess(int button) {
    m_mouseButtonsReleasedToProcess.push(button);
}

int IRGLFWWindow::joystickPresent(int joystick) {
    int res = glfwJoystickPresent(joystick);
    if (res != GLFW_TRUE) {
        IRE_LOG_INFO("Joystick {} not present", joystick);
        return GLFW_FALSE;
    }
    IRE_LOG_INFO("Joystick {} present", joystick);
    return GLFW_TRUE;
}

std::string IRGLFWWindow::getJoystickName(int joystick) {
    return glfwGetJoystickName(joystick);
}

bool IRGLFWWindow::joystickIsGamepad(int joystick) {
    return glfwJoystickIsGamepad(joystick);
}

void IRGLFWWindow::setCallbackError(GLFWerrorfun callbackFunction) {
    glfwSetErrorCallback(callbackFunction);
}

void IRGLFWWindow::setCallbackFramebufferSize(
    GLFWframebuffersizefun framebufferSizeCallbackFunction
) {
    m_framebufferSizeCallback = framebufferSizeCallbackFunction;
    if (m_windowMode != WindowMode::OFFSCREEN) {
        glfwSetFramebufferSizeCallback(m_window, framebufferSizeCallbackFunction);
    }
}

void IRGLFWWindow::setCallbackKey(GLFWkeyfun keyCallbackFunction) {
    glfwSetKeyCallback(m_window, keyCallbackFunction);
}
void IRGLFWWindow::setCallbackMouseButton(GLFWmousebuttonfun mouseButtonCallbackFunction) {
    glfwSetMouseButtonCallback(m_window, mouseButtonCallbackFunction);
}

void IRGLFWWindow::setCallbackScroll(GLFWscrollfun scrollCallbackFunction) {
    glfwSetScrollCallback(m_window, scrollCallbackFunction);
}

void IRGLFWWindow::setCallbackDrop(GLFWdropfun dropCallbackFunction) {
    glfwSetDropCallback(m_window, dropCallbackFunction);
}

void IRGLFWWindow::setWindowIcon(const GLFWimage *image) const {
    glfwSetWindowIcon(m_window, 1, image);
}

// callback functions

void irglfwCallback_error(int error, const char *msg) {
    IRE_LOG_ERROR("GLFW error {}: {}", error, msg);
}

void irglfwCallback_mouseButton(GLFWwindow *window, int button, int action, int mods) {
    IRGLFWWindow *irglfwWindow = static_cast<IRGLFWWindow *>(glfwGetWindowUserPointer(window));
    if (action == GLFW_PRESS) {
        irglfwWindow->addMouseButtonPressedToProcess(button);
        IRE_LOG_INFO("Mouse button {} pressed", button);
    }
    if (action == GLFW_RELEASE) {
        irglfwWindow->addMouseButtonReleasedToProcess(button);
        IRE_LOG_INFO("Mouse button {} released", button);
    }
}

void irglfwCallback_key(GLFWwindow *window, int key, int scancode, int action, int mods) {
    // get key press queues from user pointer
    IRGLFWWindow *irglfwWindow = static_cast<IRGLFWWindow *>(glfwGetWindowUserPointer(window));
    if (action == GLFW_PRESS) {
        // If entity creation and such was syncronous then
        // this wouldnt be much of a problem...
        irglfwWindow->addKeyPressedToProcess(key);
        IRE_LOG_INFO("Key {} pressed", key);
    }
    if (action == GLFW_RELEASE) {
        irglfwWindow->addKeyReleasedToProcess(key);
        IRE_LOG_INFO("Key {} released", key);
    }
}

void irglfwCallback_scroll(GLFWwindow *window, double xoffset, double yoffset) {
    IRGLFWWindow *irglfwWindow = static_cast<IRGLFWWindow *>(glfwGetWindowUserPointer(window));
    irglfwWindow->addScrollToProcess(xoffset, yoffset);
    IRE_LOG_INFO("Scroll: xoffset: {}, yoffset: {}", xoffset, yoffset);
}

void irglfwCallback_drop(GLFWwindow *window, int count, const char **paths) {
    if (count <= 0) {
        return;
    }
    IRGLFWWindow *irglfwWindow = static_cast<IRGLFWWindow *>(glfwGetWindowUserPointer(window));
    irglfwWindow->addFileDropToProcess(std::vector<std::string>(paths, paths + count));
    IRE_LOG_INFO("File drop: {} path(s)", count);
}

} // namespace IRWindow
