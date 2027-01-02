#include <irreden/world/hand_off.hpp>

#include <irreden/asset/creation_manifest.hpp>
#include <irreden/asset/json_reader.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/utility/path_utils.hpp>
#include <irreden/world/tool_spawn.hpp>

#include <sol/sol.hpp>

#include <algorithm>
#include <string_view>
#include <fstream>
#include <filesystem>
#include <ranges>
#include <utility>

namespace IREngine {

namespace {

bool requestsProfile(const std::vector<std::string> &argv) {
    for (const std::string &arg : argv) {
        const std::string_view view{arg};
        if (view == "--auto-profile" || view.substr(0, 15) == "--auto-profile=") {
            return true;
        }
    }
    return false;
}

constexpr std::size_t kMaxResultFileBytes = 64 * 1024;

struct ResultFile {
    std::optional<std::string> verdict_;
    /// Empty unless the file names the library the loader could not find.
    std::string missingLibrary_;
};

const std::string *stringField(const IRAsset::JsonValue &json, std::string_view key) {
    const IRAsset::JsonValue *value = json.find(key);
    return value == nullptr ? nullptr : value->asString();
}

// The name reaches logs and one-line labels, so a value that is not a short
// printable file name reads as no name.
bool isLibraryName(const std::string &name) {
    constexpr std::size_t kMaxLength = 128;
    return !name.empty() && name.size() <= kMaxLength &&
           std::ranges::all_of(name, [](char c) { return c > ' ' && c <= '~'; });
}

ResultFile readResultFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return {};
    }
    std::string text(kMaxResultFileBytes + 1, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (static_cast<std::size_t>(input.gcount()) > kMaxResultFileBytes) {
        return {};
    }
    text.resize(static_cast<std::size_t>(input.gcount()));
    const auto json = IRAsset::parseJson(text);
    if (!json.has_value()) {
        return {};
    }
    ResultFile result;
    if (const std::string *verdict = stringField(*json, "verdict")) {
        result.verdict_ = *verdict;
    }
    const std::string *reason = stringField(*json, "reason");
    const std::string *library = stringField(*json, "library");
    if (reason != nullptr && *reason == "missing-library" && library != nullptr &&
        isLibraryName(*library)) {
        result.missingLibrary_ = *library;
    }
    return result;
}

std::vector<std::string> wrapperCommand(
    const HandOffEnvironment &environment,
    const std::string &tool,
    const std::vector<std::string> &args
) {
    std::vector<std::string> command;
    command.reserve(args.size() + 2);
    if (!environment.shellPath_.empty()) {
        command.push_back(environment.shellPath_);
    }
    command.push_back(tool);
    command.insert(command.end(), args.begin(), args.end());
    return command;
}

bool exitedZero(const ChildExit &exit) {
    return exit.started_ && exit.exitCode_ == 0;
}

std::string describeExit(const ChildExit &exit) {
    return exit.started_ ? "exit " + std::to_string(exit.exitCode_) : exit.error_;
}

/// `_IR_LEASE_KEPT` in engine/tools/lib/concurrency_helpers.sh.
constexpr int kReleaseKeptLease = 78;

/// Whether a failed `ir-acquire --lease-release` left the lock with its owner. Any
/// status but its own answer can come after the lock has left the owner: a killed
/// process ends with 1 on Windows.
bool failedReleaseKeptLease(const ChildExit &exit) {
    return !exit.started_ || exit.exitCode_ == kReleaseKeptLease;
}

constexpr double kMaxArgvIndex = 4294967295.0;

bool containsNul(const std::vector<std::string> &argv) {
    for (const std::string &arg : argv) {
        if (arg.find('\0') != std::string::npos) {
            return true;
        }
    }
    return false;
}

[[noreturn]] void raise(const std::string &message) {
    throw sol::error{"IREngine.handOff: " + message};
}

std::vector<std::string> parseArgv(const sol::object &argvObject) {
    if (argvObject.get_type() != sol::type::table) {
        raise("argv must be a non-empty array of strings");
    }
    const sol::table argvTable = argvObject.as<sol::table>();
    std::size_t count = 0;
    std::size_t maxIndex = 0;
    for (const auto &[key, value] : argvTable) {
        if (key.get_type() != sol::type::number) {
            raise("argv must be an array; it has a non-integer key");
        }
        const double index = key.as<double>();
        if (index < 1.0) {
            raise("argv must be an array; it has a non-integer key");
        }
        // Converting a double beyond std::size_t's range is undefined, so the
        // range check precedes the cast. No table reaches this bound, so a
        // key past it is necessarily a hole.
        if (index > kMaxArgvIndex) {
            raise("argv must be a dense array; it has holes");
        }
        const auto position = static_cast<std::size_t>(index);
        if (static_cast<double>(position) != index) {
            raise("argv must be an array; it has a non-integer key");
        }
        if (value.get_type() != sol::type::string) {
            raise("argv[" + std::to_string(position) + "] must be a string");
        }
        if (value.as<std::string_view>().find('\0') != std::string_view::npos) {
            raise("argv[" + std::to_string(position) + "] contains a NUL byte");
        }
        ++count;
        if (position > maxIndex) {
            maxIndex = position;
        }
    }
    if (count == 0) {
        raise("argv must be a non-empty array of strings");
    }
    if (maxIndex != count) {
        raise("argv must be a dense array; it has holes");
    }
    std::vector<std::string> argv;
    argv.reserve(count);
    for (std::size_t i = 1; i <= count; ++i) {
        argv.push_back(argvTable.get<std::string>(i));
    }
    return argv;
}

HandOffRequest parseRequest(const sol::object &arg) {
    if (arg.get_type() != sol::type::table) {
        raise("expects a table { argv = {...}, resume = true }");
    }
    const sol::table options = arg.as<sol::table>();
    for (const auto &[key, value] : options) {
        (void)value;
        if (key.get_type() != sol::type::string) {
            raise("request keys must be strings");
        }
        const std::string name = key.as<std::string>();
        if (name != "argv" && name != "resume" && name != "releaseMidi") {
            raise("unknown key '" + name + "'");
        }
    }
    HandOffRequest request;
    request.argv_ = parseArgv(options["argv"]);
    const sol::object resume = options["resume"];
    if (resume.valid() && resume.get_type() != sol::type::lua_nil) {
        if (resume.get_type() != sol::type::boolean) {
            raise("resume must be a boolean");
        }
        if (!resume.as<bool>()) {
            raise("resume = false is not supported; the process always resumes");
        }
    }
    const sol::object releaseMidi = options["releaseMidi"];
    if (releaseMidi.valid() && releaseMidi.get_type() != sol::type::lua_nil) {
        if (releaseMidi.get_type() != sol::type::boolean) {
            raise("releaseMidi must be a boolean");
        }
        request.releaseMidi_ = releaseMidi.as<bool>();
    }
    return request;
}

class ScopedMidiRestore {
  public:
    ScopedMidiRestore(HandOffMidiBracket *bracket, HandOffResult &result)
        : m_bracket(bracket)
        , m_result(result) {}

