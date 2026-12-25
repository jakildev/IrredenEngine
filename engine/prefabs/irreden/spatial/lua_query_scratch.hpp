#ifndef LUA_QUERY_SCRATCH_H
#define LUA_QUERY_SCRATCH_H

#include <irreden/spatial/spatial_grid.hpp>

#include <cstddef>
#include <vector>

namespace IRPrefab::Spatial {

constexpr std::size_t kLuaQueryMaxHits = 64;

struct LuaQueryScratch {
    std::vector<SpatialHit> hits_;

    LuaQueryScratch() {
        hits_.reserve(kLuaQueryMaxHits);
    }
};

} // namespace IRPrefab::Spatial

#endif /* LUA_QUERY_SCRATCH_H */
