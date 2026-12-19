#include <irreden/ir_args.hpp>
#include <irreden/ir_catalog.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <variant>

namespace {

using IRCatalog::LaunchDescriptorStatus;

// One option of every schema-v1 type plus a positional. Each INVALID case
// edits exactly one substring of this text, so the check it names is the one
// that fires.
const std::string kGoodDescriptor = R"json({
  "format": "irargs",
  "version": 1,
  "description": "Fixture target",
  "options": [
    {"name": "--help", "alias": "-h", "type": "flag", "scope": "builtin", "help": "Show help", "default": false},
    {"name": "--grid", "alias": null, "type": "int", "scope": "target", "help": "Grid edge", "default": 7},
    {"name": "--zoom", "alias": null, "type": "float", "scope": "target", "help": "Zoom", "default": 1.25},
    {"name": "--config-preset", "alias": null, "type": "string", "scope": "engine", "help": "Preset", "default": ""},
    {"name": "--auto-screenshot", "alias": null, "type": "optional_int", "scope": "engine", "help": "Capture", "bareDefault": 10},
    {"name": "--sweep", "alias": null, "type": "float_list", "scope": "target", "help": "Sweep", "count": 3, "default": [0, 0, 0]},
    {"name": "--window-mode", "alias": null, "type": "enum", "scope": "engine", "help": "Mode", "default": "normal", "choices": ["normal", "background", "hidden", "offscreen"]},
    {"name": "--auto-profile", "alias": null, "type": "flag", "scope": "target", "help": "Profile", "default": false, "shadows": true}
  ],
  "positionals": [
    {"name": "input", "help": "Input file", "variadic": false, "minCount": 0}
  ]
})json";