    ~ScopedMidiRestore() {
        restore();
    }

    void restore() {
        if (m_bracket == nullptr) {
            return;
        }
        m_result.midiLost_ = m_bracket->restore();
        m_bracket = nullptr;
    }

  private:
    HandOffMidiBracket *m_bracket;
    HandOffResult &m_result;
};

} // namespace

HandOffEnvironment HandOffEnvironment::fromProcess() {
    HandOffEnvironment environment;
    environment.wrapperPath_ = IRUtility::envString("IR_RUN_WRAPPER");
    environment.shellPath_ = IRUtility::envString("IR_RUN_BASH");
#ifdef _WIN32
    environment.shellRequired_ = true;
#endif
    environment.leaseToken_ = IRUtility::envString("IR_RUN_LOCK_TOKEN");
    environment.acquireToolPath_ = IRUtility::envString("IR_ACQUIRE_TOOL");
    environment.heldVerb_ = IRUtility::envString("IR_ACQUIRE_HELD_VERB");
    return environment;
}

HandOffOutcome runHandOff(
    const HandOffRequest &request,
    const HandOffEnvironment &environment,
    HandOffPlatform &platform,
    const std::optional<std::filesystem::path> &toolRoot,
    HandOffMidiBracket *midiBracket
) {
    HandOffOutcome outcome;
    HandOffResult &result = outcome.result_;
    if (environment.wrapperPath_.empty() ||
        (environment.shellRequired_ && environment.shellPath_.empty())) {
        IRE_LOG_INFO(
            "IREngine.handOff: not launched through ir-run; ignoring the handoff (launch with "
            "fleet-run / ir-run to enable it)"
        );
        result.error_ = "not launched through ir-run";
        return outcome;
    }
    result.supported_ = true;
    if (request.argv_.empty()) {
        result.error_ = "argv is empty";
        return outcome;
    }
    if (!IRAsset::isTargetName(request.argv_.front())) {
        result.error_ = "argv[0] is not a valid target name";
        return outcome;
    }
    // The OS receives each argument NUL-terminated, so an embedded NUL would
    // silently truncate what the child runs.
    if (containsNul(request.argv_)) {
        result.error_ = "argv contains a NUL byte";
        return outcome;
    }
    // A benchmark parent keeps its cpu and perf locks while handed off, so a
    // profiling child would queue on them until its queue timeout.
    if (environment.heldVerb_ == "benchmark" && requestsProfile(request.argv_)) {
        result.error_ = "a benchmark run cannot hand off to an --auto-profile child";
        return outcome;
    }
    const bool holdsLease = !environment.leaseToken_.empty();
    if (holdsLease && environment.acquireToolPath_.empty()) {
        result.error_ = "IR_RUN_LOCK_TOKEN is set without IR_ACQUIRE_TOOL";
        return outcome;
    }

    const std::optional<std::filesystem::path> buildDir =
        toolRoot.has_value() ? std::optional<std::filesystem::path>{*toolRoot / "build"}
                             : std::nullopt;
    std::optional<std::filesystem::path> resultFile;
    if (buildDir.has_value()) {
        resultFile = *buildDir / "ir-run-results" / (request.argv_.front() + ".last.json");
        std::error_code error;
        std::filesystem::create_directories(resultFile->parent_path(), error);
        if (error) {
            result.error_ = "could not create the result-file directory";
            return outcome;
        }
        std::filesystem::remove(*resultFile, error);
        if (error) {
            result.error_ = "could not remove the previous result file";
            return outcome;
        }
    }

    IRE_LOG_INFO("IREngine.handOff: suspending for {}", request.argv_.front());
    platform.drainGpu();
    outcome.suspended_ = true;
    ScopedMidiRestore midiRestore{request.releaseMidi_ ? midiBracket : nullptr, result};
    if (request.releaseMidi_ && midiBracket != nullptr) {
        midiBracket->release();
    }
    if (holdsLease) {
        const ChildExit release = platform.runToExit(wrapperCommand(
            environment,
            environment.acquireToolPath_,
            {"--lease-release", environment.leaseToken_}
        ));
        if (!exitedZero(release)) {
            result.error_ = "could not release the gpu lease (" + describeExit(release) + ")";
            outcome.leaseLost_ = !failedReleaseKeptLease(release);
            if (outcome.leaseLost_) {
                IRE_LOG_ERROR(
                    "IREngine.handOff: {}; closing without rendering again",
                    result.error_
                );
            }
            midiRestore.restore();
            return outcome;
        }
        IRE_LOG_INFO("IREngine.handOff: released the gpu lease");
    }

    std::vector<std::string> runArgs;
    if (buildDir.has_value()) {
        runArgs.insert(runArgs.end(), {"--build-dir", buildDir->string()});
    }
    if (resultFile.has_value()) {
        runArgs.insert(runArgs.end(), {"--result-file", resultFile->string()});
    }
    runArgs.push_back("--");
    runArgs.insert(runArgs.end(), request.argv_.begin(), request.argv_.end());
    const ChildExit child =
        platform.runToExit(wrapperCommand(environment, environment.wrapperPath_, runArgs));
    std::string missingLibrary;
    if (child.started_) {
        result.exitCode_ = child.exitCode_;
        if (resultFile.has_value()) {
            ResultFile written = readResultFile(*resultFile);
            result.verdict_ = std::move(written.verdict_);
            missingLibrary = std::move(written.missingLibrary_);
        }
    }

    if (holdsLease) {
        const ChildExit reacquire = platform.runToExit(wrapperCommand(
            environment,
            environment.acquireToolPath_,
            {"--lease-reacquire", environment.leaseToken_}
        ));
        if (!exitedZero(reacquire)) {
            outcome.leaseLost_ = true;
            result.error_ = "could not reacquire the gpu lease (" + describeExit(reacquire) + ")";
            IRE_LOG_ERROR("IREngine.handOff: {}; closing without rendering again", result.error_);
            midiRestore.restore();
            return outcome;
        }
        IRE_LOG_INFO("IREngine.handOff: reacquired the gpu lease");
    }

    midiRestore.restore();

    if (!child.started_) {
        result.error_ = "the child did not start: " + child.error_;
    } else if (child.exitCode_ != 0 && !missingLibrary.empty()) {
        result.error_ = "missing library " + missingLibrary;
    } else if (child.exitCode_ != 0) {
        result.error_ = "the child exited with " + std::to_string(child.exitCode_);
    } else {
        result.ok_ = true;
    }
    IRE_LOG_INFO("IREngine.handOff: resumed ({})", result.ok_ ? "ok" : result.error_);
    return outcome;
}

