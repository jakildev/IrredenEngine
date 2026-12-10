#include <irreden/ir_engine.hpp>
#include <irreden/script/lua_script.hpp>

#include <array>
#include <string>
#include <string_view>

namespace {

constexpr std::array<const char *, 5> kVerdictCases{
    "pass", "fail", "fail-at-load", "unresolved", "script-error"
};

std::string scriptForCase(std::string_view verdictCase) {
    std::string script{verdictCase};
    for (char &character : script) {
        if (character == '-') {
            character = '_';
        }
    }
    return script + ".lua";
}

} // namespace

int main(int argc, char **argv) {
    IREngine::args().enumValue(
        "--verdict-case",
        "Run pass, fail, fail-at-load, unresolved, or script-error",
        kVerdictCases,
        "pass"
    );
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) { script.bindLuaDrivenEcs(); });
    IREngine::init(argc, argv);

    IREngine::runScript("frame_hook.lua", IREngine::ScriptErrorPolicy::FAIL_RUN);
    const std::string caseScript = scriptForCase(IREngine::args().getEnum("--verdict-case"));
    IREngine::runScript(caseScript.c_str(), IREngine::ScriptErrorPolicy::FAIL_RUN);
    return IREngine::gameLoop();
}
