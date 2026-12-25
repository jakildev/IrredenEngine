#ifndef IR_ARGS_H
#define IR_ARGS_H

#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <vector>

// IRArgs — declarative command-line argument framework.
//
//     IRArgs::Parser args("my_demo — what it does.");
//     args.flag("--no-overlay", "Hide the debug overlay");
//     args.integer("--grid-size", "Grid edge in cells", 64);
//     args.parse(argc, argv);
//     if (args.getFlag("--no-overlay")) ...
//     int n = args.getInt("--grid-size");
//
// Standalone tools that don't run the engine loop construct the parser in
// no-common-args mode (so --help doesn't advertise --auto-screenshot /
// --auto-record / --config-preset / --worker-threads / --window-mode /
// --subdivision-mode / --base-subdivisions) and take
// positional arguments:
//
//     IRArgs::Parser args("img_diff — highlight PNG drift.", IRArgs::Common::NONE);
//     args.integer("--threshold", "Per-channel tolerance", 0);
//     args.positional("baseline", "Baseline PNG");
//     args.positional("current", "Current PNG");
//     args.positional("out_diff", "Output diff PNG");
//     args.parse(argc, argv);
//     std::string base = args.getPositional("baseline");
namespace IRArgs {

// The engine-common --auto-screenshot warmup default when the flag is given
// without a trailing frame count.
inline constexpr int kDefaultAutoScreenshotWarmup = 10;
// The engine-common --auto-record capture window (render frames) when the
// flag is given without a trailing count: 180 frames = 3 s of sim time at
// IRConstants::kFPS.
inline constexpr int kDefaultAutoRecordFrames = 180;
// The engine-common --auto-profile window (render frames) when the flag is
// given without a trailing count.
inline constexpr int kDefaultAutoProfileFrames = 300;

// What workerThreads() reports when --worker-threads was absent, so the
// creation's configured `worker_thread_count` stands. Far below any count a
// command line can mean, so an explicit value never collides with it. The
// meaningful values are the engine's own (-1 auto, 0 inline-serial, N
// workers); this header can't name them, since standalone tools compile
// ir_args.cpp with no engine dependency.
inline constexpr int kWorkerThreadsUnset = std::numeric_limits<int>::min();
inline constexpr int kBaseSubdivisionsUnset = std::numeric_limits<int>::min();

// Kind of a registered argument. Drives both the parse rule and the value
// placeholder shown in --help.
enum class Type {
    FLAG,         // boolean switch, no value           (--no-overlay)
    INT,          // takes an integer value             (--grid-size 64)
    FLOAT,        // takes a float value                (--zoom 4.0)
    STRING,       // takes a string value               (--config-preset path.lua)
    OPTIONAL_INT, // switch with an optional trailing int (--auto-screenshot [frames])
    FLOAT_LIST,   // takes a fixed count of float values  (--sweep-yaw 0 360 8)
    ENUM,         // one value from a fixed set           (--debug-overlay shadow)
};

// Input fields use the same whole-token and range checks as parse()
// without terminating the process on an unfinished edit.
bool isIntegerToken(const std::string &token);
bool isFloatToken(const std::string &token);

// Which built-in args the constructor pre-registers. ENGINE (the default) adds
// the engine-common args; NONE adds only the built-ins (--help / -h and
// --describe-args), for standalone tools that don't run the engine loop and
// shouldn't advertise --auto-screenshot / --exit-after-frames / --config-preset.
enum class Common {
    ENGINE,
    NONE,
};

// Who declared an option. BUILTIN is the parser's own (--help,
// --describe-args), ENGINE an engine-common arg the target did not shadow, and
// TARGET everything the target registered, including a shadowing
// re-declaration.
enum class Scope {
    BUILTIN,
    ENGINE,
    TARGET,
};

class Parser {
  public:
    // `programDescription` is an optional one-line summary printed under the
    // usage header. The constructor always pre-registers the built-ins --help /
    // -h and --describe-args. With Common::ENGINE (the default) it also pre-registers the
    // engine-common args (--auto-screenshot, --exit-after-frames,
    // --config-preset) so every engine target inherits them without
    // re-declaring; with Common::NONE it does not, for standalone tools (see
    // the header example).
    explicit Parser(const char *programDescription = nullptr, Common common = Common::ENGINE);

