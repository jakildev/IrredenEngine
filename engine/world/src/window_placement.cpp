#include <irreden/asset/key_value_store.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/world/detail/window_placement.hpp>

#include <utility>

namespace IRWorld::detail {

namespace {

constexpr int kMaxStoredExtent = 32768;

int storedExtent(const IRAsset::KeyValueStore &store, const char *key, int minimum, int available) {
    const double value = store.getNumber(key, minimum);
    return value >= minimum && value <= kMaxStoredExtent
               ? IRMath::min(static_cast<int>(value), IRMath::max(minimum, available))
               : minimum;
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

PlacementRect GlfwPlacementWindow::workArea() const {
    PlacementRect area;
    glfwGetMonitorWorkarea(
        glfwGetPrimaryMonitor(),
        &area.position_.x,
        &area.position_.y,
        &area.size_.x,
        &area.size_.y
    );
    return area;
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

void WindowPlacement::install(PlacementWindow &window, IRMath::ivec2 minimumSize) {
    window.setMinimumSize(minimumSize);
    m_restoredSize = window.size();
    const auto saved = IRAsset::loadKeyValueStore(m_storePath.string());
    if (saved.ok()) {
        const PlacementRect area = window.workArea();
        const PlacementFrame frame = window.frame();
        const IRMath::ivec2 available = area.size_ - frame.topLeft_ - frame.bottomRight_;
        m_restoredSize = {
            storedExtent(saved.value_, "width", minimumSize.x, available.x),
            storedExtent(saved.value_, "height", minimumSize.y, available.y)
        };
        window.setSize(m_restoredSize);
        window.setPosition(
            {area.position_.x + (area.size_.x - m_restoredSize.x) / 2,
             area.position_.y + frame.topLeft_.y + (available.y - m_restoredSize.y) / 2}
        );
        if (saved.value_.getBool("maximized", false)) {
            window.maximize();
        }
    }
    observe(window);
}

void WindowPlacement::observe(const PlacementWindow &window) {
    if (window.minimized()) {
        return;
    }
    m_maximized = window.maximized();
    if (!m_maximized) {
        m_restoredSize = window.size();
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
    store.set("width", static_cast<double>(m_restoredSize.x));
    store.set("height", static_cast<double>(m_restoredSize.y));
    store.set("maximized", m_maximized);
    if (!IRAsset::saveKeyValueStore(m_storePath.string(), store).ok()) {
        IRE_LOG_WARN("Could not save desktop window size");
    }
}

} // namespace IRWorld::detail
