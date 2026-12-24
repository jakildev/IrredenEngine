// Build-time tool: scans Lua schema files for `IRComponent.register(...)` and
// `IRSystem.registerSystem({...})` calls and emits a C++ header containing
// component structs, Lua bindings, codegen system create-functions, and
// registration helpers. The CODEGEN side of the Lua-driven ECS
// (docs/design/lua-driven-ecs.md).
//
// Components: runs the input as Lua against a stub `IRComponent`
// table whose `register` callback captures every call.
//
// Systems: the `IRSystem.registerSystem` shim captures system
// metadata + the source location of the `tick = function(arch) ... end`
// block via Lua's `lua_getinfo` debug API. The body source is then sliced
// out of the input file, parsed by `system_dsl.{hpp,cpp}` against the DSL
// subset, and emitted as a `IRSystem::createSystem<...>`
// call wrapped in a per-system create function.
//
// Usage: ir_lua_codegen --out <output.hpp> <input1.lua> [input2.lua ...]
//
// Field types supported in CODEGEN mode: int32, float, bool, string, vec3,
// ivec3, vec4. Tables and functions in component schemas are an explicit codegen-time
// error pointing at file/line/field — those fields belong in EVAL mode.
// CODEGEN system bodies may use Lua-defined components plus the reviewed
// engine-component registry in system_dsl.cpp. Other C++-bound types stay in
// EVAL.

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include "system_dsl.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/script/lua_ecs_schema.hpp>
#include <irreden/script/lua_enum_def.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <variant>
#include <vector>

namespace {

using IRLuaCodegen::cppTypeForFieldType;
using IRLuaCodegen::FieldType;

struct Field {
    std::string name_;
    FieldType type_;
    // Packed-vector defaults are held as POD arrays here because the
    // codegen tool links only sol2 + Lua (no engine math); the generated
    // header — which DOES include <irreden/ir_math.hpp> — spells the value as
    // corresponding IRMath literal (renderDefaultLiteral).
    std::variant<
        std::int32_t,
        float,
        bool,
        std::string,
        std::array<float, 3>,
        std::array<std::int32_t, 3>,
        std::array<float, 4>>
        default_;
    int count_ = 1; // above 1 the member is a std::array, each element `default_`
};

struct Component {
    std::string name_;
    std::string sourceFile_;
    std::vector<Field> fields_;
};

struct Capture {
    std::vector<Component> components_;
    std::vector<IRLuaCodegen::SystemRecord> systems_;
    std::string currentSource_;
};

// Caller is the Lua `IRComponent.register` shim. Inspects the schema table
// and either appends a Component to capture or raises a Lua error with a
// schema-pointing message (file/component/field).
// Emit the error immediately to stderr (captured by 2>&1 in subprocess test
// invocations), then throw to stop execution. luaL_error is avoided here
// because it uses longjmp, which is UB when unwinding past C++ objects on
// the stack (sol2 for_each callbacks). LuaJIT's C++ exception integration
// also loses the exception's what() message (uses the Lua stack top instead),
// so we print before throwing.
[[noreturn]] void schemaError(sol::this_state ts, const std::string &message) {
    std::string located = message;
    lua_Debug caller;
    // Level 1 is the Lua code that called the shim. `source` rather than
    // `short_src`, which elides a long path.
    if (lua_getstack(ts, 1, &caller) == 1 && lua_getinfo(ts, "Sl", &caller) != 0 &&
        caller.currentline > 0 && caller.source[0] == '@') {
        located = std::string{caller.source + 1} + ":" + std::to_string(caller.currentline) +
                  ": " + message;
    }
    std::cerr << located << "\n";
    throw std::runtime_error(located);
}

std::string escapeStringLiteral(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char c : s) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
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
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\x%02x", c);
                out += buf;
            } else {
                out.push_back(c);
            }
        }
    }
    out.push_back('"');
    return out;
}

// The `<dir>/` prefix of a path, empty when the path names a bare file.
std::string_view pathDirPrefix(std::string_view path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash + 1);
}

// A path's basename with its last extension stripped. Both `--out`-derived
// names below are built from this, and both must agree byte-for-byte with the
// CMake-side derivations in `cmake/ir_functions.cmake`, which strip the
// extension off `get_filename_component(... NAME)` with `\.[^.]*$` — hence the
// basename-only scope here, so a dot in a parent directory can never eat the
// filename. That regex takes a leading-dot-only stem (`.hpp`) down to empty, so
// the strip is unconditional rather than skipping a dot at position 0; `.hpp`
// is the input the two spellings would otherwise diverge on.
std::string_view pathStem(std::string_view path) {
    std::string_view stem = path.substr(pathDirPrefix(path).size());
    const size_t dot = stem.find_last_of('.');
    return dot == std::string_view::npos ? stem : stem.substr(0, dot);
}

// The per-run namespace identifier. Every symbol the registry block emits
// lives in `IRScript::CodegenRegistry::<runId>`, so two codegen runs linked
// into one binary get distinct mangled names instead of merging.
// Derived from the `--out` stem only — never the resolved path, which is
// host-specific and would make the generated header non-reproducible across
// build trees. Non-identifier bytes become `_`; a leading digit gets a `run_`
// prefix. A stem two runs on a single target share is what
// `--registry-namespace` exists to resolve; CMake catches that half at
// configure time. A stem that sanitizes to a C++ keyword is rejected outright
// — see `isReservedKeyword` and the check at the `--registry-namespace` read.
std::string deriveRunId(std::string_view outPath) {
    const std::string_view stem = pathStem(outPath);
    std::string id;
    id.reserve(stem.size() + 4);
    for (char c : stem) {
        const bool ok =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        id.push_back(ok ? c : '_');
    }
    if (id.empty()) {
        return "run_unnamed";
    }
    if (id[0] >= '0' && id[0] <= '9') {
        id.insert(0, "run_");
    }
    return id;
}

// The per-component link-time claim symbol. Spelled once so the
// header's declaration and the companion .cpp's definition cannot drift apart
// — the symbol name IS the diagnostic a duplicate-symbol link error prints.
std::string claimSymbol(const std::string &componentName) {
    return "C_" + componentName + "_declared_by_more_than_one_codegen_run_in_this_binary";
}

// Fallback path for the companion claims .cpp when `--out-cpp` is absent: the
// `--out` path with its last extension replaced by `_claims.cpp`. Under CMake
// the flag is always passed explicitly (same reason `--registry-namespace` is),
// so this only has to match `cmake/ir_functions.cmake` for a direct CLI run.
std::string deriveClaimsCppPath(std::string_view outPath) {
    return std::string{pathDirPrefix(outPath)} + std::string{pathStem(outPath)} + "_claims.cpp";
}

