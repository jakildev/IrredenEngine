#include <gtest/gtest.h>
#include <irreden/asset/json_reader.hpp>
#include <irreden/ir_args.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/render/ir_render_types.hpp>

#include "env_var.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

using namespace IRArgs;

// Turns a token list into the char** argv parse() expects. argv[0] is the
// (skipped) program name; a trailing nullptr terminates the array. Storage
// backs the pointers via std::string::data() (C++17 non-const overload) —
// parse() never writes through them.
struct Argv {
    std::vector<std::string> store_;
    std::vector<char *> ptrs_;

    explicit Argv(std::vector<std::string> tokens)
        : store_(std::move(tokens)) {
        for (auto &s : store_) {
            ptrs_.push_back(s.data());
        }
        ptrs_.push_back(nullptr);
    }

    int argc() const {
        return static_cast<int>(store_.size());
    }
    char **argv() {
        return ptrs_.data();
    }
};

TEST(IRArgsTokenTest, NonTerminatingChecksRejectPartialAndOutOfRangeValues) {
    EXPECT_TRUE(isIntegerToken("-2147483648"));
    EXPECT_TRUE(isIntegerToken("2147483647"));
    EXPECT_TRUE(isFloatToken("-2.75e-3"));
    EXPECT_FALSE(isIntegerToken("2147483648"));
    EXPECT_FALSE(isIntegerToken("1.5"));
    EXPECT_FALSE(isFloatToken("inf"));
    EXPECT_FALSE(isFloatToken("nan"));
    EXPECT_FALSE(isFloatToken("2e100"));
    for (const std::string token : {"", " 2", "+2", "2 ", "1x"}) {
        EXPECT_FALSE(isIntegerToken(token));
        EXPECT_FALSE(isFloatToken(token));
    }
    EXPECT_FALSE(isIntegerToken(std::string("12\0x", 4)));
    EXPECT_FALSE(isFloatToken(std::string("12\0x", 4)));
}

TEST(IRArgsOptionViewTest, VisitsOnlyActiveDeclarationsAndKeepsBareDefaultAfterParsing) {
    Parser parser;
    parser.flag("--auto-profile", "Target profiling");
    parser.enumValue("--mode", "View", {"day", "night"}, "day");
    parser.numbers("--point", "Point", 2);
    Argv args({"prog", "--auto-screenshot", "47", "--mode", "night"});
    parser.parse(args.argc(), args.argv());
    std::vector<std::string> found;
    parser.forEachOption([&](const Parser::OptionView &option) {
        if (option.name_ == "--auto-screenshot") {
            EXPECT_EQ(option.type_, Type::OPTIONAL_INT);
            EXPECT_EQ(option.optionalIntDefault_, kDefaultAutoScreenshotWarmup);
        } else if (option.name_ == "--auto-profile") {
            EXPECT_EQ(option.type_, Type::FLAG);
            EXPECT_EQ(option.help_, "Target profiling");
        } else if (option.name_ == "--mode") {
            EXPECT_EQ(option.type_, Type::ENUM);
            EXPECT_EQ(option.enumValues_, (std::vector<std::string>{"day", "night"}));
        } else if (option.name_ == "--point") {
            EXPECT_EQ(option.type_, Type::FLOAT_LIST);
            EXPECT_EQ(option.listCount_, 2);
        } else {
            return;
        }
        found.push_back(option.name_);
    });
    EXPECT_EQ(
        found,
        (std::vector<std::string>{"--auto-screenshot", "--auto-profile", "--mode", "--point"})
    );
}

TEST(IRArgsOptionViewTest, StandaloneToolDoesNotAdvertiseEngineOptions) {
    Parser parser(nullptr, Common::NONE);
    std::vector<std::string> names;
    parser.forEachOption([&](const Parser::OptionView &option) { names.push_back(option.name_); });
    EXPECT_EQ(names, (std::vector<std::string>{"--help", "--describe-args"}));
}

// ─────────────────────────────────────────────
// numbers() / getFloats() — happy path
// ─────────────────────────────────────────────

TEST(IRArgsFloatListTest, SpaceSeparatedFormParsesInOrder) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 3);
    Argv a({"prog", "--sweep-yaw", "0", "360", "8"});
    p.parse(a.argc(), a.argv());
    const std::vector<float> &v = p.getFloats("--sweep-yaw");
    ASSERT_EQ(v.size(), 3u);
    EXPECT_FLOAT_EQ(v[0], 0.0f);
    EXPECT_FLOAT_EQ(v[1], 360.0f);
    EXPECT_FLOAT_EQ(v[2], 8.0f);
    EXPECT_TRUE(p.wasProvided("--sweep-yaw"));
}

TEST(IRArgsFloatListTest, InlineCommaFormParsesInOrder) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 3);
    Argv a({"prog", "--sweep-yaw=0,360,8"});
    p.parse(a.argc(), a.argv());
    const std::vector<float> &v = p.getFloats("--sweep-yaw");
    ASSERT_EQ(v.size(), 3u);
    EXPECT_FLOAT_EQ(v[0], 0.0f);
    EXPECT_FLOAT_EQ(v[1], 360.0f);
    EXPECT_FLOAT_EQ(v[2], 8.0f);
    EXPECT_TRUE(p.wasProvided("--sweep-yaw"));
}

TEST(IRArgsFloatListTest, DefaultsToAllZeroWhenAbsent) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 3);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    const std::vector<float> &v = p.getFloats("--sweep-yaw");
    ASSERT_EQ(v.size(), 3u);
    EXPECT_FLOAT_EQ(v[0], 0.0f);
    EXPECT_FLOAT_EQ(v[1], 0.0f);
    EXPECT_FLOAT_EQ(v[2], 0.0f);
    EXPECT_FALSE(p.wasProvided("--sweep-yaw"));
}

// ─────────────────────────────────────────────
// Malformed input — death tests (parse() exits on these branches)
// ─────────────────────────────────────────────

TEST(IRArgsFloatListDeathTest, SpaceSeparatedTooFewValuesExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 3);
    Argv a({"prog", "--sweep-yaw", "0", "360"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects 3 float values"
    );
}

TEST(IRArgsFloatListDeathTest, InlineWrongCountExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 3);
    Argv a({"prog", "--sweep-yaw=0,360"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects 3 comma-separated float values"
    );
}

TEST(IRArgsDeathTest, UnknownArgExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    Argv a({"prog", "--bogus"});
    EXPECT_EXIT(p.parse(a.argc(), a.argv()), ::testing::ExitedWithCode(2), "Unknown argument");
}

TEST(IRArgsDeathTest, MissingValueExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.integer("--grid-size", "Grid edge in cells", 64);
    Argv a({"prog", "--grid-size"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects an integer value"
    );
}

// ─────────────────────────────────────────────
// Malformed numeric values — hard exit 2 with a typed diagnostic.
// ─────────────────────────────────────────────

TEST(IRArgsFloatListDeathTest, InlineTrailingCommaExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 2);
    Argv a({"prog", "--sweep-yaw=8,"});
    EXPECT_EXIT(p.parse(a.argc(), a.argv()), ::testing::ExitedWithCode(2), "expects a float value");
}

TEST(IRArgsFloatListDeathTest, SpaceSeparatedNonNumericTokenExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--sweep-yaw", "Yaw sweep", 2);
    Argv a({"prog", "--sweep-yaw", "8", "xyz"});
    EXPECT_EXIT(p.parse(a.argc(), a.argv()), ::testing::ExitedWithCode(2), "expects a float value");
}

