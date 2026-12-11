#include <irreden/world/run_verdict_lua.hpp>

#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/world/run_verdict.hpp>

#include <sol/sol.hpp>

#include <string>
#include <string_view>

namespace IREngine {

namespace {

[[noreturn]] void raise(const std::string &message) {
    throw sol::error{"IRRun: " + message};
}

void requireMainThread(const std::function<bool()> &isMainThread) {
    if (!isMainThread()) {
        raise("must be called from the main thread");
    }
}

std::string requireText(const sol::object &value, std::string_view name) {
    if (value.get_type() != sol::type::string) {
        raise(std::string{name} + " must be a non-empty string");
    }
    std::string text = value.as<std::string>();
    if (text.empty()) {
        raise(std::string{name} + " must be a non-empty string");
    }
    return text;
}

} // namespace

void bindRunVerdictLua(
    IRScript::LuaScript &script,
    RunVerdict &verdict,
    std::function<void()> requestClose,
    std::function<bool()> isMainThread
) {
    sol::state &lua = script.lua();
    sol::table run =
        lua["IRRun"].valid() ? lua["IRRun"].get<sol::table>() : lua.create_named_table("IRRun");
    run["fail"] = IRScript::detail::statefulLuaFunction(
        [&verdict, requestClose, isMainThread](sol::object reason) {
            requireMainThread(isMainThread);
            verdict.fail(requireText(reason, "reason"));
            requestClose();
        }
    );
    run["finish"] = IRScript::detail::statefulLuaFunction([&verdict, requestClose, isMainThread]() {
        requireMainThread(isMainThread);
        verdict.finish();
        requestClose();
    });
    run["expect"] =
        IRScript::detail::statefulLuaFunction([&verdict, isMainThread](sol::object name) {
            requireMainThread(isMainThread);
            const std::string check = requireText(name, "name");
            if (!verdict.expect(check)) {
                raise("check '" + check + "' is already armed");
            }
        });
    run["pass"] = IRScript::detail::statefulLuaFunction([&verdict, isMainThread](sol::object name) {
        requireMainThread(isMainThread);
        const std::string check = requireText(name, "name");
        if (!verdict.pass(check)) {
            raise("check '" + check + "' is not armed");
        }
    });
    run["failed"] = IRScript::detail::statefulLuaFunction([&verdict, isMainThread]() {
        requireMainThread(isMainThread);
        return verdict.failed();
    });
}

} // namespace IREngine