// A `--registry-namespace` override has to be a bare C++ identifier — it is
// pasted straight into a `namespace <id> {` in the generated header, so a
// qualified or punctuated value would surface as a syntax error in generated
// code rather than as a diagnostic naming the flag.
bool isIdentifier(std::string_view s) {
    if (s.empty())
        return false;
    if (!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z') || s[0] == '_')) {
        return false;
    }
    for (char c : s.substr(1)) {
        const bool ok =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok)
            return false;
    }
    return true;
}

// `isIdentifier` cannot stand in for this: a keyword is identifier-shaped, so
// it passes. A keyword run id emits `namespace template {` and fails the
// *generated* header with "expected identifier or '{'" — a diagnostic naming
// neither the flag nor the caller that chose the id.
//
// The tool owns the check for every entry point rather than mirroring it into
// `ir_functions.cmake`: the tool is what emits the namespace, and it validates
// the id CMake passes as well as one it derives itself, so one list covers the
// CMake path, a manual invocation, and the override. A second ~90-entry list
// in CMake would buy a configure-time error at the price of keeping two
// language-specific copies in step.
bool isReservedKeyword(std::string_view s) {
    // C++20 keywords, including the alternative-token spellings (`and`, `compl`,
    // …), which are equally unusable as a namespace name. Identifiers with
    // special meaning (`final`, `override`, `import`, `module`) are contextual,
    // not reserved, so they are legal here and deliberately absent.
    static constexpr std::string_view kKeywords[] = {
        "alignas",       "alignof",     "and",
        "and_eq",        "asm",         "auto",
        "bitand",        "bitor",       "bool",
        "break",         "case",        "catch",
        "char",          "char16_t",    "char32_t",
        "char8_t",       "class",       "co_await",
        "co_return",     "co_yield",    "compl",
        "concept",       "const",       "const_cast",
        "consteval",     "constexpr",   "constinit",
        "continue",      "decltype",    "default",
        "delete",        "do",          "double",
        "dynamic_cast",  "else",        "enum",
        "explicit",      "export",      "extern",
        "false",         "float",       "for",
        "friend",        "goto",        "if",
        "inline",        "int",         "long",
        "mutable",       "namespace",   "new",
        "noexcept",      "not",         "not_eq",
        "nullptr",       "operator",    "or",
        "or_eq",         "private",     "protected",
        "public",        "register",    "reinterpret_cast",
        "requires",      "return",      "short",
        "signed",        "sizeof",      "static",
        "static_assert", "static_cast", "struct",
        "switch",        "template",    "this",
        "thread_local",  "throw",       "true",
        "try",           "typedef",     "typeid",
        "typename",      "union",       "unsigned",
        "using",         "virtual",     "void",
        "volatile",      "wchar_t",     "while",
        "xor",           "xor_eq",
    };
    for (std::string_view kw : kKeywords) {
        if (kw == s)
            return true;
    }
    return false;
}

// Render a float as a valid C++ float literal — always with a decimal point
// before the `f` suffix (`100f` is a parse error; `100.f` is fine).
std::string renderFloatLiteral(float v) {
    std::ostringstream os;
    os.precision(9);
    os << v;
    std::string s = os.str();
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos) {
        s += ".0";
    }
    s += "f";
    return s;
}

std::string renderDefaultLiteral(const Field &f) {
    switch (f.type_) {
    case FieldType::INT32:
        return std::to_string(std::get<std::int32_t>(f.default_));
    case FieldType::FLOAT:
        return renderFloatLiteral(std::get<float>(f.default_));
    case FieldType::BOOL:
        return std::get<bool>(f.default_) ? "true" : "false";
    case FieldType::STRING:
        return escapeStringLiteral(std::get<std::string>(f.default_));
    case FieldType::VEC3: {
        const auto &v = std::get<std::array<float, 3>>(f.default_);
        return "IRMath::vec3{" + renderFloatLiteral(v[0]) + ", " + renderFloatLiteral(v[1]) + ", " +
               renderFloatLiteral(v[2]) + "}";
    }
    case FieldType::IVEC3: {
        const auto &v = std::get<std::array<std::int32_t, 3>>(f.default_);
        return "IRMath::ivec3{" + std::to_string(v[0]) + ", " + std::to_string(v[1]) + ", " +
               std::to_string(v[2]) + "}";
    }
    case FieldType::VEC4: {
        const auto &v = std::get<std::array<float, 4>>(f.default_);
        return "IRMath::vec4{" + renderFloatLiteral(v[0]) + ", " + renderFloatLiteral(v[1]) + ", " +
               renderFloatLiteral(v[2]) + ", " + renderFloatLiteral(v[3]) + "}";
    }
    }
    return "/*unknown*/";
}

std::string cppMemberType(const Field &f) {
    const std::string element = cppTypeForFieldType(f.type_);
    return f.count_ == 1 ? element
                         : "std::array<" + element + ", " + std::to_string(f.count_) + ">";
}

std::string renderMemberInit(const Field &f) {
    const std::string element = renderDefaultLiteral(f);
    if (f.count_ == 1)
        return element;
    std::string list = "{{" + element;
    for (int i = 1; i < f.count_; ++i) {
        list += ", " + element;
    }
    return list + "}}";
}

// The fields `C.new(...)` takes, in constructor order.
std::vector<Field> scalarFields(const Component &c) {
    std::vector<Field> out;
    std::copy_if(c.fields_.begin(), c.fields_.end(), std::back_inserter(out), [](const Field &f) {
        return f.count_ == 1;
    });
    return out;
}

// One field's override read inside an emitted attach factory. Scalars
// read through `sol::optional<T>` so a missing key or a type-mismatched value
// leaves the schema default in place — the same silently-ignore contract
// `IComponentDataLuaTyped::writeRowFromTable` documents for the EVAL path.
// Packed vector fields have no single `sol::optional` spelling (they accept an
// `{ x, y, z[, w] }` table or an IRMath userdata), so they test for a non-nil value
// and hand it to the shared IRScript converter.
// An array field takes a sequence, under the EVAL column's rule for one.
void emitAttachFieldRead(std::ostream &os, const Field &f, const char *indent) {
    const std::string key = escapeStringLiteral(f.name_);
    if (f.count_ > 1) {
        os << indent << "IRScript::detail::writeNumberSequence<" << cppTypeForFieldType(f.type_)
           << ">(fields->get<sol::object>(" << key << "), value." << f.name_ << "_, "
           << renderDefaultLiteral(f) << ");\n";
        return;
    }
    if (f.type_ == FieldType::VEC4) {
        os << indent << "{\n";
        os << indent << "    sol::object raw = fields->get<sol::object>(" << key << ");\n";
        os << indent
           << "    if (raw.is<IRMath::vec4>() || raw.get_type() == sol::type::table) {\n";
        os << indent << "        value." << f.name_ << "_ = IRScript::quatFromLua(raw);\n";
        os << indent << "    }\n";
        os << indent << "}\n";
        return;
    }
    if (f.type_ == FieldType::VEC3 || f.type_ == FieldType::IVEC3) {
        const char *converter = f.type_ == FieldType::VEC3 ? "vec3FromLua" : "ivec3FromLua";
        os << indent << "{\n";
        os << indent << "    sol::object raw = fields->get<sol::object>(" << key << ");\n";
        os << indent << "    if (raw.valid() && raw.get_type() != sol::type::lua_nil) {\n";
        os << indent << "        value." << f.name_ << "_ = IRScript::" << converter << "(raw);\n";
        os << indent << "    }\n";
        os << indent << "}\n";
        return;
    }
    const std::string cppType = cppTypeForFieldType(f.type_);
    os << indent << "if (sol::optional<" << cppType << "> v = fields->get<sol::optional<" << cppType
       << ">>(" << key << ")) {\n";
    os << indent << "    value." << f.name_ << "_ = *v;\n";
    os << indent << "}\n";
}

