#include <gtest/gtest.h>

#include <irreden/video/auto_screenshot.hpp>
#include <irreden/video/ir_video_types.hpp>

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string_view>

// The check IREngine::gameLoop() runs before its first frame: every requested
// --auto-* verb needs its own declared handler. The pure reducer and the
// flag-list formatter run in this process. The declared-handler set is sticky
// process state, so the public declare / query path runs only inside a
// death-test child: latching it here would make later tests in this shared
// binary order-dependent. The runtime half is a live run of a target with no
// capture wiring.

namespace {

using IRVideo::armDeterministicAutoCapture;
using IRVideo::autoCaptureFlagList;
using IRVideo::AutoCaptureVerb;
using IRVideo::AutoCaptureVerbs;
using IRVideo::declareAutoCaptureHandler;
using IRVideo::declaredAutoCaptureHandlers;
using IRVideo::isAutoCaptureActive;
using IRVideo::isAutoCaptureFixedStep;
using IRVideo::unhandledAutoCaptureVerbs;

constexpr AutoCaptureVerbs kNone{};
constexpr AutoCaptureVerbs kScreenshot{true, false};
constexpr AutoCaptureVerbs kRecord{false, true};
constexpr AutoCaptureVerbs kBoth{true, true};

static_assert(unhandledAutoCaptureVerbs(kScreenshot, kNone) == kScreenshot);
static_assert(unhandledAutoCaptureVerbs(kBoth, kRecord) == kScreenshot);
static_assert(unhandledAutoCaptureVerbs(kNone, kNone) == kNone);
static_assert(!kNone.any() && kScreenshot.any() && kRecord.any());

TEST(AutoCaptureRegistrationTest, MissingScreenshotHandlerIsUnhandled) {
    const AutoCaptureVerbs unhandled = unhandledAutoCaptureVerbs(kScreenshot, kNone);
    EXPECT_EQ(unhandled, kScreenshot);
    EXPECT_EQ(std::string_view{autoCaptureFlagList(unhandled)}, "--auto-screenshot");
}

TEST(AutoCaptureRegistrationTest, MissingRecordHandlerIsUnhandled) {
    const AutoCaptureVerbs unhandled = unhandledAutoCaptureVerbs(kRecord, kNone);
    EXPECT_EQ(unhandled, kRecord);
    EXPECT_EQ(std::string_view{autoCaptureFlagList(unhandled)}, "--auto-record");
}

TEST(AutoCaptureRegistrationTest, BothMissingNamesBothFlagsOnce) {
    const AutoCaptureVerbs unhandled = unhandledAutoCaptureVerbs(kBoth, kNone);
    EXPECT_EQ(unhandled, kBoth);
    EXPECT_EQ(
        std::string_view{autoCaptureFlagList(unhandled)},
        "--auto-screenshot and --auto-record"
    );
}

// The per-verb discrimination: a handler for one verb never satisfies a
// request for the other, which an "any capture armed" bit cannot express.
TEST(AutoCaptureRegistrationTest, OneOfTwoHandledNamesOnlyTheOther) {
    const AutoCaptureVerbs recordMissing = unhandledAutoCaptureVerbs(kBoth, kScreenshot);
    EXPECT_EQ(recordMissing, kRecord);
    EXPECT_EQ(std::string_view{autoCaptureFlagList(recordMissing)}, "--auto-record");

    const AutoCaptureVerbs screenshotMissing = unhandledAutoCaptureVerbs(kBoth, kRecord);
    EXPECT_EQ(screenshotMissing, kScreenshot);
    EXPECT_EQ(std::string_view{autoCaptureFlagList(screenshotMissing)}, "--auto-screenshot");
}

TEST(AutoCaptureRegistrationTest, HandlerForTheOtherVerbDoesNotCover) {
    EXPECT_EQ(unhandledAutoCaptureVerbs(kScreenshot, kRecord), kScreenshot);
    EXPECT_EQ(unhandledAutoCaptureVerbs(kRecord, kScreenshot), kRecord);
}

TEST(AutoCaptureRegistrationTest, NoRequestedVerbNeverFails) {
    for (const AutoCaptureVerbs declared : {kNone, kScreenshot, kRecord, kBoth}) {
        EXPECT_FALSE(unhandledAutoCaptureVerbs(kNone, declared).any());
    }
    EXPECT_EQ(std::string_view{autoCaptureFlagList(kNone)}, "");
}

TEST(AutoCaptureRegistrationTest, MatchingDeclarationsSatisfyTheRequest) {
    EXPECT_FALSE(unhandledAutoCaptureVerbs(kScreenshot, kScreenshot).any());
    EXPECT_FALSE(unhandledAutoCaptureVerbs(kRecord, kRecord).any());
    EXPECT_FALSE(unhandledAutoCaptureVerbs(kBoth, kBoth).any());
    EXPECT_FALSE(unhandledAutoCaptureVerbs(kScreenshot, kBoth).any());
    EXPECT_FALSE(unhandledAutoCaptureVerbs(kRecord, kBoth).any());
}

// ─────────────────────────────────────────────
// Public declare / query path — each test latches the process-lifetime set
// inside a death-test child, so this process's set stays empty.
// ─────────────────────────────────────────────

// Exits the child with code 1 and names the step when the declared set is not
// @p expected; the parent's ExitedWithCode(0) then fails with that stderr.
void requireDeclared(AutoCaptureVerbs expected, const char *step) {
    const AutoCaptureVerbs declared = declaredAutoCaptureHandlers();
    if (declared == expected) {
        return;
    }
    std::fprintf(
        stderr,
        "%s: declared {screenshot=%d, record=%d}, expected {screenshot=%d, record=%d}\n",
        step,
        declared.screenshot_,
        declared.record_,
        expected.screenshot_,
        expected.record_
    );
    std::_Exit(1);
}

void requireUnhandled(AutoCaptureVerbs expected, const char *step) {
    if (unhandledAutoCaptureVerbs(kBoth, declaredAutoCaptureHandlers()) == expected) {
        return;
    }
    std::fprintf(stderr, "%s: wrong unhandled set for a request of both verbs\n", step);
    std::_Exit(1);
}

void declareScreenshotThenRecord() {
    requireDeclared(kNone, "fresh process");
    declareAutoCaptureHandler(AutoCaptureVerb::SCREENSHOT);
    requireDeclared(kScreenshot, "after SCREENSHOT");
    requireUnhandled(kRecord, "after SCREENSHOT");
    declareAutoCaptureHandler(AutoCaptureVerb::SCREENSHOT);
    requireDeclared(kScreenshot, "after a repeated SCREENSHOT");
    declareAutoCaptureHandler(AutoCaptureVerb::RECORD);
    requireDeclared(kBoth, "after RECORD");
    requireUnhandled(kNone, "after RECORD");
    std::_Exit(0);
}

void declareRecordOnly() {
    requireDeclared(kNone, "fresh process");
    declareAutoCaptureHandler(AutoCaptureVerb::RECORD);
    requireDeclared(kRecord, "after RECORD");
    requireUnhandled(kScreenshot, "after RECORD");
    std::_Exit(0);
}

void armDeterministicCapture() {
    if (isAutoCaptureActive()) {
        std::fprintf(stderr, "fresh process: auto capture already active\n");
        std::_Exit(1);
    }
    armDeterministicAutoCapture();
    if (!isAutoCaptureActive()) {
        std::fprintf(stderr, "deterministic capture did not arm auto capture\n");
        std::_Exit(1);
    }
    if (!isAutoCaptureFixedStep()) {
        std::fprintf(stderr, "deterministic capture did not select the fixed step\n");
        std::_Exit(1);
    }
    std::_Exit(0);
}

// "threadsafe" re-executes the binary for the child, so the child starts from
// a fresh declared set even if an earlier test in this process latched one; a
// forked "fast" child would inherit it. GoogleTest restores the flag after the
// test.
TEST(AutoCaptureHandlerDeathTest, ScreenshotDeclarationLatchesOnlyScreenshot) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(declareScreenshotThenRecord(), ::testing::ExitedWithCode(0), "");
}

TEST(AutoCaptureHandlerDeathTest, RecordDeclarationLatchesOnlyRecord) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(declareRecordOnly(), ::testing::ExitedWithCode(0), "");
}

TEST(AutoCaptureHandlerDeathTest, DeterministicCaptureArmsAutoCapture) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(armDeterministicCapture(), ::testing::ExitedWithCode(0), "");
}

} // namespace
