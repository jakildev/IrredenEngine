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
using IRWorld::detail::PlacementOutcome;
using IRWorld::detail::PlacementRect;
using IRWorld::detail::PlacementRun;
using IRWorld::detail::PlacementWindow;
using IRWorld::detail::WindowPlacement;

constexpr ivec2 kInitialSize{1280, 720};
constexpr ivec2 kMinimumSize{1000, 640};

class FakeWindow final : public PlacementWindow {
  public:
    bool minimized() const override {
        return minimized_;
    }
    bool maximized() const override {
        return maximized_;
    }
    ivec2 size() const override {
        return maximized_ ? area_.size_ : size_;
    }
    PlacementRect workArea() const override {
        return area_;
    }
    PlacementFrame frame() const override {
        return frame_;
    }
    void setMinimumSize(ivec2 size) override {
        minimumSize_ = size;
    }
    void setSize(ivec2 size) override {
        size_ = size;
        ++resizes_;
    }
    void setPosition(ivec2 position) override {
        position_ = position;
    }
    void maximize() override {
        maximized_ = true;
    }

    bool minimized_ = false;
    bool maximized_ = false;
    ivec2 size_ = kInitialSize;
    int resizes_ = 0;
    ivec2 minimumSize_{0};
    std::optional<ivec2> position_;
    PlacementRect area_{ivec2{100, 40}, ivec2{1920, 1000}};
    PlacementFrame frame_{ivec2{8, 30}, ivec2{8, 10}};
};

class WindowPlacementTest : public ::testing::Test {
  protected:
    void store(IRAsset::Value width, IRAsset::Value height, bool maximized = false) {
        IRAsset::KeyValueStore values;
        values.set("width", std::move(width));
        values.set("height", std::move(height));
        values.set("maximized", maximized);
        ASSERT_TRUE(IRAsset::saveKeyValueStore(path_.string(), values).ok());
    }

    FakeWindow installed() const {
        FakeWindow window;
        WindowPlacement placement{path_};
        placement.install(window, kMinimumSize);
        return window;
    }

    void expectStored(ivec2 size, bool maximized) const {
        const auto stored = IRAsset::loadKeyValueStore(path_.string());
        ASSERT_TRUE(stored.ok());
        EXPECT_EQ(stored.value_.size(), 3u);
        EXPECT_EQ(stored.value_.getNumber("width"), size.x);
        EXPECT_EQ(stored.value_.getNumber("height"), size.y);
        ASSERT_TRUE(stored.value_.has("maximized"));
        EXPECT_EQ(stored.value_.getBool("maximized", !maximized), maximized);
    }

    IRTest::ScopedTempDir directory_{"window-placement"};
    std::filesystem::path path_ = directory_ / "save_files/desktop_window.irkv";
};

TEST_F(WindowPlacementTest, SizeRoundTripsThroughTheStore) {
    FakeWindow first;
    WindowPlacement writer{path_};
    writer.install(first, kMinimumSize);
    first.size_ = {1451, 789};
    writer.saveAtExit(first, PlacementRun{}, PlacementOutcome{});
    expectStored({1451, 789}, false);

    const FakeWindow second = installed();
    EXPECT_EQ(second.size_, ivec2(1451, 789));
    EXPECT_FALSE(second.maximized_);
    EXPECT_EQ(second.minimumSize_, kMinimumSize);
    ASSERT_TRUE(second.position_.has_value());
    EXPECT_EQ(*second.position_, ivec2(100 + (1920 - 1451) / 2, 40 + 30 + (960 - 789) / 2));
}

TEST_F(WindowPlacementTest, MaximizedStateRoundTripsWithTheRestoredSize) {
    FakeWindow first;
    WindowPlacement writer{path_};
    writer.install(first, kMinimumSize);
    first.size_ = {1400, 800};
    writer.observe(first);
    first.maximized_ = true;
    writer.observe(first);
    writer.saveAtExit(first, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, true);

    FakeWindow second;
    WindowPlacement reader{path_};
    reader.install(second, kMinimumSize);
    EXPECT_TRUE(second.maximized_);
    EXPECT_EQ(second.size_, ivec2(1400, 800));
    reader.saveAtExit(second, PlacementRun{}, PlacementOutcome{});
    expectStored({1400, 800}, true);
}

TEST_F(WindowPlacementTest, MinimizedWindowKeepsTheLastState) {
    FakeWindow window;
    WindowPlacement placement{path_};
    placement.install(window, kMinimumSize);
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
    EXPECT_FALSE(window.position_.has_value());
    EXPECT_FALSE(window.maximized_);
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
    placement.install(window, kMinimumSize);
    for (const Row &row : rows) {
        SCOPED_TRACE(row.name_);
        placement.saveAtExit(window, row.run_, row.outcome_);
        EXPECT_FALSE(std::filesystem::exists(path_));
    }
    placement.saveAtExit(window, PlacementRun{}, PlacementOutcome{});
    EXPECT_TRUE(std::filesystem::exists(path_));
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
        EXPECT_EQ(window.maximized_, maximized);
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

TEST_F(WindowPlacementMacTest, RealWindowTakesAndStoresItsSize) {
    IRWindow::IRGLFWWindow window{ivec2(640, 360), false, 0, "", WindowMode::HIDDEN};
    GlfwPlacementWindow placed{window};
    store(720.0, 450.0);
    WindowPlacement placement{path_};
    placement.install(placed, ivec2(320, 200));

    ivec2 size{0};
    IRWindow::getWindowSize(size);
    EXPECT_EQ(size, ivec2(720, 450));

    IRWindow::setWindowSize(ivec2(700, 420));
    placement.saveAtExit(placed, PlacementRun{}, PlacementOutcome{});
    expectStored({700, 420}, false);
}

} // namespace
