#ifndef PREFAB_PART_RUNTIME_H
#define PREFAB_PART_RUNTIME_H

#include <irreden/ir_entity.hpp>
#include <irreden/render/lod_level.hpp>
#include <irreden/update/components/component_prefab_parts.hpp>

#include <cstddef>

namespace IRPrefab::Prefab {

// These runtime operations are defined by engine/script; callers link the scripting library.
// A staged part receives its entity id at the next structural flush.
void stagePartSpawn(IREntity::EntityId root, IRComponents::C_PrefabParts &parts, std::size_t index);

// Marks the part tree and detached canvas for deletion, then clears the slot.
void despawnPart(IRComponents::PrefabPartSlot &slot);

// Pins a resident part's content to the root's resolved tier.
void pinResidentPart(const IRComponents::PrefabPartSlot &slot, IRRender::LodLevel tier);

} // namespace IRPrefab::Prefab

#endif /* PREFAB_PART_RUNTIME_H */
