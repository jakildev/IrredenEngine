#include <irreden/script/lua_nav_bindings.hpp>
#include <irreden/script/lua_spatial_bindings.hpp>

#include <irreden/ir_entity.hpp>
#include <irreden/spatial/components/component_nav_fields.hpp>
#include <irreden/spatial/components/component_spatial_index.hpp>
#include <irreden/spatial/lua_query_scratch.hpp>
#include <irreden/spatial/nav_flow_field.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace IRScript::detail {

namespace {

std::atomic<IREntity::EntityManager *> g_cacheOwner{nullptr};
std::atomic<IRComponents::C_SpatialIndex *> g_spatialIndex{nullptr};
std::atomic<IRComponents::C_NavFields *> g_navFields{nullptr};
thread_local IRPrefab::Spatial::LuaQueryScratch t_spatialScratch;
thread_local std::uint32_t t_evalRowDepth = 0;

IRComponents::C_SpatialIndex *cachedSpatialIndex() {
    if (g_cacheOwner.load(std::memory_order_acquire) != IREntity::g_entityManager) {
        return nullptr;
    }
    return g_spatialIndex.load(std::memory_order_relaxed);
}

IRComponents::C_NavFields *cachedNavFields() {
    if (g_cacheOwner.load(std::memory_order_acquire) != IREntity::g_entityManager) {
        return nullptr;
    }
    return g_navFields.load(std::memory_order_relaxed);
}

const IRPrefab::Spatial::SpatialHit *spatialHit(std::int32_t index) {
    if (index < 0 || static_cast<std::size_t>(index) >= t_spatialScratch.hits_.size()) {
        return nullptr;
    }
    return &t_spatialScratch.hits_[static_cast<std::size_t>(index)];
}

} // namespace

void refreshSpatialQueryCaches() {
    auto *owner = IREntity::g_entityManager;
    g_spatialIndex.store(
        owner == nullptr ? nullptr : IREntity::findSingleton<IRComponents::C_SpatialIndex>(),
        std::memory_order_relaxed
    );
    g_navFields.store(
        owner == nullptr ? nullptr : IREntity::findSingleton<IRComponents::C_NavFields>(),
        std::memory_order_relaxed
    );
    g_cacheOwner.store(owner, std::memory_order_release);
}

void ensureSpatialQueryCachesForEval() {
    if (t_evalRowDepth == 0) {
        refreshSpatialQueryCaches();
    }
}

void enterSpatialQueryEvalRows() {
    ++t_evalRowDepth;
}

void leaveSpatialQueryEvalRows() {
    --t_evalRowDepth;
}

std::int32_t spatialGather(float x, float y, float z, float radius, std::int32_t maxHits) {
    t_spatialScratch.hits_.clear();
    auto *spatialIndex = cachedSpatialIndex();
    if (spatialIndex == nullptr || maxHits <= 0) {
        return 0;
    }
    const std::size_t limit =
        IRMath::min(static_cast<std::size_t>(maxHits), IRPrefab::Spatial::kLuaQueryMaxHits);
    spatialIndex->grid_.queryRadius({x, y, z}, radius, t_spatialScratch.hits_, limit);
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
    auto *navFields = cachedNavFields();
    return navFields == nullptr ? 0.0f : IRPrefab::Nav::flowAt(*navFields, fieldId, {x, y}).x;
}

float navFlowY(std::int32_t fieldId, float x, float y) {
    auto *navFields = cachedNavFields();
    return navFields == nullptr ? 0.0f : IRPrefab::Nav::flowAt(*navFields, fieldId, {x, y}).y;
}

float navDistance(std::int32_t fieldId, float x, float y) {
    auto *navFields = cachedNavFields();
    return navFields == nullptr ? -1.0f : IRPrefab::Nav::distanceAt(*navFields, fieldId, {x, y});
}

} // namespace IRScript::detail
