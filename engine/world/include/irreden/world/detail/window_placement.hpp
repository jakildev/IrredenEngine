#ifndef IR_WORLD_DETAIL_WINDOW_PLACEMENT_H
#define IR_WORLD_DETAIL_WINDOW_PLACEMENT_H

#include <irreden/ir_math.hpp>
#include <irreden/window/ir_glfw_window.hpp>

#include <filesystem>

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

/// The window operations placement needs. All sizes are client window points.
class PlacementWindow {
  public:
    virtual ~PlacementWindow() = default;
    virtual bool minimized() const = 0;
    virtual bool maximized() const = 0;
    virtual IRMath::ivec2 size() const = 0;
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

/// Restores and stores a desktop window's client size and maximized state.
/// The stored size is always the restored one, never the maximized one.
class WindowPlacement {
  public:
    explicit WindowPlacement(std::filesystem::path storePath);

    /// Applies @p minimumSize and the stored placement, centred on the primary
    /// monitor's work area. A missing store leaves size and position alone.
    void install(PlacementWindow &window, IRMath::ivec2 minimumSize);
    /// Records the current state. A minimized window keeps the last one.
    void observe(const PlacementWindow &window);
    /// Writes the store when the run and its outcome allow it.
    void saveAtExit(
        const PlacementWindow &window, const PlacementRun &run, const PlacementOutcome &outcome
    );

  private:
    std::filesystem::path m_storePath;
    IRMath::ivec2 m_restoredSize{0};
    bool m_maximized = false;
};

} // namespace IRWorld::detail

#endif /* IR_WORLD_DETAIL_WINDOW_PLACEMENT_H */
