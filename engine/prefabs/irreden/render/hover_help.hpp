#ifndef IR_PREFAB_HOVER_HELP_H
#define IR_PREFAB_HOVER_HELP_H

#include <irreden/ir_system.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/systems/system_hover_help.hpp>

#include <list>

namespace IRPrefab::HoverHelp {

inline std::list<IRSystem::SystemId> systems() {
    return {IRSystem::System<IRSystem::HOVER_HELP>::create()};
}

} // namespace IRPrefab::HoverHelp

#endif /* IR_PREFAB_HOVER_HELP_H */
