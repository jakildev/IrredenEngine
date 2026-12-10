#ifndef RUN_VERDICT_LUA_H
#define RUN_VERDICT_LUA_H

#include <functional>

namespace IRScript {
class LuaScript;
}

namespace IREngine {

class RunVerdict;

void bindRunVerdictLua(
    IRScript::LuaScript &script,
    RunVerdict &verdict,
    std::function<void()> requestClose,
    std::function<bool()> isMainThread
);

} // namespace IREngine

#endif /* RUN_VERDICT_LUA_H */
