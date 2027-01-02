#ifndef CLIP_COMPONENT_TABLE_H
#define CLIP_COMPONENT_TABLE_H

#include <irreden/ir_entity.hpp>

#include <algorithm>
#include <vector>

namespace IRPrefab::Animation {

// Every live row of a shared clip component, resolved once per dispatch. An
// animation system owns one as a member, calls `capture()` in `beginTick` and
// `find()` per entity, so the per-entity path neither allocates nor looks up a
// foreign component.
//
// The pointers hold until the next structural change, which can move a clip's
// row: read the table only between `capture()` and the end of that dispatch.
//
// `capture()` only reads the entity manager, so it can run on the worker that
// dispatches its system in a parallel group. It visits every archetype node,
// then sorts the C live clips in O(C log C), and allocates only while the clip
// population grows. It walks the nodes itself because
// `queryArchetypeNodesSimple` returns a fresh vector per call.
template <typename Component> class ClipComponentTable {
  public:
    void capture() {
        m_entries.clear();
        IREntity::EntityManager &entityManager = IREntity::getEntityManager();
        const IREntity::ComponentId type = entityManager.findComponentType<Component>();
        if (type == IREntity::kNullComponent) {
            return;
        }
        for (const auto &node : entityManager.getArchetypeNodes()) {
            const auto column = node->components_.find(type);
            if (node->length_ <= 0 || column == node->components_.end()) {
                continue;
            }
            const std::vector<Component> &clips =
                IREntity::castComponentDataPointer<Component>(column->second.get())->dataVector;
            for (int i = 0; i < node->length_; ++i) {
                m_entries.push_back(Entry{entityBits(node->entities_[i]), &clips[i]});
            }
        }
        std::sort(m_entries.begin(), m_entries.end(), [](const Entry &a, const Entry &b) {
            return a.entity_ < b.entity_;
        });
    }

    // Null for a null, dead or unplaced id and for an entity without the
    // component. A clip marked for destruction resolves until the marks drain.
    const Component *find(IREntity::EntityId clipEntity) const {
        const IREntity::EntityId entity = entityBits(clipEntity);
        const auto found = std::lower_bound(
            m_entries.begin(),
            m_entries.end(),
            entity,
            [](const Entry &entry, IREntity::EntityId id) { return entry.entity_ < id; }
        );
        return found != m_entries.end() && found->entity_ == entity ? found->clip_ : nullptr;
    }

  private:
    struct Entry {
        IREntity::EntityId entity_;
        const Component *clip_;
    };

    // `markEntityForDeletion` flags the caller's copy of an id while the row is live.
    static IREntity::EntityId entityBits(IREntity::EntityId entity) {
        return entity & IREntity::IR_ENTITY_ID_BITS;
    }

    // Sorted by entity id.
    std::vector<Entry> m_entries;
};

} // namespace IRPrefab::Animation

#endif /* CLIP_COMPONENT_TABLE_H */
