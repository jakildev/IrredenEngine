#include <gtest/gtest.h>

#include <irreden/ir_platform.hpp>
#include <irreden/window/ir_window_platform.hpp>

#include <string>

namespace {

// The id is process state and stays set for the rest of the test run; nothing
// else in the suite reads it.
TEST(ApplicationIdTest, OnlyWindowsTakesTheId) {
    const std::string reported = IRWindow::platformApplyApplicationId("dev.example.engine-test");
    EXPECT_EQ(reported, IRPlatform::kIsWindows ? "dev.example.engine-test" : "");
}

} // namespace
