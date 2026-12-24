#ifndef NAV_FLOW_FIELD_H
#define NAV_FLOW_FIELD_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/spatial/components/component_nav_fields.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <queue>
#include <vector>

namespace IRPrefab::Nav {

constexpr std::int32_t kInvalidNavFieldId = -1;
constexpr std::int64_t kMaxRebuildCells = INT64_C(1) << 20;
static_assert(
    static_cast<std::uint64_t>(kMaxRebuildCells) * 14u * UINT8_MAX < kUnreachableCost,
    "the largest bounded field must fit in the integrated-cost representation"
);

struct FieldConfig {
    IRMath::ivec2 windowMin_{0};
    IRMath::ivec2 windowSize_{0};
    float cellSize_ = 1.0f;
};

namespace detail {

inline constexpr std::array<IRMath::ivec2, 8> kNavNeighbours{
    IRMath::ivec2{-1, 0},
    IRMath::ivec2{0, -1},
    IRMath::ivec2{1, 0},
    IRMath::ivec2{0, 1},
    IRMath::ivec2{-1, -1},
    IRMath::ivec2{1, -1},
    IRMath::ivec2{1, 1},
    IRMath::ivec2{-1, 1},
};

inline FlowField *fieldById(IRComponents::C_NavFields &fields, std::int32_t fieldId) {
    if (fieldId < 0 || fieldId >= kMaxFields) {
        return nullptr;
    }
    FlowField &field = fields.fields_[static_cast<std::size_t>(fieldId)];
    return field.active_ ? &field : nullptr;
}

inline const FlowField *fieldById(const IRComponents::C_NavFields &fields, std::int32_t fieldId) {
    if (fieldId < 0 || fieldId >= kMaxFields) {
        return nullptr;
    }
    const FlowField &field = fields.fields_[static_cast<std::size_t>(fieldId)];
    return field.active_ ? &field : nullptr;
}

inline bool contains(const FlowField &field, std::int64_t x, std::int64_t y) {
    const std::int64_t localX = x - field.windowMin_.x;
    const std::int64_t localY = y - field.windowMin_.y;
    return localX >= 0 && localY >= 0 && localX < field.windowSize_.x &&
           localY < field.windowSize_.y;
}

inline bool contains(const FlowField &field, IRMath::ivec2 cell) {
    return contains(field, cell.x, cell.y);
}

inline bool hasValidCoordinateRange(const FieldConfig &config) {
    if (config.windowSize_.x <= 0 || config.windowSize_.y <= 0) {
        return false;
    }
    const std::int64_t maxX =
        static_cast<std::int64_t>(config.windowMin_.x) + config.windowSize_.x - 1;
    const std::int64_t maxY =
        static_cast<std::int64_t>(config.windowMin_.y) + config.windowSize_.y - 1;
    return maxX <= std::numeric_limits<std::int32_t>::max() &&
           maxY <= std::numeric_limits<std::int32_t>::max();
}

inline bool walkable(const FlowField &field, std::int64_t x, std::int64_t y) {
    if (!contains(field, x, y)) {
        return false;
    }
    const IRMath::ivec2 cell{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)};
    std::uint8_t cost = 0;
    return field.costs_.getCell(cell, cost) && cost != 0;
}

inline bool walkable(const FlowField &field, IRMath::ivec2 cell) {
    return walkable(field, cell.x, cell.y);
}

inline bool
diagonalCrossesBlockedCorner(const FlowField &field, IRMath::ivec2 from, IRMath::ivec2 offset) {
    if (offset.x == 0 || offset.y == 0) {
        return false;
    }
    return !walkable(field, static_cast<std::int64_t>(from.x) + offset.x, from.y) ||
           !walkable(field, from.x, static_cast<std::int64_t>(from.y) + offset.y);
}

inline bool worldToCell(const FlowField &field, IRMath::vec2 worldXY, IRMath::ivec2 &out) {
    if (!IRMath::isFinite(worldXY.x) || !IRMath::isFinite(worldXY.y)) {
        return false;
    }
    const float x = IRMath::floor(worldXY.x / field.cellSize_);
    const float y = IRMath::floor(worldXY.y / field.cellSize_);
    constexpr float kIntMin = static_cast<float>(std::numeric_limits<std::int32_t>::min());
    constexpr float kIntMax = static_cast<float>(std::numeric_limits<std::int32_t>::max());
    if (x < kIntMin || x >= kIntMax || y < kIntMin || y >= kIntMax) {
        return false;
    }
    out = {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)};
    return contains(field, out);
}

struct FrontierNode {
    std::uint32_t cost_ = 0;
    IRMath::ivec2 cell_{0};
};

