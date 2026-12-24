#ifndef COMPONENT_NAV_FIELDS_H
#define COMPONENT_NAV_FIELDS_H

#include <irreden/spatial/chunked_field.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace IRPrefab::Nav {

constexpr int kMaxFields = 16;
constexpr std::uint16_t kUnreachableCost = UINT16_MAX;

namespace detail {

template <typename T>
inline void copyChunkedField(
    const IRPrefab::Spatial::ChunkedField2D<T> &source,
    IRPrefab::Spatial::ChunkedField2D<T> &destination
) {
    std::vector<IRPrefab::Spatial::FieldChunkKey> keys;
    source.chunkKeys(keys);
    for (IRPrefab::Spatial::FieldChunkKey key : keys) {
        const IRMath::ivec2 chunk = IRPrefab::Spatial::unpackFieldChunkKey(key);
        destination.assignChunk(chunk, source.findChunk(chunk)->cells());
    }
    destination.update();
}

} // namespace detail

struct FlowField {
    FlowField() = default;

    FlowField(const FlowField &other)
        : windowMin_{other.windowMin_}
        , windowSize_{other.windowSize_}
        , cellSize_{other.cellSize_}
        , active_{other.active_} {
        detail::copyChunkedField(other.costs_, costs_);
        detail::copyChunkedField(other.goals_, goals_);
        detail::copyChunkedField(other.integrated_, integrated_);
    }

    FlowField &operator=(const FlowField &other) {
        if (this != &other) {
            *this = FlowField{other};
        }
        return *this;
    }

    FlowField(FlowField &&) noexcept = default;
    FlowField &operator=(FlowField &&) noexcept = default;

    IRPrefab::Spatial::ChunkedField2D<std::uint8_t> costs_;
    IRPrefab::Spatial::ChunkedField2D<std::uint8_t> goals_;
    IRPrefab::Spatial::ChunkedField2D<std::uint16_t> integrated_;
    IRMath::ivec2 windowMin_{0};
    IRMath::ivec2 windowSize_{0};
    float cellSize_ = 1.0f;
    bool active_ = false;
};

} // namespace IRPrefab::Nav

namespace IRComponents {

// World-scoped navigation fields. Callers cache this singleton once before a
// parallel sampling pass and pass it to the allocation-free Nav read surface.
struct C_NavFields {
    std::array<IRPrefab::Nav::FlowField, IRPrefab::Nav::kMaxFields> fields_;
};

} // namespace IRComponents

#endif /* COMPONENT_NAV_FIELDS_H */
