#include <irreden/ir_args.hpp>

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// IRArgs invariants are programmer errors (duplicate registration, typed-getter
// mismatch). We assert on a dependency-free macro rather than the engine's
// IR_ASSERT so the standalone tools — img_diff, jitter_probe, lua_codegen —
// can compile this translation unit without linking the engine profiler. The
// Release config defines NDEBUG alongside IR_RELEASE, so assert() and IR_ASSERT
// share the same compiled-out-in-release behavior; in debug both abort/throw on
// the same conditions.
#define IR_ASSERT(cond, msg) assert((cond) && (msg))

namespace IRArgs {

namespace {

// Per-type value placeholder shown after the arg name in --help. FLOAT_LIST
// repeats " <float>" once per declared value so the arity is visible.
std::string placeholderFor(Type type, int listCount) {
    switch (type) {
    case Type::FLAG:
        return "";
    case Type::INT:
        return " <int>";
    case Type::FLOAT:
        return " <float>";
    case Type::STRING:
        return " <value>";
    case Type::OPTIONAL_INT:
        return " [int]";
    case Type::FLOAT_LIST: {
        std::string placeholder;
        for (int k = 0; k < listCount; ++k) {
            placeholder += " <float>";
        }
        return placeholder;
    }
    case Type::ENUM:
        // A generic placeholder keeps the --help left column narrow; the allowed
        // set lives in the arg's help text (and the parse-error diagnostic).
        return " <value>";
    }
    return "";
}

// Whole-token integer parse: rejects an empty token, a leading '+' or
// whitespace, and trailing junk. std::from_chars is the strict primitive.
bool parseIntStrict(const char *token, int &out) {
    const char *end = token + std::strlen(token);
    const auto result = std::from_chars(token, end, out);
    return result.ec == std::errc{} && result.ptr == end && token != end;
}

// Whole-token float parse. Floating-point std::from_chars is unavailable on the
// macOS deployment target, so this wraps std::strtof and requires the end
// pointer to land on the terminator. Leading whitespace and '+' (which strtof
// accepts), out-of-range values, and inf/nan are rejected to match the integer
// form.
bool parseFloatStrict(const char *token, float &out) {
    if (token[0] == '\0' || token[0] == '+' ||
        std::isspace(static_cast<unsigned char>(token[0])) != 0) {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    const float value = std::strtof(token, &end);
    if (end == token || *end != '\0' || errno == ERANGE || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

// Parse exactly `count` comma-separated floats from an inline "--name=a,b,c"
// value into `out`. Returns false when the token count doesn't match. A piece
// that is not a strict float (including the empty tail of "8,") stops the
// parse, sets `pieceInvalid`, and is reported through `badPiece`.
bool splitInlineFloatList(
    const std::string &value,
    int count,
    std::vector<float> &out,
    bool &pieceInvalid,
    std::string &badPiece
) {
    out.clear();
    pieceInvalid = false;
    badPiece.clear();
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t comma = value.find(',', start);
        const std::size_t end = comma == std::string::npos ? value.size() : comma;
        const std::string piece = value.substr(start, end - start);
        float parsed = 0.0f;
        if (!parseFloatStrict(piece.c_str(), parsed)) {
            pieceInvalid = true;
            badPiece = piece;
            return false;
        }
        out.push_back(parsed);
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return static_cast<int>(out.size()) == count;
}

// Split a "--name=value" long option into its name (before the first '=') and
// inline value (after). Returns true when an inline value was present; for any
// other token the whole token is the name and the value is empty. Splitting on
// the first '=' only, so a value may itself contain '='.
bool splitInlineValue(const char *token, std::string &name, std::string &value) {
    std::string t = token != nullptr ? token : "";
    if (t.rfind("--", 0) == 0) {
        const auto eq = t.find('=');
        if (eq != std::string::npos) {
            name = t.substr(0, eq);
            value = t.substr(eq + 1);
            return true;
        }
    }
    name = std::move(t);
    value.clear();
    return false;
}

const char *typeName(Type type) {
    switch (type) {
    case Type::FLAG:
        return "flag";
    case Type::INT:
        return "int";
    case Type::FLOAT:
        return "float";
    case Type::STRING:
        return "string";
    case Type::OPTIONAL_INT:
        return "optional_int";
    case Type::FLOAT_LIST:
        return "float_list";
    case Type::ENUM:
        return "enum";
    }
    return "";
}

const char *scopeName(Scope scope) {
    switch (scope) {
    case Scope::BUILTIN:
        return "builtin";
    case Scope::ENGINE:
        return "engine";
    case Scope::TARGET:
        return "target";
    }
    return "";
}

// JSON string literal. Bytes >= 0x80 pass through, so UTF-8 help text stays
// readable; every other control byte takes a \u00XX escape.
void appendJsonString(std::string &out, const std::string &text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char escape[8];
                std::snprintf(escape, sizeof(escape), "\\u%04x", static_cast<unsigned>(c));
                out += escape;
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

// Shortest text that parses back to the same float; std::to_chars never
// consults the locale.
void appendJsonFloat(std::string &out, float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr);
}

} // namespace

bool isIntegerToken(const std::string &token) {
    int value;
    return token.find('\0') == std::string::npos && parseIntStrict(token.c_str(), value);
}

bool isFloatToken(const std::string &token) {
    float value;
    return token.find('\0') == std::string::npos && parseFloatStrict(token.c_str(), value);
}

Parser::Parser(const char *programDescription, Common common)
    : m_description(programDescription != nullptr ? programDescription : "") {
    // Built-ins — owned by the parser, free for every target.
    flag("--help", "Show this help and exit", "-h");
    flag("--describe-args", "Print this program's options as a JSON launch descriptor and exit");
    for (Entry &e : m_entries) {
        e.scope_ = Scope::BUILTIN;
    }
    if (common == Common::NONE) {
        // Standalone tool: only the built-ins. Caller declares its own flags /
        // positionals; the engine-common args would be misleading noise.
        return;
    }
    const std::size_t firstEngineEntry = m_entries.size();
    // Engine-common args: every engine target that constructs a Parser inherits
    // these (and --help) without re-declaring. The canonical spellings are
    // preserved so existing command lines keep working.
    optionalInt(
        "--auto-screenshot",
        "Headless capture: cycle the shot table then exit; optional warmup frame count",
        kDefaultAutoScreenshotWarmup
    );
    flag("--help-probe", "Drive and verify the standard presentation chrome");
    optionalInt(
        "--auto-record",
        "Headless capture: record an mp4 clip then exit; optional frame count",
        kDefaultAutoRecordFrames
    );
    integer(
        "--exit-after-frames",
        "Close the window after this many rendered frames, allowing normal teardown",
        0
    );
    // Shadowable: a target that declares --auto-profile itself keeps its own
    // shape (a bare flag, a count of UPDATE ticks) and its own consumer.
    optionalInt(
        "--auto-profile",
        "Headless timing: write save_files/profile_report.txt and exit after N rendered "
        "frames (default 300)",
        kDefaultAutoProfileFrames
    );
    m_entries.back().shadowable_ = true;
    flag(
        "--auto-record-realtime",
        "Pace auto-record against wall clock for external audio or MIDI synchronization"
    );
    string(
        "--config-preset",
        "Path to a Lua config preset whose `config` table overlays config.lua",
        ""
    );
    integer(
        "--worker-threads",
        "Worker pool size, overriding config `worker_thread_count`: -1 auto, 0 inline-serial, "
        "N workers",
        kWorkerThreadsUnset
    );
    enumValue(
        "--window-mode",
        "Window presentation: normal (shown, focused) | background (shown, never focused or "
        "activated) | hidden (never shown; renders and captures as usual) | offscreen (hidden, "
        "and the engine renders into its own screen target instead of the swapchain). "
        "Overrides the IR_WINDOW_MODE env var and config `window_mode`",
        {"normal", "background", "hidden", "offscreen"},
        "normal"
    );
    // This standalone parser cannot depend on render; EveryAllowedNameMapsThroughTheRenderNameTable
    // keeps this spelling list aligned with the render table.
    enumValue(
        "--subdivision-mode",
        "Voxel subdivision mode, overriding config `subdivision_mode`: none | position | "
        "position_only | full",
        {"none", "position", "position_only", "full"},
        "full"
    );
    integer(
        "--base-subdivisions",
        "Base voxel-render subdivision count, overriding config `voxel_render_subdivisions`",
        kBaseSubdivisionsUnset
    );
    for (std::size_t i = firstEngineEntry; i < m_entries.size(); ++i) {
        m_entries[i].scope_ = Scope::ENGINE;
    }
}

Parser::Entry &Parser::add(const char *name, const char *help, Type type, const char *shortAlias) {
    IR_ASSERT(
        name != nullptr && std::strncmp(name, "--", 2) == 0,
        "IRArgs: argument name must start with '--'"
    );
    Entry *const existing = find(name);
    IR_ASSERT(
        existing == nullptr || existing->shadowable_,
        "IRArgs: duplicate argument registered"
    );
    IR_ASSERT(
        shortAlias == nullptr || find(shortAlias) == nullptr,
        "IRArgs: duplicate short alias registered"
    );
    Entry entry;
    entry.name_ = name;
    entry.shortAlias_ = shortAlias != nullptr ? shortAlias : "";
    entry.help_ = help != nullptr ? help : "";
    entry.type_ = type;
    if (existing != nullptr && existing->shadowable_) {
        // The replacement is not itself shadowable, so a second
        // re-declaration asserts like any other duplicate.
        entry.shadowed_ = true;
        *existing = std::move(entry);
        return *existing;
    }
    m_entries.push_back(std::move(entry));
    return m_entries.back();
}

Parser &Parser::flag(const char *name, const char *help, const char *shortAlias) {
    Entry &e = add(name, help, Type::FLAG, shortAlias);
    e.boolValue_ = false;
    return *this;
}

Parser &
Parser::integer(const char *name, const char *help, int defaultValue, const char *shortAlias) {
    Entry &e = add(name, help, Type::INT, shortAlias);
    e.intValue_ = defaultValue;
    e.intDefault_ = defaultValue;
    return *this;
}

Parser &
Parser::number(const char *name, const char *help, float defaultValue, const char *shortAlias) {
    Entry &e = add(name, help, Type::FLOAT, shortAlias);
    IR_ASSERT(std::isfinite(defaultValue), "IRArgs: number() default must be finite");
    e.floatValue_ = defaultValue;
    e.floatDefault_ = defaultValue;
    return *this;
}

Parser &Parser::string(
    const char *name, const char *help, const char *defaultValue, const char *shortAlias
) {
    Entry &e = add(name, help, Type::STRING, shortAlias);
    e.stringValue_ = defaultValue != nullptr ? defaultValue : "";
    e.stringDefault_ = e.stringValue_;
    return *this;
}

Parser &
Parser::optionalInt(const char *name, const char *help, int defaultIfBare, const char *shortAlias) {
    Entry &e = add(name, help, Type::OPTIONAL_INT, shortAlias);
    e.optionalIntDefault_ = defaultIfBare;
    e.intValue_ = defaultIfBare;
    return *this;
}

Parser &Parser::numbers(const char *name, const char *help, int count, const char *shortAlias) {
    IR_ASSERT(count > 0, "IRArgs: numbers() requires a positive value count");
    Entry &e = add(name, help, Type::FLOAT_LIST, shortAlias);
    e.listCount_ = count;
    e.floatValues_.assign(static_cast<std::size_t>(count), 0.0f);
    return *this;
}

Parser &Parser::enumValue(
    const char *name,
    const char *help,
    std::initializer_list<const char *> allowed,
    const char *defaultValue,
    const char *shortAlias
) {
    return enumValue(
        name,
        help,
        std::span<const char *const>(allowed.begin(), allowed.size()),
        defaultValue,
        shortAlias
    );
}

Parser &Parser::enumValue(
    const char *name,
    const char *help,
    std::span<const char *const> allowed,
    const char *defaultValue,
    const char *shortAlias
) {
    IR_ASSERT(allowed.size() > 0, "IRArgs: enumValue() needs at least one allowed value");
    Entry &e = add(name, help, Type::ENUM, shortAlias);
    for (const char *a : allowed) {
        e.enumValues_.push_back(a != nullptr ? a : "");
    }
    e.stringValue_ = defaultValue != nullptr ? defaultValue : "";
    e.stringDefault_ = e.stringValue_;
    IR_ASSERT(
        std::find(e.enumValues_.begin(), e.enumValues_.end(), e.stringValue_) !=
            e.enumValues_.end(),
        "IRArgs: enumValue() default must be one of the allowed values"
    );
    return *this;
}

Parser &Parser::positional(const char *name, const char *help) {
    IR_ASSERT(
        m_positionals.empty() || !m_positionals.back().variadic_,
        "IRArgs: a fixed positional cannot follow a variadic one"
    );
    Positional p;
    p.name_ = name != nullptr ? name : "";
    p.help_ = help != nullptr ? help : "";
    m_positionals.push_back(std::move(p));
    return *this;
}

Parser &Parser::variadic(const char *name, const char *help, int minCount) {
    IR_ASSERT(
        m_positionals.empty() || !m_positionals.back().variadic_,
        "IRArgs: only one variadic positional, registered last"
    );
    Positional p;
    p.name_ = name != nullptr ? name : "";
    p.help_ = help != nullptr ? help : "";
    p.variadic_ = true;
    p.minCount_ = minCount;
    m_positionals.push_back(std::move(p));
    return *this;
}

Parser::Entry *Parser::find(const std::string &token) {
    for (Entry &e : m_entries) {
        if (e.name_ == token || (!e.shortAlias_.empty() && e.shortAlias_ == token)) {
            return &e;
        }
    }
    return nullptr;
}

const Parser::Entry *Parser::findByName(const char *name) const {
    for (const Entry &e : m_entries) {
        if (e.name_ == name) {
            return &e;
        }
    }
    return nullptr;
}

void Parser::parse(int argc, char **argv) {
    if (argc > 0 && argv[0] != nullptr) {
        std::string path = argv[0];
        const auto slash = path.find_last_of("/\\");
        m_programName = (slash == std::string::npos) ? path : path.substr(slash + 1);
    }

    // --help / -h takes precedence regardless of position, and must run before
    // any heavy init — so resolve it up front, before mutating any entry. This
    // also keeps usage() reporting the registered defaults rather than values
    // parsed from tokens that happened to precede --help on the line.
    // --describe-args gets its own complete pass after it: folding both into
    // one first-match loop would let `--describe-args --help` skip the help.
    const auto anyTokenNames = [&](const char *builtin) {
        for (int i = 1; i < argc; ++i) {
            std::string name;
            std::string value;
            splitInlineValue(argv[i], name, value);
            const Entry *e = find(name);
            if (e != nullptr && e->name_ == builtin) {
                return true;
            }
        }
        return false;
    };
    if (anyTokenNames("--help")) {
        exitWithUsage(0);
    }
    if (anyTokenNames("--describe-args")) {
        const std::string text = describe() + "\n";
        std::fputs(text.c_str(), stdout);
        std::exit(0);
    }

    m_positionalValues.clear();
    for (int i = 1; i < argc; ++i) {
        std::string name;
        std::string inlineValue;
        const bool hasInline = splitInlineValue(argv[i], name, inlineValue);
        Entry *e = find(name);
        if (e == nullptr) {
            // Not a registered named arg. A dash-led token is an unknown flag;
            // anything else is a positional (its count is validated below).
            if (!name.empty() && name[0] == '-') {
                std::fprintf(stderr, "Unknown argument: %s\n\n", argv[i]);
                exitWithUsage(2);
            }
            m_positionalValues.push_back(argv[i]);
            continue;
        }

        // The value for a value-taking arg comes inline ("--name=value") or as
        // the next token ("--name value"); a missing next token is an error.
        const auto valueFor = [&](const char *expects) -> std::string {
            if (hasInline) {
                return inlineValue;
            }
            if (i + 1 < argc) {
                return argv[++i];
            }
            std::fprintf(stderr, "Argument %s expects %s\n\n", name.c_str(), expects);
            exitWithUsage(2);
        };

        const auto rejectValue = [&](const char *expects, const char *got) {
            std::fprintf(
                stderr,
                "Argument %s expects %s, got '%s'\n\n",
                name.c_str(),
                expects,
                got
            );
            exitWithUsage(2);
        };

        e->provided_ = true;
        switch (e->type_) {
        case Type::FLAG:
            if (hasInline) {
                std::fprintf(stderr, "Argument %s takes no value\n\n", name.c_str());
                exitWithUsage(2);
            }
            e->boolValue_ = true;
            break;
        case Type::INT: {
            const std::string token = valueFor("an integer value");
            if (!parseIntStrict(token.c_str(), e->intValue_)) {
                rejectValue("an integer value", token.c_str());
            }
            break;
        }
        case Type::FLOAT: {
            const std::string token = valueFor("a float value");
            if (!parseFloatStrict(token.c_str(), e->floatValue_)) {
                rejectValue("a float value", token.c_str());
            }
            break;
        }
        case Type::STRING:
            e->stringValue_ = valueFor("a value");
            break;
        case Type::OPTIONAL_INT:
            // An inline value must be a strict integer. Otherwise consume the
            // next token only when it fully parses as a positive integer,
            // leaving it for the loop otherwise; the bare default stays in
            // intValue_.
            if (hasInline) {
                if (!parseIntStrict(inlineValue.c_str(), e->intValue_)) {
                    rejectValue("an integer value", inlineValue.c_str());
                }
                e->providedBare_ = false;
            } else if (i + 1 < argc) {
                int parsed = 0;
                if (parseIntStrict(argv[i + 1], parsed) && parsed > 0) {
                    e->intValue_ = parsed;
                    e->providedBare_ = false;
                    ++i;
                } else {
                    e->intValue_ = e->optionalIntDefault_;
                    e->providedBare_ = true;
                }
            } else {
                e->intValue_ = e->optionalIntDefault_;
                e->providedBare_ = true;
            }
            break;
        case Type::FLOAT_LIST:
            // An inline value is one comma-separated token ("--name=a,b,c");
            // otherwise consume the next listCount_ tokens space-separated. Too
            // few tokens (or a wrong inline count) is a hard parse error so a
            // malformed sweep can't silently run with zeroed values.
            if (hasInline) {
                bool pieceInvalid = false;
                std::string badPiece;
                if (!splitInlineFloatList(
                        inlineValue,
                        e->listCount_,
                        e->floatValues_,
                        pieceInvalid,
                        badPiece
                    )) {
                    if (pieceInvalid) {
                        rejectValue("a float value", badPiece.c_str());
                    } else {
                        std::fprintf(
                            stderr,
                            "Argument %s expects %d comma-separated float values\n\n",
                            name.c_str(),
                            e->listCount_
                        );
                    }
                    exitWithUsage(2);
                }
            } else {
                for (int k = 0; k < e->listCount_; ++k) {
                    if (i + 1 >= argc) {
                        std::fprintf(
                            stderr,
                            "Argument %s expects %d float values\n\n",
                            name.c_str(),
                            e->listCount_
                        );
                        exitWithUsage(2);
                    }
                    const char *token = argv[++i];
                    if (!parseFloatStrict(token, e->floatValues_[static_cast<std::size_t>(k)])) {
                        rejectValue("a float value", token);
                    }
                }
            }
            break;
        case Type::ENUM: {
            // Accepts inline ("--name=value") or the next token; a value outside
            // the registered set is a hard parse error whose diagnostic lists the
            // allowed names, so a typo can't silently fall through to the default.
            const std::string chosen = valueFor("one of the allowed values");
            if (std::find(e->enumValues_.begin(), e->enumValues_.end(), chosen) ==
                e->enumValues_.end()) {
                std::string allowedList;
                for (std::size_t k = 0; k < e->enumValues_.size(); ++k) {
                    allowedList += (k != 0 ? "|" : "") + e->enumValues_[k];
                }
                std::fprintf(
                    stderr,
                    "Argument %s expects one of {%s}, got '%s'\n\n",
                    name.c_str(),
                    allowedList.c_str(),
                    chosen.c_str()
                );
                exitWithUsage(2);
            }
            e->stringValue_ = chosen;
            break;
        }
        }
    }

    // Validate positional count against the declarations.
    std::size_t fixedCount = 0;
    for (const Positional &p : m_positionals) {
        if (!p.variadic_) {
            ++fixedCount;
        }
    }
    const bool hasVariadic = !m_positionals.empty() && m_positionals.back().variadic_;
    const std::size_t minNeeded =
        fixedCount + (hasVariadic ? static_cast<std::size_t>(m_positionals.back().minCount_) : 0);
    if (m_positionalValues.size() < minNeeded) {
        std::fprintf(
            stderr,
            "Expected %s%zu positional argument(s), got %zu\n\n",
            hasVariadic ? "at least " : "",
            minNeeded,
            m_positionalValues.size()
        );
        exitWithUsage(2);
    }
    if (!hasVariadic && m_positionalValues.size() > fixedCount) {
        std::fprintf(
            stderr,
            "Unexpected positional argument: %s\n\n",
            m_positionalValues[fixedCount].c_str()
        );
        exitWithUsage(2);
    }
}

bool Parser::getFlag(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::FLAG,
        "IRArgs: getFlag on unregistered/non-flag arg"
    );
    return e != nullptr && e->boolValue_;
}

int Parser::getInt(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && (e->type_ == Type::INT || e->type_ == Type::OPTIONAL_INT),
        "IRArgs: getInt on unregistered/non-int arg"
    );
    return e != nullptr ? e->intValue_ : 0;
}

float Parser::getFloat(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::FLOAT,
        "IRArgs: getFloat on unregistered/non-float arg"
    );
    return e != nullptr ? e->floatValue_ : 0.0f;
}

std::string Parser::getString(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::STRING,
        "IRArgs: getString on unregistered/non-string arg"
    );
    return e != nullptr ? e->stringValue_ : std::string{};
}

