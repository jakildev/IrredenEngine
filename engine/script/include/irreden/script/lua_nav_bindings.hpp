#ifndef LUA_NAV_BINDINGS_H
#define LUA_NAV_BINDINGS_H

#include <irreden/ir_math.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/spatial/nav_flow_field.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <limits>
#include <string>

namespace IRScript::detail {

void refreshSpatialQueryCaches();
void ensureSpatialQueryCachesForEval();
void enterSpatialQueryEvalRows();
void leaveSpatialQueryEvalRows();
float navFlowX(std::int32_t fieldId, float x, float y);
float navFlowY(std::int32_t fieldId, float x, float y);
float navDistance(std::int32_t fieldId, float x, float y);

class SpatialQueryEvalRowsScope final {
  public:
    SpatialQueryEvalRowsScope() {
        enterSpatialQueryEvalRows();
    }
    ~SpatialQueryEvalRowsScope() {
        leaveSpatialQueryEvalRows();
    }
    SpatialQueryEvalRowsScope(const SpatialQueryEvalRowsScope &) = delete;
    SpatialQueryEvalRowsScope &operator=(const SpatialQueryEvalRowsScope &) = delete;
};

inline sol::error navArgumentError(const char *function, const std::string &message) {
    return sol::error{std::string{"IRNav."} + function + ": " + message};
}

inline IRMath::ivec2 navWorldCell(float x, float y, float cellSize, const char *function) {
    if (!IRMath::isFinite(x) || !IRMath::isFinite(y) || !IRMath::isFinite(cellSize) ||
        cellSize <= 0.0f) {
        throw navArgumentError(function, "coordinates and cellSize must be finite; cellSize > 0");
    }
    const float cellX = IRMath::floor(x / cellSize);
    const float cellY = IRMath::floor(y / cellSize);
    constexpr float kIntMin = static_cast<float>(std::numeric_limits<std::int32_t>::min());
    constexpr float kIntMax = static_cast<float>(std::numeric_limits<std::int32_t>::max());
    if (cellX < kIntMin || cellX >= kIntMax || cellY < kIntMin || cellY >= kIntMax) {
        throw navArgumentError(function, "coordinates are outside the supported cell range");
    }
    return {static_cast<std::int32_t>(cellX), static_cast<std::int32_t>(cellY)};
}

inline IRPrefab::Nav::FieldConfig navWorldWindow(
    float cellSize, float minX, float minY, float maxX, float maxY, const char *function
) {
    // Treat the world rectangle as [min, max): floor its minimum and ceil its
    // maximum so every partly covered edge cell is included.
    const IRMath::ivec2 minCell = navWorldCell(minX, minY, cellSize, function);
    if (!IRMath::isFinite(maxX) || !IRMath::isFinite(maxY) || maxX <= minX || maxY <= minY) {
        throw navArgumentError(function, "max coordinates must be finite and greater than min");
    }
    const float maxCellX = IRMath::ceil(maxX / cellSize);
    const float maxCellY = IRMath::ceil(maxY / cellSize);
    constexpr float kIntMaxExclusive = static_cast<float>(std::numeric_limits<std::int32_t>::max());
    if (maxCellX > kIntMaxExclusive || maxCellY > kIntMaxExclusive) {
        throw navArgumentError(function, "coordinates are outside the supported cell range");
    }
    const std::int64_t width = static_cast<std::int64_t>(maxCellX) - minCell.x;
    const std::int64_t height = static_cast<std::int64_t>(maxCellY) - minCell.y;
    if (width <= 0 || height <= 0 || width > std::numeric_limits<std::int32_t>::max() ||
        height > std::numeric_limits<std::int32_t>::max()) {
        throw navArgumentError(function, "world rectangle produces an invalid cell window");
    }
    return {
        minCell,
        {static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)},
        cellSize,
    };
}