HandOffOutcome runHandOff(
    const HandOffRequest &request,
    const HandOffEnvironment &environment,
    HandOffPlatform &platform,
    ToolService &toolService,
    HandOffMidiBracket *midiBracket
) {
    if (toolService.live()) {
        throw std::runtime_error("IREngine.handOff: a tool is still running");
    }
    if (!toolService.root().has_value()) {
        return runHandOff(request, environment, platform, std::nullopt, midiBracket);
    }
    const std::optional<std::filesystem::path> activeRoot = toolService.activeRoot();
    if (!activeRoot.has_value()) {
        HandOffOutcome refused;
        refused.result_.supported_ = true;
        refused.result_.error_ =
            "the active root '" + toolService.activeRootId() + "' is no longer a live worktree";
        return refused;
    }
    return runHandOff(request, environment, platform, activeRoot, midiBracket);
}

void bindHandOffLua(
    IRScript::LuaScript &script, HandOffInvoker invoker, std::function<bool()> isMainThread
) {
    sol::state &lua = script.lua();
    sol::table engine = lua["IREngine"].valid() ? lua["IREngine"].get<sol::table>()
                                                : lua.create_named_table("IREngine");
    engine["handOff"] = IRScript::detail::statefulLuaFunction(
        [invoker = std::move(invoker),
         isMainThread = std::move(isMainThread)](sol::object arg, sol::this_state state) {
            if (!isMainThread()) {
                raise("must be called from the main thread");
            }
            const HandOffResult result = invoker(parseRequest(arg));
            sol::state_view view{state};
            sol::table out = view.create_table();
            out["ok"] = result.ok_;
            out["supported"] = result.supported_;
            if (result.exitCode_.has_value()) {
                out["exitCode"] = *result.exitCode_;
            }
            if (result.verdict_.has_value()) {
                out["verdict"] = *result.verdict_;
            }
            if (!result.error_.empty()) {
                out["error"] = result.error_;
            }
            sol::table midiLost = view.create_table(static_cast<int>(result.midiLost_.size()), 0);
            for (std::size_t i = 0; i < result.midiLost_.size(); ++i) {
                midiLost[i + 1] = result.midiLost_[i];
            }
            out["midiLost"] = midiLost;
            return out;
        }
    );
}

namespace detail {

std::string windowsCommandLine(const std::vector<std::string> &argv) {
    std::string line;
    for (const std::string &arg : argv) {
        if (!line.empty()) {
            line += ' ';
        }
        if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) {
            line += arg;
            continue;
        }
        line += '"';
        std::size_t backslashes = 0;
        for (const char c : arg) {
            if (c == '\\') {
                ++backslashes;
                continue;
            }
            // Backslashes escape only a following quote: double them there,
            // and escape the quote itself.
            line.append(c == '"' ? backslashes * 2 + 1 : backslashes, '\\');
            line += c;
            backslashes = 0;
        }
        // ...and before the closing quote.
        line.append(backslashes * 2, '\\');
        line += '"';
    }
    return line;
}

} // namespace detail

} // namespace IREngine