TEST(IRArgsIntDeathTest, MalformedIntegerFormsExitWithCode2) {
    for (const char *bad : {"abc", "12x", "", "+5", " 5", "1e3", "1.5"}) {
        Parser p(nullptr, Common::NONE);
        p.integer("--grid-size", "Grid edge in cells", 64);
        Argv a({"prog", "--grid-size", bad});
        EXPECT_EXIT(
            p.parse(a.argc(), a.argv()),
            ::testing::ExitedWithCode(2),
            "expects an integer value"
        ) << "token: '"
          << bad << "'";
    }
}

TEST(IRArgsIntDeathTest, InlineEmptyIntegerExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.integer("--grid-size", "Grid edge in cells", 64);
    Argv a({"prog", "--grid-size="});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects an integer value"
    );
}

TEST(IRArgsIntDeathTest, WorkerThreadsAutoExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.integer("--worker-threads", "Worker pool size", kWorkerThreadsUnset);
    Argv a({"prog", "--worker-threads", "auto"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects an integer value"
    );
}

TEST(IRArgsFloatDeathTest, MalformedFloatFormsExitWithCode2) {
    for (const char *bad : {"1.5abc", "abc", "", "+1.5", "inf", "nan", "1e999"}) {
        Parser p(nullptr, Common::NONE);
        p.number("--scale", "Scale factor", 1.0f);
        Argv a({"prog", "--scale", bad});
        EXPECT_EXIT(
            p.parse(a.argc(), a.argv()),
            ::testing::ExitedWithCode(2),
            "expects a float value"
        ) << "token: '"
          << bad << "'";
    }
}

TEST(IRArgsOptionalIntDeathTest, InlineNonNumericExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.optionalInt("--auto-screenshot", "Headless capture", kDefaultAutoScreenshotWarmup);
    Argv a({"prog", "--auto-screenshot=abc"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects an integer value"
    );
}

// ─────────────────────────────────────────────
// Baseline regression — pre-existing types
// ─────────────────────────────────────────────

TEST(IRArgsFlagTest, DefaultsFalseAndSetsTrueWhenPresent) {
    Parser p(nullptr, Common::NONE);
    p.flag("--no-overlay", "Hide the debug overlay");
    Argv absent({"prog"});
    p.parse(absent.argc(), absent.argv());
    EXPECT_FALSE(p.getFlag("--no-overlay"));
    EXPECT_FALSE(p.wasProvided("--no-overlay"));

    Parser p2(nullptr, Common::NONE);
    p2.flag("--no-overlay", "Hide the debug overlay");
    Argv present({"prog", "--no-overlay"});
    p2.parse(present.argc(), present.argv());
    EXPECT_TRUE(p2.getFlag("--no-overlay"));
    EXPECT_TRUE(p2.wasProvided("--no-overlay"));
}

TEST(IRArgsIntTest, SpaceAndInlineFormsAndDefault) {
    Parser p(nullptr, Common::NONE);
    p.integer("--grid-size", "Grid edge in cells", 64);
    Argv absent({"prog"});
    p.parse(absent.argc(), absent.argv());
    EXPECT_EQ(p.getInt("--grid-size"), 64);

    Parser p2(nullptr, Common::NONE);
    p2.integer("--grid-size", "Grid edge in cells", 64);
    Argv spaceForm({"prog", "--grid-size", "128"});
    p2.parse(spaceForm.argc(), spaceForm.argv());
    EXPECT_EQ(p2.getInt("--grid-size"), 128);

    Parser p3(nullptr, Common::NONE);
    p3.integer("--grid-size", "Grid edge in cells", 64);
    Argv inlineForm({"prog", "--grid-size=256"});
    p3.parse(inlineForm.argc(), inlineForm.argv());
    EXPECT_EQ(p3.getInt("--grid-size"), 256);
}

TEST(IRArgsFloatTest, SpaceAndInlineFormsAndDefault) {
    Parser p(nullptr, Common::NONE);
    p.number("--zoom", "Camera zoom", 4.0f);
    Argv absent({"prog"});
    p.parse(absent.argc(), absent.argv());
    EXPECT_FLOAT_EQ(p.getFloat("--zoom"), 4.0f);

    Parser p2(nullptr, Common::NONE);
    p2.number("--zoom", "Camera zoom", 4.0f);
    Argv spaceForm({"prog", "--zoom", "2.5"});
    p2.parse(spaceForm.argc(), spaceForm.argv());
    EXPECT_FLOAT_EQ(p2.getFloat("--zoom"), 2.5f);

    Parser p3(nullptr, Common::NONE);
    p3.number("--zoom", "Camera zoom", 4.0f);
    Argv inlineForm({"prog", "--zoom=1.5"});
    p3.parse(inlineForm.argc(), inlineForm.argv());
    EXPECT_FLOAT_EQ(p3.getFloat("--zoom"), 1.5f);
}

TEST(IRArgsStringTest, SpaceAndInlineFormsAndDefault) {
    Parser p(nullptr, Common::NONE);
    p.string("--config-preset", "Path to a Lua config preset", "");
    Argv absent({"prog"});
    p.parse(absent.argc(), absent.argv());
    EXPECT_EQ(p.getString("--config-preset"), "");

    Parser p2(nullptr, Common::NONE);
    p2.string("--config-preset", "Path to a Lua config preset", "");
    Argv spaceForm({"prog", "--config-preset", "a.lua"});
    p2.parse(spaceForm.argc(), spaceForm.argv());
    EXPECT_EQ(p2.getString("--config-preset"), "a.lua");

    Parser p3(nullptr, Common::NONE);
    p3.string("--config-preset", "Path to a Lua config preset", "");
    Argv inlineForm({"prog", "--config-preset=b.lua"});
    p3.parse(inlineForm.argc(), inlineForm.argv());
    EXPECT_EQ(p3.getString("--config-preset"), "b.lua");
}

TEST(IRArgsOptionalIntTest, BareSwitchResolvesToDefault) {
    Parser p(nullptr, Common::NONE);
    p.optionalInt("--auto-screenshot", "Headless capture", kDefaultAutoScreenshotWarmup);
    Argv a({"prog", "--auto-screenshot"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.getInt("--auto-screenshot"), kDefaultAutoScreenshotWarmup);
    EXPECT_TRUE(p.wasProvided("--auto-screenshot"));
}

TEST(IRArgsOptionalIntTest, SpaceSeparatedTrailingIntIsConsumed) {
    Parser p(nullptr, Common::NONE);
    p.optionalInt("--auto-screenshot", "Headless capture", kDefaultAutoScreenshotWarmup);
    Argv a({"prog", "--auto-screenshot", "25"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.getInt("--auto-screenshot"), 25);
}

TEST(IRArgsOptionalIntTest, NonPositiveTrailingTokenIsNotConsumed) {
    Parser p(nullptr, Common::NONE);
    p.optionalInt("--auto-screenshot", "Headless capture", kDefaultAutoScreenshotWarmup);
    p.positional("next", "Next positional");
    Argv a({"prog", "--auto-screenshot", "0"});
    p.parse(a.argc(), a.argv());
    // "0" is not > 0, so it is left for the positional loop rather than
    // consumed as the trailing int.
    EXPECT_EQ(p.getInt("--auto-screenshot"), kDefaultAutoScreenshotWarmup);
    EXPECT_EQ(p.getPositional("next"), "0");
}

TEST(IRArgsOptionalIntTest, AbsentTokenLeavesWarmupFramesZero) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.autoScreenshotWarmupFrames(), 0);
}

TEST(IRArgsOptionalIntTest, HelpProbeOwnsScreenshotWarmupWhenBothFlagsArePresent) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-screenshot", "17", "--help-probe"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.autoScreenshotWarmupFrames(), 0);
    EXPECT_EQ(p.helpProbeWarmupFrames(), 17);
}

TEST(IRArgsOptionalIntTest, HelpProbeWithoutScreenshotHasNoWarmup) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--help-probe"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.helpProbeWarmupFrames(), 0);
}

