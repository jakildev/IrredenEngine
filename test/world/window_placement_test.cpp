#include <gtest/gtest.h>

#include <irreden/asset/key_value_store.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/world/detail/window_placement.hpp>

#include "../common/scoped_temp_dir.hpp"

#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using IRMath::ivec2;
using IRWindow::WindowMode;
using IRWorld::detail::GlfwPlacementWindow;
using IRWorld::detail::PlacementFrame;
using IRWorld::detail::PlacementMonitor;
using IRWorld::detail::PlacementOutcome;
using IRWorld::detail::PlacementRect;
using IRWorld::detail::PlacementRun;
using IRWorld::detail::PlacementWindow;
using IRWorld::detail::WindowPlacement;

constexpr ivec2 kInitialSize{1280, 720};
constexpr ivec2 kMinimumSize{1000, 640};
constexpr ivec2 kInitialPosition{150, 90};

constexpr PlacementFrame kFrame{ivec2{8, 30}, ivec2{8, 10}};
constexpr PlacementMonitor kPrimary{
    {ivec2{0, 0}, ivec2{2020, 1080}}, {ivec2{100, 40}, ivec2{1920, 1000}}
};
constexpr PlacementMonitor kRight{
    {ivec2{2020, 0}, ivec2{1600, 900}}, {ivec2{2020, 40}, ivec2{1600, 860}}
};
constexpr PlacementMonitor kLeft{
    {ivec2{-1920, -200}, ivec2{1920, 1080}}, {ivec2{-1920, -160}, ivec2{1920, 1040}}
};

ivec2 centredOn(const PlacementMonitor &monitor, ivec2 size) {
    const PlacementRect &area = monitor.workArea_;
    const ivec2 available = area.size_ - kFrame.topLeft_ - kFrame.bottomRight_;
    return {
        area.position_.x + (area.size_.x - size.x) / 2,
        area.position_.y + kFrame.topLeft_.y + (available.y - size.y) / 2
    };
}

// The first monitor is the primary one.
class FakeWindow final : public PlacementWindow {
  public:
    explicit FakeWindow(std::vector<PlacementMonitor> monitors = {kPrimary})
        : monitors_{std::move(monitors)} {}

    bool minimized() const override {
        return minimized_;
    }
    bool maximized() const override {
        return maximizedOn_.has_value();
    }
    ivec2 size() const override {
        return maximizedOn_ ? maximizedOn_->workArea_.size_ : size_;
    }
    bool canPlace() const override {
        return canPlace_;
    }
    ivec2 position() const override {
        EXPECT_TRUE(canPlace_);
        return maximizedOn_ ? maximizedOn_->workArea_.position_ : position_;
    }
    std::vector<PlacementMonitor> monitors() const override {
        return monitors_;
    }
    PlacementRect workArea() const override {
        return monitors_.front().workArea_;
    }
    PlacementFrame frame() const override {
        return frame_;
    }
    void setMinimumSize(ivec2 size) override {
        minimumSize_ = size;
        ++changes_;
    }
    void setSize(ivec2 size) override {
        size_ = size;
        ++resizes_;
        ++changes_;
    }
    void setPosition(ivec2 position) override {
        EXPECT_TRUE(canPlace_);
        position_ = position;
        ++moves_;
        ++changes_;
    }
    // Maximizes on the monitor under the window's centre, as a window system
    // does.
    void maximize() override {
        const ivec2 centre = position_ + size_ / 2;
        maximizedOn_ = monitors_.front();
        for (const PlacementMonitor &monitor : monitors_) {
            const ivec2 offset = centre - monitor.bounds_.position_;
            if (offset.x >= 0 && offset.y >= 0 && offset.x < monitor.bounds_.size_.x &&
                offset.y < monitor.bounds_.size_.y) {
                maximizedOn_ = monitor;
            }
        }
        ++changes_;
    }

    std::vector<PlacementMonitor> monitors_;
    bool minimized_ = false;
    bool canPlace_ = true;
    std::optional<PlacementMonitor> maximizedOn_;
    ivec2 size_ = kInitialSize;
    ivec2 position_ = kInitialPosition;
    int resizes_ = 0;
    int moves_ = 0;
    int changes_ = 0;
    ivec2 minimumSize_{0};
    PlacementFrame frame_ = kFrame;
};