struct FrontierGreater {
    bool operator()(const FrontierNode &left, const FrontierNode &right) const {
        if (left.cost_ != right.cost_) {
            return left.cost_ > right.cost_;
        }
        if (left.cell_.y != right.cell_.y) {
            return left.cell_.y > right.cell_.y;
        }
        return left.cell_.x > right.cell_.x;
    }
};

} // namespace detail

inline IRComponents::C_NavFields &fields() {
    return IREntity::singleton<IRComponents::C_NavFields>();
}

inline IRComponents::C_NavFields *fieldsOrNull() {
    return IREntity::singletonOrNull<IRComponents::C_NavFields>();
}

inline std::int32_t createField(IRComponents::C_NavFields &fields, const FieldConfig &config) {
    if (!IRMath::isFinite(config.cellSize_) || config.cellSize_ <= 0.0f ||
        !detail::hasValidCoordinateRange(config)) {
        IRE_LOG_ERROR("IRPrefab::Nav::createField received an invalid cell size or window");
        return kInvalidNavFieldId;
    }

    for (std::int32_t fieldId = 0; fieldId < kMaxFields; ++fieldId) {
        FlowField &field = fields.fields_[static_cast<std::size_t>(fieldId)];
        if (field.active_) {
            continue;
        }
        field = FlowField{};
        field.windowMin_ = config.windowMin_;
        field.windowSize_ = config.windowSize_;
        field.cellSize_ = config.cellSize_;
        field.active_ = true;
        return fieldId;
    }

    IRE_LOG_ERROR("IRPrefab::Nav supports at most {} fields", kMaxFields);
    return kInvalidNavFieldId;
}

inline bool destroyField(IRComponents::C_NavFields &fields, std::int32_t fieldId) {
    FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr) {
        return false;
    }
    *field = FlowField{};
    return true;
}

inline bool setCost(
    IRComponents::C_NavFields &fields, std::int32_t fieldId, IRMath::ivec2 cell, std::uint8_t cost
) {
    FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr || !detail::contains(*field, cell)) {
        return false;
    }
    field->costs_.setCell(cell, cost);
    return true;
}

inline bool addGoal(IRComponents::C_NavFields &fields, std::int32_t fieldId, IRMath::ivec2 cell) {
    FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr || !detail::contains(*field, cell)) {
        return false;
    }
    field->goals_.setCell(cell, 1);
    return true;
}

inline bool setGoal(IRComponents::C_NavFields &fields, std::int32_t fieldId, IRMath::ivec2 cell) {
    FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr || !detail::contains(*field, cell)) {
        return false;
    }
    field->goals_.clear();
    field->goals_.setCell(cell, 1);
    return true;
}