// --auto-record is the recording twin of --auto-screenshot on the same
// engine-common parser: bare resolves to kDefaultAutoRecordFrames, a
// trailing positive int is the capture window, absent reads back as 0.
TEST(IRArgsAutoRecordTest, BareSwitchResolvesToDefaultFrames) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-record"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.wasProvided("--auto-record"));
    EXPECT_EQ(p.autoRecordFrames(), kDefaultAutoRecordFrames);
    EXPECT_EQ(kDefaultAutoRecordFrames, 180);
}

TEST(IRArgsAutoRecordTest, TrailingIntIsTheCaptureWindow) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-record", "360"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.autoRecordFrames(), 360);
    // The screenshot twin stays untouched by the record switch.
    EXPECT_EQ(p.autoScreenshotWarmupFrames(), 0);
}

TEST(IRArgsAutoRecordTest, AbsentReadsBackZero) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-screenshot", "25"});
    p.parse(a.argc(), a.argv());
    EXPECT_FALSE(p.wasProvided("--auto-record"));
    EXPECT_EQ(p.autoRecordFrames(), 0);
    EXPECT_EQ(p.autoScreenshotWarmupFrames(), 25);
}

TEST(IRArgsAutoRecordTest, RealTimeFlagDefaultsFalseAndReadsTrueWhenPresent) {
    Parser absent(nullptr, Common::ENGINE);
    Argv absentArgs({"prog"});
    absent.parse(absentArgs.argc(), absentArgs.argv());
    EXPECT_FALSE(absent.autoRecordRealTime());

    Parser present(nullptr, Common::ENGINE);
    Argv presentArgs({"prog", "--auto-record-realtime"});
    present.parse(presentArgs.argc(), presentArgs.argv());
    EXPECT_TRUE(present.autoRecordRealTime());
}

TEST(IRArgsAutoRecordTest, BareRecordBeforeRealTimeKeepsDefaultWindow) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-record", "--auto-record-realtime"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.autoRecordFrames(), kDefaultAutoRecordFrames);
    EXPECT_TRUE(p.autoRecordRealTime());
}

TEST(IRArgsScriptedRunTest, RecognizesEveryAutomatedVerbIndependentOfFrameCount) {
    for (const std::vector<std::string> args : {
             std::vector<std::string>{"prog", "--auto-screenshot"},
             std::vector<std::string>{"prog", "--auto-record", "12"},
             std::vector<std::string>{"prog", "--auto-profile"},
             std::vector<std::string>{"prog", "--auto-profile=7"},
             std::vector<std::string>{"prog", "--auto-record-realtime"},
         }) {
        Parser parser(nullptr, Common::ENGINE);
        Argv argv(args);
        parser.parse(argv.argc(), argv.argv());
        EXPECT_TRUE(parser.isScriptedRun()) << args[1];
    }

    Parser interactive(nullptr, Common::ENGINE);
    Argv interactiveArgs({"prog", "--exit-after-frames", "4"});
    interactive.parse(interactiveArgs.argc(), interactiveArgs.argv());
    EXPECT_FALSE(interactive.isScriptedRun());
}

TEST(StartupTest, OnlyPlainNormalWindowWaitsForDismissal) {
    using Mode = IRWindow::WindowMode;
    const auto attended = [](Mode mode, bool active, std::vector<std::string> tokens) {
        Parser parser(nullptr, Common::ENGINE);
        Argv argv(std::move(tokens));
        parser.parse(argv.argc(), argv.argv());
        return IREngine::detail::attendedRun(parser, mode, active);
    };
    EXPECT_TRUE(attended(Mode::NORMAL, false, {"prog"}));
    for (auto mode : {Mode::BACKGROUND, Mode::HIDDEN, Mode::OFFSCREEN}) {
        EXPECT_FALSE(attended(mode, false, {"prog"}));
    }
    EXPECT_FALSE(attended(Mode::NORMAL, true, {"prog"}));
    for (auto flag :
         {"--auto-screenshot", "--auto-record", "--auto-profile", "--exit-after-frames"}) {
        EXPECT_FALSE(attended(Mode::NORMAL, false, {"prog", flag, "5"})) << flag;
    }
    for (auto flag : {"--auto-record-realtime", "--help-probe"}) {
        EXPECT_FALSE(attended(Mode::NORMAL, false, {"prog", flag})) << flag;
    }
}

TEST(IRArgsExitAfterFramesTest, SpaceAndInlineFormsReadBack) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--exit-after-frames", "60"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.wasProvided("--exit-after-frames"));
    EXPECT_EQ(p.exitAfterFrames(), 60);

    Parser q(nullptr, Common::ENGINE);
    Argv b({"prog", "--exit-after-frames=60"});
    q.parse(b.argc(), b.argv());
    EXPECT_EQ(q.exitAfterFrames(), 60);
}

TEST(IRArgsExitAfterFramesTest, AbsentReadsBackZeroAndUsageAdvertisesFlag) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_FALSE(p.wasProvided("--exit-after-frames"));
    EXPECT_EQ(p.exitAfterFrames(), 0);
    EXPECT_NE(p.usage().find("--exit-after-frames <int>"), std::string::npos);
}