class WindowPlacementTest : public ::testing::Test {
  protected:
    void store(IRAsset::Value width, IRAsset::Value height, bool maximized = false) {
        storeWith(std::move(width), std::move(height), maximized, {});
    }

    void storeAt(ivec2 size, ivec2 position, bool maximized = false) {
        storeWith(
            static_cast<double>(size.x),
            static_cast<double>(size.y),
            maximized,
            {{"x", static_cast<double>(position.x)}, {"y", static_cast<double>(position.y)}}
        );
    }

    void storeMaximizedOn(ivec2 size, ivec2 position, ivec2 monitorOrigin) {
        storeWith(
            static_cast<double>(size.x),
            static_cast<double>(size.y),
            true,
            {{"x", static_cast<double>(position.x)},
             {"y", static_cast<double>(position.y)},
             {"monitor_x", static_cast<double>(monitorOrigin.x)},
             {"monitor_y", static_cast<double>(monitorOrigin.y)}}
        );
    }

    void storeWith(
        IRAsset::Value width,
        IRAsset::Value height,
        bool maximized,
        const std::vector<std::pair<std::string, IRAsset::Value>> &extra
    ) {
        IRAsset::KeyValueStore values;
        values.set("width", std::move(width));
        values.set("height", std::move(height));
        values.set("maximized", maximized);
        for (const auto &[key, value] : extra) {
            values.set(key, value);
        }
        ASSERT_TRUE(IRAsset::saveKeyValueStore(path_.string(), values).ok());
    }

    void install(WindowPlacement &placement, FakeWindow &window) const {
        EXPECT_TRUE(placement.install(window, kMinimumSize, PlacementRun{}));
    }

    FakeWindow installed(std::vector<PlacementMonitor> monitors = {kPrimary}) const {
        FakeWindow window{std::move(monitors)};
        WindowPlacement placement{path_};
        install(placement, window);
        return window;
    }

    void expectStored(ivec2 size, bool maximized, std::size_t keys = 7) const {
        const auto stored = IRAsset::loadKeyValueStore(path_.string());
        ASSERT_TRUE(stored.ok());
        EXPECT_EQ(stored.value_.size(), keys);
        EXPECT_EQ(stored.value_.getNumber("width"), size.x);
        EXPECT_EQ(stored.value_.getNumber("height"), size.y);
        ASSERT_TRUE(stored.value_.has("maximized"));
        EXPECT_EQ(stored.value_.getBool("maximized", !maximized), maximized);
    }

    void expectStoredPoint(const char *xKey, const char *yKey, ivec2 point) const {
        const auto stored = IRAsset::loadKeyValueStore(path_.string());
        ASSERT_TRUE(stored.ok());
        ASSERT_TRUE(stored.value_.has(xKey));
        ASSERT_TRUE(stored.value_.has(yKey));
        EXPECT_EQ(ivec2(stored.value_.getNumber(xKey), stored.value_.getNumber(yKey)), point);
    }

    IRTest::ScopedTempDir directory_{"window-placement"};
    std::filesystem::path path_ = directory_ / "save_files/desktop_window.irkv";
};

TEST_F(WindowPlacementTest, PositionOnTheSecondMonitorRoundTrips) {
    storeAt({1200, 700}, {2100, 120});
    FakeWindow window{{kPrimary, kRight}};
    WindowPlacement placement{path_};
    install(placement, window);
    EXPECT_EQ(window.position_, ivec2(2100, 120));
    EXPECT_EQ(window.size_, ivec2(1200, 700));

    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored({1200, 700}, false);
    expectStoredPoint("x", "y", {2100, 120});
    expectStoredPoint("monitor_x", "monitor_y", kRight.bounds_.position_);
}

TEST_F(WindowPlacementTest, MaximizedSaveKeepsTheMovedRectangle) {
    FakeWindow window;
    WindowPlacement placement{path_};
    install(placement, window);
    window.size_ = {1400, 800};
    window.position_ = {333, 111};
    placement.observe(window);
    window.maximize();
    placement.observe(window);
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, true);
    expectStoredPoint("x", "y", {333, 111});
}

