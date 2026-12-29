#ifndef COMPONENT_HOVER_HELP_STATE_H
#define COMPONENT_HOVER_HELP_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace IRComponents {

struct C_HoverHelpState {
    std::vector<std::string> texts_{std::string{}};
    std::unordered_map<std::string, std::uint32_t> textIds_;
    std::string sceneDefault_;
    std::string idleHint_;
    std::string currentText_;
    // Entity whose help or action description currentText_ is; null when the
    // strip shows the scene default or the idle line.
    IREntity::EntityId currentSource_ = IREntity::kNullEntity;
    IREntity::EntityId probeTarget_ = IREntity::kNullEntity;
    IRMath::ivec4 stripRect_{0};
    std::optional<bool> stripOverride_;
};

} // namespace IRComponents

#endif /* COMPONENT_HOVER_HELP_STATE_H */