// Read a vec3 / ivec3 `{ x, y, z }` (or positional `{1, 2, 3}`) default table
// into 3 components. nil → zeros. Accepts named (x/y/z) or positional (1/2/3)
// keys, matching vec3FromLua / ivec3FromLua on the EVAL side. `T` is `float`
// for vec3 and `std::int32_t` for ivec3 (the int cast truncates toward zero,
// same as a C++ `static_cast<int>`).
template <typename T> std::array<T, 3> readVec3Default(const sol::object &def) {
    if (def.get_type() != sol::type::table) {
        return {T{}, T{}, T{}};
    }
    sol::table t = def.as<sol::table>();
    auto pick = [&](const char *key, int idx) -> T {
        sol::object o = t[key];
        if (!o.valid() || o.get_type() == sol::type::lua_nil) {
            o = t[idx];
        }
        if (o.valid() && o.get_type() == sol::type::number) {
            return static_cast<T>(o.as<double>());
        }
        return T{};
    };
    return {pick("x", 1), pick("y", 2), pick("z", 3)};
}

std::array<float, 4> readVec4Default(const sol::object &def) {
    if (def.get_type() != sol::type::table) {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    sol::table t = def.as<sol::table>();
    auto pick = [&](const char *key, int idx, float fallback) {
        sol::object o = t[key];
        if (!o.valid() || o.get_type() == sol::type::lua_nil) {
            o = t[idx];
        }
        return o.valid() && o.get_type() == sol::type::number ? static_cast<float>(o.as<double>()) : fallback;
    };
    return {pick("x", 1, 0.0f), pick("y", 2, 0.0f), pick("z", 3, 0.0f), pick("w", 4, 1.0f)};
}

Field convertParsedField(
    sol::this_state ts,
    const std::string &componentName,
    const IRScript::LuaEcsSchema::Field &parsed
) {
    Field f;
    f.name_ = parsed.name_;
    f.count_ = parsed.count_;
    const sol::object &defaultVal = parsed.default_;
    if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::INT32) {
        f.type_ = FieldType::INT32;
        f.default_ = defaultVal.get_type() == sol::type::number
                         ? static_cast<std::int32_t>(defaultVal.as<std::int64_t>())
                         : std::int32_t{0};
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::FLOAT) {
        f.type_ = FieldType::FLOAT;
        f.default_ = defaultVal.get_type() == sol::type::number
                         ? static_cast<float>(defaultVal.as<double>())
                         : 0.0f;
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::BOOL) {
        f.type_ = FieldType::BOOL;
        f.default_ = defaultVal.get_type() == sol::type::boolean && defaultVal.as<bool>();
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::STRING) {
        f.type_ = FieldType::STRING;
        f.default_ = defaultVal.get_type() == sol::type::string ? defaultVal.as<std::string>()
                                                                : std::string{};
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::VEC3) {
        f.type_ = FieldType::VEC3;
        f.default_ = readVec3Default<float>(defaultVal);
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::IVEC3) {
        f.type_ = FieldType::IVEC3;
        f.default_ = readVec3Default<std::int32_t>(defaultVal);
    } else if (parsed.kind_ == IRScript::LuaEcsSchema::FieldKind::VEC4) {
        f.type_ = FieldType::VEC4;
        f.default_ = readVec4Default(defaultVal);
    } else {
        schemaError(
            ts,
            "lua_codegen: field '" + componentName + "." + parsed.name_ + "' has type '" +
                IRScript::LuaEcsSchema::fieldKindName(parsed.kind_) +
                "' which is EVAL-only (not supported in CODEGEN)"
        );
    }
    return f;
}

void registerComponentCb(
    sol::this_state ts, Capture &cap, const std::string &name, const sol::table &schema
) {
    for (const auto &engineComponent : IRLuaCodegen::engineComponentRegistry()) {
        if (engineComponent.name_ == name) {
            schemaError(
                ts,
                "lua_codegen: component '" + name +
                    "' is an engine component exposed by the CODEGEN whitelist"
            );
        }
    }
    for (const auto &existing : cap.components_) {
        if (existing.name_ == name) {
            schemaError(
                ts,
                "lua_codegen: duplicate component '" + name +
                    "' (already registered earlier in this codegen run)"
            );
        }
    }
    const auto parsedFields = IRScript::LuaEcsSchema::parseComponentFields(
        name,
        schema,
        [](const sol::object &) -> std::optional<IRScript::LuaEcsSchema::FieldKind> {
            return std::nullopt;
        },
        [ts](const std::string &message) { schemaError(ts, "lua_codegen: " + message); }
    );
    Component comp;
    comp.name_ = name;
    comp.sourceFile_ = cap.currentSource_;
    comp.fields_.reserve(parsedFields.size());
    for (const IRScript::LuaEcsSchema::Field &field : parsedFields) {
        comp.fields_.push_back(convertParsedField(ts, name, field));
    }
    // Lua hash-table iteration order is implementation-defined and not
    // stable across runs. Sort fields alphabetically by name so the
    // generated struct has a deterministic field/constructor order.
    std::sort(comp.fields_.begin(), comp.fields_.end(), [](const Field &a, const Field &b) {
        return a.name_ < b.name_;
    });
    cap.components_.push_back(std::move(comp));
}

// Push the tick function onto the Lua stack and ask `lua_getinfo` for the
// source location. Pops the function as a side effect (the `>` flag in the
// what-string consumes the stack-top function).
void captureTickSource(
    lua_State *L,
    const sol::function &tickFn,
    const std::string &systemName,
    std::string &outSource,
    int &outLineDefined,
    int &outLastLineDefined
) {
    sol::stack::push(L, tickFn);
    lua_Debug ar;
    if (lua_getinfo(L, ">S", &ar) == 0) {
        // `>` already popped the function on failure path per Lua docs.
        schemaError(
            sol::this_state{L},
            "lua_codegen: lua_getinfo failed for system '" + systemName + "' tick function"
        );
    }
    outSource = ar.source ? ar.source : "";
    outLineDefined = ar.linedefined;
    outLastLineDefined = ar.lastlinedefined;
}

