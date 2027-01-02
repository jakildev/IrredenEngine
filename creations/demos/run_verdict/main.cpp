#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/script/lua_script.hpp>

#include <array>
#include <list>
#include <string>
#include <string_view>

namespace {

constexpr std::array<const char *, 8> kVerdictCases{
    "pass",
    "fail",
    "fail-at-load",
    "unresolved",
    "script-error",
    "load-error",
    "log-error",
    "frame-error"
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
    IREngine::args()
        .enumValue("--verdict-case", "Choose the run verdict scenario", kVerdictCases, "pass");
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.lua()["runVerdictOnFirstFrame"] = [] {
            if (IREngine::args().getEnum("--verdict-case") == "frame-error") {
                IREngine::runScript("load_error.lua");
            }
        };
    });
    IREngine::init(argc, argv);

    IREngine::runScript("frame_hook.lua", IREngine::ScriptErrorPolicy::FAIL_RUN);
    const auto scenario = IREngine::args().getEnum("--verdict-case");
    if (scenario == "load-error" || scenario == "log-error" || scenario == "frame-error") {
        constexpr IRVideo::AutoScreenshotShot shots[] = {{1.0f, {}, 0.0f, "verdict"}};
        std::list<IRSystem::SystemId> pipeline;
        IREngine::appendCaptureSystems(pipeline, shots);
        if (!pipeline.empty()) {
            IRSystem::registerPipeline(IRTime::Events::RENDER, pipeline);
        }
        if (scenario == "load-error") {
            IREngine::runScript("load_error.lua");
        } else if (scenario == "log-error") {
            IREngine::runScript("load_error.lua", IREngine::ScriptErrorPolicy::LOG);
        }
        IREngine::gameLoop();
        return 0;
    }
    const std::string caseScript = scriptForCase(scenario);
    IREngine::runScript(caseScript.c_str(), IREngine::ScriptErrorPolicy::FAIL_RUN);
    return IREngine::gameLoop();
}
