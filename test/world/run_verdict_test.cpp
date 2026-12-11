#include <irreden/world/run_verdict.hpp>

#include <gtest/gtest.h>

#include <stdexcept>

namespace IREngine {

TEST(RunVerdictTest, UntouchedRunFinalizesAsSuccess) {
    RunVerdict verdict;

    EXPECT_EQ(verdict.finalize(), 0);
    EXPECT_FALSE(verdict.failed());
    EXPECT_TRUE(verdict.failureReason().empty());
}

TEST(RunVerdictTest, FirstFailureReasonWins) {
    RunVerdict verdict;

    verdict.fail("first reason");
    verdict.fail("later reason");

    EXPECT_EQ(verdict.finalize(), 1);
    EXPECT_EQ(verdict.failureReason(), "first reason");
}

TEST(RunVerdictTest, UnresolvedCheckFailsWithItsName) {
    RunVerdict verdict;

    EXPECT_TRUE(verdict.expect("world-loaded"));

    EXPECT_EQ(verdict.finalize(), 1);
    EXPECT_NE(verdict.failureReason().find("world-loaded"), std::string::npos);
}

TEST(RunVerdictTest, PassedCheckFinalizesAsSuccess) {
    RunVerdict verdict;

    EXPECT_TRUE(verdict.expect("world-loaded"));
    EXPECT_TRUE(verdict.pass("world-loaded"));

    EXPECT_EQ(verdict.finalize(), 0);
    EXPECT_FALSE(verdict.failed());
}

TEST(RunVerdictTest, EmptyFailureReasonAndCheckNameAreRejected) {
    RunVerdict verdict;

    EXPECT_THROW(verdict.fail(""), std::runtime_error);
    EXPECT_THROW(verdict.expect(""), std::runtime_error);
}

} // namespace IREngine