// Caller is the Lua `IRSystem.registerSystem` shim. Captures one
// SystemRecord per call. Body source extraction + DSL parsing are deferred
// to writeOutput so the full component registry is available when the
// systems emitter validates `components = {...}` entries.
void registerSystemCb(
    sol::this_state ts, Capture &cap, IRLuaCodegen::SystemMode defaultMode, const sol::table &schema
) {
    const IRScript::LuaEcsSchema::SystemSpec spec =
        IRScript::LuaEcsSchema::parseSystemSpec(schema, [ts](const std::string &message) {
            schemaError(ts, "lua_codegen: " + message);
        });
    const std::string &name = spec.name_;

    IRLuaCodegen::SystemMode resolvedMode = defaultMode;
    if (spec.mode_ == IRScript::LuaEcsSchema::SystemMode::CODEGEN) {
        resolvedMode = IRLuaCodegen::SystemMode::CODEGEN;
    } else if (spec.mode_ == IRScript::LuaEcsSchema::SystemMode::EVAL) {
        resolvedMode = IRLuaCodegen::SystemMode::EVAL;
    }

    std::vector<std::string> components;
    components.reserve(spec.components_.size() + spec.reads_.size());
    for (const IRScript::LuaEcsSchema::ComponentReference &reference : spec.components_) {
        components.push_back(reference.typeName_);
    }
    std::vector<std::string> excludes;
    excludes.reserve(spec.excludes_.size());
    for (const IRScript::LuaEcsSchema::ComponentReference &reference : spec.excludes_) {
        excludes.push_back(reference.typeName_);
    }
    std::vector<std::string> reads;
    reads.reserve(spec.reads_.size());
    for (const IRScript::LuaEcsSchema::ComponentReference &reference : spec.reads_) {
        reads.push_back(reference.typeName_);
    }
    for (const std::string &read : reads) {
        if (std::find(components.begin(), components.end(), read) == components.end()) {
            components.push_back(read);
        }
    }

    static_assert(static_cast<int>(IRLuaCodegen::Concurrency::MAIN_THREAD) == 2);
    const IRLuaCodegen::Concurrency concurrency =
        static_cast<IRLuaCodegen::Concurrency>(spec.concurrency_);

    std::string source;
    int linedefined = 0;
    int lastlinedefined = 0;
    captureTickSource(ts.lua_state(), spec.tick_, name, source, linedefined, lastlinedefined);

    // Lua's `source` for files starts with '@'; strip it. For inline strings
    // (`load("...")`) the source starts with '=' and we reject those — codegen
    // requires a real on-disk file for source extraction.
    if (source.empty() || source[0] != '@') {
        schemaError(
            ts,
            "lua_codegen: system '" + name +
                "' tick must be defined in an on-disk Lua file (got source='" + source + "')"
        );
    }
    std::string file = source.substr(1);

    IRLuaCodegen::SystemRecord rec;
    rec.name_ = name;
    rec.mode_ = resolvedMode;
    rec.concurrency_ = concurrency;
    rec.components_ = std::move(components);
    rec.excludes_ = std::move(excludes);
    rec.reads_ = std::move(reads);
    rec.sourceFile_ = std::move(file);
    rec.linedefined_ = linedefined;
    rec.lastlinedefined_ = lastlinedefined;
    cap.systems_.push_back(std::move(rec));
}

// Convert main.cpp's `Component` registry into the `ComponentSchema` shape
// that system_dsl.hpp consumes. Fields keep their alphabetical order from
// the component registration sort.
std::vector<IRLuaCodegen::ComponentSchema> toComponentSchemas(const std::vector<Component> &comps) {
    std::vector<IRLuaCodegen::ComponentSchema> out;
    const auto &engineComponents = IRLuaCodegen::engineComponentRegistry();
    out.reserve(comps.size() + engineComponents.size());
    for (const auto &c : comps) {
        IRLuaCodegen::ComponentSchema s;
        s.name_ = c.name_;
        s.sourceFile_ = c.sourceFile_;
        s.fields_.reserve(c.fields_.size());
        for (const auto &f : c.fields_) {
            s.fields_.push_back(
                {f.name_,
                 f.type_,
                 "",
                 true,
                 f.count_,
                 f.count_ > 1 ? renderDefaultLiteral(f) : std::string{}}
            );
        }
        out.push_back(std::move(s));
    }
    out.insert(out.end(), engineComponents.begin(), engineComponents.end());
    return out;
}

void writeFile(const std::string &path, const std::string &contents) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "lua_codegen: failed to open output '" << path << "'\n";
        std::exit(2);
    }
    out << contents;
}

// The companion translation unit for the run's component-name claims.
// Emitted unconditionally, even with no components: `irreden_lua_codegen()`
// declares it as an add_custom_command OUTPUT, and CMake requires every
// declared OUTPUT to actually appear.
//
// It includes the generated header rather than re-declaring the symbols, which
// buys two things: the compiler checks the definitions against the header's
// declarations, and every codegen run has a permanent second includer of its
// own header, so no target can quietly acquire a single-TU-only header again.
void writeClaimsCpp(const std::string &cppPath, const std::string &headerPath, Capture &cap) {
    const size_t slash = headerPath.find_last_of("/\\");
    const std::string headerName =
        slash == std::string::npos ? headerPath : headerPath.substr(slash + 1);

    std::ostringstream os;
    os << "// AUTO-GENERATED by cmake/lua_codegen — do not edit by hand.\n";
    os << "// Companion TU for " << headerName << ": holds the single definition of\n";
    os << "// each component-name claim the header declares (#3091).\n\n";
    os << "#include \"" << headerName << "\"\n\n";
    if (!cap.components_.empty()) {
        os << "namespace IRScript::CodegenClaims {\n\n";
        for (const auto &c : cap.components_) {
            os << "const char " << claimSymbol(c.name_) << " = 1;\n";
        }
        os << "\n} // namespace IRScript::CodegenClaims\n";
    }
    writeFile(cppPath, os.str());
}

