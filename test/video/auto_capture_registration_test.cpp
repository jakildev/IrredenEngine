#include <gtest/gtest.h>

#include <irreden/video/ir_video_types.hpp>

#include <initializer_list>
#include <string_view>

// The check IREngine::gameLoop() runs before its first frame: every requested
// --auto-* verb needs its own declared handler. Only the pure reducer and the
// flag-list formatter are exercised here; the declared-handler set is sticky
// process state, so latching it in this shared binary would make later tests
// order-dependent. The runtime half is a live run of a target with no capture
// wiring.

namespace {

using IRVideo::autoCaptureFlagList;
using IRVideo::AutoCaptureVerbs;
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

} // namespace
