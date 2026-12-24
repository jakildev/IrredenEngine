// Entry source of every `irreden_lua_creation()` executable
// (`cmake/ir_functions.cmake`). `IR_LUA_CREATION_CODEGEN` is defined when the
// creation passes CODEGEN_SOURCES, which also generates the header below.

#include <irreden/script/lua_creation_host.hpp>

#if defined(IR_LUA_CREATION_CODEGEN)
#include "lua_creation_codegen.hpp"
#endif

int main(int argc, char **argv) {
    IRScript::LuaCreationCodegen codegen{};
#if defined(IR_LUA_CREATION_CODEGEN)
    namespace Registry = IRScript::CodegenRegistry::lua_creation;
    codegen.registerComponents_ = Registry::registerCodegenComponents;
    codegen.registerSystems_ = [] { (void)Registry::registerCodegenSystems(); };
    codegen.defaultMode_ = Registry::kDefaultEcsMode;
#endif
    return IRScript::runLuaCreation(argc, argv, codegen);
}