// --auto-profile is engine-common and shadowable: the engine's optional count
// stands until a target declares the name itself, whose shape then replaces
// it whole and turns the engine's consumer off (autoProfileFrames() reads 0).
TEST(IRArgsAutoProfileTest, EngineSpecificationReadsBareDefaultAndCount) {
    Parser bare(nullptr, Common::ENGINE);
    Argv bareArgs({"prog", "--auto-profile"});
    bare.parse(bareArgs.argc(), bareArgs.argv());
    EXPECT_FALSE(bare.isShadowed("--auto-profile"));
    EXPECT_TRUE(bare.wasProvidedBare("--auto-profile"));
    EXPECT_TRUE(bare.autoProfileBare());
    EXPECT_EQ(bare.autoProfileFrames(), kDefaultAutoProfileFrames);
    EXPECT_EQ(kDefaultAutoProfileFrames, 300);

    Parser counted(nullptr, Common::ENGINE);
    Argv countedArgs({"prog", "--auto-profile", "30"});
    counted.parse(countedArgs.argc(), countedArgs.argv());
    EXPECT_FALSE(counted.wasProvidedBare("--auto-profile"));
    EXPECT_FALSE(counted.autoProfileBare());
    EXPECT_EQ(counted.autoProfileFrames(), 30);

    Parser countedDefault(nullptr, Common::ENGINE);
    Argv countedDefaultArgs({"prog", "--auto-profile", "300"});
    countedDefault.parse(countedDefaultArgs.argc(), countedDefaultArgs.argv());
    EXPECT_FALSE(countedDefault.wasProvidedBare("--auto-profile"));
    EXPECT_FALSE(countedDefault.autoProfileBare());
    EXPECT_EQ(countedDefault.autoProfileFrames(), 300);

    Parser inlineCounted(nullptr, Common::ENGINE);
    Argv inlineCountedArgs({"prog", "--auto-profile=300"});
    inlineCounted.parse(inlineCountedArgs.argc(), inlineCountedArgs.argv());
    EXPECT_FALSE(inlineCounted.wasProvidedBare("--auto-profile"));
    EXPECT_EQ(inlineCounted.autoProfileFrames(), 300);

    Parser bareThenCounted(nullptr, Common::ENGINE);
    Argv bareThenCountedArgs({"prog", "--auto-profile", "--auto-profile", "30"});
    bareThenCounted.parse(bareThenCountedArgs.argc(), bareThenCountedArgs.argv());
    EXPECT_FALSE(bareThenCounted.wasProvidedBare("--auto-profile"));
    EXPECT_EQ(bareThenCounted.autoProfileFrames(), 30);

    Parser countedThenBare(nullptr, Common::ENGINE);
    Argv countedThenBareArgs({"prog", "--auto-profile", "30", "--auto-profile"});
    countedThenBare.parse(countedThenBareArgs.argc(), countedThenBareArgs.argv());
    EXPECT_TRUE(countedThenBare.wasProvidedBare("--auto-profile"));
    EXPECT_EQ(countedThenBare.autoProfileFrames(), kDefaultAutoProfileFrames);

    Parser bareBeforeFlag(nullptr, Common::ENGINE);
    bareBeforeFlag.integer("--profile-frames", "Creation frame count", 0);
    Argv bareBeforeFlagArgs({"prog", "--auto-profile", "--profile-frames", "360"});
    bareBeforeFlag.parse(bareBeforeFlagArgs.argc(), bareBeforeFlagArgs.argv());
    EXPECT_TRUE(bareBeforeFlag.wasProvidedBare("--auto-profile"));
    EXPECT_TRUE(bareBeforeFlag.autoProfileBare());
    EXPECT_EQ(bareBeforeFlag.autoProfileFrames(), kDefaultAutoProfileFrames);

    Parser absent(nullptr, Common::ENGINE);
    Argv absentArgs({"prog"});
    absent.parse(absentArgs.argc(), absentArgs.argv());
    EXPECT_FALSE(absent.wasProvidedBare("--auto-profile"));
    EXPECT_FALSE(absent.autoProfileBare());
    EXPECT_EQ(absent.autoProfileFrames(), 0);
}

