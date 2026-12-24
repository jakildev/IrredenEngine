#ifndef SYSTEM_ASSIGN_CADENCE_CLASS_H
#define SYSTEM_ASSIGN_CADENCE_CLASS_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/common/components/component_chunk_membership.hpp>
#include <irreden/system/cadence_class_tags.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/world/cadence_class.hpp>
#include <irreden/world/chunk_coord.hpp>
#include <irreden/world/components/component_chunk_cadence_classes.hpp>
#include <irreden/world/systems/system_propagate_chunk_membership.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace IRSystem {

// The only writer of the cadence class tags: gives every entity that carries
// C_ChunkMembership and is not declared static the class of its chunk
// (docs/design/cadence-classes.md, "How an entity takes its class").
//
// A row changes class only at the end of an update in which its old and its
// new class are both due: the old class has then integrated it up to that
// update and the new one covers exactly the updates after it. Until then the
// row waits, and it takes whatever class its chunk has when it stops waiting.
//
// Slot: in UPDATE after the last classed system, so a row keeps one class for a
// whole update. With PROPAGATE_CHUNK_MEMBERSHIP registered, an entity that
// crosses a chunk border is followed; without it an entity keeps the chunk its
// membership was built with.
//
// The row tick adopts: it matches a row until it carries a tag, the class 0 tag
// included.
template <> struct System<ASSIGN_CADENCE_CLASS> {
    // Rows this dispatch gave another class, and static rows it untagged.
    std::uint64_t retagged_ = 0;

    const IRComponents::C_ChunkCadenceClasses *table_ = nullptr;
    CadenceClassTags tags_{};
    std::array<bool, kCadenceClassCount> due_{};
    // Tagged rows that may be in another class than their chunk.
    std::vector<IREntity::EntityId> waiting_;

    void beginTick() {
        retagged_ = 0;
        table_ = &IREntity::singleton<IRComponents::C_ChunkCadenceClasses>();
        tags_ = CadenceClassTags::find();
        for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
            due_[cls] = cadenceClassDue(IRTime::Events::UPDATE, cls);
        }
    }

    void tick(IREntity::EntityId entity, const IRComponents::C_ChunkMembership &membership) {
        const CadenceClassId cls = classOfChunk(membership);
        if (due_[cls]) {
            attachTag(entity, cls);
            ++retagged_;
        }
    }

    void endTick() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        queueCrossings();
        queueChangedChunks();
        retagWaiting();
        untagStatics();
    }

    static SystemId create() {
        IREntity::singletonEntity<IRComponents::C_ChunkCadenceClasses>();
        static_assert(kCadenceClassCount == 4, "exclude one tag per class");
        return registerSystem<
            ASSIGN_CADENCE_CLASS,
            const IRComponents::C_ChunkMembership,
            Exclude<IRComponents::C_CadenceClass<0>>,
            Exclude<IRComponents::C_CadenceClass<1>>,
            Exclude<IRComponents::C_CadenceClass<2>>,
            Exclude<IRComponents::C_CadenceClass<3>>,
            Exclude<IRComponents::C_Static>,
            MainThread>("AssignCadenceClass");
    }

  private:
    CadenceClassId classOfChunk(const IRComponents::C_ChunkMembership &membership) const {
        return IRPrefab::CadenceClass::chunkClass(
            *table_,
            IRWorld::Chunk::pack(membership.chunkCoord_)
        );
    }

    // Calls `fn` with the tag type of `cls`.
    template <typename Fn> static void withTag(CadenceClassId cls, Fn fn) {
        switch (cls) {
        case 0:
            fn(IRComponents::C_CadenceClass<0>{});
            break;
        case 1:
            fn(IRComponents::C_CadenceClass<1>{});
            break;
        case 2:
            fn(IRComponents::C_CadenceClass<2>{});
            break;
        case 3:
            fn(IRComponents::C_CadenceClass<3>{});
            break;
        default:
            IR_ASSERT(false, "cadence class {} out of range", cls);
        }
    }

    static void attachTag(IREntity::EntityId entity, CadenceClassId cls) {
        withTag(cls, [entity](auto tag) { IREntity::setComponentDeferred(entity, tag); });
    }

    static void removeTag(IREntity::EntityId entity, CadenceClassId cls) {
        withTag(cls, [entity](auto tag) {
            IREntity::removeComponentDeferred<decltype(tag)>(entity);
        });
    }

    void queueCrossings() {
        const SystemId propagate = findSystem(PROPAGATE_CHUNK_MEMBERSHIP);
        if (propagate == kNullSystemId) {
            return;
        }
        for (const auto &crossed :
             getSystemParams<System<PROPAGATE_CHUNK_MEMBERSHIP>>(propagate)->migrations_) {
            if (IRPrefab::CadenceClass::chunkClass(*table_, crossed.oldKey_) !=
                IRPrefab::CadenceClass::chunkClass(*table_, crossed.newKey_)) {
                waiting_.push_back(crossed.entityId_ & IREntity::IR_ENTITY_ID_BITS);
            }
        }
    }

    // Finds the rows of the chunks that changed class by one walk over the
    // rows of each class a chunk left.
    void queueChangedChunks() {
        std::vector<IRComponents::ChunkClassChange> &changes =
            IREntity::singleton<IRComponents::C_ChunkCadenceClasses>().changedChunks_;
        if (changes.empty()) {
            return;
        }
        std::sort(
            changes.begin(),
            changes.end(),
            [](const IRComponents::ChunkClassChange &a, const IRComponents::ChunkClassChange &b) {
                return a.from_ < b.from_ || (a.from_ == b.from_ && a.chunk_ < b.chunk_);
            }
        );
        for (auto first = changes.begin(); first != changes.end();) {
            const CadenceClassId from = first->from_;
            const auto last =
                std::find_if(first, changes.end(), [from](const IRComponents::ChunkClassChange &c) {
                    return c.from_ != from;
                });
            queueRowsOf(from, first, last);
            first = last;
        }
        changes.clear();
    }

    template <typename Iterator>
    void queueRowsOf(CadenceClassId from, Iterator firstChunk, Iterator lastChunk) {
        if (tags_.ids_[from] == IREntity::kNullComponent) {
            return;
        }
        IREntity::Archetype include = IREntity::getArchetype<IRComponents::C_ChunkMembership>();
        include.insert(tags_.ids_[from]);
        for (IREntity::ArchetypeNode *node :
             IREntity::queryArchetypeNodesSimple(include, staticTag())) {
            const auto &memberships =
                IREntity::getComponentData<IRComponents::C_ChunkMembership>(node);
            for (int row = 0; row < node->length_; ++row) {
                const IRWorld::Chunk::ChunkKey chunk =
                    IRWorld::Chunk::pack(memberships[row].chunkCoord_);
                const auto found = std::lower_bound(
                    firstChunk,
                    lastChunk,
                    chunk,
                    [](const IRComponents::ChunkClassChange &change, IRWorld::Chunk::ChunkKey key) {
                        return change.chunk_ < key;
                    }
                );
                if (found != lastChunk && found->chunk_ == chunk) {
                    waiting_.push_back(node->entities_[row] & IREntity::IR_ENTITY_ID_BITS);
                }
            }
        }
    }

    static IREntity::Archetype staticTag() {
        const IREntity::ComponentId tag =
            IREntity::getEntityManager().findComponentType<IRComponents::C_Static>();
        return tag == IREntity::kNullComponent ? IREntity::Archetype{} : IREntity::Archetype{tag};
    }

    void retagWaiting() {
        if (waiting_.empty()) {
            return;
        }
        std::sort(waiting_.begin(), waiting_.end());
        waiting_.erase(std::unique(waiting_.begin(), waiting_.end()), waiting_.end());
        std::erase_if(waiting_, [this](IREntity::EntityId entity) { return retag(entity); });
    }

    // Returns whether the row is done waiting: it has its chunk's class, or it
    // is no longer a row this system tags.
    bool retag(IREntity::EntityId entity) {
        const IREntity::EntityRecord *record = IREntity::getEntityManager().findRecord(entity);
        if (record == nullptr || record->archetypeNode == nullptr) {
            return true;
        }
        const IREntity::Archetype &type = record->archetypeNode->type_;
        const IREntity::ComponentId staticType =
            IREntity::getEntityManager().findComponentType<IRComponents::C_Static>();
        const auto membership =
            IREntity::getComponentOptional<IRComponents::C_ChunkMembership>(entity);
        const CadenceClassId from = tags_.classOf(type);
        if (!membership || !tags_.carries(type, from) ||
            (staticType != IREntity::kNullComponent && type.contains(staticType))) {
            return true;
        }
        const CadenceClassId to = classOfChunk(**membership);
        if (from == to) {
            return true;
        }
        if (!due_[from] || !due_[to]) {
            return false;
        }
        removeTag(entity, from);
        attachTag(entity, to);
        ++retagged_;
        return true;
    }

    // A static row takes no class. The match is empty once a frozen row has
    // been untagged.
    void untagStatics() {
        const IREntity::Archetype frozen = staticTag();
        if (frozen.empty()) {
            return;
        }
        for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
            if (tags_.ids_[cls] == IREntity::kNullComponent) {
                continue;
            }
            IREntity::Archetype include = frozen;
            include.insert(tags_.ids_[cls]);
            for (const IREntity::ArchetypeNode *node :
                 IREntity::queryArchetypeNodesSimple(include)) {
                for (int row = 0; row < node->length_; ++row) {
                    removeTag(node->entities_[row] & IREntity::IR_ENTITY_ID_BITS, cls);
                    ++retagged_;
                }
            }
        }
    }
};

} // namespace IRSystem

#endif /* SYSTEM_ASSIGN_CADENCE_CLASS_H */