TEST_F(WindowPlacementTest, MaximizedOnAnotherMonitorStoresThatMonitor) {
    storeAt({1200, 700}, {300, 120});
    FakeWindow window{{kPrimary, kRight}};
    WindowPlacement placement{path_};
    install(placement, window);
    window.maximizedOn_ = kRight;
    placement.observe(window);
    // Minimizing afterwards loses neither the rectangle nor the monitor.
    window.minimized_ = true;
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored({1200, 700}, true);
    expectStoredPoint("x", "y", {300, 120});
    expectStoredPoint("monitor_x", "monitor_y", kRight.bounds_.position_);
}

TEST_F(WindowPlacementTest, WindowOutsideEveryMonitorStoresNoMonitor) {
    FakeWindow window;
    WindowPlacement placement{path_};
    install(placement, window);
    window.position_ = {9000, 9000};
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored(kInitialSize, false, 5);
    expectStoredPoint("x", "y", {9000, 9000});
}

TEST_F(WindowPlacementTest, RestoredWindowIsAlwaysReachable) {
    struct Row {
        const char *name_;
        std::vector<PlacementMonitor> monitors_;
        ivec2 storedSize_;
        ivec2 storedPosition_;
        ivec2 size_;
        ivec2 position_;
    };
    constexpr ivec2 kSize{1200, 700};
    constexpr int kAreaLeft = kPrimary.workArea_.position_.x;
    constexpr int kAreaTop = kPrimary.workArea_.position_.y;
    constexpr int kAreaBottom = kAreaTop + kPrimary.workArea_.size_.y;
    const ivec2 centred = centredOn(kPrimary, kSize);
    const std::vector<Row> rows{
        {"inside the work area", {kPrimary}, kSize, {300, 120}, kSize, {300, 120}},
        {"monitor gone", {kPrimary}, kSize, {2100, 120}, kSize, centred},
        {"monitor still there", {kPrimary, kRight}, kSize, {2100, 120}, kSize, {2100, 120}},
        {"100 points of title bar",
         {kPrimary},
         kSize,
         {kAreaLeft + 100 - kSize.x, 120},
         kSize,
         {kAreaLeft + 100 - kSize.x, 120}},
        {"99 points of title bar",
         {kPrimary},
         kSize,
         {kAreaLeft + 99 - kSize.x, 120},
         kSize,
         centred},
        {"half the title bar's height",
         {kPrimary},
         kSize,
         {300, kAreaTop + 15},
         kSize,
         {300, kAreaTop + 15}},
        {"title bar above the work area", {kPrimary}, kSize, {300, kAreaTop + 14}, kSize, centred},
        {"title bar below the work area",
         {kPrimary},
         kSize,
         {300, kAreaBottom + 30},
         kSize,
         centred},
        {"monitor at negative coordinates",
         {kPrimary, kLeft},
         kSize,
         {-1500, -90},
         kSize,
         {-1500, -90}},
        {"oversized for the second monitor",
         {kPrimary, kRight},
         {1800, 900},
         {2100, 120},
         {1600 - 16, 860 - 40},
         {2020 + 8, 40 + 30}},
        {"too wide only", {kPrimary, kRight}, {1800, 700}, {2100, 120}, {1584, 700}, {2028, 120}},
    };
    for (const Row &row : rows) {
        SCOPED_TRACE(row.name_);
        storeAt(row.storedSize_, row.storedPosition_);
        const FakeWindow window = installed(row.monitors_);
        EXPECT_EQ(window.size_, row.size_);
        EXPECT_EQ(window.position_, row.position_);
    }
}

TEST_F(WindowPlacementTest, FramelessWindowIsReachedByItsFirstRow) {
    for (const bool shown : {true, false}) {
        SCOPED_TRACE(shown);
        const ivec2 position{300, kPrimary.workArea_.position_.y - (shown ? 0 : 1)};
        storeAt({1200, 700}, position);
        FakeWindow window;
        window.frame_ = PlacementFrame{};
        WindowPlacement placement{path_};
        install(placement, window);
        EXPECT_EQ(window.position_ == position, shown);
    }
}

