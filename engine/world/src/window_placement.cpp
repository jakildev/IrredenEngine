#include <irreden/asset/key_value_store.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/world/detail/window_placement.hpp>

#include <limits>
#include <optional>
#include <utility>

namespace IRWorld::detail {

namespace {

using IRMath::ivec2;

constexpr int kMaxStoredExtent = 32768;
constexpr int kMinimumTitleBarWidth = 100;

int storedExtent(const IRAsset::KeyValueStore &store, const char *key, int minimum) {
    const double value = store.getNumber(key, minimum);
    return value >= minimum && value <= kMaxStoredExtent ? static_cast<int>(value) : minimum;
}

std::optional<ivec2>
storedPoint(const IRAsset::KeyValueStore &store, const char *xKey, const char *yKey) {
    constexpr double kAbsent = std::numeric_limits<double>::infinity();
    const double x = store.getNumber(xKey, kAbsent);
    const double y = store.getNumber(yKey, kAbsent);
    const auto inRange = [](double value) {
        return value >= -kMaxStoredExtent && value <= kMaxStoredExtent;
    };
    if (!inRange(x) || !inRange(y)) {
        return std::nullopt;
    }
    return ivec2{static_cast<int>(x), static_cast<int>(y)};
}

ivec2 overlap(const PlacementRect &a, const PlacementRect &b) {
    const ivec2 low = IRMath::max(a.position_, b.position_);
    const ivec2 high = IRMath::min(a.position_ + a.size_, b.position_ + b.size_);
    return IRMath::max(high - low, ivec2{0});
}

// The band between the frame's top edge and the client area. A frame without a
// top leaves the client's first row to stand for it.
PlacementRect titleBar(const PlacementRect &client, const PlacementFrame &frame) {
    return {
        {client.position_.x, client.position_.y - frame.topLeft_.y},
        {client.size_.x, IRMath::max(frame.topLeft_.y, 1)}
    };
}

// The monitor whose work area shows most of @p bar, or null when none shows
// enough of it to reach and drag.
const PlacementMonitor *
monitorShowing(const std::vector<PlacementMonitor> &monitors, const PlacementRect &bar) {
    const PlacementMonitor *best = nullptr;
    int bestArea = 0;
    for (const PlacementMonitor &monitor : monitors) {
        const ivec2 shown = overlap(bar, monitor.workArea_);
        const bool reachable = shown.x >= IRMath::min(kMinimumTitleBarWidth, bar.size_.x) &&
                               2 * shown.y >= bar.size_.y;
        if (reachable && shown.x * shown.y > bestArea) {
            best = &monitor;
            bestArea = shown.x * shown.y;
        }
    }
    return best;
}

const PlacementMonitor *
monitorAt(const std::vector<PlacementMonitor> &monitors, std::optional<ivec2> origin) {
    for (const PlacementMonitor &monitor : monitors) {
        if (origin == monitor.bounds_.position_) {
            return &monitor;
        }
    }
    return nullptr;
}

const PlacementMonitor *
monitorHolding(const std::vector<PlacementMonitor> &monitors, const PlacementRect &window) {
    const PlacementMonitor *best = nullptr;
    int bestArea = 0;
    for (const PlacementMonitor &monitor : monitors) {
        const ivec2 held = overlap(window, monitor.bounds_);
        if (held.x * held.y > bestArea) {
            best = &monitor;
            bestArea = held.x * held.y;
        }
    }
    return best;
}

PlacementRect monitorWorkArea(GLFWmonitor *monitor) {
    PlacementRect area;
    glfwGetMonitorWorkarea(
        monitor,
        &area.position_.x,
        &area.position_.y,
        &area.size_.x,
        &area.size_.y
    );
    return area;
}

PlacementRect currentRect(const PlacementWindow &window) {
    return {window.canPlace() ? window.position() : ivec2{0}, window.size()};
}

} // namespace

GlfwPlacementWindow::GlfwPlacementWindow(IRWindow::IRGLFWWindow &window)
    : m_window{window} {}

bool GlfwPlacementWindow::minimized() const {
    return glfwGetWindowAttrib(m_window.getRawWindow(), GLFW_ICONIFIED) != 0;
}

bool GlfwPlacementWindow::maximized() const {
    return glfwGetWindowAttrib(m_window.getRawWindow(), GLFW_MAXIMIZED) != 0;
}

IRMath::ivec2 GlfwPlacementWindow::size() const {
    IRMath::ivec2 size{0};
    m_window.getWindowSize(size.x, size.y);
    return size;
}

bool GlfwPlacementWindow::canPlace() const {
    return glfwGetPlatform() != GLFW_PLATFORM_WAYLAND;
}

IRMath::ivec2 GlfwPlacementWindow::position() const {
    IRMath::ivec2 position{0};
    glfwGetWindowPos(m_window.getRawWindow(), &position.x, &position.y);
    return position;
}

std::vector<PlacementMonitor> GlfwPlacementWindow::monitors() const {
    int count = 0;
    GLFWmonitor **connected = glfwGetMonitors(&count);
    std::vector<PlacementMonitor> monitors;
    monitors.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const GLFWvidmode *mode = glfwGetVideoMode(connected[i]);
        if (mode == nullptr) {
            continue;
        }
        PlacementMonitor monitor{.workArea_ = monitorWorkArea(connected[i])};
        glfwGetMonitorPos(connected[i], &monitor.bounds_.position_.x, &monitor.bounds_.position_.y);
        monitor.bounds_.size_ = {mode->width, mode->height};
        monitors.push_back(monitor);
    }
    return monitors;
}