std::string replaced(std::string text, const std::string &from, const std::string &to) {
    const auto at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

class LaunchDescriptorTest : public testing::Test {
  protected:
    LaunchDescriptorTest()
        : m_dir(std::filesystem::temp_directory_path() / "ir_catalog_launch_descriptor_test") {
        std::error_code error;
        std::filesystem::remove_all(m_dir, error);
        std::filesystem::create_directories(m_dir);
        m_exe = m_dir / "IRFixture";
        writeFile(m_exe, "exe");
        m_descriptor = m_dir / "IRFixture.irargs.json";
    }

    ~LaunchDescriptorTest() override {
        std::error_code error;
        std::filesystem::remove_all(m_dir, error);
    }

    static void writeFile(const std::filesystem::path &path, const std::string &text) {
        std::ofstream output(path, std::ios::binary);
        ASSERT_TRUE(output) << path;
        output << text;
    }

    // Writes the descriptor and dates it `offset` from the executable.
    IRCatalog::LaunchDescriptorRead
    read(const std::string &text, std::chrono::seconds offset = std::chrono::seconds(10)) {
        writeFile(m_descriptor, text);
        const auto exeTime = std::filesystem::last_write_time(m_exe);
        std::filesystem::last_write_time(m_descriptor, exeTime + offset);
        return readExisting();
    }

    IRCatalog::LaunchDescriptorRead readExisting() {
        return IRCatalog::readLaunchDescriptor(m_descriptor, exeMtime());
    }

    double exeMtime() const {
        const auto system =
            std::chrono::file_clock::to_sys(std::filesystem::last_write_time(m_exe));
        return std::chrono::duration<double>(system.time_since_epoch()).count();
    }

    std::filesystem::path m_dir;
    std::filesystem::path m_exe;
    std::filesystem::path m_descriptor;
};

TEST_F(LaunchDescriptorTest, NewerValidDescriptorIsFreshWithEveryField) {
    const auto result = read(kGoodDescriptor);
    ASSERT_EQ(result.status_, LaunchDescriptorStatus::FRESH);
    ASSERT_TRUE(result.descriptor_.has_value());
    const auto &descriptor = *result.descriptor_;
    EXPECT_EQ(descriptor.description_, "Fixture target");
    ASSERT_EQ(descriptor.options_.size(), 8u);

    const auto &help = descriptor.options_[0];
    EXPECT_EQ(help.alias_, std::optional<std::string>("-h"));
    EXPECT_EQ(help.scope_, IRCatalog::LaunchOptionScope::BUILTIN);
    EXPECT_EQ(std::get<bool>(help.default_), false);

    const auto &grid = descriptor.options_[1];
    EXPECT_EQ(grid.type_, IRCatalog::LaunchOptionType::INT);
    EXPECT_FALSE(grid.alias_.has_value());
    EXPECT_EQ(std::get<std::int64_t>(grid.default_), 7);

    EXPECT_EQ(std::get<double>(descriptor.options_[2].default_), 1.25);
    EXPECT_EQ(std::get<std::string>(descriptor.options_[3].default_), "");

    const auto &capture = descriptor.options_[4];
    EXPECT_EQ(capture.type_, IRCatalog::LaunchOptionType::OPTIONAL_INT);
    EXPECT_EQ(capture.bareDefault_, 10);
    EXPECT_TRUE(std::holds_alternative<std::monostate>(capture.default_));

    const auto &sweep = descriptor.options_[5];
    EXPECT_EQ(sweep.count_, 3);
    EXPECT_EQ(std::get<std::vector<double>>(sweep.default_).size(), 3u);

    const auto &mode = descriptor.options_[6];
    EXPECT_EQ(mode.choices_.size(), 4u);
    EXPECT_EQ(std::get<std::string>(mode.default_), "normal");

    EXPECT_TRUE(descriptor.options_[7].shadows_);
    EXPECT_FALSE(descriptor.options_[6].shadows_);

    ASSERT_EQ(descriptor.positionals_.size(), 1u);
    EXPECT_EQ(descriptor.positionals_[0].name_, "input");
    EXPECT_FALSE(descriptor.positionals_[0].variadic_);
}

TEST_F(LaunchDescriptorTest, EqualMtimeIsFresh) {
    EXPECT_EQ(
        read(kGoodDescriptor, std::chrono::seconds(0)).status_,
        LaunchDescriptorStatus::FRESH
    );
}

TEST_F(LaunchDescriptorTest, UnknownKeysAreIgnored) {
    const auto result = read(replaced(
        kGoodDescriptor,
        R"("help": "Grid edge",)",
        R"("help": "Grid edge", "unit": "cells",)"
    ));
    EXPECT_EQ(result.status_, LaunchDescriptorStatus::FRESH);
}

TEST_F(LaunchDescriptorTest, NoFileIsMissing) {
    const auto result = readExisting();
    EXPECT_EQ(result.status_, LaunchDescriptorStatus::MISSING);
    EXPECT_FALSE(result.descriptor_.has_value());
}

TEST_F(LaunchDescriptorTest, OlderThanTheExecutableIsStale) {
    const auto result = read(kGoodDescriptor, std::chrono::seconds(-10));
    EXPECT_EQ(result.status_, LaunchDescriptorStatus::STALE);
    EXPECT_FALSE(result.descriptor_.has_value());
}

TEST_F(LaunchDescriptorTest, AnotherVersionIsUnsupported) {
    const auto result = read(replaced(kGoodDescriptor, R"("version": 1)", R"("version": 2)"));
    EXPECT_EQ(result.status_, LaunchDescriptorStatus::UNSUPPORTED_VERSION);
    EXPECT_FALSE(result.descriptor_.has_value());
}

struct InvalidCase {
    const char *label_;
    std::string text_;
};

TEST_F(LaunchDescriptorTest, EachSchemaViolationIsInvalid) {
    const std::string grid =
        R"({"name": "--grid", "alias": null, "type": "int", "scope": "target", "help": "Grid edge", "default": 7})";
    const InvalidCase cases[] = {
        {"truncated JSON", kGoodDescriptor.substr(0, kGoodDescriptor.size() / 2)},
        {"format other",
         replaced(kGoodDescriptor, R"("format": "irargs")", R"("format": "other")")},
        {"version string", replaced(kGoodDescriptor, R"("version": 1)", R"("version": "1")")},
        {"options missing", replaced(kGoodDescriptor, R"("options": [)", R"("opts": [)")},
        {"type bogus", replaced(kGoodDescriptor, R"("type": "int")", R"("type": "bogus")")},
        {"help missing", replaced(kGoodDescriptor, R"("help": "Grid edge", )", "")},
        {"alias missing",
         replaced(
             kGoodDescriptor,
             R"("name": "--grid", "alias": null, )",
             R"("name": "--grid", )"
         )},
        {"enum choices missing",
         replaced(
             kGoodDescriptor,
             R"(, "choices": ["normal", "background", "hidden", "offscreen"])",
             ""
         )},
        {"enum default outside choices",
         replaced(kGoodDescriptor, R"("default": "normal")", R"("default": "fullscreen")")},
        {"float_list count string", replaced(kGoodDescriptor, R"("count": 3)", R"("count": "3")")},
        {"float_list default length",
         replaced(kGoodDescriptor, R"("default": [0, 0, 0])", R"("default": [0, 0])")},
        {"int default missing",
         replaced(
             kGoodDescriptor,
             R"("help": "Grid edge", "default": 7)",
             R"("help": "Grid edge")"
         )},
        {"int default string", replaced(kGoodDescriptor, R"("default": 7)", R"("default": "4")")},
        {"optional_int bareDefault missing",
         replaced(kGoodDescriptor, R"(, "bareDefault": 10)", "")},
        {"optional_int carries default",
         replaced(kGoodDescriptor, R"("bareDefault": 10)", R"("bareDefault": 10, "default": 10)")},
        {"positional minCount missing", replaced(kGoodDescriptor, R"(, "minCount": 0)", "")},
        {"positional variadic string",
         replaced(kGoodDescriptor, R"("variadic": false)", R"("variadic": "yes")")},
        {"duplicate name", replaced(kGoodDescriptor, grid, grid + ",\n    " + grid)},
    };
    for (const auto &invalid : cases) {
        const auto result = read(invalid.text_);
        EXPECT_EQ(result.status_, LaunchDescriptorStatus::INVALID) << invalid.label_;
        EXPECT_FALSE(result.descriptor_.has_value()) << invalid.label_;
    }
}

TEST_F(LaunchDescriptorTest, StatusTypeAndScopeNamesAreTheSchemaSpellings) {
    EXPECT_STREQ(
        IRCatalog::launchDescriptorStatusName(LaunchDescriptorStatus::UNSUPPORTED_VERSION),
        "unsupported"
    );
    EXPECT_STREQ(
        IRCatalog::launchOptionTypeName(IRCatalog::LaunchOptionType::OPTIONAL_INT),
        "optional_int"
    );
    EXPECT_STREQ(
        IRCatalog::launchOptionScopeName(IRCatalog::LaunchOptionScope::BUILTIN),
        "builtin"
    );
}

// The writer (IRArgs) and the reader keep separate spelling tables; this is
// the case that holds them together.
TEST_F(LaunchDescriptorTest, ParserDescribeOutputReadsBackFresh) {
    using IRCatalog::LaunchOptionScope;
    using IRCatalog::LaunchOptionType;
    IRArgs::Parser parser("Round trip");
    parser.flag("--fast", "Skip the intro");
    parser.integer("--grid", "Grid edge", 7, "-g");
    parser.number("--zoom", "Zoom factor", 1.25f);
    parser.string("--label", "Window label", "main");
    parser.optionalInt("--warmup", "Warmup frames", 12);
    parser.numbers("--sweep", "Sweep from, to, steps", 3);
    parser.enumValue("--theme", "Colour theme", {"dark", "light", "auto"}, "light");
    parser.positional("input", "Input file");
    parser.variadic("rest", "Remaining files", 2);

    const auto result = read(parser.describe());
    ASSERT_EQ(result.status_, LaunchDescriptorStatus::FRESH);
    ASSERT_TRUE(result.descriptor_.has_value());
    EXPECT_EQ(result.descriptor_->description_, "Round trip");

    std::map<std::string, const IRCatalog::LaunchOption *> byName;
    for (const auto &option : result.descriptor_->options_) {
        byName[option.name_] = &option;
    }
    const std::map<std::string, std::pair<LaunchOptionType, LaunchOptionScope>> expected{
        {"--help", {LaunchOptionType::FLAG, LaunchOptionScope::BUILTIN}},
        {"--describe-args", {LaunchOptionType::FLAG, LaunchOptionScope::BUILTIN}},
        {"--window-mode", {LaunchOptionType::ENUM, LaunchOptionScope::ENGINE}},
        {"--auto-screenshot", {LaunchOptionType::OPTIONAL_INT, LaunchOptionScope::ENGINE}},
        {"--fast", {LaunchOptionType::FLAG, LaunchOptionScope::TARGET}},
        {"--grid", {LaunchOptionType::INT, LaunchOptionScope::TARGET}},
        {"--zoom", {LaunchOptionType::FLOAT, LaunchOptionScope::TARGET}},
        {"--label", {LaunchOptionType::STRING, LaunchOptionScope::TARGET}},
        {"--warmup", {LaunchOptionType::OPTIONAL_INT, LaunchOptionScope::TARGET}},
        {"--sweep", {LaunchOptionType::FLOAT_LIST, LaunchOptionScope::TARGET}},
        {"--theme", {LaunchOptionType::ENUM, LaunchOptionScope::TARGET}},
    };
    for (const auto &[name, typeAndScope] : expected) {
        const auto found = byName.find(name);
        ASSERT_NE(found, byName.end()) << name;
        EXPECT_EQ(found->second->type_, typeAndScope.first) << name;
        EXPECT_EQ(found->second->scope_, typeAndScope.second) << name;
    }
    EXPECT_EQ(byName.at("--grid")->alias_, std::optional<std::string>("-g"));
    EXPECT_EQ(std::get<std::int64_t>(byName.at("--grid")->default_), 7);
    EXPECT_EQ(byName.at("--warmup")->bareDefault_, 12);
    EXPECT_EQ(byName.at("--sweep")->count_, 3);
    EXPECT_EQ(byName.at("--theme")->choices_, (std::vector<std::string>{"dark", "light", "auto"}));

    const auto &positionals = result.descriptor_->positionals_;
    ASSERT_EQ(positionals.size(), 2u);
    EXPECT_EQ(positionals[0].name_, "input");
    EXPECT_FALSE(positionals[0].variadic_);
    EXPECT_EQ(positionals[1].name_, "rest");
    EXPECT_TRUE(positionals[1].variadic_);
    EXPECT_EQ(positionals[1].minCount_, 2);
}

void writeText(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    ASSERT_TRUE(output) << path;
    output << text;
}

TEST(CatalogLaunchDescriptorScanTest, ScanFillsEachBuiltTargetsDescriptorStatus) {
    const auto base = std::filesystem::temp_directory_path() / "ir_catalog_launch_descriptor_scan";
    std::error_code error;
    std::filesystem::remove_all(base, error);

    writeText(
        base / "creations/demos/described/creation.json",
        R"json({
  "version": 1,
  "name": "Described",
  "targets": [{"name": "IRDescribed"}, {"name": "IRUndescribed"}, {"name": "IRUnbuilt"}]
})json"
    );
    for (const char *name : {"IRDescribed", "IRUndescribed"}) {
        const auto executable = base / "build/demos" / (std::string(name) + ".exe");
        writeText(executable, "exe");
        std::filesystem::permissions(
            executable,
            std::filesystem::perms::owner_exec,
            std::filesystem::perm_options::add,
            error
        );
        ASSERT_FALSE(error);
    }
    const auto descriptor = base / "build/demos/IRDescribed.irargs.json";
    writeText(descriptor, kGoodDescriptor);
    std::filesystem::last_write_time(
        descriptor,
        std::filesystem::last_write_time(base / "build/demos/IRDescribed.exe") +
            std::chrono::seconds(5)
    );

    const IRCatalog::CatalogService service(base);
    const auto catalog = service.scan(".", "build");
    ASSERT_EQ(catalog.creations_.size(), 1u);
    const auto &targets = catalog.creations_[0].targets_;
    ASSERT_EQ(targets.size(), 3u);
    EXPECT_TRUE(targets[0].built_);
    EXPECT_EQ(targets[0].launchDescriptor_.status_, LaunchDescriptorStatus::FRESH);
    ASSERT_TRUE(targets[0].launchDescriptor_.descriptor_.has_value());
    EXPECT_EQ(targets[0].launchDescriptor_.descriptor_->options_.size(), 8u);
    EXPECT_TRUE(targets[1].built_);
    EXPECT_EQ(targets[1].launchDescriptor_.status_, LaunchDescriptorStatus::MISSING);
    EXPECT_FALSE(targets[2].built_);
    EXPECT_EQ(targets[2].launchDescriptor_.status_, LaunchDescriptorStatus::MISSING);

    std::filesystem::remove_all(base, error);
}

} // namespace