TEST_F(WindowPlacementTest, MinimumTallerThanTheWorkAreaKeepsTheTitleBarInside) {
    constexpr PlacementMonitor kShort{
        {ivec2{0, 0}, ivec2{1600, 600}},
        {ivec2{0, 40}, ivec2{1600, 560}}
    };
    store(1200.0, 700.0);
    const FakeWindow window = installed({kShort});
    EXPECT_EQ(window.size_, ivec2(1200, kMinimumSize.y));
    EXPECT_EQ(window.position_.y, 40 + kFrame.topLeft_.y);
}

TEST_F(WindowPlacementTest, MaximizedWindowReturnsToItsMonitor) {
    struct Row {
        const char *name_;
        std::vector<PlacementMonitor> monitors_;
        ivec2 storedSize_;
        ivec2 storedPosition_;
        ivec2 monitorOrigin_;
        ivec2 size_;
        ivec2 position_;
        ivec2 maximizedOn_;
    };
    constexpr ivec2 kSize{1200, 700};
    constexpr ivec2 kGone{5000, 0};
    const ivec2 primary = kPrimary.bounds_.position_;
    const ivec2 right = kRight.bounds_.position_;
    const std::vector<PlacementMonitor> both{kPrimary, kRight};
    const std::vector<Row> rows{
        {"restored on its monitor", both, kSize, {2100, 120}, right, kSize, {2100, 120}, right},
        {"restored on another",
         both,
         kSize,
         {300, 120},
         right,
         kSize,
         centredOn(kRight, kSize),
         right},
        {"position unusable",
         both,
         kSize,
         {9000, 9000},
         right,
         kSize,
         centredOn(kRight, kSize),
         right},
        {"stored monitor smaller than the size",
         both,
         {1800, 900},
         {150, 80},
         right,
         {1584, 820},
         centredOn(kRight, {1584, 820}),
         right},
        {"only the position's monitor left",
         both,
         kSize,
         {2100, 120},
         kGone,
         kSize,
         {2100, 120},
         right},
        {"neither monitor left",
         {kPrimary},
         kSize,
         {2100, 120},
         right,
         kSize,
         centredOn(kPrimary, kSize),
         primary},
    };
    for (const Row &row : rows) {
        SCOPED_TRACE(row.name_);
        storeMaximizedOn(row.storedSize_, row.storedPosition_, row.monitorOrigin_);
        const FakeWindow window = installed(row.monitors_);
        EXPECT_EQ(window.size_, row.size_);
        EXPECT_EQ(window.position_, row.position_);
        ASSERT_TRUE(window.maximizedOn_.has_value());
        EXPECT_EQ(window.maximizedOn_->bounds_.position_, row.maximizedOn_);
    }
}

TEST_F(WindowPlacementTest, UnusableCoordinatesCentreTheWindow) {
    const std::vector<std::optional<IRAsset::Value>> unusable{
        std::nullopt,
        std::string{"300"},
        32769.0,
        -32769.0,
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::quiet_NaN()
    };
    for (std::size_t i = 0; i < unusable.size(); ++i) {
        for (const char *key : {"x", "y"}) {
            SCOPED_TRACE(std::string{key} + " " + std::to_string(i));
            std::vector<std::pair<std::string, IRAsset::Value>> extra{
                {std::string{key} == "x" ? "y" : "x", 200.0}
            };
            if (unusable[i]) {
                extra.emplace_back(key, *unusable[i]);
            }
            storeWith(1200.0, 700.0, false, extra);
            const FakeWindow window = installed();
            EXPECT_EQ(window.size_, ivec2(1200, 700));
            EXPECT_EQ(window.position_, centredOn(kPrimary, {1200, 700}));
        }
    }
}

TEST_F(WindowPlacementTest, WindowSystemWithoutPlacementKeepsTheSizeOnly) {
    storeMaximizedOn({1200, 700}, {300, 120}, kPrimary.bounds_.position_);
    FakeWindow window;
    window.canPlace_ = false;
    WindowPlacement placement{path_};
    install(placement, window);
    EXPECT_EQ(window.size_, ivec2(1200, 700));
    EXPECT_TRUE(window.maximized());
    EXPECT_EQ(window.moves_, 0);
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored({1200, 700}, true, 3);
}

