#ifndef SUN_EXACT_STAND_DOWN_H
#define SUN_EXACT_STAND_DOWN_H

#include <irreden/render/sun_face_query_layout.hpp>

#include <cstdint>

namespace IRPrefab::SunShadow {

// Demand at or past this many ceilings stands the exact searches down.
constexpr std::uint32_t kExactStandDownEnterCeilings = 8u;
// Demand under this many ceilings counts towards bringing them back.
constexpr std::uint32_t kExactStandDownLeaveCeilings = 4u;
// Consecutive completed samples under the leave line that bring them back.
constexpr std::uint32_t kExactStandDownCalmSamples = 30u;
// Record capacity of a stood-down frame: every tile a face overlaps loses its
// record, so neither the tile list nor the hierarchy can answer a receiver.
constexpr std::uint32_t kExactStandDownCapacity = 0u;

struct ExactStandDown {
    bool active_ = false;
    std::uint32_t calmSamples_ = 0;
};

// State after one completed sample that requested @p demand records against a
// pool bounded by @p ceiling. Demand between the two lines keeps the state and
// restarts the calm count, so a scene in that band renders by its history.
constexpr ExactStandDown
nextExactStandDown(ExactStandDown state, std::uint32_t demand, std::uint32_t ceiling) {
    if (!state.active_) {
        return {demand >= kExactStandDownEnterCeilings * ceiling, 0u};
    }
    if (demand >= kExactStandDownLeaveCeilings * ceiling) {
        return {true, 0u};
    }
    const std::uint32_t calm = state.calmSamples_ + 1u;
    if (calm >= kExactStandDownCalmSamples) {
        return {};
    }
    return {true, calm};
}

static_assert(
    kExactStandDownLeaveCeilings < kExactStandDownEnterCeilings,
    "The leave line sits below the enter line"
);
static_assert(
    kSourceFaceCapacityDispatchLimit <= 0xFFFFFFFFu / kExactStandDownEnterCeilings,
    "The enter line of the largest ceiling fits the demand word"
);

} // namespace IRPrefab::SunShadow

#endif