inline void installNavApi(LuaScript &script) {
    sol::state &lua = script.lua();
    sol::table nav = lua.create_table();

    // New fields contain no costs, so every cell is blocked until setCost
    // assigns a nonzero cost. Cost and goal edits take effect on rebuild.
    nav["createField"] = [](sol::table config) {
        const float cellSize = config.get<float>("cellSize");
        const auto window = navWorldWindow(
            cellSize,
            config.get<float>("minX"),
            config.get<float>("minY"),
            config.get<float>("maxX"),
            config.get<float>("maxY"),
            "createField"
        );
        const std::int32_t id = IRPrefab::Nav::createField(IRPrefab::Nav::fields(), window);
        refreshSpatialQueryCaches();
        return id;
    };
    nav["setCost"] = [](std::int32_t fieldId, float x0, float y0, float x1, float y1, int cost) {
        if (cost < 0 || cost > UINT8_MAX) {
            throw navArgumentError("setCost", "cost must be in [0, 255]");
        }
        auto &fields = IRPrefab::Nav::fields();
        const auto *field = IRPrefab::Nav::detail::fieldById(fields, fieldId);
        if (field == nullptr) {
            return false;
        }
        const auto cells = navWorldWindow(field->cellSize_, x0, y0, x1, y1, "setCost");
        const std::int64_t minX =
            IRMath::max<std::int64_t>(cells.windowMin_.x, field->windowMin_.x);
        const std::int64_t minY =
            IRMath::max<std::int64_t>(cells.windowMin_.y, field->windowMin_.y);
        const std::int64_t maxX = IRMath::min<std::int64_t>(
            static_cast<std::int64_t>(cells.windowMin_.x) + cells.windowSize_.x,
            static_cast<std::int64_t>(field->windowMin_.x) + field->windowSize_.x
        );
        const std::int64_t maxY = IRMath::min<std::int64_t>(
            static_cast<std::int64_t>(cells.windowMin_.y) + cells.windowSize_.y,
            static_cast<std::int64_t>(field->windowMin_.y) + field->windowSize_.y
        );
        bool changed = false;
        for (std::int64_t y = minY; y < maxY; ++y) {
            for (std::int64_t x = minX; x < maxX; ++x) {
                changed = IRPrefab::Nav::setCost(
                              fields,
                              fieldId,
                              {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)},
                              static_cast<std::uint8_t>(cost)
                          ) ||
                          changed;
            }
        }
        return changed;
    };
    nav["setGoal"] = [](std::int32_t fieldId, float x, float y) {
        auto &fields = IRPrefab::Nav::fields();
        const auto *field = IRPrefab::Nav::detail::fieldById(fields, fieldId);
        return field != nullptr && IRPrefab::Nav::setGoal(
                                       fields,
                                       fieldId,
                                       navWorldCell(x, y, field->cellSize_, "setGoal")
                                   );
    };
    nav["addGoal"] = [](std::int32_t fieldId, float x, float y) {
        auto &fields = IRPrefab::Nav::fields();
        const auto *field = IRPrefab::Nav::detail::fieldById(fields, fieldId);
        return field != nullptr && IRPrefab::Nav::addGoal(
                                       fields,
                                       fieldId,
                                       navWorldCell(x, y, field->cellSize_, "addGoal")
                                   );
    };
    nav["rebuild"] = [](std::int32_t fieldId) {
        const bool rebuilt = IRPrefab::Nav::rebuild(IRPrefab::Nav::fields(), fieldId);
        refreshSpatialQueryCaches();
        return rebuilt;
    };
    nav["flowX"] = [](std::int32_t fieldId, float x, float y) {
        ensureSpatialQueryCachesForEval();
        return navFlowX(fieldId, x, y);
    };
    nav["flowY"] = [](std::int32_t fieldId, float x, float y) {
        ensureSpatialQueryCachesForEval();
        return navFlowY(fieldId, x, y);
    };
    nav["distance"] = [](std::int32_t fieldId, float x, float y) {
        ensureSpatialQueryCachesForEval();
        return navDistance(fieldId, x, y);
    };
    lua["IRNav"] = nav;
}

} // namespace IRScript::detail

#endif /* LUA_NAV_BINDINGS_H */