const std::vector<float> &Parser::getFloats(const char *name) const {
    static const std::vector<float> empty;
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::FLOAT_LIST,
        "IRArgs: getFloats on unregistered/non-float-list arg"
    );
    return e != nullptr ? e->floatValues_ : empty;
}

std::string Parser::getEnum(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::ENUM,
        "IRArgs: getEnum on unregistered/non-enum arg"
    );
    return e != nullptr ? e->stringValue_ : std::string{};
}

bool Parser::wasProvided(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(e != nullptr, "IRArgs: wasProvided on unregistered arg");
    return e != nullptr && e->provided_;
}

bool Parser::wasProvidedBare(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(
        e != nullptr && e->type_ == Type::OPTIONAL_INT,
        "IRArgs: wasProvidedBare on unregistered/non-optional-int arg"
    );
    return e != nullptr && e->providedBare_;
}

bool Parser::isShadowed(const char *name) const {
    const Entry *e = findByName(name);
    IR_ASSERT(e != nullptr, "IRArgs: isShadowed on unregistered arg");
    return e != nullptr && e->shadowed_;
}

std::string Parser::getPositional(const char *name) const {
    // Fixed positionals fill the first slots of m_positionalValues in
    // registration order (the variadic tail, if any, captures the rest), so a
    // declaration's index doubles as its value index.
    for (std::size_t i = 0; i < m_positionals.size(); ++i) {
        if (!m_positionals[i].variadic_ && m_positionals[i].name_ == name) {
            return i < m_positionalValues.size() ? m_positionalValues[i] : std::string{};
        }
    }
    IR_ASSERT(false, "IRArgs: getPositional on unregistered positional");
    return std::string{};
}

