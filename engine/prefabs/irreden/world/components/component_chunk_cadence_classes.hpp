#ifndef COMPONENT_CHUNK_CADENCE_CLASSES_H
#define COMPONENT_CHUNK_CADENCE_CLASSES_H

#include <irreden/system/ir_system_types.hpp>
#include <irreden/world/chunk_coord.hpp>

#include <unordered_map>
#include <vector>

namespace IRComponents {

/// A chunk whose class changed, with the class its rows carry.
struct ChunkClassChange {
    IRWorld::Chunk::ChunkKey chunk_;
    IRSystem::CadenceClassId from_;
};

/// The cadence class of each world chunk, a singleton. A chunk with no entry
/// is in class 0. Written through `IRPrefab::CadenceClass`; it is the
/// creation's policy, set again after a load, so never saved.
struct C_ChunkCadenceClasses {
    std::unordered_map<IRWorld::Chunk::ChunkKey, IRSystem::CadenceClassId> classes_;
    /// Chunks whose rows ASSIGN_CADENCE_CLASS has yet to look up.
    std::vector<ChunkClassChange> changedChunks_;
};

} // namespace IRComponents

#endif /* COMPONENT_CHUNK_CADENCE_CLASSES_H */