TEST_F(WindowPlacementTest, SizeRoundTripsThroughTheStore) {
    FakeWindow first;
    WindowPlacement writer{path_};
    install(writer, first);
    first.size_ = {1451, 789};
    writer.saveAtExit(first, PlacementRun{}, PlacementOutcome{});
    expectStored({1451, 789}, false);

    const FakeWindow second = installed();
    EXPECT_EQ(second.size_, ivec2(1451, 789));
    EXPECT_FALSE(second.maximized());
    EXPECT_EQ(second.minimumSize_, kMinimumSize);
    EXPECT_EQ(second.position_, kInitialPosition);
}

TEST_F(WindowPlacementTest, MaximizedStateRoundTripsWithTheRestoredSize) {
    FakeWindow first;
    WindowPlacement writer{path_};
    install(writer, first);
    first.size_ = {1400, 800};
    writer.observe(first);
    first.maximize();
    writer.observe(first);
    writer.saveAtExit(first, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, true);

    FakeWindow second;
    WindowPlacement reader{path_};
    install(reader, second);
    EXPECT_TRUE(second.maximized());
    EXPECT_EQ(second.size_, ivec2(1400, 800));
    reader.saveAtExit(second, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, true);
}

TEST_F(WindowPlacementTest, MinimizedWindowKeepsTheLastState) {
    FakeWindow window;
    WindowPlacement placement{path_};
    install(placement, window);
    window.size_ = {1400, 800};
    placement.observe(window);
    window.minimized_ = true;
    window.size_ = {0, 0};
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, false);
}

TEST_F(WindowPlacementTest, OversizedStoreIsClampedToTheWorkArea) {
    store(5000.0, 4000.0);
    const FakeWindow window = installed();
    EXPECT_EQ(window.size_, ivec2(1920 - 16, 1000 - 40));
}

TEST_F(WindowPlacementTest, UnusableExtentsGiveTheMinimum) {
    const std::vector<IRAsset::Value> unusable{
        599.0,
        -5.0,
        32769.0,
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::quiet_NaN(),
        std::string{"1400"}
    };
    for (std::size_t i = 0; i < unusable.size(); ++i) {
        SCOPED_TRACE(i);
        store(unusable[i], unusable[i]);
        EXPECT_EQ(installed().size_, kMinimumSize);
    }
}

TEST_F(WindowPlacementTest, MissingStoreChangesNothing) {
    const FakeWindow window = installed();
    EXPECT_EQ(window.resizes_, 0);
    EXPECT_EQ(window.size_, kInitialSize);
    EXPECT_EQ(window.moves_, 0);
    EXPECT_FALSE(window.maximized());
    EXPECT_EQ(window.minimumSize_, kMinimumSize);
    EXPECT_FALSE(std::filesystem::exists(path_));
}

TEST_F(WindowPlacementTest, RunsThatKeepNoPlacementWriteNoStore) {
    struct Row {
        const char *name_;
        PlacementRun run_;
        PlacementOutcome outcome_;
    };
    const std::vector<Row> rows{
        {"not a desktop window", {.desktopWindow_ = false}, {}},
        {"failed before the first frame", {.failedBeforeFirstFrame_ = true}, {}},
        {"capture", {.capture_ = true}, {}},
        {"exit after frames", {.exitAfterFrames_ = true}, {}},
        {"background", {.windowMode_ = WindowMode::BACKGROUND}, {}},
        {"hidden", {.windowMode_ = WindowMode::HIDDEN}, {}},
        {"offscreen", {.windowMode_ = WindowMode::OFFSCREEN}, {}},
        {"fullscreen", {.fullscreen_ = true}, {}},
        {"lost lease", {}, {.leaseLost_ = true}},
        {"failed verdict", {}, {.verdictFailed_ = true}},
    };
    FakeWindow window;
    WindowPlacement placement{path_};
    install(placement, window);
    for (const Row &row : rows) {
        SCOPED_TRACE(row.name_);
        placement.saveAtExit(window, row.run_, row.outcome_);
        EXPECT_FALSE(std::filesystem::exists(path_));
    }
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    EXPECT_TRUE(std::filesystem::exists(path_));

    storeAt({1200, 700}, {300, 120}, true);
    for (const Row &row : rows) {
        if (row.run_.interactiveDesktop()) {
            continue;
        }
        SCOPED_TRACE(row.name_);
        FakeWindow untouched;
        WindowPlacement refused{path_};
        EXPECT_FALSE(refused.install(untouched, kMinimumSize, row.run_));
        EXPECT_EQ(untouched.changes_, 0);
    }
}