const std::vector<std::string> &Parser::positionalArgs() const {
    return m_positionalValues;
}

int Parser::autoScreenshotWarmupFrames() const {
    return wasProvided("--auto-screenshot") && !getFlag("--help-probe")
               ? getInt("--auto-screenshot")
               : 0;
}

int Parser::helpProbeWarmupFrames() const {
    return getFlag("--help-probe") && wasProvided("--auto-screenshot") ? getInt("--auto-screenshot")
                                                                       : 0;
}

int Parser::autoRecordFrames() const {
    return wasProvided("--auto-record") ? getInt("--auto-record") : 0;
}

int Parser::exitAfterFrames() const {
    return getInt("--exit-after-frames");
}

int Parser::autoProfileFrames() const {
    return wasProvided("--auto-profile") && !isShadowed("--auto-profile") ? getInt("--auto-profile")
                                                                          : 0;
}

bool Parser::autoProfileBare() const {
    return !isShadowed("--auto-profile") && wasProvidedBare("--auto-profile");
}

bool Parser::autoRecordRealTime() const {
    return getFlag("--auto-record-realtime");
}

bool Parser::isScriptedRun() const {
    return wasProvided("--auto-screenshot") || wasProvided("--auto-record") ||
           wasProvided("--auto-profile") || wasProvided("--auto-record-realtime") ||
           getFlag("--help-probe");
}