TEST(IRArgsAutoProfileTest, RedeclarationReplacesTheEngineSpecificationAndShadows) {
    Parser p(nullptr, Common::ENGINE);
    p.flag("--auto-profile", "Creation timing switch");
    p.integer("--profile-frames", "Creation frame count", 0);
    Argv a({"prog", "--auto-profile", "--profile-frames", "45"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.isShadowed("--auto-profile"));
    EXPECT_TRUE(p.getFlag("--auto-profile"));
    EXPECT_EQ(p.getInt("--profile-frames"), 45);
    EXPECT_EQ(p.autoProfileFrames(), 0);
    EXPECT_FALSE(p.autoProfileBare());
    const std::string text = p.usage();
    EXPECT_NE(text.find("Creation timing switch"), std::string::npos);
    EXPECT_EQ(text.find("--auto-profile [int]"), std::string::npos);
}

TEST(IRArgsAutoProfileTest, ShadowingOptionalCountKeepsTheCreationDefault) {
    Parser p(nullptr, Common::ENGINE);
    p.optionalInt("--auto-profile", "Run for N UPDATE ticks then exit", 600);
    Argv a({"prog", "--auto-profile"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.isShadowed("--auto-profile"));
    EXPECT_EQ(p.getInt("--auto-profile"), 600);
    EXPECT_EQ(p.autoProfileFrames(), 0);
    EXPECT_FALSE(p.autoProfileBare());
}

TEST(IRArgsAutoProfileDeathTest, SecondRedeclarationAsserts) {
    Parser p(nullptr, Common::ENGINE);
    p.optionalInt("--auto-profile", "Creation count", 300);
    EXPECT_DEBUG_DEATH(p.flag("--auto-profile", "Another copy"), "duplicate argument registered");
}

TEST(IRArgsAutoProfileDeathTest, DuplicateOfAnotherEngineArgStillAsserts) {
    Parser p(nullptr, Common::ENGINE);
    EXPECT_DEBUG_DEATH(
        p.integer("--exit-after-frames", "Creation copy", 0),
        "duplicate argument registered"
    );
}

TEST(IRArgsAutoProfileDeathTest, IsShadowedOnAnUnregisteredNameAsserts) {
    Parser p(nullptr, Common::NONE);
    EXPECT_DEBUG_DEATH(p.isShadowed("--auto-profile"), "isShadowed on unregistered arg");
}

TEST(IRArgsAutoProfileDeathTest, WasProvidedBareOnANonOptionalIntAsserts) {
    Parser p(nullptr, Common::NONE);
    p.flag("--toggle", "Not an optional integer");
    EXPECT_DEBUG_DEATH(
        p.wasProvidedBare("--toggle"),
        "wasProvidedBare on unregistered/non-optional-int arg"
    );
}

TEST(IRArgsAutoProfileDeathTest, StandaloneParserHasNoAutoProfile) {
    Parser p(nullptr, Common::NONE);
    Argv a({"prog", "--auto-profile"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "Unknown argument: --auto-profile"
    );
}

// With no capture arg on the command line, the capture entry point appends
// nothing, so a target can call it unconditionally.
TEST(IRArgsAutoProfileTest, AppendCaptureSystemsIsANoOpWithoutCaptureArgs) {
    ASSERT_FALSE(IREngine::args().wasProvided("--auto-screenshot"));
    ASSERT_FALSE(IREngine::args().wasProvided("--auto-record"));
    static constexpr IRVideo::AutoScreenshotShot kShots[] = {{}};
    std::vector<IRSystem::SystemId> pipeline;
    IREngine::appendCaptureSystems(pipeline, kShots);
    EXPECT_TRUE(pipeline.empty());
}

// The active branches, observed through recording appenders in place of the
// IRVideo creators, which would latch the process-lifetime auto-capture flag
// for every later test in this binary.
struct CaptureAppendRecord {
    int warmupFrames_ = -1;
    int settleFrames_ = -1;
    const IRVideo::AutoScreenshotShot *shots_ = nullptr;
    std::size_t numShots_ = 0;
    int recordFrames_ = -1;
};

constexpr IRSystem::SystemId kScreenshotSystem = 71;
constexpr IRSystem::SystemId kRecordSystem = 72;
constexpr IRVideo::AutoScreenshotShot kCaptureShots[] = {{}, {}};

std::vector<IRSystem::SystemId> appendCaptureSystemsFrom(
    std::vector<std::string> tokens, int settleFrames, CaptureAppendRecord &record
) {
    Parser p(nullptr, Common::ENGINE);
    Argv a(std::move(tokens));
    p.parse(a.argc(), a.argv());
    std::vector<IRSystem::SystemId> pipeline;
    IREngine::detail::appendCaptureSystems(
        pipeline,
        p,
        kCaptureShots,
        settleFrames,
        [&record](auto &target, int warmupFrames, const auto &shots, int settle) {
            record.warmupFrames_ = warmupFrames;
            record.settleFrames_ = settle;
            record.shots_ = shots;
            record.numShots_ = std::size(shots);
            target.push_back(kScreenshotSystem);
        },
        [&record](auto &target, int frames) {
            record.recordFrames_ = frames;
            target.push_back(kRecordSystem);
        }
    );
    return pipeline;
}

TEST(IRArgsAutoProfileTest, AppendCaptureSystemsForwardsBothParsedCountsAndTheSettleCount) {
    CaptureAppendRecord record;
    const auto pipeline = appendCaptureSystemsFrom(
        {"prog", "--auto-screenshot", "7", "--auto-record", "90"},
        5,
        record
    );
    EXPECT_EQ(pipeline, (std::vector<IRSystem::SystemId>{kScreenshotSystem, kRecordSystem}));
    EXPECT_EQ(record.warmupFrames_, 7);
    EXPECT_EQ(record.settleFrames_, 5);
    EXPECT_EQ(record.shots_, kCaptureShots);
    EXPECT_EQ(record.numShots_, std::size(kCaptureShots));
    EXPECT_EQ(record.recordFrames_, 90);
}

TEST(IRArgsAutoProfileTest, AppendCaptureSystemsPassesZeroForTheAbsentCapture) {
    CaptureAppendRecord screenshotOnly;
    appendCaptureSystemsFrom({"prog", "--auto-screenshot", "12"}, 3, screenshotOnly);
    EXPECT_EQ(screenshotOnly.warmupFrames_, 12);
    EXPECT_EQ(screenshotOnly.recordFrames_, 0);

    CaptureAppendRecord recordOnly;
    appendCaptureSystemsFrom({"prog", "--auto-record", "40"}, 3, recordOnly);
    EXPECT_EQ(recordOnly.warmupFrames_, 0);
    EXPECT_EQ(recordOnly.recordFrames_, 40);
}

// ─────────────────────────────────────────────
// Positionals / standalone path
// ─────────────────────────────────────────────

TEST(IRArgsPositionalTest, FixedPositionalsReadBackByName) {
    Parser p(nullptr, Common::NONE);
    p.positional("baseline", "Baseline PNG");
    p.positional("current", "Current PNG");
    Argv a({"prog", "base.png", "cur.png"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.getPositional("baseline"), "base.png");
    EXPECT_EQ(p.getPositional("current"), "cur.png");
}

TEST(IRArgsPositionalTest, VariadicTailCapturesRemainder) {
    Parser p(nullptr, Common::NONE);
    p.positional("out", "Output file");
    p.variadic("inputs", "Input files", 1);
    Argv a({"prog", "out.png", "a.png", "b.png", "c.png"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.getPositional("out"), "out.png");
    const std::vector<std::string> &all = p.positionalArgs();
    ASSERT_EQ(all.size(), 4u);
    EXPECT_EQ(all[0], "out.png");
    EXPECT_EQ(all[3], "c.png");
}

TEST(IRArgsPositionalDeathTest, TooFewPositionalsExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.positional("baseline", "Baseline PNG");
    p.positional("current", "Current PNG");
    Argv a({"prog", "base.png"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "Expected 2 positional argument"
    );
}

TEST(IRArgsPositionalDeathTest, UnexpectedExtraPositionalExitsWithCode2) {
    Parser p(nullptr, Common::NONE);
    p.positional("baseline", "Baseline PNG");
    Argv a({"prog", "base.png", "extra.png"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "Unexpected positional argument"
    );
}

// ─────────────────────────────────────────────
// --help / usage()
// ─────────────────────────────────────────────

TEST(IRArgsHelpDeathTest, HelpFlagExitsWithCode0) {
    Parser p(nullptr, Common::NONE);
    p.flag("--no-overlay", "Hide the debug overlay");
    Argv a({"prog", "--help"});
    EXPECT_EXIT(p.parse(a.argc(), a.argv()), ::testing::ExitedWithCode(0), "");
}

TEST(IRArgsUsageTest, ContainsRegisteredArgName) {
    Parser p(nullptr, Common::NONE);
    p.flag("--no-overlay", "Hide the debug overlay");
    const std::string text = p.usage();
    EXPECT_NE(text.find("--no-overlay"), std::string::npos);
}

// ─────────────────────────────────────────────
// Multi-value lists coexist with other flags and accept negative values.
// ─────────────────────────────────────────────

TEST(IRArgsFloatListTest, CoexistsWithOtherFlags) {
    Parser p(nullptr, Common::NONE);
    p.flag("--verbose", "A flag");
    p.numbers("--xy", "x y", 2);
    p.integer("--n", "Count", 0);
    Argv a({"prog", "--verbose", "--xy", "3", "4", "--n", "9"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.getFlag("--verbose"));
    EXPECT_EQ(p.getInt("--n"), 9);
    const std::vector<float> &v = p.getFloats("--xy");
    ASSERT_EQ(v.size(), 2u);
    EXPECT_FLOAT_EQ(v[0], 3.0f);
    EXPECT_FLOAT_EQ(v[1], 4.0f);
}

TEST(IRArgsFloatListTest, AcceptsNegativeValues) {
    Parser p(nullptr, Common::NONE);
    p.numbers("--range", "lo hi", 2);
    Argv a({"prog", "--range", "-1.5", "2.5"});
    p.parse(a.argc(), a.argv());
    const std::vector<float> &v = p.getFloats("--range");
    ASSERT_EQ(v.size(), 2u);
    EXPECT_FLOAT_EQ(v[0], -1.5f);
    EXPECT_FLOAT_EQ(v[1], 2.5f);
}

// ─────────────────────────────────────────────
// enumValue() / getEnum() — validated-enum flag coverage in the unified
// IRArgs suite.
// ─────────────────────────────────────────────

TEST(IRArgsEnumTest, AcceptsAllowedValue) {
    Parser p(nullptr, Common::NONE);
    p.enumValue("--debug-overlay", "mode", {"none", "ao", "shadow"}, "none");
    Argv a({"prog", "--debug-overlay", "shadow"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.wasProvided("--debug-overlay"));
    EXPECT_EQ(p.getEnum("--debug-overlay"), "shadow");
}

TEST(IRArgsEnumTest, OmittedReturnsDefault) {
    Parser p(nullptr, Common::NONE);
    p.enumValue("--debug-overlay", "mode", {"none", "ao", "shadow"}, "none");
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_FALSE(p.wasProvided("--debug-overlay"));
    EXPECT_EQ(p.getEnum("--debug-overlay"), "none");
}

TEST(IRArgsEnumTest, InlineEqualsFormAccepted) {
    Parser p(nullptr, Common::NONE);
    p.enumValue("--mode", "mode", {"a", "b", "c"}, "a");
    Argv a({"prog", "--mode=b"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.getEnum("--mode"), "b");
}

TEST(IRArgsEnumTest, SpanMatchesInitializerListValidation) {
    constexpr std::array<const char *, 3> allowed{"none", "ao", "shadow"};
    for (const char *value : allowed) {
        Parser initializerListParser(nullptr, Common::NONE);
        initializerListParser.enumValue("--mode", "mode", {"none", "ao", "shadow"}, "none");
        Argv initializerListArgs({"prog", "--mode", value});
        initializerListParser.parse(initializerListArgs.argc(), initializerListArgs.argv());

        Parser spanParser(nullptr, Common::NONE);
        spanParser.enumValue(
            "--mode",
            "mode",
            std::span<const char *const>(allowed.data(), allowed.size()),
            "none"
        );
        Argv spanArgs({"prog", "--mode", value});
        spanParser.parse(spanArgs.argc(), spanArgs.argv());

        EXPECT_EQ(spanParser.getEnum("--mode"), initializerListParser.getEnum("--mode"));
    }
}

TEST(IRArgsEnumDeathTest, SpanRejectsTheSameValueAsInitializerList) {
    constexpr std::array<const char *, 3> allowed{"none", "ao", "shadow"};
    EXPECT_EXIT(
        {
            Parser p(nullptr, Common::NONE);
            p.enumValue("--mode", "mode", {"none", "ao", "shadow"}, "none");
            Argv a({"prog", "--mode", "bogus"});
            p.parse(a.argc(), a.argv());
        },
        ::testing::ExitedWithCode(2),
        "expects one of \\{none\\|ao\\|shadow\\}, got 'bogus'"
    );
    EXPECT_EXIT(
        {
            Parser p(nullptr, Common::NONE);
            p.enumValue(
                "--mode",
                "mode",
                std::span<const char *const>(allowed.data(), allowed.size()),
                "none"
            );
            Argv a({"prog", "--mode", "bogus"});
            p.parse(a.argc(), a.argv());
        },
        ::testing::ExitedWithCode(2),
        "expects one of \\{none\\|ao\\|shadow\\}, got 'bogus'"
    );
}

} // namespace

// ─────────────────────────────────────────────
// --worker-threads — engine-common worker-pool override
// ─────────────────────────────────────────────

TEST(IRArgsWorkerThreadsTest, SpaceAndInlineFormsReadBack) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--worker-threads", "3"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.wasProvided("--worker-threads"));
    EXPECT_EQ(p.workerThreads(), 3);

    Parser q(nullptr, Common::ENGINE);
    Argv b({"prog", "--worker-threads=0"});
    q.parse(b.argc(), b.argv());
    EXPECT_TRUE(q.wasProvided("--worker-threads"));
    EXPECT_EQ(q.workerThreads(), 0);
}

TEST(IRArgsWorkerThreadsTest, AutoSentinelIsAProvidedValue) {
    // -1 on the command line is a meaningful request ("force auto"), not
    // the absent-flag sentinel.
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--worker-threads", "-1"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.workerThreads(), -1);
    EXPECT_NE(p.workerThreads(), kWorkerThreadsUnset);
}

TEST(IRArgsWorkerThreadsTest, AbsentReadsBackUnsetSentinel) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-screenshot", "5"});
    p.parse(a.argc(), a.argv());
    EXPECT_FALSE(p.wasProvided("--worker-threads"));
    EXPECT_EQ(p.workerThreads(), kWorkerThreadsUnset);
}

// ─────────────────────────────────────────────
// --window-mode / windowMode() — flag > IR_WINDOW_MODE env > empty
// ─────────────────────────────────────────────

using IRTest::ScopedEnv;

TEST(IRArgsWindowModeTest, AbsentWithNoEnvReadsBackEmpty) {
    ScopedEnv env("IR_WINDOW_MODE", nullptr);
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_FALSE(p.wasProvided("--window-mode"));
    EXPECT_EQ(p.getEnum("--window-mode"), "normal");
    EXPECT_EQ(p.windowMode(), "");
}

TEST(IRArgsWindowModeTest, EnvFillsInWhenTheFlagIsAbsent) {
    ScopedEnv env("IR_WINDOW_MODE", "hidden");
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--auto-screenshot"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.windowMode(), "hidden");
}

TEST(IRArgsWindowModeTest, EnvIsPassedThroughUnvalidated) {
    // The engine maps the string and warns on a bad spelling; the parser only
    // relays what the launcher set.
    ScopedEnv env("IR_WINDOW_MODE", "minimized");
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.windowMode(), "minimized");
}

TEST(IRArgsWindowModeTest, EmptyEnvCountsAsUnset) {
    ScopedEnv env("IR_WINDOW_MODE", "");
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.windowMode(), "");
}

TEST(IRArgsWindowModeTest, FlagBeatsEnv) {
    ScopedEnv env("IR_WINDOW_MODE", "hidden");
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--window-mode", "background"});
    p.parse(a.argc(), a.argv());
    EXPECT_TRUE(p.wasProvided("--window-mode"));
    EXPECT_EQ(p.windowMode(), "background");
}

TEST(IRArgsWindowModeTest, InlineFormParses) {
    ScopedEnv env("IR_WINDOW_MODE", nullptr);
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--window-mode=hidden"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.windowMode(), "hidden");
}

TEST(IRArgsWindowModeDeathTest, RejectsAValueOutsideTheSet) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--window-mode", "minimized"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects one of \\{normal\\|background\\|hidden\\|offscreen\\}, got 'minimized'"
    );
}

// Common::NONE drops the engine-common args, so a standalone tool's --help
// never advertises the flag and the parser rejects it as unknown.
void expectStandaloneParserRejects(const char *flag, const char *value) {
    Parser p(nullptr, Common::NONE);
    Argv a({"prog", flag, value});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        std::string("Unknown argument: ") + flag
    );
}

TEST(IRArgsWindowModeDeathTest, StandaloneParserRejectsTheFlag) {
    expectStandaloneParserRejects("--window-mode", "hidden");
}

TEST(IRArgsWorkerThreadsDeathTest, StandaloneParserRejectsTheFlag) {
    expectStandaloneParserRejects("--worker-threads", "2");
}

TEST(IRArgsSubdivisionTest, SpaceAndInlineFormsReadBack) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--subdivision-mode", "position", "--base-subdivisions=3"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.subdivisionMode(), "position");
    EXPECT_EQ(p.baseSubdivisions(), 3);

    Parser q(nullptr, Common::ENGINE);
    Argv b({"prog", "--subdivision-mode=position_only", "--base-subdivisions", "4"});
    q.parse(b.argc(), b.argv());
    EXPECT_EQ(q.subdivisionMode(), "position_only");
    EXPECT_EQ(q.baseSubdivisions(), 4);
}

TEST(IRArgsSubdivisionTest, AbsentReadsBackNoOverride) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog"});
    p.parse(a.argc(), a.argv());
    EXPECT_EQ(p.subdivisionMode(), "");
    EXPECT_EQ(p.baseSubdivisions(), kBaseSubdivisionsUnset);
}

