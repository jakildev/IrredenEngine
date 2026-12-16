#include <irreden/ir_command.hpp>

namespace IRCommand {

CommandManager *g_commandManager = nullptr;
CommandManager &getCommandManager() {
    IR_ASSERT(g_commandManager != nullptr, "CommandManager not initialized");
    return *g_commandManager;
}

void fire(CommandId id) {
    getCommandManager().fireUserCommand(id);
}

} // namespace IRCommand