inline bool rebuild(IRComponents::C_NavFields &fields, std::int32_t fieldId) {
    FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr) {
        return false;
    }
    field->integrated_.clear();

    const std::int64_t cellCount =
        static_cast<std::int64_t>(field->windowSize_.x) * field->windowSize_.y;
    if (cellCount > kMaxRebuildCells) {
        IRE_LOG_ERROR(
            "IRPrefab::Nav rebuild window has {} cells; maximum is {}",
            cellCount,
            kMaxRebuildCells
        );
        return false;
    }

    field->costs_.update();
    field->goals_.update();

    for (int y = 0; y < field->windowSize_.y; ++y) {
        field->integrated_.fillRow(
            {field->windowMin_.x, field->windowMin_.y + y},
            field->windowSize_.x,
            kUnreachableCost
        );
    }

    std::priority_queue<
        detail::FrontierNode,
        std::vector<detail::FrontierNode>,
        detail::FrontierGreater>
        frontier;
    std::vector<IRPrefab::Spatial::FieldChunkKey> goalChunks;
    field->goals_.chunkKeys(goalChunks);
    for (IRPrefab::Spatial::FieldChunkKey key : goalChunks) {
        const IRMath::ivec2 chunk = IRPrefab::Spatial::unpackFieldChunkKey(key);
        const auto *goalChunk = field->goals_.findChunk(chunk);
        for (int localY = 0; localY < IRPrefab::Spatial::kFieldChunkEdge; ++localY) {
            for (int localX = 0; localX < IRPrefab::Spatial::kFieldChunkEdge; ++localX) {
                const int localIndex = IRPrefab::Spatial::fieldChunkLocalIndex({localX, localY});
                if (goalChunk->cells()[static_cast<std::size_t>(localIndex)] == 0) {
                    continue;
                }
                const std::int64_t x =
                    static_cast<std::int64_t>(chunk.x) * IRPrefab::Spatial::kFieldChunkEdge +
                    localX;
                const std::int64_t y =
                    static_cast<std::int64_t>(chunk.y) * IRPrefab::Spatial::kFieldChunkEdge +
                    localY;
                if (!detail::contains(*field, x, y)) {
                    continue;
                }
                const IRMath::ivec2 goal{
                    static_cast<std::int32_t>(x),
                    static_cast<std::int32_t>(y),
                };
                if (!detail::walkable(*field, goal)) {
                    continue;
                }
                field->integrated_.setCell(goal, 0);
                frontier.push({0, goal});
            }
        }
    }

    while (!frontier.empty()) {
        const detail::FrontierNode current = frontier.top();
        frontier.pop();
        std::uint32_t storedCost = kUnreachableCost;
        if (!field->integrated_.getCell(current.cell_, storedCost) || storedCost != current.cost_) {
            continue;
        }

        for (IRMath::ivec2 offset : detail::kNavNeighbours) {
            const std::int64_t candidateX = static_cast<std::int64_t>(current.cell_.x) + offset.x;
            const std::int64_t candidateY = static_cast<std::int64_t>(current.cell_.y) + offset.y;
            if (!detail::contains(*field, candidateX, candidateY)) {
                continue;
            }
            const IRMath::ivec2 candidate{
                static_cast<std::int32_t>(candidateX),
                static_cast<std::int32_t>(candidateY),
            };
            if (detail::diagonalCrossesBlockedCorner(*field, current.cell_, offset)) {
                continue;
            }
            std::uint8_t stepCost = 0;
            if (!field->costs_.getCell(candidate, stepCost) || stepCost == 0) {
                continue;
            }

            const std::uint32_t stepScale = offset.x == 0 || offset.y == 0 ? 10u : 14u;
            const std::uint32_t candidateCost = current.cost_ + stepScale * stepCost;
            std::uint32_t previousCost = kUnreachableCost;
            if (field->integrated_.getCell(candidate, previousCost) &&
                candidateCost >= previousCost) {
                continue;
            }
            field->integrated_.setCell(candidate, candidateCost);
            frontier.push({candidateCost, candidate});
        }
    }

    field->integrated_.update();
    return true;
}

inline IRMath::vec2
flowAt(const IRComponents::C_NavFields &fields, std::int32_t fieldId, IRMath::vec2 worldXY) {
    const FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr) {
        return {0.0f, 0.0f};
    }
    IRMath::ivec2 cell{0};
    std::uint32_t cellCost = kUnreachableCost;
    if (!detail::worldToCell(*field, worldXY, cell) ||
        !field->integrated_.getCell(cell, cellCost) || cellCost == 0 ||
        cellCost == kUnreachableCost) {
        return {0.0f, 0.0f};
    }

    std::uint32_t bestCost = cellCost;
    IRMath::ivec2 bestOffset{0};
    for (IRMath::ivec2 offset : detail::kNavNeighbours) {
        const std::int64_t candidateX = static_cast<std::int64_t>(cell.x) + offset.x;
        const std::int64_t candidateY = static_cast<std::int64_t>(cell.y) + offset.y;
        if (!detail::contains(*field, candidateX, candidateY) ||
            detail::diagonalCrossesBlockedCorner(*field, cell, offset)) {
            continue;
        }
        const IRMath::ivec2 candidate{
            static_cast<std::int32_t>(candidateX),
            static_cast<std::int32_t>(candidateY),
        };
        std::uint32_t candidateCost = kUnreachableCost;
        if (field->integrated_.getCell(candidate, candidateCost) && candidateCost < bestCost) {
            bestCost = candidateCost;
            bestOffset = offset;
        }
    }
    if (bestOffset == IRMath::ivec2(0)) {
        return {0.0f, 0.0f};
    }
    return IRMath::normalize(IRMath::vec2(bestOffset));
}

/// Returns cost-weighted world distance; it equals geometric distance only at cost 1.
inline float
distanceAt(const IRComponents::C_NavFields &fields, std::int32_t fieldId, IRMath::vec2 worldXY) {
    const FlowField *field = detail::fieldById(fields, fieldId);
    if (field == nullptr) {
        return -1.0f;
    }
    IRMath::ivec2 cell{0};
    std::uint32_t integratedCost = kUnreachableCost;
    if (!detail::worldToCell(*field, worldXY, cell) ||
        !field->integrated_.getCell(cell, integratedCost) || integratedCost == kUnreachableCost) {
        return -1.0f;
    }
    return static_cast<float>(integratedCost) * field->cellSize_ / 10.0f;
}

} // namespace IRPrefab::Nav

#endif /* NAV_FLOW_FIELD_H */