// A store file a launcher wrote: `width` 1302, `height` 728, `maximized` false.
// A format or key change that drops existing stores fails here.
TEST_F(WindowPlacementTest, ExistingThreeKeyFileStillLoads) {
    std::vector<unsigned char> bytes{0x49, 0x52, 0x4b, 0x56, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
                                     0x00, 0x00, 0x4b, 0x56, 0x50, 0x52, 0x20, 0x00, 0x00, 0x00,
                                     0x00, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x00,
                                     0x00, 0x00, 0x03, 0x06, 0x68, 0x65, 0x69, 0x67, 0x68, 0x74,
                                     0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x86, 0x40, 0x09,
                                     0x6d, 0x61, 0x78, 0x69, 0x6d, 0x69, 0x7a, 0x65, 0x64, 0x01,
                                     0x00, 0x05, 0x77, 0x69, 0x64, 0x74, 0x68, 0x00, 0x00, 0x00,
                                     0x00, 0x00, 0x00, 0x58, 0x94, 0x40};
    constexpr std::size_t kMaximizedByte = 60;
    for (const bool maximized : {false, true}) {
        SCOPED_TRACE(maximized);
        bytes.at(kMaximizedByte) = maximized ? 1 : 0;
        directory_.write("save_files/desktop_window.irkv", std::string{bytes.begin(), bytes.end()});
        const FakeWindow window = installed();
        EXPECT_EQ(window.size_, ivec2(1302, 728));
        EXPECT_EQ(window.maximized(), maximized);
        EXPECT_EQ(window.position_, centredOn(kPrimary, {1302, 728}));
    }
}

// Drives a real hidden IRGLFWWindow. Skips where no window can be made, the
// same gate as WindowOffscreenSurfaceTest.
class WindowPlacementMacTest : public WindowPlacementTest {
  protected:
    void SetUp() override {
        if (!IRPlatform::kIsMacOS) {
            GTEST_SKIP() << "Real window placement is proven on macOS.";
        }
        if (!glfwInit()) {
            GTEST_SKIP() << "glfwInit failed — no display / headless host without a GPU.";
        }
        for (int i = 0; i < IRWindow::kNumWindowHints; ++i) {
            const auto &[hint, value] = IRWindow::getWindowHint(i);
            glfwWindowHint(hint, value);
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        GLFWwindow *probe = glfwCreateWindow(16, 16, "ir-window-placement-probe", nullptr, nullptr);
        const bool available = probe != nullptr;
        if (probe != nullptr) {
            glfwDestroyWindow(probe);
        }
        glfwTerminate();
        if (!available) {
            GTEST_SKIP() << "No window with the engine's context hints on this host.";
        }
    }
};

TEST_F(WindowPlacementMacTest, RealWindowTakesAndStoresItsRectangle) {
    IRWindow::IRGLFWWindow window{ivec2(640, 360), false, 0, "", WindowMode::HIDDEN};
    GlfwPlacementWindow placed{window};
    const ivec2 corner = placed.workArea().position_ + placed.frame().topLeft_;
    storeAt({720, 450}, corner + ivec2(37, 23));
    WindowPlacement placement{path_};
    EXPECT_TRUE(placement.install(placed, ivec2(320, 200), PlacementRun{}));

    ivec2 size{0};
    IRWindow::getWindowSize(size);
    EXPECT_EQ(size, ivec2(720, 450));
    ivec2 position{0};
    glfwGetWindowPos(window.getRawWindow(), &position.x, &position.y);
    EXPECT_EQ(position, corner + ivec2(37, 23));

    IRWindow::setWindowSize(ivec2(700, 420));
    const ivec2 moved = corner + ivec2(61, 48);
    glfwSetWindowPos(window.getRawWindow(), moved.x, moved.y);
    placement.saveAtExit(placed, PlacementRun{}, PlacementOutcome{});
    expectStored({700, 420}, false);
    expectStoredPoint("x", "y", moved);
}

} // namespace
