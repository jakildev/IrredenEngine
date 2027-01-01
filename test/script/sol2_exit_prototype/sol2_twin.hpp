#ifndef SOL2_EXIT_PROTOTYPE_SOL2_TWIN_H
#define SOL2_EXIT_PROTOTYPE_SOL2_TWIN_H

namespace IRScript {
class LuaScript;
}

namespace IRTest::Sol2ExitPrototype {

// Binds the production hierarchy verbs on `IREntity`, as `bindLuaDrivenEcs`
// already did; calling it again rebinds the same seven names.
void bindSol2Twin(IRScript::LuaScript &script);

} // namespace IRTest::Sol2ExitPrototype

#endif /* SOL2_EXIT_PROTOTYPE_SOL2_TWIN_H */