    // Declarative registration. All return *this so calls can chain.
    // `name` must start with "--"; `shortAlias` is an optional single-dash
    // alias such as "-z" (nullptr for none). Registering a duplicate name
    // asserts in debug, with one exception: the first re-declaration of a
    // shadowable engine-common arg (only --auto-profile) replaces the engine's
    // specification whole — type, default, help — and isShadowed() reports it.
    Parser &flag(const char *name, const char *help, const char *shortAlias = nullptr);
    Parser &
    integer(const char *name, const char *help, int defaultValue, const char *shortAlias = nullptr);
    Parser &number(
        const char *name, const char *help, float defaultValue, const char *shortAlias = nullptr
    );
    Parser &string(
        const char *name,
        const char *help,
        const char *defaultValue,
        const char *shortAlias = nullptr
    );
    // A switch that may carry an optional trailing positive integer; when the
    // value is omitted the arg resolves to `defaultIfBare`. wasProvided() still
    // reports whether the switch itself appeared.
    Parser &optionalInt(
        const char *name, const char *help, int defaultIfBare, const char *shortAlias = nullptr
    );
    // A flag that consumes exactly `count` float values, given space-separated
    // ("--sweep-yaw 0 360 8") or as one comma-separated inline token
    // ("--sweep-yaw=0,360,8"). `count` must be positive; too few values (or a
    // wrong inline count) is a parse error. Read back with getFloats(); each
    // value defaults to 0 until provided. Integer-valued slots are recovered by
    // the caller via static_cast<int> on the float.
    Parser &
    numbers(const char *name, const char *help, int count, const char *shortAlias = nullptr);
    // A value restricted to one of `allowed` (the accepted set). A value outside
    // the set is a hard parse error (exit 2) whose diagnostic lists the allowed
    // names. `defaultValue` must be one of `allowed` (asserted in debug) and is
    // what getEnum() returns when the arg is omitted. Read back with getEnum()
    // and map the string to your C++ enum at the call site — the CLI stays
    // string-named while the C++ side stays a typed enum (the cpp-lua-enums.md
    // "enum, not string-match" rule applied at the CLI edge). The allowed set
    // belongs in the help text too, since --help shows only a generic <value>.
    Parser &enumValue(
        const char *name,
        const char *help,
        std::initializer_list<const char *> allowed,
        const char *defaultValue,
        const char *shortAlias = nullptr
    );
    Parser &enumValue(
        const char *name,
        const char *help,
        std::span<const char *const> allowed,
        const char *defaultValue,
        const char *shortAlias = nullptr
    );

    // Positional arguments (ordered, no leading dash). Register one fixed
    // positional with `positional`; declare a trailing variable-count tail with
    // `variadic` (which must be the last positional registered and captures all
    // remaining positionals, requiring at least `minCount`). `name` is the
    // placeholder shown in --help; access values after parse() via
    // getPositional(name) (fixed) or positionalArgs() (all, in order).
    Parser &positional(const char *name, const char *help);
    Parser &variadic(const char *name, const char *help, int minCount = 0);

    // Parse argv (argv[0] is the program path and is skipped). Value-taking args
    // accept both "--name value" and "--name=value". On --help / -h: print usage
    // to stdout and exit(0). Otherwise, on --describe-args: print describe() to
    // stdout and exit(0). Both checks scan the whole line before any value is
    // parsed, so --help wins in either order and no other token is validated.
    // On an unknown arg, a missing value, or too few / many positionals: print
    // the diagnostic + usage to stderr and exit(2).
    void parse(int argc, char **argv);

    // Typed access, valid after parse(). Each returns the registered default
    // when the arg was not supplied. A name/type mismatch asserts in debug.
    bool getFlag(const char *name) const;
    int getInt(const char *name) const;
    float getFloat(const char *name) const;
    std::string getString(const char *name) const;
    // The `count` floats bound to a FLOAT_LIST arg (registered via numbers()),
    // in command-line order. Returns the registered all-zero defaults when the
    // arg was not supplied.
    const std::vector<float> &getFloats(const char *name) const;
    // The chosen value of an ENUM arg (one of its registered `allowed` set), or
    // the registered default when the arg was omitted.
    std::string getEnum(const char *name) const;

    // True when the arg appeared on the command line (vs. resolved to its
    // default). The honest "present?" signal for OPTIONAL_INT switches such as
    // --auto-screenshot, where presence alone changes behavior.
    bool wasProvided(const char *name) const;

    // True when an OPTIONAL_INT arg appeared without an inline or trailing
    // integer value. Asserts when `name` is not an OPTIONAL_INT arg.
    bool wasProvidedBare(const char *name) const;

    // True when the target re-declared the shadowable engine-common arg
    // `name`, so its own specification is in force and the engine's consumer
    // of that arg stands down.
    bool isShadowed(const char *name) const;

    // Positional access, valid after parse(). getPositional returns the value
    // bound to a fixed positional by name (asserts in debug if `name` wasn't
    // registered via positional()). positionalArgs returns every positional
    // token in command-line order, including the variadic tail.
    std::string getPositional(const char *name) const;
    const std::vector<std::string> &positionalArgs() const;