void writeOutput(
    const std::string &outPath,
    const std::string &cppPath,
    Capture &cap,
    IRLuaCodegen::SystemMode defaultMode,
    const std::string &runId
) {
    std::ostringstream os;
    os << "// AUTO-GENERATED by cmake/lua_codegen — do not edit by hand.\n";
    os << "// Generated from:\n";
    for (const auto &c : cap.components_) {
        os << "//   " << c.sourceFile_ << " (component " << c.name_ << ")\n";
    }
    for (const auto &s : cap.systems_) {
        os << "//   " << s.sourceFile_ << " (system " << s.name_ << ")\n";
    }
    os << "#pragma once\n\n";

    // Pre-emit the CODEGEN system bodies into a buffer first, so we can
    // collect the set of engine-binding headers their whitelisted
    // side-effecting calls (e.g. `IRRender.setSunIntensity`) require and emit
    // those #includes alongside the static core set below. The buffer is
    // flushed into the IRScript::CodegenRegistry namespace further down, in its
    // original position — only the parse/emit timing moves, not the output
    // order.
    std::string systemsBuf;
    std::set<std::string> extraIncludes;
    const bool hasCodegenSystems = std::any_of(
        cap.systems_.begin(),
        cap.systems_.end(),
        [](const IRLuaCodegen::SystemRecord &r) {
            return r.mode_ == IRLuaCodegen::SystemMode::CODEGEN;
        }
    );
    if (hasCodegenSystems) {
        const auto componentRegistry = toComponentSchemas(cap.components_);
        for (auto &rec : cap.systems_) {
            if (rec.mode_ != IRLuaCodegen::SystemMode::CODEGEN) {
                continue;
            }
            int bodyStartLine = 0;
            try {
                rec.bodySource_ = IRLuaCodegen::sliceFunctionBody(
                    rec.sourceFile_,
                    rec.linedefined_,
                    rec.lastlinedefined_,
                    bodyStartLine
                );
                rec.bodyStartLine_ = bodyStartLine;
                IRLuaCodegen::ParsedBody body = IRLuaCodegen::parseSystemBody(
                    rec.sourceFile_,
                    rec.bodyStartLine_,
                    rec.bodySource_
                );
                IRLuaCodegen::emitSystem(systemsBuf, rec, body, componentRegistry, extraIncludes);
            } catch (const IRLuaCodegen::ParseError &err) {
                std::cerr << "lua_codegen: error in system '" << rec.name_ << "' at " << err.file_
                          << ":" << err.line_ << ": " << err.message_ << "\n";
                std::exit(1);
            }
        }
    }

    const bool hasArrayField =
        std::any_of(cap.components_.begin(), cap.components_.end(), [](const Component &c) {
            return std::any_of(c.fields_.begin(), c.fields_.end(), [](const Field &f) {
                return f.count_ > 1;
            });
        });
    if (hasArrayField) {
        os << "#include <array>\n";
        extraIncludes.insert("irreden/script/lua_codegen_array.hpp");
    }
    os << "#include <cstdint>\n";
    os << "#include <string>\n";
    os << "#include <utility>\n";
    os << "#include <vector>\n\n";
    os << "#include <irreden/ir_entity.hpp>\n";
    os << "#include <irreden/ir_math.hpp>\n";
    os << "#include <irreden/ir_system.hpp>\n";
    os << "#include <irreden/script/ir_script_utils.hpp>\n";
    os << "#include <irreden/script/lua_binding_traits.hpp>\n";
    os << "#include <irreden/script/lua_script.hpp>\n";
    os << "#include <irreden/system/ir_system_types.hpp>\n";
    // Headers only some runs need: engine components and bindings a CODEGEN
    // tick body uses, and the array accessors (std::set → sorted, deduped).
    for (const auto &inc : extraIncludes) {
        os << "#include <" << inc << ">\n";
    }
    os << "\n";

    os << "namespace IRComponents {\n\n";
    for (const auto &c : cap.components_) {
        const std::string structName = "C_" + c.name_;
        os << "// From " << c.sourceFile_ << "\n";
        const std::vector<Field> scalars = scalarFields(c);
        os << "struct " << structName << " {\n";
        for (const auto &f : c.fields_) {
            os << "    " << cppMemberType(f) << " " << f.name_ << "_ = " << renderMemberInit(f)
               << ";\n";
        }
        os << "\n";
        os << "    " << structName << "() = default;\n";
        // Field-by-field constructor to mirror the Lua `Comp.new(...)` shape
        // and to give the Lua binding's sol::constructors a non-default ctor.
        if (!scalars.empty()) {
            os << "    " << structName << "(";
            for (size_t i = 0; i < scalars.size(); ++i) {
                if (i)
                    os << ", ";
                os << cppTypeForFieldType(scalars[i].type_) << " " << scalars[i].name_;
            }
            os << ")\n";
            for (size_t i = 0; i < scalars.size(); ++i) {
                os << (i == 0 ? "        : " : "        , ");
                os << scalars[i].name_ << "_{" << scalars[i].name_ << "}\n";
            }
            os << "    {}\n";
        }
        os << "};\n\n";
    }
    os << "} // namespace IRComponents\n\n";

    os << "namespace IRScript {\n\n";
    for (const auto &c : cap.components_) {
        const std::string structName = "C_" + c.name_;
        const std::vector<Field> scalars = scalarFields(c);
        // Bind the sol2 usertype under the unprefixed component name
        // (`Foo`, not `C_Foo`). Lua user code (DSL bodies, EVAL bodies
        // in coexistence mode, runtime `Foo.new(...)` calls) all use
        // the unprefixed name. The Lua-side name in `registerType`
        // also gates the `IRComponent.<name>` handle binding via
        // `recordComponentLuaName`, which is what `IRComponent.register`
        // checks for the coexistence-mode idempotency carve-out.
        os << "template <> inline constexpr bool kHasLuaBinding<IRComponents::" << structName
           << "> = true;\n\n";
        os << "template <> inline void bindLuaType<IRComponents::" << structName
           << ">(LuaScript &luaScript) {\n";
        os << "    using IRComponents::" << structName << ";\n";
        os << "    luaScript.registerType<" << structName;
        if (scalars.empty()) {
            os << ", " << structName << "()";
        } else {
            os << ", " << structName << "(";
            for (size_t i = 0; i < scalars.size(); ++i) {
                if (i)
                    os << ", ";
                os << cppTypeForFieldType(scalars[i].type_);
            }
            os << ")";
        }
        os << ">(\n";
        os << "        \"" << c.name_ << "\"";
        // An array field gets no property: sol2 would expose the std::array as a
        // 1-based container, against the 0-based element accessors.
        for (const auto &f : scalars) {
            // Bind each field by member pointer (`&C_X::field_`) under
            // its unprefixed Lua name (`field`). sol2 exposes member
            // pointers as read+write properties — EVAL bodies in
            // coexistence mode can read and write `pos.x` directly.
            // The trailing `_` on the C++ side stays per the engine's
            // component-naming convention; sol2 hides that detail
            // behind whatever Lua key is supplied. CODEGEN bodies
            // don't use this binding (the DSL parser translates
            // `pos.x` to direct C++ field access), so the per-row
            // sol2 dispatch only matters for the EVAL / runtime path.
            os << ",\n        " << escapeStringLiteral(f.name_) << ",\n";
            os << "        &" << structName << "::" << f.name_ << "_";
        }
        os << "\n    );\n";
        // The Lua attach path for this component. `addComponentDynamic`
        // refuses to append a default row for a C++-typed impl (some engine
        // components have deleted default ctors), and applying the overrides
        // table needs per-field typed writes that only the codegen — which
        // knows the field set — can supply. So the factory owns both halves:
        // default-construct, write whichever overrides are present, attach via
        // the templated `setComponent<T>`. Registered here rather than in
        // `registerCodegenComponents` because `bindLuaType<C_X>` is unique per
        // component. That specialization is keyed on the component *name*, not
        // on the codegen run, so cross-run uniqueness of component names is what
        // keeps two runs' factories distinct — the `IRScript::CodegenClaims`
        // constants enforce that at link time.
        os << "    luaScript.registerComponentAttachFactory(\n";
        os << "        IREntity::getEntityManager().getComponentType<" << structName << ">(),\n";
        // A fieldless component has nothing to read, so the overrides
        // parameter goes unnamed rather than unused.
        os << "        [](IREntity::EntityId entity, const sol::optional<sol::table> &"
           << (c.fields_.empty() ? "" : "fields") << ") {\n";
        os << "            " << structName << " value{};\n";
        if (!c.fields_.empty()) {
            os << "            if (fields) {\n";
            for (const auto &f : c.fields_) {
                emitAttachFieldRead(os, f, "                ");
            }
            os << "            }\n";
        }
        os << "            IREntity::setComponent(entity, std::move(value));\n";
        os << "        }\n";
        os << "    );\n";
        os << "}\n\n";
    }
    os << "} // namespace IRScript\n\n";

    // Codegen system create-functions. Each captured
    // `IRSystem.registerSystem({...})` call with `mode = "codegen"` (or with
    // mode absent under a CODEGEN creation default) becomes one
    // `inline IRSystem::SystemId createSystem_<NAME>()` that wraps a
    // typed `IRSystem::createSystem<...>` invocation with the translated
    // tick body. Component validation, intrinsic-whitelist enforcement, and
    // strict DSL-violation errors all happen in that emit pass — any reject
    // surfaces as a codegen-time error pointing at file:line:feature.
    //
    // Systems with `mode = "eval"` are deliberately skipped here. Their
    // names are captured in `kEvalSystemNames` below as a prepared hook for
    // a future runtime verification loop — not yet consumed.
    //
    // The parse/emit pass ran earlier (so its required #includes could
    // be hoisted into the include block above); `systemsBuf` already holds the
    // emitted create-functions. Flush it here in its original output position.
    //
    // Opened inside the per-run namespace. Both `IRScript::CodegenRegistry`
    // blocks must share one `runId`: `registerCodegenSystems()` calls
    // `createSystem_<NAME>()` unqualified, so they have to land in the same
    // enclosing namespace. The using-directive that re-exports the whole run is
    // emitted once, at the end of the registry block.
    if (hasCodegenSystems) {
        os << "namespace IRScript::CodegenRegistry {\nnamespace " << runId << " {\n\n";
        os << systemsBuf;
        os << "} // namespace " << runId << "\n";
        os << "} // namespace IRScript::CodegenRegistry\n\n";
    }

    // Component-name claims. Everything below is namespaced per run, but three
    // emitted surfaces are keyed on the *user-authored* component name and so
    // live outside any per-run namespace by necessity: `IRComponents::C_<Name>`
    // itself, `bindLuaType<C_<Name>>`, and the attach factory it registers.
    // Two runs declaring the same component name merge those silently,
    // swapping attach factories.
    //
    // One external-linkage constant per component turns that collision into a
    // duplicate-symbol *link* error whose demangled name states the diagnosis
    // and names the component. `const` (not mutable state) with an explicit
    // `extern` declaration so it keeps external linkage — a bare namespace-scope
    // `const` is internal-linkage in C++ and would never collide, making the
    // guard silently dead.
    //
    // Only the *declarations* live here. The matching definitions go
    // into the companion .cpp `irreden_lua_codegen()` adds to the target's
    // sources, so exactly one definition per run reaches the link no matter how
    // many TUs include this header — while two runs still emit two definitions
    // of the same symbol into one binary, which is the collision this guard is
    // for. Defining here instead would also reject a target that legitimately
    // includes the header from two TUs, under a symbol name naming the wrong
    // cause.
    if (!cap.components_.empty()) {
        os << "namespace IRScript::CodegenClaims {\n\n";
        for (const auto &c : cap.components_) {
            os << "extern const char " << claimSymbol(c.name_) << ";\n";
        }
        os << "\n} // namespace IRScript::CodegenClaims\n\n";
    }

    // Registration helper: pre-registers each codegen'd component with the
    // EntityManager (so its ComponentId is allocated up front, matching the
    // EVAL path's behaviour) and binds the Lua usertype via the trait. The
    // creation calls this once during init after `bindLuaDrivenEcs()`.
    //
    // The per-run namespace gives each run its own mangled name for this
    // function, so its body carries no size budget — correctness does not rest
    // on the compiler choosing to inline it. `bindLuaType<C_X>` remains
    // the home for per-component work as an organizational choice.
    //
    // The using-directive after the closing brace re-exports the whole run into
    // `IRScript::CodegenRegistry`, so every `IRScript::CodegenRegistry::X` call
    // site resolves unchanged ([namespace.qual] — qualified lookup unions
    // using-directed namespaces when the namespace itself declares no such
    // name). A TU that includes two runs' headers turns that spelling into a
    // compile-time ambiguity naming both candidates; the per-run qualified name
    // is the fix, and it is in the error text.
    os << "namespace IRScript::CodegenRegistry {\nnamespace " << runId << " {\n\n";
    os << "inline void registerCodegenComponents(IRScript::LuaScript &luaScript) {\n";
    os << "    auto &em = IREntity::getEntityManager();\n";
    for (const auto &c : cap.components_) {
        const std::string structName = "C_" + c.name_;
        os << "    em.getComponentType<IRComponents::" << structName << ">();\n";
        os << "    luaScript.registerTypeFromTraits<IRComponents::" << structName << ">();\n";
    }
    os << "}\n\n";

    // Systems registry: returns one SystemId per CODEGEN system. Test cases
    // and creations call this once after `registerCodegenComponents`. The
    // returned struct's field names mirror the system names — direct,
    // boilerplate-free access without juggling indices.
    //
    // EVAL systems are deliberately excluded from the registry struct
    // — they register at runtime via Lua-side `IRSystem.registerSystem` and
    // the user retrieves their SystemId from Lua, not from C++. Coexistence
    // pattern: `registerCodegenSystems()` for CODEGEN ids, then
    // `scriptFile()` to register EVAL systems via the existing Lua-driven
    // path. Runtime-side `IRSystem.registerSystem` skips `mode="codegen"`
    // calls so the .lua file can be reloaded without re-registering CODEGEN
    // systems.
    //
    // The struct + helper are emitted unconditionally so creations that
    // toggle between CODEGEN and EVAL via `IR_LUA_ECS_DEFAULT_MODE` do not
    // get a header that disappears symbols on the EVAL side. Empty struct
    // + empty body when no codegen systems exist; the caller's `if
    // constexpr (kDefaultEcsMode == CODEGEN)` guard then governs whether
    // the ids are actually consumed.
    os << "struct CodegenSystemIds {\n";
    for (const auto &s : cap.systems_) {
        if (s.mode_ != IRLuaCodegen::SystemMode::CODEGEN)
            continue;
        os << "    IRSystem::SystemId " << s.name_ << ";\n";
    }
    os << "};\n\n";
    os << "inline CodegenSystemIds registerCodegenSystems() {\n";
    os << "    CodegenSystemIds ids{};\n";
    for (const auto &s : cap.systems_) {
        if (s.mode_ != IRLuaCodegen::SystemMode::CODEGEN)
            continue;
        os << "    ids." << s.name_ << " = createSystem_" << s.name_ << "();\n";
    }
    os << "    return ids;\n";
    os << "}\n\n";

    // Creation-default mode constant. Mirrors the
    // IR_LUA_ECS_DEFAULT_MODE CMake cache var that drove this codegen run.
    // Runtime side reads it via `LuaScript::setEcsDefaultMode()` so that
    // `IRSystem.registerSystem` calls without an explicit `mode` field
    // match the build-time decision.
    os << "inline constexpr IRScript::EcsMode kDefaultEcsMode = IRScript::EcsMode::"
       << (defaultMode == IRLuaCodegen::SystemMode::CODEGEN ? "CODEGEN" : "EVAL") << ";\n\n";

    // EVAL system names captured from this codegen run. Emitted as a
    // hook for a future runtime-side verification loop (will iterate the
    // list at script-eval boundary and confirm each name registered, to
    // catch typos / mode mismatches at startup rather than months later
    // when a pipeline reaches a missing SystemId). Not yet consumed.
    os << "inline constexpr const char *kEvalSystemNames[] = {\n";
    for (const auto &s : cap.systems_) {
        if (s.mode_ != IRLuaCodegen::SystemMode::EVAL)
            continue;
        os << "    \"" << s.name_ << "\",\n";
    }
    os << "    nullptr\n";
    os << "};\n\n";

    os << "} // namespace " << runId << "\n\n";
    os << "using namespace " << runId << ";\n\n";
    os << "} // namespace IRScript::CodegenRegistry\n";

    writeFile(outPath, os.str());
    writeClaimsCpp(cppPath, outPath, cap);
}

