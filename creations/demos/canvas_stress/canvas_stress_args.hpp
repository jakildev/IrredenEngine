#ifndef CANVAS_STRESS_ARGS_H
#define CANVAS_STRESS_ARGS_H

#include "canvas_stress_state.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace CanvasStress {

bool groupRequested(const CanvasStressState &state, std::uint32_t group);
std::optional<std::uint32_t> parseSpawnGroups(const std::string &list);
void registerArgs(CanvasStressState &state);
void applyArgs(CanvasStressState &state);
void readConfig(CanvasStressState &state);

} // namespace CanvasStress

#endif /* CANVAS_STRESS_ARGS_H */
