#include <irreden/script/lua_nav_bindings.hpp>
#include <irreden/script/lua_spatial_bindings.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/spatial/components/component_nav_fields.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>
#include <irreden/spatial/lua_query_scratch.hpp>
#include <irreden/spatial/nav_flow_field.hpp>

#include <cstddef>
#include <cstdint>

namespace IRScript::detail {

namespace {

IRComponents::C_SpatialIndex *g_spatialIndex = nullptr;
IRComponents::C_NavFields *g_navFields = nullptr;
thread_local IRPrefab::Spatial::LuaQueryScratch t_spatialScratch;

const IRPrefab::Spatial::SpatialHit *spatialHit(std::int32_t index) {
    if (index < 0 || static_cast<std::size_t>(index) >= t_spatialScratch.hits_.size()) {
        return nullptr;
    }
    return &t_spatialScratch.hits_[static_cast<std::size_t>(index)];
}

} // namespace

void refreshSpatialQueryCaches() {
    g_spatialIndex = IREntity::findSingleton<IRComponents::C_SpatialIndex>();
    g_navFields = IREntity::findSingleton<IRComponents::C_NavFields>();
}

std::int32_t spatialGather(float x, float y, float z, float radius, std::int32_t maxHits) {
    t_spatialScratch.hits_.clear();
    if (g_spatialIndex == nullptr || maxHits <= 0) {
        return 0;
    }
    const std::size_t limit =
        IRMath::min(static_cast<std::size_t>(maxHits), IRPrefab::Spatial::kLuaQueryMaxHits);
    g_spatialIndex->grid_.queryRadius({x, y, z}, radius, t_spatialScratch.hits_, limit);
    return static_cast<std::int32_t>(t_spatialScratch.hits_.size());
}

float spatialHitX(std::int32_t index) {
    const auto *hit = spatialHit(index);
    return hit == nullptr ? 0.0f : hit->pos_.x;
}

float spatialHitY(std::int32_t index) {
    const auto *hit = spatialHit(index);
    return hit == nullptr ? 0.0f : hit->pos_.y;
}

float spatialHitZ(std::int32_t index) {
    const auto *hit = spatialHit(index);
    return hit == nullptr ? 0.0f : hit->pos_.z;
}

float navFlowX(std::int32_t fieldId, float x, float y) {
    return g_navFields == nullptr ? 0.0f : IRPrefab::Nav::flowAt(*g_navFields, fieldId, {x, y}).x;
}

float navFlowY(std::int32_t fieldId, float x, float y) {
    return g_navFields == nullptr ? 0.0f : IRPrefab::Nav::flowAt(*g_navFields, fieldId, {x, y}).y;
}

float navDistance(std::int32_t fieldId, float x, float y) {
    return g_navFields == nullptr ? -1.0f
                                  : IRPrefab::Nav::distanceAt(*g_navFields, fieldId, {x, y});
}

} // namespace IRScript::detail
