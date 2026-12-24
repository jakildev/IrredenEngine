#ifndef IR_PREFAB_CADENCE_CLASS_H
#define IR_PREFAB_CADENCE_CLASS_H

// IRPrefab::CadenceClass — the cadence class of a world chunk
// (docs/design/cadence-classes.md, "The per-chunk API"). The entities that
// carry C_ChunkMembership take the class of their chunk through
// ASSIGN_CADENCE_CLASS; IRSystem::setCadenceClass sets how often a class runs.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/system/ir_system_types.hpp>
#include <irreden/world/chunk_coord.hpp>
#include <irreden/world/components/component_chunk_cadence_classes.hpp>

#include <algorithm>

namespace IRPrefab::CadenceClass {

/// The class of the chunk `key`, 0 when nothing set one.
inline IRSystem::CadenceClassId
chunkClass(const IRComponents::C_ChunkCadenceClasses &table, IRWorld::Chunk::ChunkKey key) {
    const auto found = table.classes_.find(key);
    return found == table.classes_.end() ? IRSystem::kDefaultCadenceClass : found->second;
}

/// The class of a chunk, by the coordinate `IRWorld::Chunk::worldToChunk`
/// returns.
inline IRSystem::CadenceClassId chunkClass(IRMath::ivec3 chunkCoord) {
    const IRComponents::C_ChunkCadenceClasses *table =
        IREntity::singletonOrNull<IRComponents::C_ChunkCadenceClasses>();
    return table == nullptr ? IRSystem::kDefaultCadenceClass
                            : chunkClass(*table, IRWorld::Chunk::pack(chunkCoord));
}

/// Puts a chunk in class `cls`; class 0 is the class of a chunk nobody set.
/// The chunk's entities change class in the first update that both the old and
/// the new class are due in, so none is integrated twice or skipped.
inline void setChunkClass(IRMath::ivec3 chunkCoord, IRSystem::CadenceClassId cls) {
    IR_ASSERT(
        cls < IRSystem::kCadenceClassCount,
        "setChunkClass: class {} out of range; classes are 0 to {}.",
        cls,
        IRSystem::kCadenceClassCount - 1
    );
    IRComponents::C_ChunkCadenceClasses &table =
        IREntity::singleton<IRComponents::C_ChunkCadenceClasses>();
    const IRWorld::Chunk::ChunkKey key = IRWorld::Chunk::pack(chunkCoord);
    const IRSystem::CadenceClassId previous = chunkClass(table, key);
    if (previous == cls) {
        return;
    }
    if (cls == IRSystem::kDefaultCadenceClass) {
        table.classes_.erase(key);
    } else {
        table.classes_[key] = cls;
    }
    // The rows still carry the class the chunk had when it was first queued.
    const bool queued = std::any_of(
        table.changedChunks_.begin(),
        table.changedChunks_.end(),
        [key](const IRComponents::ChunkClassChange &change) { return change.chunk_ == key; }
    );
    if (!queued) {
        table.changedChunks_.push_back(IRComponents::ChunkClassChange{key, previous});
    }
}

} // namespace IRPrefab::CadenceClass

#endif /* IR_PREFAB_CADENCE_CLASS_H */