    // Engine-common convenience accessors — read the pre-registered common args
    // with their canonical semantics so every target drives them identically:
    //   - 0 when --auto-screenshot is absent (the established "not requested"
    //     sentinel), else the warmup frame count.
    //   - 0 when --auto-record is absent, else the capture window in render
    //     frames (kDefaultAutoRecordFrames for the bare switch).
    //   - 0 when --exit-after-frames is absent, else the requested render-frame
    //     limit.
    //   - 0 when --auto-profile is absent or shadowed, else the profile window
    //     in render frames (kDefaultAutoProfileFrames for the bare switch). A
    //     target that shadows the arg reads its own declaration back instead.
    //   - autoProfileBare(): true only when the engine's --auto-profile is in
    //     force and its last occurrence carried no count; false when absent,
    //     counted (including an explicit 300), or shadowed.
    //   - empty string when --config-preset is absent, else the path.
    //   - kWorkerThreadsUnset when --worker-threads is absent, else the
    //     requested worker count: -1 for auto, 0 for inline-serial, N for an
    //     N-worker pool.
    //   - the --window-mode value when the flag was given, else the
    //     IR_WINDOW_MODE environment variable when set and non-empty (verbatim,
    //     unvalidated — the engine maps and warns), else the empty string so
    //     the creation's configured `window_mode` stands. The env rung exists
    //     for launchers (ir-run) that must keep unattended demos off the
    //     screen without editing every call site.
    //   - empty string / kBaseSubdivisionsUnset when the subdivision flags
    //     are absent, so the configured values stand.
    int autoScreenshotWarmupFrames() const;
    int helpProbeWarmupFrames() const;
    int autoRecordFrames() const;
    int exitAfterFrames() const;
    int autoProfileFrames() const;
    bool autoProfileBare() const;
    bool autoRecordRealTime() const;
    /// True when any automated capture or profiling verb was supplied,
    /// independent of its parsed frame count.
    bool isScriptedRun() const;
    std::string configPreset() const;
    int workerThreads() const;
    std::string windowMode() const;
    std::string subdivisionMode() const;
    int baseSubdivisions() const;

    // The auto-generated usage text (exactly what --help prints).
    std::string usage() const;

    // The versioned JSON launch descriptor (exactly what --describe-args
    // prints, minus the trailing newline): every option in declaration order
    // with its registration default, then the positionals. A pure function of
    // the registrations — parse() never changes it, and it carries no program
    // name. Schema: docs/design/engine-launcher.md "Launch descriptor".
    std::string describe() const;

    // Borrow the active declarations in registration order. Values supplied
    // on the command line never change the shape or the bare-switch default.
    struct OptionView {
        const std::string &name_;
        Type type_;
        const std::string &help_;
        const std::vector<std::string> &enumValues_;
        int listCount_;
        int optionalIntDefault_;
        Scope scope_;
    };

    template <typename Visitor> void forEachOption(Visitor &&visit) const {
        for (const Entry &entry : m_entries) {
            visit(
                OptionView{
                    entry.name_,
                    entry.type_,
                    entry.help_,
                    entry.enumValues_,
                    entry.listCount_,
                    entry.optionalIntDefault_,
                    entry.scope_
                }
            );
        }
    }

  private:
    struct Entry {
        std::string name_;
        std::string shortAlias_;
        std::string help_;
        Type type_;
        bool boolValue_ = false;
        int intValue_ = 0;
        int optionalIntDefault_ = 0;
        float floatValue_ = 0.0f;
        std::string stringValue_;
        std::vector<float> floatValues_;      // FLOAT_LIST values (sized to listCount_)
        int listCount_ = 0;                   // FLOAT_LIST arity
        std::vector<std::string> enumValues_; // ENUM: the accepted set
        // Registration defaults. parse() overwrites the value slots, so
        // describe() reads these instead. FLAG (false) and FLOAT_LIST (zeros)
        // defaults follow from the type.
        int intDefault_ = 0;
        float floatDefault_ = 0.0f;
        std::string stringDefault_;
        Scope scope_ = Scope::TARGET;
        bool provided_ = false;
        bool providedBare_ = false;
        bool shadowable_ = false;
        bool shadowed_ = false;
    };

    // A declared positional argument. The `variadic_` tail captures all
    // positionals past the fixed ones (>= minCount_).
    struct Positional {
        std::string name_;
        std::string help_;
        bool variadic_ = false;
        int minCount_ = 0;
    };

    Entry &add(const char *name, const char *help, Type type, const char *shortAlias);
    Entry *find(const std::string &token);
    const Entry *findByName(const char *name) const;
    [[noreturn]] void exitWithUsage(int code) const;

    std::string m_description;
    std::string m_programName = "program";
    std::vector<Entry> m_entries;
    std::vector<Positional> m_positionals;       // declared, fixed then optional variadic tail
    std::vector<std::string> m_positionalValues; // captured at parse, in order
};

} // namespace IRArgs

namespace IREngine {

// The process-global engine argument parser, pre-loaded with the engine-common
// args (--auto-screenshot, --auto-record, --exit-after-frames,
// --config-preset, --worker-threads, --window-mode, --help/-h, --describe-args) by the
// IRArgs::Parser ctor. A launch target registers its own flags on this parser
// BEFORE calling init(argc, argv) — init parses it as its first action — then
// reads results back via args(). See engine/CLAUDE.md "CLI args go through
// IRArgs" for the no-custom-flags / custom-flags patterns. Inline so the
// function-local static is one shared instance across every translation unit.
inline IRArgs::Parser &args() {
    static IRArgs::Parser parser;
    return parser;
}

} // namespace IREngine

#endif /* IR_ARGS_H */