std::string Parser::configPreset() const {
    return getString("--config-preset");
}

int Parser::workerThreads() const {
    return wasProvided("--worker-threads") ? getInt("--worker-threads") : kWorkerThreadsUnset;
}

std::string Parser::windowMode() const {
    if (wasProvided("--window-mode")) {
        return getEnum("--window-mode");
    }
    const char *fromEnv = std::getenv("IR_WINDOW_MODE");
    return (fromEnv != nullptr && fromEnv[0] != '\0') ? std::string(fromEnv) : std::string();
}

std::string Parser::subdivisionMode() const {
    return wasProvided("--subdivision-mode") ? getEnum("--subdivision-mode") : std::string();
}

int Parser::baseSubdivisions() const {
    return wasProvided("--base-subdivisions") ? getInt("--base-subdivisions")
                                              : kBaseSubdivisionsUnset;
}

std::string Parser::describe() const {
    std::string out = R"({"format":"irargs","version":1,"description":)";
    appendJsonString(out, m_description);
    out += R"(,"options":[)";
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const Entry &e = m_entries[i];
        out += i == 0 ? "{" : ",{";
        out += R"("name":)";
        appendJsonString(out, e.name_);
        out += R"(,"alias":)";
        if (e.shortAlias_.empty()) {
            out += "null";
        } else {
            appendJsonString(out, e.shortAlias_);
        }
        out += R"(,"type":")";
        out += typeName(e.type_);
        out += R"(","scope":")";
        out += scopeName(e.scope_);
        out += R"(","help":)";
        appendJsonString(out, e.help_);
        switch (e.type_) {
        case Type::FLAG:
            out += R"(,"default":false)";
            break;
        case Type::INT:
            out += R"(,"default":)" + std::to_string(e.intDefault_);
            break;
        case Type::FLOAT:
            out += R"(,"default":)";
            appendJsonFloat(out, e.floatDefault_);
            break;
        case Type::STRING:
            out += R"(,"default":)";
            appendJsonString(out, e.stringDefault_);
            break;
        case Type::OPTIONAL_INT:
            out += R"(,"bareDefault":)" + std::to_string(e.optionalIntDefault_);
            break;
        case Type::FLOAT_LIST:
            out += R"(,"count":)" + std::to_string(e.listCount_);
            out += R"(,"default":[)";
            for (int k = 0; k < e.listCount_; ++k) {
                out += k == 0 ? "0" : ",0";
            }
            out += "]";
            break;
        case Type::ENUM:
            out += R"(,"default":)";
            appendJsonString(out, e.stringDefault_);
            out += R"(,"choices":[)";
            for (std::size_t k = 0; k < e.enumValues_.size(); ++k) {
                if (k != 0) {
                    out += ",";
                }
                appendJsonString(out, e.enumValues_[k]);
            }
            out += "]";
            break;
        }
        if (e.shadowed_) {
            out += R"(,"shadows":true)";
        }
        out += "}";
    }
    out += R"(],"positionals":[)";
    for (std::size_t i = 0; i < m_positionals.size(); ++i) {
        const Positional &p = m_positionals[i];
        out += i == 0 ? "{" : ",{";
        out += R"("name":)";
        appendJsonString(out, p.name_);
        out += R"(,"help":)";
        appendJsonString(out, p.help_);
        out += R"(,"variadic":)";
        out += p.variadic_ ? "true" : "false";
        out += R"(,"minCount":)" + std::to_string(p.minCount_);
        out += "}";
    }
    out += "]}";
    return out;
}