PlacementRect GlfwPlacementWindow::workArea() const {
    return monitorWorkArea(glfwGetPrimaryMonitor());
}

PlacementFrame GlfwPlacementWindow::frame() const {
    PlacementFrame frame;
    glfwGetWindowFrameSize(
        m_window.getRawWindow(),
        &frame.topLeft_.x,
        &frame.topLeft_.y,
        &frame.bottomRight_.x,
        &frame.bottomRight_.y
    );
    return frame;
}

void GlfwPlacementWindow::setMinimumSize(IRMath::ivec2 size) {
    glfwSetWindowSizeLimits(
        m_window.getRawWindow(),
        size.x,
        size.y,
        GLFW_DONT_CARE,
        GLFW_DONT_CARE
    );
}

void GlfwPlacementWindow::setSize(IRMath::ivec2 size) {
    m_window.setWindowSize(size);
}

void GlfwPlacementWindow::setPosition(IRMath::ivec2 position) {
    glfwSetWindowPos(m_window.getRawWindow(), position.x, position.y);
}

void GlfwPlacementWindow::maximize() {
    glfwMaximizeWindow(m_window.getRawWindow());
}

bool PlacementRun::interactiveDesktop() const {
    return desktopWindow_ && !failedBeforeFirstFrame_ && !capture_ && !exitAfterFrames_ &&
           windowMode_ == IRWindow::WindowMode::NORMAL && !fullscreen_;
}

WindowPlacement::WindowPlacement(std::filesystem::path storePath)
    : m_storePath{std::move(storePath)} {}

bool WindowPlacement::install(
    PlacementWindow &window, IRMath::ivec2 minimumSize, const PlacementRun &run
) {
    if (!run.interactiveDesktop()) {
        return false;
    }
    window.setMinimumSize(minimumSize);
    m_restored = currentRect(window);
    m_shown = m_restored;
    const auto saved = IRAsset::loadKeyValueStore(m_storePath.string());
    if (saved.ok()) {
        restore(window, minimumSize, saved.value_);
    }
    observe(window);
    return true;
}

void WindowPlacement::restore(
    PlacementWindow &window, IRMath::ivec2 minimumSize, const IRAsset::KeyValueStore &saved
) {
    const bool canPlace = window.canPlace();
    const PlacementFrame frame = window.frame();
    const auto monitors = canPlace ? window.monitors() : std::vector<PlacementMonitor>{};
    const ivec2 storedSize{
        storedExtent(saved, "width", minimumSize.x),
        storedExtent(saved, "height", minimumSize.y)
    };
    const auto position = storedPoint(saved, "x", "y");
    const bool maximized = saved.getBool("maximized", false);

    const PlacementMonitor *target =
        position ? monitorShowing(monitors, titleBar({*position, storedSize}, frame)) : nullptr;
    const PlacementMonitor *maximizeOn =
        maximized ? monitorAt(monitors, storedPoint(saved, "monitor_x", "monitor_y")) : nullptr;
    // A window maximizes on the monitor it is on, so one whose restored
    // rectangle is elsewhere moves to the stored monitor first.
    const bool moveToMaximize = maximizeOn != nullptr && maximizeOn != target;
    const PlacementMonitor *monitor = moveToMaximize ? maximizeOn : target;
    const PlacementRect area = monitor != nullptr ? monitor->workArea_ : window.workArea();
    const ivec2 available = area.size_ - frame.topLeft_ - frame.bottomRight_;

    const ivec2 size = IRMath::min(storedSize, IRMath::max(minimumSize, available));
    window.setSize(size);
    m_restored.size_ = size;
    if (canPlace) {
        if (target != nullptr && !moveToMaximize) {
            const ivec2 corner = area.position_ + frame.topLeft_;
            m_restored.position_ = {
                size.x == storedSize.x ? position->x : corner.x,
                size.y == storedSize.y ? position->y : corner.y
            };
        } else {
            // A minimum taller than the work area must not push the title bar
            // above it.
            m_restored.position_ = {
                area.position_.x + (area.size_.x - size.x) / 2,
                area.position_.y + frame.topLeft_.y + IRMath::max(available.y - size.y, 0) / 2
            };
        }
        window.setPosition(m_restored.position_);
    }
    if (maximized) {
        window.maximize();
    }
}

void WindowPlacement::observe(const PlacementWindow &window) {
    if (window.minimized()) {
        return;
    }
    m_maximized = window.maximized();
    m_shown = currentRect(window);
    if (!m_maximized) {
        m_restored = m_shown;
    }
}

void WindowPlacement::saveAtExit(
    const PlacementWindow &window, const PlacementRun &run, const PlacementOutcome &outcome
) {
    if (!run.interactiveDesktop() || outcome.leaseLost_ || outcome.verdictFailed_) {
        return;
    }
    observe(window);
    IRAsset::KeyValueStore store;
    store.set("width", static_cast<double>(m_restored.size_.x));
    store.set("height", static_cast<double>(m_restored.size_.y));
    store.set("maximized", m_maximized);
    if (window.canPlace()) {
        store.set("x", static_cast<double>(m_restored.position_.x));
        store.set("y", static_cast<double>(m_restored.position_.y));
        const auto monitors = window.monitors();
        if (const PlacementMonitor *monitor = monitorHolding(monitors, m_shown)) {
            store.set("monitor_x", static_cast<double>(monitor->bounds_.position_.x));
            store.set("monitor_y", static_cast<double>(monitor->bounds_.position_.y));
        }
    }
    if (!IRAsset::saveKeyValueStore(m_storePath.string(), store).ok()) {
        IRE_LOG_WARN("Could not save the desktop window placement");
    }
}

} // namespace IRWorld::detail
