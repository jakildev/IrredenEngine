#include <gtest/gtest.h>

#include <climits>
#include <cstddef>

// Each case needs a report from its own sanitizer, so a build that lost the
// flags of one fails here.

TEST(SanitizerCanaryDeathTest, AddressSanitizerReportsHeapOverread) {
#ifndef IR_TEST_SANITIZE
    GTEST_SKIP() << "Needs a build with IRREDEN_SANITIZE";
#else
    // A raw pointer: a hardened container aborts in the library before the read.
    // A volatile one: when the compiler knows the array size, UBSan reports first.
    int *volatile values = new int[3]{};
    volatile std::size_t index = 3;
    EXPECT_DEATH(
        { [[maybe_unused]] volatile int value = values[index]; },
        "AddressSanitizer: heap-buffer-overflow"
    );
    delete[] values;
#endif
}

TEST(SanitizerCanaryDeathTest, UndefinedBehaviorSanitizerReportsSignedOverflow) {
#ifndef IR_TEST_SANITIZE
    GTEST_SKIP() << "Needs a build with IRREDEN_SANITIZE";
#else
    volatile int largest = INT_MAX;
    EXPECT_DEATH(
        { [[maybe_unused]] volatile int sum = largest + 1; },
        "runtime error: signed integer overflow"
    );
#endif
}
