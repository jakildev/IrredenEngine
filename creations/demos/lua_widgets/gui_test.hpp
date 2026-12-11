#ifndef GUI_TEST_H
#define GUI_TEST_H

#include <irreden/ir_system.hpp>

#include <list>

namespace IRScript {
class LuaScript;
}

namespace IRLuaWidgets {

void registerGuiTestBindings(IRScript::LuaScript &script);
void appendGuiTestSystem(std::list<IRSystem::SystemId> &renderPipeline, int warmupFrames);

} // namespace IRLuaWidgets

#endif
