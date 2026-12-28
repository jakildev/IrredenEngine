#ifndef HOVER_HELP_STATE_H
#define HOVER_HELP_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/render/components/component_hover_help.hpp>
#include <irreden/render/components/component_hover_help_state.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace IRPrefab::HoverHelp {

// Between the parts of the strip's idle line. ASCII: the bundled fonts have no
// glyph for typographic separators.
inline constexpr std::string_view kIdleSeparator = " | ";

inline IRComponents::C_HoverHelpState &state() {
    return IREntity::singleton<IRComponents::C_HoverHelpState>();
}

inline void ensureStateSingleton() {
    state();
}

// Help sentences are fixed text: the table never shrinks, so a sentence that
// changes every frame grows it without limit.
inline std::uint32_t intern(std::string_view text) {
    auto &value = state();
    const auto found = value.textIds_.find(std::string{text});
    if (found != value.textIds_.end()) {
        return found->second;
    }
    const auto id = static_cast<std::uint32_t>(value.texts_.size());
    value.texts_.emplace_back(text);
    value.textIds_.emplace(value.texts_.back(), id);
    return id;
}

inline std::string_view text(std::uint32_t id) {
    const auto &texts = state().texts_;
    return id < texts.size() ? std::string_view{texts[id]} : std::string_view{};
}

inline void set(IREntity::EntityId entity, std::string_view value) {
    IR_ASSERT(IREntity::entityExists(entity), "HoverHelp::set received an unknown entity id");
    IREntity::setComponent(entity, IRComponents::C_HoverHelp{intern(value)});
}

inline void clear(IREntity::EntityId entity) {
    IR_ASSERT(IREntity::entityExists(entity), "HoverHelp::clear received an unknown entity id");
    IREntity::removeComponent<IRComponents::C_HoverHelp>(entity);
}

inline void setSceneDefault(std::string_view value) {
    state().sceneDefault_ = value;
}

inline void setIdleHint(std::string_view value) {
    state().idleHint_ = value;
}

inline void setProbeTarget(IREntity::EntityId entity) {
    IR_ASSERT(
        entity == IREntity::kNullEntity || IREntity::entityExists(entity),
        "HoverHelp::setProbeTarget received an unknown entity id"
    );
    state().probeTarget_ = entity;
}

inline IREntity::EntityId probeTarget() {
    return state().probeTarget_;
}

inline void showStrip(bool show) {
    state().stripOverride_ = show;
}

inline std::string_view currentText() {
    return state().currentText_;
}

inline IREntity::EntityId currentSource() {
    return state().currentSource_;
}

inline IRMath::ivec4 stripRect() {
    return state().stripRect_;
}

} // namespace IRPrefab::HoverHelp

#endif /* HOVER_HELP_STATE_H */