bool parseModeArg(const std::string &val, IRLuaCodegen::SystemMode &out) {
    // Accept lowercase (helper's preferred form, see CMake CODEGEN-token
    // workaround in ir_functions.cmake) and uppercase for direct CLI use.
    if (val == "codegen" || val == "CODEGEN") {
        out = IRLuaCodegen::SystemMode::CODEGEN;
        return true;
    }
    if (val == "eval" || val == "EVAL") {
        out = IRLuaCodegen::SystemMode::EVAL;
        return true;
    }
    return false;
}

} // namespace

int main(int argc, char **argv) {
    // Creation-default mode for systems without an explicit `mode = "..."`
    // field. Threaded from the CMake helper's DEFAULT_MODE param (sourced from
    // the IR_LUA_ECS_DEFAULT_MODE cache var). IRArgs accepts both
    // `--default-mode codegen` and the `--default-mode=codegen` form the CMake
    // helper passes (ir_functions.cmake's CODEGEN-token workaround).
    IRArgs::Parser parser(
        "ir_lua_codegen — emit C++ component/system definitions from Lua schemas.",
        IRArgs::Common::NONE
    );
    parser.string("--out", "Output .hpp path (required)", "");
    // The claim definitions live in a companion TU, not the header, so a
    // target may include the header from as many TUs as it likes. CMake passes
    // this explicitly (its add_custom_command has to declare the same path as an
    // OUTPUT); a direct CLI run gets `deriveClaimsCppPath`'s default.
    parser.string(
        "--out-cpp",
        "Output .cpp path for the component-name claim definitions "
        "(default: the --out path with '_claims.cpp' for its extension)",
        ""
    );
    parser.string(
        "--default-mode",
        "Default mode for schemas without an explicit mode: codegen | eval",
        "codegen"
    );
    // Per-run namespace id. Defaults to the --out stem, which is unique
    // per run for every in-tree caller; the override exists for the cases stem
    // derivation cannot serve (two same-stem outputs on one target, or a stem
    // that sanitizes to a C++ keyword).
    parser.string(
        "--registry-namespace",
        "Identifier for this run's registry namespace (default: the --out stem)",
        ""
    );
    parser.variadic("inputs", "Lua schema files (.lua)", 1);
    parser.parse(argc, argv);

    const std::string outPath = parser.getString("--out");
    const std::vector<std::string> inputs = parser.positionalArgs();
    IRLuaCodegen::SystemMode defaultMode = IRLuaCodegen::SystemMode::CODEGEN;
    if (!parseModeArg(parser.getString("--default-mode"), defaultMode)) {
        std::cerr << "lua_codegen: --default-mode must be codegen or eval (got '"
                  << parser.getString("--default-mode") << "')\n";
        return 1;
    }
    if (outPath.empty()) {
        std::cerr << "lua_codegen: --out <output.hpp> is required\n";
        return 1;
    }
    std::string cppPath = parser.getString("--out-cpp");
    if (cppPath.empty()) {
        cppPath = deriveClaimsCppPath(outPath);
    }
    std::string runId = parser.getString("--registry-namespace");
    const bool runIdWasDerived = runId.empty();
    if (runIdWasDerived) {
        runId = deriveRunId(outPath);
    } else if (!isIdentifier(runId)) {
        std::cerr << "lua_codegen: --registry-namespace must be a bare C++ identifier (got '"
                  << runId << "')\n";
        return 1;
    }
    // Outside the branch above deliberately: this applies to a derived id as
    // well as an overridden one.
    if (isReservedKeyword(runId)) {
        std::cerr << "lua_codegen: registry namespace '" << runId
                  << "' is a C++ keyword and cannot name a namespace";
        if (runIdWasDerived) {
            std::cerr << " (derived from the --out stem '" << outPath << "')";
        } else {
            // `ir_functions.cmake` passes --registry-namespace unconditionally so its
            // duplicate check tests the identifier the header will actually carry.
            // Every CMake-driven build therefore lands here rather than in the
            // derived branch, and the flag alone cannot say whether the caller wrote
            // REGISTRY_NAMESPACE or an OUTPUT_HPP whose stem sanitizes to a keyword —
            // so name both origins instead of sending a CMake reader hunting for an
            // argument they never wrote.
            std::cerr << " (from --registry-namespace; under CMake that flag carries"
                         " REGISTRY_NAMESPACE, or the OUTPUT_HPP stem when it is unset)";
        }
        std::cerr << ".\n  Pass an explicit id: --registry-namespace=<identifier>"
                     " (CMake: REGISTRY_NAMESPACE <identifier> on irreden_lua_codegen()).\n";
        return 1;
    }

    Capture cap;
    sol::state lua;
    lua.open_libraries(
        sol::lib::base,
        sol::lib::package,
        sol::lib::string,
        sol::lib::table,
        sol::lib::math
    );

    sol::table irComponent = lua.create_named_table("IRComponent");
    irComponent.set_function(
        "register",
        [&cap](sol::this_state ts, const std::string &name, const sol::table &schema) {
            registerComponentCb(ts, cap, name, schema);
            // Return a stub handle table so user-side `local C = IRComponent.register(...)`
            // captures something callable for subsequent toplevel statements.
            sol::state_view sv(ts);
            sol::table handle = sv.create_table();
            handle["typeName"] = name;
            handle["componentId"] = 0;
            handle["fields"] = sv.create_table();
            return handle;
        }
    );
    for (const auto &component : IRLuaCodegen::engineComponentRegistry()) {
        sol::table handle = lua.create_table();
        handle["typeName"] = component.name_;
        handle["componentId"] = 0;
        handle["fields"] = lua.create_table();
        irComponent[component.name_] = std::move(handle);
    }
    sol::table irComponentMetatable = lua.create_table();
    irComponentMetatable.set_function(
        "__index",
        [](sol::this_state ts, const sol::table &, const std::string &name) -> sol::object {
            if (!name.starts_with("C_")) return sol::make_object(ts, sol::nil);

            sol::state_view state(ts);
            sol::table handle = state.create_table();
            handle["typeName"] = name;
            handle["componentId"] = 0;
            handle["fields"] = state.create_table();
            return sol::make_object(state, std::move(handle));
        }
    );
    irComponent[sol::metatable_key] = std::move(irComponentMetatable);

    // IREnum.register shim — shared detail::registerLuaEnum guarantees identical ordinals at build
    // time and runtime.
    std::unordered_set<std::string> enumNames;
    sol::table irEnum = lua.create_named_table("IREnum");
    irEnum.set_function(
        "register",
        [&lua, &enumNames](sol::this_state, const std::string &name, const sol::table &members)
            -> sol::table {
            try {
                return IRScript::detail::registerLuaEnum(lua, enumNames, name, members);
            } catch (const std::exception &e) {
                // Mirror schemaError(): print before the exception unwinds
                // through LuaJIT, which drops what() in this tool (no
                // SOL_EXCEPTIONS_ALWAYS_UNSAFE here). Keeps the diagnostic
                // visible in the codegen build log / test 2>&1 capture.
                std::cerr << e.what() << "\n";
                throw;
            }
        }
    );

    // Real `IRSystem.registerSystem` shim — captures the system
    // metadata + tick function source location for later parse + emit. The
    // remaining IRSystem surface stays stubbed because the codegen tool
    // doesn't run pipelines or hot-reload systems; only registration is
    // captured for emission.
    sol::table irSystem = lua.create_named_table("IRSystem");
    irSystem.set_function(
        "registerSystem",
        [&cap, defaultMode](sol::this_state ts, const sol::table &schema) {
            registerSystemCb(ts, cap, defaultMode, schema);
            // Return a pseudo-system-id (zero) so user-side
            // `local sysId = IRSystem.registerSystem(...)` captures something.
            // Pipelines aren't run here, so the value is never read in earnest.
            return 0;
        }
    );
    irSystem.set_function("registerPipeline", [](sol::variadic_args) {});
    irSystem.set_function("systemId", [](sol::variadic_args) { return 0; });
    irSystem.set_function("replaceSystemBody", [](sol::variadic_args) {});
    irSystem["SystemName"] = lua.create_table();

    // Expose IRSystem.Concurrency as an integer table so .lua
    // schemas can reference `IRSystem.Concurrency.PARALLEL_FOR` etc. on
    // the registerSystem spec. Values mirror IRLuaCodegen::Concurrency
    // (which in turn mirrors IRSystem::Concurrency on the engine side).
    sol::table concurrencyTbl = lua.create_table();
    concurrencyTbl["SERIAL"] = static_cast<lua_Integer>(IRLuaCodegen::Concurrency::SERIAL);
    concurrencyTbl["PARALLEL_FOR"] =
        static_cast<lua_Integer>(IRLuaCodegen::Concurrency::PARALLEL_FOR);
    concurrencyTbl["MAIN_THREAD"] =
        static_cast<lua_Integer>(IRLuaCodegen::Concurrency::MAIN_THREAD);
    irSystem["Concurrency"] = concurrencyTbl;

    sol::table irTime = lua.create_named_table("IRTime");
    irTime["UPDATE"] = 0;
    irTime["RENDER"] = 1;
    irTime["INPUT"] = 2;
    irTime["START"] = 3;
    irTime["END"] = 4;

    sol::table irEntity = lua.create_named_table("IREntity");
    irEntity.set_function("addLuaComponent", [](sol::variadic_args) {});
    irEntity.set_function("getLuaComponent", [](sol::variadic_args) { return sol::nil; });
    irEntity.set_function("removeLuaComponent", [](sol::variadic_args) {});
    irEntity.set_function("hasLuaComponent", [](sol::variadic_args) { return false; });
    irEntity.set_function("getLuaField", [](sol::variadic_args) { return sol::nil; });
    irEntity.set_function("setLuaField", [](sol::variadic_args) {});
    irEntity.set_function("deferredSetComponent", [](sol::variadic_args) {});
    irEntity.set_function("deferredRemoveComponent", [](sol::variadic_args) {});
    irEntity.set_function("create_some_entity", [](sol::variadic_args) { return 0; });

    sol::table irModifier = lua.create_named_table("IRModifier");
    irModifier.set_function("registerField", [](sol::variadic_args) { return 0; });
    irModifier.set_function("fieldId", [](sol::variadic_args) { return 0; });
    irModifier.set_function("fieldName", [](sol::variadic_args) { return sol::nil; });
    irModifier.set_function("add", [](sol::variadic_args) {});
    irModifier.set_function("addGlobal", [](sol::variadic_args) {});
    irModifier.set_function("addLambda", [](sol::variadic_args) {});
    irModifier.set_function("removeBySource", [](sol::variadic_args) {});
    irModifier.set_function("applyToField", [](sol::variadic_args) { return 0.0; });
    irModifier.set_function("resolved", [](sol::variadic_args) { return 0.0; });
    irModifier["Transform"] = lua.create_table();

    for (const auto &input : inputs) {
        cap.currentSource_ = input;
        try {
            sol::protected_function_result result =
                lua.safe_script_file(input, sol::script_pass_on_error);
            if (!result.valid()) {
                sol::error err = result;
                std::cerr << "lua_codegen: error executing '" << input << "':\n  " << err.what()
                          << "\n";
                return 1;
            }
        } catch (const std::runtime_error &e) {
            std::cerr << "lua_codegen: error executing '" << input << "':\n  " << e.what() << "\n";
            return 1;
        }
    }

    writeOutput(outPath, cppPath, cap, defaultMode, runId);
    return 0;
}