std::string Parser::usage() const {
    // Sort by name for stable, scannable output; the registration order is an
    // implementation detail no reader should have to track.
    std::vector<const Entry *> sorted;
    sorted.reserve(m_entries.size());
    for (const Entry &e : m_entries) {
        sorted.push_back(&e);
    }
    std::sort(sorted.begin(), sorted.end(), [](const Entry *a, const Entry *b) {
        return a->name_ < b->name_;
    });

    // Build each left column ("--name, -a <value>") and find the widest so the
    // help text aligns into a second column. Positional names share the same
    // width so both sections line up.
    std::vector<std::string> leftCols;
    leftCols.reserve(sorted.size());
    std::size_t widest = 0;
    for (const Entry *e : sorted) {
        std::string left = e->name_;
        if (!e->shortAlias_.empty()) {
            left += ", " + e->shortAlias_;
        }
        left += placeholderFor(e->type_, e->listCount_);
        if (left.size() > widest) {
            widest = left.size();
        }
        leftCols.push_back(std::move(left));
    }
    for (const Positional &p : m_positionals) {
        if (p.name_.size() > widest) {
            widest = p.name_.size();
        }
    }

    // Usage line: positional placeholders trail the [options] marker, with the
    // variadic tail shown as "<name>...".
    std::string out = "Usage: " + m_programName + " [options]";
    for (const Positional &p : m_positionals) {
        out += " <" + p.name_ + (p.variadic_ ? ">..." : ">");
    }
    out += "\n";
    if (!m_description.empty()) {
        out += "\n" + m_description + "\n";
    }
    out += "\nOptions:\n";
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        out += "  " + leftCols[i];
        out += std::string(widest - leftCols[i].size() + 2, ' ');
        out += sorted[i]->help_;
        out += "\n";
    }
    if (!m_positionals.empty()) {
        out += "\nPositional arguments:\n";
        for (const Positional &p : m_positionals) {
            out += "  " + p.name_;
            out += std::string(widest - p.name_.size() + 2, ' ');
            out += p.help_;
            out += "\n";
        }
    }
    return out;
}

void Parser::exitWithUsage(int code) const {
    const std::string text = usage();
    std::fputs(text.c_str(), code == 0 ? stdout : stderr);
    std::exit(code);
}

} // namespace IRArgs
