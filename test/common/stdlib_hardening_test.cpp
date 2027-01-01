#include <gtest/gtest.h>

#include <cstddef>
#include <vector>

TEST(StdlibHardeningDeathTest, RejectsOutOfRangeSubscript) {
#ifdef IR_RELEASE
    GTEST_SKIP() << "Release builds do not require standard library assertions";
#else
    // Keep the index inside allocated storage so a page fault cannot stand in for a bounds check.
    std::vector<int> values(4);
    values.pop_back();
    volatile std::size_t index = values.size();
    EXPECT_DEATH({ [[maybe_unused]] volatile int value = values[index]; }, "");
#endif
}
