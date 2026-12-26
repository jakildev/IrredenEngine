#ifndef IR_WORLD_DETAIL_WINDOW_PLACEMENT_H
#define IR_WORLD_DETAIL_WINDOW_PLACEMENT_H

#include <irreden/ir_math.hpp>
#include <irreden/window/ir_glfw_window.hpp>

#include <filesystem>
#include <vector>

namespace IRAsset {
class KeyValueStore;
}

namespace IRWorld::detail {

/// A rectangle in window points.
struct PlacementRect {
    IRMath::ivec2 position_{0};
    IRMath::ivec2 size_{0};
};

/// The window manager's decoration around the client area, in window points.
struct PlacementFrame {
    IRMath::ivec2 topLeft_{0};
    IRMath::ivec2 bottomRight_{0};
};

/// A connected monitor, in the virtual desktop's window points.
struct PlacementMonitor {
    PlacementRect bounds_;
    PlacementRect workArea_;
};

/// The window operations placement needs. Sizes are client window points;
/// positions are the client area's top-left in the virtual desktop.
class PlacementWindow {
  public:
    virtual ~PlacementWindow() = default;
    virtual bool minimized() const = 0;
    virtual bool maximized() const = 0;
    virtual IRMath::ivec2 size() const = 0;
    /// Whether the window system lets a client read and set its own position.
    /// When false, `position` and `setPosition` must not be called.
    virtual bool canPlace() const = 0;
    virtual IRMath::ivec2 position() const = 0;
    virtual std::vector<PlacementMonitor> monitors() const = 0;
    /// The primary monitor's work area.
    virtual PlacementRect workArea() const = 0;
    virtual PlacementFrame frame() const = 0;
    virtual void setMinimumSize(IRMath::ivec2 size) = 0;
    virtual void setSize(IRMath::ivec2 size) = 0;
    virtual void setPosition(IRMath::ivec2 position) = 0;
    virtual void maximize() = 0;
};

/// `PlacementWindow` over the engine window, which must outlive this.
class GlfwPlacementWindow final : public PlacementWindow {
  public:
    explicit GlfwPlacementWindow(IRWindow::IRGLFWWindow &window);
    bool minimized() const override;
    bool maximized() const override;
    IRMath::ivec2 size() const override;
    bool canPlace() const override;
    IRMath::ivec2 position() const override;
    std::vector<PlacementMonitor> monitors() const override;
    PlacementRect workArea() const override;
    PlacementFrame frame() const override;
    void setMinimumSize(IRMath::ivec2 size) override;
    void setSize(IRMath::ivec2 size) override;
    void setPosition(IRMath::ivec2 position) override;
    void maximize() override;

  private:
    IRWindow::IRGLFWWindow &m_window;
};

/// What decides whether a run keeps its window placement. The defaults
/// describe an interactive desktop run.
struct PlacementRun {
    bool desktopWindow_ = true;
    bool failedBeforeFirstFrame_ = false;
    bool capture_ = false;
    bool exitAfterFrames_ = false;
    IRWindow::WindowMode windowMode_ = IRWindow::WindowMode::NORMAL;
    bool fullscreen_ = false;

    bool interactiveDesktop() const;
};

/// How the main loop ended.
struct PlacementOutcome {
    bool leaseLost_ = false;
    bool verdictFailed_ = false;
};

/// Restores and stores a desktop window's client rectangle, maximized state
/// and monitor. The stored rectangle is always the restored one, never the
/// maximized one. A monitor is identified by its origin in the virtual desktop.
class WindowPlacement {
  public:
    explicit WindowPlacement(std::filesystem::path storePath);

    /// Applies @p minimumSize and the stored placement. A position whose title
    /// bar no connected monitor shows is replaced by the centre of the primary
    /// monitor's work area. A missing store leaves size and position alone.
    /// Returns false, having read and changed nothing, for a @p run that keeps
    /// no placement.
    bool install(PlacementWindow &window, IRMath::ivec2 minimumSize, const PlacementRun &run);
    /// Records the current state. A minimized window keeps the last one.
    void observe(const PlacementWindow &window);
    /// Writes the store when the run and its outcome allow it.
    void saveAtExit(
        const PlacementWindow &window, const PlacementRun &run, const PlacementOutcome &outcome
    );

  private:
    void restore(
        PlacementWindow &window, IRMath::ivec2 minimumSize, const IRAsset::KeyValueStore &saved
    );

    std::filesystem::path m_storePath;
    PlacementRect m_restored;
    // The last rectangle that was not minimized, maximized ones included.
    PlacementRect m_shown;
    bool m_maximized = false;
};

} // namespace IRWorld::detail

#endif /* IR_WORLD_DETAIL_WINDOW_PLACEMENT_H */