TEST(IRArgsSubdivisionTest, EveryAllowedNameMapsThroughTheRenderNameTable) {
    for (const char *name : {"none", "position", "position_only", "full"}) {
        Parser p(nullptr, Common::ENGINE);
        Argv a({"prog", "--subdivision-mode", name});
        p.parse(a.argc(), a.argv());
        EXPECT_TRUE(IRRender::subdivisionModeFromString(p.subdivisionMode()).has_value());
    }
}

TEST(IRArgsSubdivisionDeathTest, RejectsAValueOutsideTheSet) {
    Parser p(nullptr, Common::ENGINE);
    Argv a({"prog", "--subdivision-mode", "smooth"});
    EXPECT_EXIT(
        p.parse(a.argc(), a.argv()),
        ::testing::ExitedWithCode(2),
        "expects one of \\{none\\|position\\|position_only\\|full\\}, got 'smooth'"
    );
}

TEST(IRArgsSubdivisionDeathTest, StandaloneParserRejectsTheFlags) {
    expectStandaloneParserRejects("--subdivision-mode", "full");
    expectStandaloneParserRejects("--base-subdivisions", "2");
}

TEST(IRArgsExitAfterFramesDeathTest, StandaloneParserRejectsTheFlag) {
    Parser p(nullptr, Common::NONE);
    EXPECT_EQ(p.usage().find("--exit-after-frames"), std::string::npos);
    expectStandaloneParserRejects("--exit-after-frames", "5");
}

// ─────────────────────────────────────────────
// describe() / --describe-args
// ─────────────────────────────────────────────

namespace {

IRAsset::JsonValue parseDescriptor(const Parser &parser) {
    auto parsed = IRAsset::parseJson(parser.describe());
    EXPECT_TRUE(parsed.has_value()) << parser.describe();
    return parsed ? *parsed : IRAsset::JsonValue{};
}

const IRAsset::JsonArray &descriptorOptions(const IRAsset::JsonValue &descriptor) {
    static const IRAsset::JsonArray empty;
    const auto *options = descriptor.find("options");
    return options != nullptr && options->asArray() != nullptr ? *options->asArray() : empty;
}

const IRAsset::JsonValue *descriptorOption(const IRAsset::JsonValue &descriptor, const char *name) {
    for (const auto &option : descriptorOptions(descriptor)) {
        const auto *optionName = option.find("name");
        if (optionName != nullptr && optionName->asString() != nullptr &&
            *optionName->asString() == name) {
            return &option;
        }
    }
    return nullptr;
}

std::string stringField(const IRAsset::JsonValue *object, const char *key) {
    if (object == nullptr) {
        return "<no object>";
    }
    const auto *value = object->find(key);
    return value != nullptr && value->asString() != nullptr ? *value->asString() : "<missing>";
}

std::vector<std::string> optionNames(const IRAsset::JsonValue &descriptor) {
    std::vector<std::string> names;
    for (const auto &option : descriptorOptions(descriptor)) {
        names.push_back(stringField(&option, "name"));
    }
    return names;
}

// One registration of every type, with non-zero defaults where a type has one.
void registerEveryType(Parser &parser) {
    parser.flag("--fast", "Skip the intro");
    parser.integer("--grid", "Grid edge", 7, "-g");
    parser.number("--zoom", "Zoom factor", 1.25f);
    parser.string("--label", "Window label", "main");
    parser.optionalInt("--warmup", "Warmup frames", 12);
    parser.numbers("--sweep", "Sweep from, to, steps", 3);
    parser.enumValue("--theme", "Colour theme", {"dark", "light", "auto"}, "light");
}

TEST(IRArgsDescribeTest, TopLevelCarriesFormatVersionAndDescriptionButNoProgram) {
    Parser p("fog — what it does.");
    EXPECT_EQ(p.describe().find('\n'), std::string::npos);
    const auto descriptor = parseDescriptor(p);
    ASSERT_TRUE(descriptor.isObject());
    EXPECT_EQ(stringField(&descriptor, "format"), "irargs");
    ASSERT_NE(descriptor.find("version"), nullptr);
    EXPECT_EQ(descriptor.find("version")->asInt(), 1);
    EXPECT_EQ(stringField(&descriptor, "description"), "fog — what it does.");
    EXPECT_EQ(descriptor.find("program"), nullptr);
    ASSERT_NE(descriptor.find("positionals"), nullptr);
    EXPECT_TRUE(descriptor.find("positionals")->isArray());
    const auto unnamed = parseDescriptor(Parser{});
    EXPECT_EQ(stringField(&unnamed, "description"), "");
}

TEST(IRArgsDescribeTest, EveryTypeCarriesItsTypedRegistrationDefault) {
    Parser p(nullptr, Common::NONE);
    registerEveryType(p);
    const auto descriptor = parseDescriptor(p);

    const auto *fast = descriptorOption(descriptor, "--fast");
    ASSERT_NE(fast, nullptr);
    EXPECT_EQ(stringField(fast, "type"), "flag");
    EXPECT_EQ(fast->find("default")->asBool(), false);
    EXPECT_TRUE(fast->find("alias")->isNull());

    const auto *grid = descriptorOption(descriptor, "--grid");
    ASSERT_NE(grid, nullptr);
    EXPECT_EQ(stringField(grid, "type"), "int");
    EXPECT_EQ(grid->find("default")->asInt(), 7);
    EXPECT_EQ(stringField(grid, "alias"), "-g");

    const auto *zoom = descriptorOption(descriptor, "--zoom");
    ASSERT_NE(zoom, nullptr);
    EXPECT_EQ(stringField(zoom, "type"), "float");
    EXPECT_EQ(static_cast<float>(*zoom->find("default")->asNumber()), 1.25f);

    const auto *label = descriptorOption(descriptor, "--label");
    ASSERT_NE(label, nullptr);
    EXPECT_EQ(stringField(label, "type"), "string");
    EXPECT_EQ(stringField(label, "default"), "main");

    const auto *warmup = descriptorOption(descriptor, "--warmup");
    ASSERT_NE(warmup, nullptr);
    EXPECT_EQ(stringField(warmup, "type"), "optional_int");
    EXPECT_EQ(warmup->find("bareDefault")->asInt(), 12);
    EXPECT_EQ(warmup->find("default"), nullptr);

    const auto *sweep = descriptorOption(descriptor, "--sweep");
    ASSERT_NE(sweep, nullptr);
    EXPECT_EQ(stringField(sweep, "type"), "float_list");
    EXPECT_EQ(sweep->find("count")->asInt(), 3);
    ASSERT_NE(sweep->find("default")->asArray(), nullptr);
    EXPECT_EQ(sweep->find("default")->asArray()->size(), 3u);
    for (const auto &value : *sweep->find("default")->asArray()) {
        EXPECT_EQ(value.asNumber(), 0.0);
    }

    const auto *theme = descriptorOption(descriptor, "--theme");
    ASSERT_NE(theme, nullptr);
    EXPECT_EQ(stringField(theme, "type"), "enum");
    EXPECT_EQ(stringField(theme, "default"), "light");
    const auto *choices = theme->find("choices")->asArray();
    ASSERT_NE(choices, nullptr);
    std::vector<std::string> choiceNames;
    for (const auto &choice : *choices) {
        choiceNames.push_back(*choice.asString());
    }
    EXPECT_EQ(choiceNames, (std::vector<std::string>{"dark", "light", "auto"}));
}

TEST(IRArgsDescribeTest, EngineIntegerSentinelsAreWrittenAsPlainIntegers) {
    const auto descriptor = parseDescriptor(Parser{});
    const auto *workers = descriptorOption(descriptor, "--worker-threads");
    ASSERT_NE(workers, nullptr);
    EXPECT_EQ(workers->find("default")->asInt(), kWorkerThreadsUnset);
    const auto *subdivisions = descriptorOption(descriptor, "--base-subdivisions");
    ASSERT_NE(subdivisions, nullptr);
    EXPECT_EQ(subdivisions->find("default")->asInt(), kBaseSubdivisionsUnset);
}

TEST(IRArgsDescribeTest, ScopesSeparateBuiltinEngineAndTargetOptions) {
    Parser p;
    p.flag("--mine", "Target option");
    const auto descriptor = parseDescriptor(p);
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--help"), "scope"), "builtin");
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--help"), "alias"), "-h");
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--describe-args"), "scope"), "builtin");
    EXPECT_TRUE(descriptorOption(descriptor, "--describe-args")->find("alias")->isNull());
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--auto-profile"), "scope"), "engine");
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--mine"), "scope"), "target");

    const auto *windowMode = descriptorOption(descriptor, "--window-mode");
    ASSERT_NE(windowMode, nullptr);
    EXPECT_EQ(stringField(windowMode, "scope"), "engine");
    EXPECT_EQ(stringField(windowMode, "type"), "enum");
    EXPECT_EQ(windowMode->find("choices")->asArray()->size(), 4u);
}

TEST(IRArgsDescribeTest, ShadowingRedeclarationKeepsTheEngineSlotAndIsTheOnlyShadow) {
    const auto engineNames = optionNames(parseDescriptor(Parser{}));
    const auto engineSlot = std::find(engineNames.begin(), engineNames.end(), "--auto-profile");
    ASSERT_NE(engineSlot, engineNames.end());

    Parser p;
    p.flag("--auto-profile", "Creation timing switch");
    p.flag("--after", "Registered after the shadow");
    const auto descriptor = parseDescriptor(p);
    const auto names = optionNames(descriptor);
    const auto slot = std::find(names.begin(), names.end(), "--auto-profile");
    ASSERT_NE(slot, names.end());
    EXPECT_EQ(slot - names.begin(), engineSlot - engineNames.begin());
    EXPECT_EQ(names.back(), "--after");

    const auto *shadow = descriptorOption(descriptor, "--auto-profile");
    EXPECT_EQ(stringField(shadow, "scope"), "target");
    EXPECT_EQ(stringField(shadow, "type"), "flag");
    EXPECT_EQ(stringField(shadow, "help"), "Creation timing switch");
    EXPECT_EQ(shadow->find("default")->asBool(), false);
    ASSERT_NE(shadow->find("shadows"), nullptr);
    EXPECT_EQ(shadow->find("shadows")->asBool(), true);
    for (const auto &option : descriptorOptions(descriptor)) {
        if (&option != shadow) {
            EXPECT_EQ(option.find("shadows"), nullptr) << stringField(&option, "name");
        }
    }
}

TEST(IRArgsDescribeTest, OptionsFollowDeclarationOrderNotUsageOrder) {
    Parser p(nullptr, Common::NONE);
    p.flag("--zz", "Declared first");
    p.flag("--aa", "Declared second");
    EXPECT_EQ(
        optionNames(parseDescriptor(p)),
        (std::vector<std::string>{"--help", "--describe-args", "--zz", "--aa"})
    );
    const std::string text = p.usage();
    EXPECT_LT(text.find("--aa"), text.find("--zz"));
}

TEST(IRArgsDescribeTest, PositionalsCarryVariadicMinCount) {
    Parser p(nullptr, Common::NONE);
    p.positional("input", "Input file");
    p.variadic("rest", "More files", 2);
    const auto descriptor = parseDescriptor(p);
    const auto *positionals = descriptor.find("positionals")->asArray();
    ASSERT_NE(positionals, nullptr);
    ASSERT_EQ(positionals->size(), 2u);
    const auto &input = (*positionals)[0];
    EXPECT_EQ(stringField(&input, "name"), "input");
    EXPECT_EQ(stringField(&input, "help"), "Input file");
    EXPECT_EQ(input.find("variadic")->asBool(), false);
    EXPECT_EQ(input.find("minCount")->asInt(), 0);
    const auto &rest = (*positionals)[1];
    EXPECT_EQ(stringField(&rest, "name"), "rest");
    EXPECT_EQ(rest.find("variadic")->asBool(), true);
    EXPECT_EQ(rest.find("minCount")->asInt(), 2);
}

TEST(IRArgsDescribeTest, HelpTextEscapesRoundTripExactly) {
    const std::string help = "Say \"hi\" \\ to C:\\path\nnext\tline\x01"
                             "end é";
    Parser p(nullptr, Common::NONE);
    p.flag("--odd", help.c_str());
    EXPECT_EQ(stringField(descriptorOption(parseDescriptor(p), "--odd"), "help"), help);
}

TEST(IRArgsDescribeTest, ParsingNeverChangesTheDescriptor) {
    Parser p;
    registerEveryType(p);
    const std::string before = p.describe();

    Argv values(
        {"prog",          "--fast", "--grid",           "99", "--zoom", "8.5", "--label", "other",
         "--warmup",      "40",     "--sweep",          "1",  "2",      "3",   "--theme", "dark",
         "--window-mode", "hidden", "--worker-threads", "4"}
    );
    p.parse(values.argc(), values.argv());
    ASSERT_EQ(p.getInt("--grid"), 99);
    ASSERT_EQ(p.getInt("--warmup"), 40);
    ASSERT_EQ(p.getEnum("--theme"), "dark");
    const std::string afterValues = p.describe();

    Argv renamed({"/x/other-name"});
    p.parse(renamed.argc(), renamed.argv());
    const std::string afterRename = p.describe();

    EXPECT_EQ(afterValues, before);
    EXPECT_EQ(afterRename, before);
    const auto descriptor = parseDescriptor(p);
    EXPECT_EQ(descriptorOption(descriptor, "--grid")->find("default")->asInt(), 7);
    EXPECT_EQ(
        static_cast<float>(*descriptorOption(descriptor, "--zoom")->find("default")->asNumber()),
        1.25f
    );
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--label"), "default"), "main");
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--theme"), "default"), "light");
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--window-mode"), "default"), "normal");
}

TEST(IRArgsDescribeTest, StandaloneParserListsOnlyBuiltinsAndItsOwnOptions) {
    Parser p(nullptr, Common::NONE);
    p.integer("--threshold", "Per-channel tolerance", 0);
    const auto descriptor = parseDescriptor(p);
    EXPECT_EQ(
        optionNames(descriptor),
        (std::vector<std::string>{"--help", "--describe-args", "--threshold"})
    );
    EXPECT_EQ(stringField(descriptorOption(descriptor, "--threshold"), "scope"), "target");
}

TEST(IRArgsDescribeDeathTest, NonFiniteFloatDefaultAsserts) {
    Parser p(nullptr, Common::NONE);
    EXPECT_DEBUG_DEATH(
        p.number("--zoom", "Zoom", std::numeric_limits<float>::infinity()),
        "default must be finite"
    );
}

TEST(IRArgsDescribeTest, OptionViewReportsBuiltinScope) {
    Parser p;
    p.flag("--mine", "Target option");
    std::vector<std::string> builtins;
    p.forEachOption([&](const Parser::OptionView &option) {
        if (option.scope_ == Scope::BUILTIN) {
            builtins.push_back(option.name_);
        } else if (option.name_ == "--mine") {
            EXPECT_EQ(option.scope_, Scope::TARGET);
        } else {
            EXPECT_EQ(option.scope_, Scope::ENGINE) << option.name_;
        }
    });
    EXPECT_EQ(builtins, (std::vector<std::string>{"--help", "--describe-args"}));
}

// Death-test regexes match the child's stderr, so the statement points stdout
// at stderr before parse() prints.
void parseWithStdoutOnStderr(Parser &parser, std::vector<std::string> tokens) {
    std::fflush(stdout);
    ::dup2(2, 1);
    Argv args(std::move(tokens));
    parser.parse(args.argc(), args.argv());
}

TEST(IRArgsDescribeDeathTest, DescribeArgsPrintsTheDescriptorAndExitsWithCode0) {
    Parser p;
    EXPECT_EXIT(
        parseWithStdoutOnStderr(p, {"prog", "--describe-args"}),
        ::testing::ExitedWithCode(0),
        "^.\"format\":\"irargs\""
    );
}

TEST(IRArgsDescribeDeathTest, HelpWinsInEitherOrder) {
    Parser p;
    for (const auto &tokens : std::vector<std::vector<std::string>>{
             {"prog", "--describe-args", "--help"},
             {"prog", "--help", "--describe-args"},
             {"prog", "-h", "--describe-args"},
         }) {
        EXPECT_EXIT(
            parseWithStdoutOnStderr(p, tokens),
            ::testing::ExitedWithCode(0),
            "^Usage: prog"
        ) << tokens[1]
          << " " << tokens[2];
    }
}

TEST(IRArgsDescribeDeathTest, DescribeArgsExitsBeforeValidatingOtherTokens) {
    Parser p;
    EXPECT_EXIT(
        parseWithStdoutOnStderr(p, {"prog", "--describe-args", "--no-such-arg"}),
        ::testing::ExitedWithCode(0),
        "^.\"format\":\"irargs\""
    );
}

} // namespace
