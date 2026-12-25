#include <irreden/ir_profile.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>

#include <irreden/entity/entity_manager.hpp>
#include <irreden/job/job_manager.hpp>

#include <algorithm>
#include <atomic>
#include <memory>
#include <unordered_set>

namespace IREntity {

namespace {

// Moves one lane of every slot onto the end of `out` in dispatch order and
// empties the lanes. Returns whether anything was staged. Runs with equal
// positions keep slot order.
template <typename T>
bool drainInDispatchOrder(
    std::vector<WorkerStaging> &slots,
    WorkerStaging::Lane<T> WorkerStaging::*lane,
    std::vector<T> &out
) {
    struct Span {
        IRJob::detail::DispatchOrder order_;
        std::vector<T> *items_;
        std::size_t begin_;
        std::size_t end_;
    };
    std::vector<Span> spans;
    std::size_t total = 0;
    for (WorkerStaging &slot : slots) {
        WorkerStaging::Lane<T> &staged = slot.*lane;
        total += staged.items_.size();
        for (std::size_t run = 0; run < staged.runs_.size(); ++run) {
            const bool last = run + 1 == staged.runs_.size();
            const std::size_t end = last ? staged.items_.size() : staged.runs_[run + 1].begin_;
            spans.push_back(
                {staged.runs_[run].order_, &staged.items_, staged.runs_[run].begin_, end}
            );
        }
    }
    if (total == 0) {
        return false;
    }
    std::stable_sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) {
        return a.order_ < b.order_;
    });
    out.reserve(out.size() + total);
    for (const Span &span : spans) {
        for (std::size_t i = span.begin_; i < span.end_; ++i) {
            out.push_back(std::move((*span.items_)[i]));
        }
    }
    for (WorkerStaging &slot : slots) {
        (slot.*lane).clear();
    }
    return true;
}

} // namespace

EntityManager::EntityManager()
    : m_entityIndex{}
    , m_archetypeGraph{}
    , m_componentTypeCache{}
    , m_pureComponentTypes{}
    , m_pureComponentVectors{}
    , m_liveEntityCount{0}
    , m_workerStaging(1) {
    // Start with a single staging slot for the main thread.
    // `resizeWorkerStaging` grows the vector to
    // `IRJob::workerCount() + 1` once `JobManager` is constructed.
    g_entityManager = this;
    IRE_LOG_INFO("Created EntityManager (IR_MAX_ENTITIES={})", static_cast<int>(IR_MAX_ENTITIES));
}

std::size_t EntityManager::allocateComponentTypeSlot() {
    static std::atomic<std::size_t> nextSlot{0};
    return nextSlot.fetch_add(1, std::memory_order_relaxed);
}

void EntityManager::cacheComponentType(std::size_t slot, ComponentId componentType) {
    if (slot >= m_componentTypeCache.size()) {
        m_componentTypeCache.resize(slot + 1, kNullComponent);
    }
    m_componentTypeCache[slot] = componentType;
}

void EntityManager::recordComponentTraits(
    ComponentId componentType,
    StaticGuard guard,
    bool sleepVelocityWrite,
    bool foreignCleared,
    bool tracksInputChanges,
    bool restricted
) {
    if (guard != StaticGuard::NONE) {
        m_staticGuards.emplace(componentType, guard);
    }
    if (sleepVelocityWrite) {
        m_sleepVelocityWrites.insert(componentType);
    }
    if (foreignCleared) {
        m_foreignClearedComponents.push_back(componentType);
    }
    if (tracksInputChanges) {
        m_parentChainComponents.push_back(componentType);
    }
    if (restricted) {
        m_restrictedComponents.push_back(componentType);
    }
}

bool EntityManager::eraseForeignCleared(
    const ArchetypeNode *fromNode, ComponentId named, Archetype &type
) const {
    if (!fromNode->hasForeignCleared_) {
        return false;
    }
    bool erased = false;
    for (ComponentId component : m_foreignClearedComponents) {
        if (component != named && type.erase(component) > 0) {
            erased = true;
        }
    }
    return erased;
}

void EntityManager::removeForeignClearedRows(
    ArchetypeNode *fromNode,
    const ArchetypeNode *toNode,
    ComponentId named,
    unsigned int row,
    EntityId entity
) {
    bool dropped = false;
    for (ComponentId component : m_foreignClearedComponents) {
        if (component != named && fromNode->type_.contains(component) &&
            !toNode->type_.contains(component)) {
            fromNode->components_.at(component)->removeDataAndPack(static_cast<int>(row));
            dropped = true;
        }
    }
    if (dropped) {
        recordTrackedChange(entity);
    }
}

void EntityManager::takeTrackedChanges(std::vector<EntityId> &out) {
    IR_ASSERT(
        isMainThreadForDeferred(),
        "EntityManager::takeTrackedChanges must run on the main thread"
    );
    out.insert(out.end(), m_trackedChanges.begin(), m_trackedChanges.end());
    m_trackedChanges.clear();
}

void EntityManager::recordTrackedChange(EntityId entity) {
    const EntityId id = entityBits(entity);
    m_trackedChanges.push_back(id);
    for (const TrackedChangeHookEntry &entry : m_trackedChangeHooks) {
        entry.hook_(id);
    }
}

void EntityManager::reserveRows(ArchetypeNode *node, int rows) {
    IR_ASSERT(isMainThreadForDeferred(), "EntityManager::reserveRows must run on the main thread");
    if (rows <= 0) {
        return;
    }
    node->entities_.reserve(static_cast<std::size_t>(rows));
    for (auto &column : node->components_) {
        column.second->reserveRows(rows);
    }
}

void EntityManager::handleInputChange(EntityId entity, bool withDescendants) {
    EntityRecord *record = findRecord(entity);
    if (record == nullptr || record->archetypeNode == nullptr ||
        !record->archetypeNode->tracksInputChanges_) {
        return;
    }
    // A cleared component removed by name logs the entity; one that carried
    // none is logged here, so every handled entity is logged once.
    bool logged = false;
    for (ComponentId component : m_foreignClearedComponents) {
        if (getRecord(entity).archetypeNode->type_.contains(component)) {
            removeComponentById(entity, component);
            logged = true;
        }
    }
    if (!logged) {
        recordTrackedChange(entity);
    }
    if (withDescendants) {
        handleInputChangeOfChildren(entity);
    }
}

void EntityManager::handleInputChangeOfChildren(EntityId parent) {
    for (EntityId child : getChildren(parent)) {
        handleInputChange(child);
    }
}

ArchetypeNode *
EntityManager::moveForAddedComponent(EntityRecord &record, ComponentId componentType) {
    ArchetypeNode *fromNode = record.archetypeNode;
    const unsigned int fromRow = static_cast<unsigned int>(record.row);
    Archetype type = fromNode->type_;
    if (!eraseForeignCleared(fromNode, componentType, type)) {
        type.insert(componentType);
        ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(type);
        moveEntityByArchetype(record, fromNode->type_, fromNode, toNode);
        return toNode;
    }
    const Archetype kept = type;
    type.insert(componentType);
    ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(type);
    const EntityId entity = fromNode->entities_.at(fromRow);
    moveEntityByArchetype(record, kept, fromNode, toNode);
    removeForeignClearedRows(fromNode, toNode, componentType, fromRow, entity);
    return toNode;
}

bool EntityManager::moveNodeForAddedComponent(
    std::span<const EntityId> entities,
    ComponentId componentType,
    const std::function<void(IComponentData *)> &appendColumn
) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    if (entities.empty()) {
        return false;
    }
    const EntityRecord *first = findRecord(entities.front());
    if (first == nullptr || first->archetypeNode == nullptr) {
        return false;
    }
    ArchetypeNode *fromNode = first->archetypeNode;
    if (fromNode->hasForeignCleared_ || fromNode->type_.contains(componentType) ||
        !std::ranges::equal(entities, fromNode->entities_)) {
        return false;
    }
    Archetype type = fromNode->type_;
    type.insert(componentType);
    ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(type);
    assertRestrictedMove(fromNode, toNode);

    const int firstRow = toNode->length_;
    for (const ComponentId component : fromNode->type_) {
        if (isPureComponent(component)) {
            fromNode->components_.at(component)->moveAllInto(
                toNode->components_.at(component).get()
            );
        }
    }
    appendColumn(toNode->components_.at(componentType).get());
    for (std::size_t i = 0; i < entities.size(); ++i) {
        EntityRecord *record = findRecord(entities[i]);
        record->archetypeNode = toNode;
        record->row = firstRow + static_cast<int>(i);
    }
    toNode->entities_
        .insert(toNode->entities_.end(), fromNode->entities_.begin(), fromNode->entities_.end());
    fromNode->entities_.clear();
    toNode->length_ += fromNode->length_;
    fromNode->length_ = 0;
    IR_ASSERT(
        toNode->components_.at(componentType)->size() == toNode->length_,
        "moveNodeForAddedComponent: added column out of sync with the node's row count"
    );
    return true;
}

void EntityManager::takeEntityNotes(std::vector<EntityId> &out) {
    IR_ASSERT(
        isMainThreadForDeferred(),
        "EntityManager::takeEntityNotes must run on the main thread"
    );
    drainInDispatchOrder(m_workerStaging, &WorkerStaging::entityNotes_, out);
}

void EntityManager::resizeWorkerStaging(std::size_t workerSlots) {
    IR_ASSERT(
        workerSlots >= 1,
        "EntityManager::resizeWorkerStaging requires at least one slot (main thread)"
    );
    if (workerSlots <= m_workerStaging.size()) {
        return;
    }
    m_workerStaging.resize(workerSlots);
}

EntityManager::~EntityManager() {
    if (g_entityManager == this) {
        g_entityManager = nullptr;
    }
}

EntityId EntityManager::allocateEntity() {
    EntityId id = allocateEntityIdAtomic();
    m_entityIndex.emplace(id & IR_ENTITY_ID_BITS, EntityRecord{nullptr, -1});
    m_liveEntityCount++;

    IRE_LOG_DEBUG("Created entity={}", id);
    return id;
}

EntityId EntityManager::allocateEntityIdAtomic() {
    // ID allocation is the only contended op when workers spawn
    // entities from a `PARALLEL_FOR` body. `fetch_add` on `m_nextEntityId`
    // is cheap (one CAS-loop iteration on x86, single RMW on Apple
    // Silicon) and amortised over per-row work it is invisible. IDs are
    // monotonically allocated — no recycle pool — so the `IR_ENTITY_ID_BITS`
    // (25-bit) space gives ~33M entities per session.
    EntityId id = m_nextEntityId.fetch_add(1, std::memory_order_relaxed);
    IR_ASSERT(id < IR_MAX_ENTITIES, "Max entity size reached");
    return id;
}

void EntityManager::restoreEntitiesBatch(ArchetypeNode *node, std::span<const EntityId> entityIds) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    IR_ASSERT(
        isMainThreadForDeferred(),
        "restoreEntitiesBatch is a frame-boundary op — must run on the main thread"
    );
    if (node->hasRestricted_) {
        IRE_LOG_ERROR(
            "restoreEntitiesBatch: refused archetype {}, which holds an engine-owned component",
            makeComponentStringInternal(node->type_).c_str()
        );
        IR_ASSERT(
            false,
            "restoreEntitiesBatch into an archetype holding an engine-owned component"
        );
        return;
    }
    for (const EntityId entity : entityIds) {
        const EntityId masked = entity & IR_ENTITY_ID_BITS;
        m_entityIndex.emplace(masked, EntityRecord{node, node->length_});
        node->entities_.push_back(masked);
        node->length_++;
        ++m_liveEntityCount;
    }
}

void EntityManager::advanceEntityIdWatermark(EntityId watermark) {
    IR_ASSERT(
        isMainThreadForDeferred(),
        "advanceEntityIdWatermark is a frame-boundary op — must run on the main thread"
    );
    if (watermark > m_nextEntityId.load(std::memory_order_relaxed)) {
        m_nextEntityId.store(watermark, std::memory_order_relaxed);
    }
}

bool EntityManager::isMainThreadForDeferred() const {
    // No JobManager → unit tests + pre-`World` startup → always main.
    if (g_jobManager == nullptr) {
        return true;
    }
    return g_jobManager->isMainThread();
}

int EntityManager::workerSlotForCurrentThread() const {
    // Slot 0 is main; 1..workerCount() are IRJob workers. Out-of-range
    // wid is unreachable in a correctly configured World — it guards
    // against misconfigured setups where resizeWorkerStaging was never
    // called. Falling back to slot 0 routes the write to the main-thread
    // staging buffer, which is safe because the scheduler guarantees
    // workers and flushStructuralChanges never run concurrently.
    if (g_jobManager == nullptr) {
        return 0;
    }
    const int wid = g_jobManager->workerId();
    if (wid < 0 || static_cast<std::size_t>(wid) >= m_workerStaging.size()) {
        return 0;
    }
    return wid;
}

void EntityManager::returnEntityToPool(EntityId entity) {
    // Entity IDs are monotonic and never recycled; destruction only removes
    // the entity from the index.
    m_entityIndex.erase(entity & IR_ENTITY_ID_BITS);
    --m_liveEntityCount;
}

EntityId EntityManager::setFlags(EntityId entity, EntityId flags) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    EntityRecord &record = getRecord(entity);
    // Make sure ID bits are not getting modified
    record.archetypeNode->entities_.at(record.row) |= (flags & (~IR_ENTITY_ID_BITS));
    return record.archetypeNode->entities_.at(record.row);
}

void EntityManager::markEntityForDeletion(EntityId &entity) {
    // Route into the per-worker buffer. Workers write only
    // their own slot; the flag bit on the caller's `entity` ref is
    // the caller's memory, not ours. `destroyMarkedEntities`
    // drains every slot serially on the main thread.
    int slot = workerSlotForCurrentThread();
    m_workerStaging[slot].markedForDeletion_.push(entity);
    entity |= IR_ENTITY_FLAG_MARKED_FOR_DELETION;
}

/* TODO: destroy entities in batch after each frame */
void EntityManager::destroyEntity(EntityId entity) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    // Validate before the hooks fire: a bad id must not drive user callbacks,
    // and a double-destroy must name itself here rather than surface later as
    // a null-archetypeNode deref in unrelated code.
    if (findRecord(entity) == nullptr) {
        IR_ASSERT(
            false,
            "destroyEntity: no entity record for id={} (masked={}) — already "
            "destroyed, or never allocated. The batch drains "
            "(destroyMarkedEntities / destroyAllEntities) skip dead ids; a "
            "direct destroyEntity call on one is a caller bug.",
            entity,
            entity & IR_ENTITY_ID_BITS
        );
        return;
    }
    // Pre-destroy hooks run before component teardown so callbacks see
    // the entity (and its peers) in their final fully-valid state.
    // Hooks must not unregister hooks during this loop — see the
    // assert in unregisterPreDestroyHook.
    if (!m_preDestroyHooksSuppressed) {
        m_preDestroyHookIterating = true;
        for (std::size_t i = 0; i < m_preDestroyHooks.size(); ++i) {
            m_preDestroyHooks[i].hook_(entity);
        }
        m_preDestroyHookIterating = false;
        // The children survive and still name this parent; whatever of them
        // tracks its parent chain is derived again. A child a hook
        // re-parented went through the link-change rule already.
        if (m_parentRelations.contains(entityBits(entity))) {
            handleInputChangeOfChildren(entity);
        }
    }
    EntityRecord &record = getRecord(entity);
    IRE_LOG_DEBUG("entity={}, record.row={}", entity, record.row);
    ArchetypeNode *node = record.archetypeNode;
    destroyComponents(entity);
    removeEntityFromArchetypeNode(node, record.row);
    returnEntityToPool(entity);
    IRE_LOG_DEBUG("Destroyed entity {}", entity & IR_ENTITY_ID_BITS);
}

PreDestroyHookId EntityManager::registerPreDestroyHook(PreDestroyHook hook) {
    IR_ASSERT(static_cast<bool>(hook), "registerPreDestroyHook called with empty hook");
    PreDestroyHookId id = m_nextPreDestroyHookId++;
    m_preDestroyHooks.push_back(PreDestroyHookEntry{id, std::move(hook)});
    return id;
}

void EntityManager::unregisterPreDestroyHook(PreDestroyHookId id) {
    IR_ASSERT(
        !m_preDestroyHookIterating,
        "unregisterPreDestroyHook called from inside a pre-destroy hook callback — "
        "this would silently skip a sibling hook. Defer the unregister until destroyEntity returns."
    );
    if (id == kInvalidPreDestroyHookId)
        return;
    auto it = std::find_if(
        m_preDestroyHooks.begin(),
        m_preDestroyHooks.end(),
        [id](const PreDestroyHookEntry &e) { return e.id_ == id; }
    );
    if (it != m_preDestroyHooks.end()) {
        m_preDestroyHooks.erase(it);
    }
}

TrackedChangeHookId EntityManager::registerTrackedChangeHook(TrackedChangeHook hook) {
    IR_ASSERT(static_cast<bool>(hook), "registerTrackedChangeHook called with empty hook");
    const TrackedChangeHookId id = m_nextTrackedChangeHookId++;
    m_trackedChangeHooks.push_back(TrackedChangeHookEntry{id, std::move(hook)});
    return id;
}

void EntityManager::unregisterTrackedChangeHook(TrackedChangeHookId id) {
    if (id == kInvalidTrackedChangeHookId) {
        return;
    }
    std::erase_if(m_trackedChangeHooks, [id](const TrackedChangeHookEntry &entry) {
        return entry.id_ == id;
    });
}

void EntityManager::destroyComponents(EntityId entity) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    EntityRecord &record = getRecord(entity);
    const Archetype &type = record.archetypeNode->type_;
    for (auto itr = type.begin(); itr != type.end(); itr++) {
        destroyComponent(*itr, record.archetypeNode, record.row);
    }
}

void EntityManager::setName(EntityId entity, const std::string &name) {
    m_namedEntities[name] = entityBits(entity);
}

EntityId EntityManager::getEntityByName(const std::string &name) const {
    if (m_namedEntities.contains(name)) {
        return m_namedEntities.at(name);
    }
    IR_ASSERT(false, "Entity with name {} does not exist", name);
    return kNullEntity;
}

void EntityManager::destroyComponent(
    ComponentId component, ArchetypeNode *node, unsigned int index
) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    if (!isPureComponent(component)) {
        return;
        // IR_ASSERT(false, "non pure components not supported rn");
    }
    node->components_.at(component)->destroy(index);
    return;
}

void EntityManager::destroyMarkedEntities() {
    IR_ASSERT(
        isMainThreadForDeferred(),
        "EntityManager::destroyMarkedEntities must run on the main thread"
    );
    destroyMarkedTrees();
    // The drain is set-semantics, not sequence-semantics: an id can be marked
    // by two systems in one frame, or destroyed by a peer's pre-destroy hook
    // between marking and draining. Skipping the already-dead ones keeps the
    // drain idempotent (mirrors destroyAllEntities' contains() guard) so the
    // named destroyEntity assert stays reserved for direct caller bugs.
    // A pre-destroy hook may tree-mark a peer that a later plain mark also
    // names, so the tree queues drain again after every plain destroy.
    // Each pass takes the marks out of the staging lanes, so marks a hook
    // adds go to the next pass of this loop. The order must repeat across
    // runs: it decides the archetype-node row order, and with it whether two
    // `--auto-screenshot` runs match.
    do {
        for (; m_nextDrainingMark < m_drainingMarks.size(); ++m_nextDrainingMark) {
            const EntityId entity = m_drainingMarks[m_nextDrainingMark];
            if (findRecord(entity) == nullptr) {
                continue;
            }
            this->destroyEntity(entity);
            destroyMarkedTrees();
        }
        m_drainingMarks.clear();
        m_nextDrainingMark = 0;
    } while (
        drainInDispatchOrder(m_workerStaging, &WorkerStaging::markedForDeletion_, m_drainingMarks));
}

void EntityManager::removeComponentById(EntityId entity, ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    EntityRecord &record = getRecord(entity);
    ArchetypeNode *fromNode = record.archetypeNode;
    Archetype type = fromNode->type_;
    if (std::find(type.begin(), type.end(), componentType) == type.end()) {
        return;
    }

    type.erase(componentType);
    eraseForeignCleared(fromNode, componentType, type);
    ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(type);
    removeComponentById(record, entity, componentType, fromNode, toNode);
}

void EntityManager::flushStructuralChanges() {
    IR_ASSERT(
        isMainThreadForDeferred(),
        "EntityManager::flushStructuralChanges must run on the main thread"
    );
    // Keep looping until every staging buffer is empty. A structural-change
    // lambda may queue further changes for the next iteration.
    auto haveWork = [this]() {
        for (const auto &staging : m_workerStaging) {
            if (!staging.componentRemovals_.items_.empty() ||
                !staging.structuralChanges_.items_.empty()) {
                return true;
            }
        }
        return false;
    };

    while (haveWork()) {
        // Coalesce all component removals into one batch, so that
        // grouping by component and node amortises the archetype walk.
        std::vector<PendingComponentRemoval> pendingComponentRemovals;
        drainInDispatchOrder(
            m_workerStaging,
            &WorkerStaging::componentRemovals_,
            pendingComponentRemovals
        );

        // Groups apply in the order they were first staged: each may create
        // its destination node, so walking them by node address would make
        // the node order differ between processes.
        struct RemovalGroup {
            ComponentId componentType_;
            ArchetypeNode *fromNode_;
            std::vector<EntityId> entities_;
        };
        std::vector<RemovalGroup> removalGroups;
        std::unordered_map<ComponentId, std::unordered_map<ArchetypeNode *, std::size_t>>
            groupIndex;

        for (const auto &pendingRemoval : pendingComponentRemovals) {
            // A removal can outlive its entity (destroyed between queue and
            // flush) and can name an id whose insert has not drained yet.
            // Both are "no component to remove", not a crash — and neither
            // may probe with `operator[]`.
            EntityRecord *recordPtr = findRecord(pendingRemoval.entity_);
            if (recordPtr == nullptr || recordPtr->archetypeNode == nullptr) {
                continue;
            }

            EntityRecord &record = *recordPtr;
            ArchetypeNode *fromNode = record.archetypeNode;
            if (std::find(
                    fromNode->type_.begin(),
                    fromNode->type_.end(),
                    pendingRemoval.componentType_
                ) == fromNode->type_.end()) {
                continue;
            }

            const auto [group, isNew] = groupIndex[pendingRemoval.componentType_].try_emplace(
                fromNode,
                removalGroups.size()
            );
            if (isNew) {
                removalGroups.push_back({pendingRemoval.componentType_, fromNode, {}});
            }
            removalGroups[group->second].entities_.push_back(pendingRemoval.entity_);
        }

        for (RemovalGroup &group : removalGroups) {
            const ComponentId componentType = group.componentType_;
            ArchetypeNode *const fromNode = group.fromNode_;
            std::vector<EntityId> &entities = group.entities_;
            Archetype type = fromNode->type_;
            if (std::find(type.begin(), type.end(), componentType) == type.end()) {
                continue;
            }

            type.erase(componentType);
            eraseForeignCleared(fromNode, componentType, type);
            ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(type);

            std::sort(entities.begin(), entities.end(), [this](EntityId a, EntityId b) {
                return getRecord(a).row > getRecord(b).row;
            });

            for (EntityId entity : entities) {
                // Re-resolve per entity: an earlier removal in this group
                // may have moved or destroyed this one.
                EntityRecord *recordPtr = findRecord(entity);
                if (recordPtr == nullptr || recordPtr->archetypeNode == nullptr) {
                    continue;
                }

                if (recordPtr->archetypeNode == fromNode) {
                    removeComponentById(*recordPtr, entity, componentType, fromNode, toNode);
                    continue;
                }

                removeComponentById(entity, componentType);
            }
        }

        // The archetype-graph mutations of these lambdas MUST repeat across
        // runs so `--auto-screenshot` reproducibility holds.
        std::vector<std::function<void()>> pendingStructuralChanges;
        drainInDispatchOrder(
            m_workerStaging,
            &WorkerStaging::structuralChanges_,
            pendingStructuralChanges
        );

        for (auto &operation : pendingStructuralChanges) {
            operation();
        }
    }
    // Engine attaches apply last, so each is judged against every change
    // staged before the flush. Applying one stages nothing.
    applyPendingEngineAttaches();
}

void EntityManager::applyPendingEngineAttaches() {
    if (m_pendingEngineAttaches.empty()) {
        return;
    }
    std::vector<PendingEngineAttach> attaches = std::move(m_pendingEngineAttaches);
    m_pendingEngineAttaches.clear();
    m_applyingEngineAttach = true;
    for (const PendingEngineAttach &attach : attaches) {
        EntityRecord *record = findRecord(attach.entity_);
        if (record == nullptr || record->archetypeNode == nullptr) {
            continue;
        }
        const Archetype &type = record->archetypeNode->type_;
        if (!type.contains(attach.companion_) || type.contains(attach.component_)) {
            continue;
        }
        if (attach.canApply_ != nullptr && !attach.canApply_(entityBits(attach.entity_))) {
            continue;
        }
        if (attach.transitionComponent_ != kNullComponent) {
            ArchetypeNode *fromNode = record->archetypeNode;
            const unsigned int fromRow = static_cast<unsigned int>(record->row);
            Archetype destination = fromNode->type_;
            destination.insert(attach.component_);
            destination.insert(attach.transitionComponent_);
            destination.erase(attach.removedComponent_);
            for (ComponentId cleared : m_foreignClearedComponents) {
                if (cleared != attach.component_) {
                    destination.erase(cleared);
                }
            }
            Archetype kept;
            std::set_intersection(
                fromNode->type_.begin(),
                fromNode->type_.end(),
                destination.begin(),
                destination.end(),
                std::inserter(kept, kept.end())
            );
            const bool transitionExisted = fromNode->type_.contains(attach.transitionComponent_);
            ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(destination);
            moveEntityByArchetype(*record, kept, fromNode, toNode);
            for (ComponentId dropped : fromNode->type_) {
                if (!kept.contains(dropped)) {
                    fromNode->components_.at(dropped)->removeDataAndPack(static_cast<int>(fromRow));
                }
            }
            attach.appendDefaultRow_(toNode->components_.at(attach.component_).get());
            attach.applyTransition_(
                toNode->components_.at(attach.transitionComponent_).get(),
                record->row,
                transitionExisted
            );
            IR_ASSERT(
                toNode->components_.at(attach.component_)->size() == toNode->length_ &&
                    toNode->components_.at(attach.transitionComponent_)->size() == toNode->length_,
                "attachEngineComponentDeferred transition columns out of sync"
            );
            if (attach.didApply_ != nullptr) {
                attach.didApply_(entityBits(attach.entity_));
            }
            continue;
        }
        ArchetypeNode *toNode = moveForAddedComponent(*record, attach.component_);
        attach.appendDefaultRow_(toNode->components_.at(attach.component_).get());
        IR_ASSERT(
            toNode->components_.at(attach.component_)->size() == toNode->length_,
            "attachEngineComponentDeferred: column out of sync with archetype row count"
        );
    }
    m_applyingEngineAttach = false;
    // Hand the drained capacity back, so a steady stream of attaches does
    // not allocate.
    attaches.clear();
    m_pendingEngineAttaches.swap(attaches);
}

void EntityManager::destroyAllEntities() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);

    flushStructuralChanges();

    // Index order is not a dependency order: a canvas can die after the
    // pool storage its sets' span views alias, and a pre-destroy sweep that
    // reads through such a view faults. Nothing a hook would sweep survives
    // teardown, so hooks are quiet for both drains, deferred deletes
    // included; `onDestroy()` still runs.
    m_preDestroyHooksSuppressed = true;
    destroyMarkedEntities();

    std::vector<EntityId> entitiesToDestroy;
    entitiesToDestroy.reserve(m_entityIndex.size());
    for (const auto &[entityId, _record] : m_entityIndex) {
        entitiesToDestroy.push_back(entityId);
    }

    for (const EntityId entity : entitiesToDestroy) {
        if (m_entityIndex.contains(entity & IR_ENTITY_ID_BITS)) {
            destroyEntity(entity);
        }
    }
    m_preDestroyHooksSuppressed = false;

    m_singletonEntityByComponent.clear();
}

void EntityManager::destroyAllExceptPreserved(const std::vector<ComponentId> &preserveMarkers) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);

    flushStructuralChanges();
    destroyMarkedEntities();

    // Build the preserve set (masked ids). (1) Every singleton entity — the
    // cache is the authoritative singleton registry. (2) Every entity holding
    // a preserve-marker component, found by scanning the archetype nodes that
    // contain the marker's ComponentId (no per-entity getComponent).
    std::unordered_set<EntityId> preserved;
    // (0) Component-TYPE entities. Each registered component is itself backed
    // by an entity id (registerComponentImpl -> createEntity), so it lives in
    // m_entityIndex. Unlike destroyAllEntities (full teardown), resetGameplay
    // continues into the next scene, so these infrastructure entities MUST
    // survive — otherwise the next scene's createEntity<T> would reference a
    // ComponentId whose backing entity was torn down.
    for (const auto &[componentId, _impl] : m_pureComponentVectors) {
        preserved.insert(componentId & IR_ENTITY_ID_BITS);
    }
    for (const auto &[componentId, singletonEntity] : m_singletonEntityByComponent) {
        if (entityExists(singletonEntity)) {
            preserved.insert(singletonEntity & IR_ENTITY_ID_BITS);
        }
    }
    if (!preserveMarkers.empty()) {
        for (const auto &nodePtr : m_archetypeGraph.getArchetypeNodes()) {
            ArchetypeNode *node = nodePtr.get();
            const bool hasMarker = std::any_of(
                preserveMarkers.begin(),
                preserveMarkers.end(),
                [node](ComponentId marker) { return node->type_.contains(marker); }
            );
            if (!hasMarker) {
                continue;
            }
            for (int i = 0; i < node->length_; ++i) {
                preserved.insert(node->entities_[i] & IR_ENTITY_ID_BITS);
            }
        }
    }

    // Snapshot live ids, then destroy everything not in the preserve set.
    std::vector<EntityId> entitiesToDestroy;
    entitiesToDestroy.reserve(m_entityIndex.size());
    for (const auto &[entityId, _record] : m_entityIndex) {
        if (!preserved.contains(entityId & IR_ENTITY_ID_BITS)) {
            entitiesToDestroy.push_back(entityId);
        }
    }
    for (const EntityId entity : entitiesToDestroy) {
        if (m_entityIndex.contains(entity & IR_ENTITY_ID_BITS)) {
            destroyEntity(entity);
        }
    }

    destroyMarkedEntities();

    // Prune stale name->id entries — destroyEntity does not touch
    // m_namedEntities, so a destroyed gameplay entity's name would otherwise
    // resolve (and assert) on a dead id at the next getEntityByName.
    for (auto it = m_namedEntities.begin(); it != m_namedEntities.end();) {
        if (!m_entityIndex.contains(it->second & IR_ENTITY_ID_BITS)) {
            it = m_namedEntities.erase(it);
        } else {
            ++it;
        }
    }

    // Deliberately do NOT clear m_singletonEntityByComponent — singletons
    // survive a gameplay reset (the key difference from destroyAllEntities).
}

EntityId EntityManager::getOrCreateSingletonByComponentId(ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    if (isRestrictedAttach(componentType)) {
        IRE_LOG_ERROR(
            "getOrCreateSingletonByComponentId: componentId={} is engine-owned",
            static_cast<int>(componentType)
        );
        IR_ASSERT(false, "getOrCreateSingletonByComponentId with an engine-owned component");
        return kNullEntity;
    }
    auto it = m_singletonEntityByComponent.find(componentType);
    if (it != m_singletonEntityByComponent.end() && entityExists(it->second)) {
        return it->second;
    }
    if (it != m_singletonEntityByComponent.end()) {
        m_singletonEntityByComponent.erase(it);
    }
    EntityId entity = createEntity();
    addComponentDynamic(entity, componentType);
    m_singletonEntityByComponent[componentType] = entity;
    return entity;
}

EntityId EntityManager::getSingletonByComponentIdOrNull(ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    auto it = m_singletonEntityByComponent.find(componentType);
    if (it == m_singletonEntityByComponent.end()) {
        return kNullEntity;
    }
    if (!entityExists(it->second)) {
        m_singletonEntityByComponent.erase(it);
        return kNullEntity;
    }
    return it->second;
}

EntityRecord *EntityManager::findRecord(EntityId entity) {
    auto it = m_entityIndex.find(entity & IR_ENTITY_ID_BITS);
    return it == m_entityIndex.end() ? nullptr : &it->second;
}

const EntityRecord *EntityManager::findRecord(EntityId entity) const {
    auto it = m_entityIndex.find(entity & IR_ENTITY_ID_BITS);
    return it == m_entityIndex.end() ? nullptr : &it->second;
}

EntityRecord &EntityManager::getRecord(EntityId entity) {
    EntityRecord *record = findRecord(entity);
    IR_ASSERT(
        record != nullptr,
        "getRecord: no entity record for id={} (masked={}) — the id was never "
        "allocated, or has already been destroyed. Probe with entityExists / "
        "findRecord before reading an id that may be dead.",
        entity,
        entity & IR_ENTITY_ID_BITS
    );
    IR_ASSERT(
        record != nullptr && record->archetypeNode != nullptr,
        "getRecord: entity id={} (masked={}) has an index record but no "
        "archetype node (row={}) — {}",
        entity,
        entity & IR_ENTITY_ID_BITS,
        record != nullptr ? record->row : 0,
        (record != nullptr && record->row == -1)
            ? "the id was allocated but not yet placed (a deferred-create or "
              "batch-create window is being observed mid-flight)"
            : "the record was corrupted after placement"
    );
    // Unreachable in debug — IR_ASSERT throws. In IR_RELEASE the asserts
    // compile out and this derefs null: a hard crash at the offending access,
    // and no write into m_entityIndex either way.
    return *record;
}

// TODO: make this a flag instead
bool EntityManager::isPureComponent(ComponentId component) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    return m_pureComponentVectors.find(component) != m_pureComponentVectors.end();
}

bool EntityManager::isChildOfRelation(RelationId relation) {
    return m_childOfRelations.contains(relation);
}

NodeId EntityManager::getParentNodeFromRelation(RelationId relation) {
    if (!isChildOfRelation(relation)) {
        return kNullNode;
    }
    return getRecord(m_childOfRelations[relation]).archetypeNode->id_;
}

EntityId EntityManager::getRelatedEntityFromArchetype(Archetype type, Relation relation) {
    if (relation == NONE) {
        return kNullEntity;
    }
    if (relation == CHILD_OF) {
        return getParentEntityFromArchetype(type);
    }
    IR_ASSERT(false, "Unsupported relation: {}", static_cast<int>(relation));
    return kNullEntity;
}

EntityId EntityManager::getParentEntityFromArchetype(const Archetype &type) {
    const RelationId relation = childOfRelationInType(type);
    return relation == kNullRelation ? kNullEntity : m_childOfRelations.at(relation);
}

RelationId EntityManager::registerRelation(Relation relation, EntityId relatedEntity) {
    if (relation == CHILD_OF) {
        RelationId newRelation = createEntity();
        setFlags(newRelation, kEntityFlagIsRelation);
        m_parentRelations.insert({entityBits(relatedEntity), newRelation});
        m_childOfRelations.insert({newRelation, entityBits(relatedEntity)});
        IRE_LOG_INFO(
            "Regestered relation type={} id={} related to entity={}",
            static_cast<int>(relation),
            static_cast<int>(newRelation),
            static_cast<int>(relatedEntity)
        );
        return newRelation;
    }

    IR_ASSERT(false, "Unsupported relation: ", static_cast<int>(relation));

    return kNullEntity;
}

EntityId
EntityManager::setRelation(Relation relation, EntityId subjectEntity, EntityId targetEntity) {
    if (relation == CHILD_OF) {
        IR_ASSERT(
            entityBits(subjectEntity) != entityBits(targetEntity) &&
                !isAncestor(subjectEntity, targetEntity),
            "setRelation CHILD_OF: parenting entity={} under entity={} would create a cycle",
            entityBits(subjectEntity),
            entityBits(targetEntity)
        );
        if (!m_parentRelations.contains(entityBits(targetEntity))) {
            registerRelation(CHILD_OF, targetEntity);
        }
        setChildOfRelation(subjectEntity, m_parentRelations[entityBits(targetEntity)]);
        return subjectEntity;
    }

    IR_ASSERT(false, "Unsupported relation: ", static_cast<int>(relation));
    return kNullEntity;
}

RelationId EntityManager::childOfRelationInType(const Archetype &type) {
    for (auto id : type) {
        if (isChildOfRelation(id)) {
            return id;
        }
    }
    return kNullRelation;
}

void EntityManager::setChildOfRelation(EntityId entity, RelationId relation) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    EntityRecord &record = getRecord(entity);
    ArchetypeNode *fromNode = record.archetypeNode;
    const RelationId current = childOfRelationInType(fromNode->type_);
    if (current == relation) {
        return;
    }
    // Relations carry no column, so the shared type is everything except the
    // outgoing relation.
    Archetype kept = fromNode->type_;
    if (current != kNullRelation) {
        kept.erase(current);
    }
    const bool cleared = eraseForeignCleared(fromNode, kNullComponent, kept);
    Archetype target = kept;
    if (relation != kNullRelation) {
        target.insert(relation);
    }
    ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(target);
    const unsigned int fromRow = static_cast<unsigned int>(record.row);
    const bool tracksChain = fromNode->tracksInputChanges_;
    moveEntityByArchetype(record, kept, fromNode, toNode);
    if (cleared) {
        removeForeignClearedRows(fromNode, toNode, kNullComponent, fromRow, entity);
    }
    if (tracksChain) {
        // The link is a pose input of the entity and of everything below it.
        if (!cleared) {
            recordTrackedChange(entity);
        }
        handleInputChangeOfChildren(entity);
    }
    ++m_hierarchyRevision;
    IRE_LOG_DEBUG("Moved entity to new archetype with relation {}", relation);
}

EntityId EntityManager::getParent(EntityId entity) {
    return getParentEntityFromArchetype(getRecord(entity).archetypeNode->type_);
}

void EntityManager::clearParent(EntityId entity) {
    setChildOfRelation(entity, kNullRelation);
}

std::vector<EntityId> EntityManager::getChildren(EntityId parent) {
    std::vector<EntityId> children;
    auto it = m_parentRelations.find(entityBits(parent));
    if (it == m_parentRelations.end()) {
        return children;
    }
    for (auto *node : m_archetypeGraph.queryArchetypeNodesSimple(Archetype{it->second})) {
        for (int row = 0; row < node->length_; ++row) {
            children.push_back(entityBits(node->entities_[row]));
        }
    }
    return children;
}

bool EntityManager::isAncestor(EntityId ancestor, EntityId entity) {
    // A destroyed parent ends the walk: its orphans still name it, but it has
    // no record to read further up.
    const EntityRecord *record = findRecord(entity);
    while (record != nullptr && record->archetypeNode != nullptr) {
        const EntityId parent = getParentEntityFromArchetype(record->archetypeNode->type_);
        if (parent == kNullEntity) {
            return false;
        }
        if (entityBits(parent) == entityBits(ancestor)) {
            return true;
        }
        record = findRecord(parent);
    }
    return false;
}

void EntityManager::appendTreePostOrder(EntityId root, std::vector<EntityId> &out) {
    for (EntityId child : getChildren(root)) {
        appendTreePostOrder(child, out);
    }
    out.push_back(root);
}

void EntityManager::destroyTree(EntityId root) {
    IR_ASSERT(isMainThreadForDeferred(), "EntityManager::destroyTree must run on the main thread");
    std::vector<EntityId> members;
    appendTreePostOrder(root, members);
    destroyTreeMembers(members, false);
}

void EntityManager::markTreeForDeletion(EntityId root) {
    auto &lane = m_workerStaging[workerSlotForCurrentThread()].markedTreesForDeletion_;
    appendTreePostOrder(root, lane.openRun());
}

bool EntityManager::isMarkedForDeletion(EntityId entity) const {
    const auto names = [entity](const std::vector<EntityId> &marks) {
        return std::find(marks.begin(), marks.end(), entity) != marks.end();
    };
    for (const WorkerStaging &staging : m_workerStaging) {
        if (names(staging.markedForDeletion_.items_) ||
            names(staging.markedTreesForDeletion_.items_)) {
            return true;
        }
    }
    return std::find(
               m_drainingMarks.begin() + static_cast<std::ptrdiff_t>(m_nextDrainingMark),
               m_drainingMarks.end(),
               entity
           ) != m_drainingMarks.end();
}

int EntityManager::hierarchyDepth(EntityId entity) {
    int depth = 0;
    const EntityRecord *record = findRecord(entity);
    while (record != nullptr && record->archetypeNode != nullptr) {
        const EntityId parent = getParentEntityFromArchetype(record->archetypeNode->type_);
        if (parent == kNullEntity) {
            break;
        }
        record = findRecord(parent);
        if (record != nullptr) {
            ++depth;
        }
    }
    return depth;
}

void EntityManager::destroyMarkedTrees() {
    destroyTreeMembers({}, true);
}

void EntityManager::destroyTreeMembers(
    const std::vector<EntityId> &members, bool absorbMarkedTrees
) {
    struct Doomed {
        EntityId entity_;
        int depth_;
    };
    std::vector<Doomed> doomed;
    doomed.reserve(members.size());
    for (EntityId entity : members) {
        doomed.push_back({entity, 0});
    }
    std::size_t next = 0;
    std::uint64_t rankedRevision = m_hierarchyRevision;
    // A pre-destroy hook may re-parent a pending entry or queue another tree,
    // so after every destroy the queues are re-read and, when either happened,
    // the remainder is re-ranked against the hierarchy as it then stands.
    while (true) {
        std::vector<EntityId> marked;
        const bool absorbed =
            absorbMarkedTrees &&
            drainInDispatchOrder(m_workerStaging, &WorkerStaging::markedTreesForDeletion_, marked);
        for (EntityId entity : marked) {
            doomed.push_back({entity, 0});
        }
        if (absorbed || rankedRevision != m_hierarchyRevision) {
            rankedRevision = m_hierarchyRevision;
            const auto pending = doomed.begin() + static_cast<std::ptrdiff_t>(next);
            for (auto it = pending; it != doomed.end(); ++it) {
                it->depth_ = hierarchyDepth(it->entity_);
            }
            // Stable, so equal depths keep the order they were marked in.
            std::stable_sort(pending, doomed.end(), [](const Doomed &a, const Doomed &b) {
                return a.depth_ > b.depth_;
            });
        }
        if (next == doomed.size()) {
            return;
        }
        const EntityId entity = doomed[next++].entity_;
        if (findRecord(entity) != nullptr) {
            destroyEntity(entity);
        }
    }
}

void EntityManager::detachChildren(EntityId parent) {
    for (EntityId child : getChildren(parent)) {
        clearParent(child);
    }
}

smart_ComponentData EntityManager::createComponentDataVector(ComponentId component) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    return m_pureComponentVectors[component]->cloneEmpty();
}

ComponentId
EntityManager::registerComponentImpl(const std::string &typeName, smart_ComponentData impl) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    ComponentId componentId = createEntity();
    m_pureComponentTypes.insert({typeName, componentId});
    m_pureComponentVectors.emplace(componentId, std::move(impl));
    return componentId;
}

ComponentId
EntityManager::registerComponentDynamic(const std::string &typeName, smart_ComponentData impl) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    if (m_pureComponentTypes.contains(typeName)) {
        IRE_LOG_WARN("registerComponentDynamic skipped: type {} already registered", typeName);
        return kNullComponent;
    }
    ComponentId componentId = registerComponentImpl(typeName, std::move(impl));
    IRE_LOG_INFO(
        "Registered dynamic component type={} with id={}",
        typeName,
        static_cast<int>(componentId)
    );
    return componentId;
}

void EntityManager::addComponentByIdImpl(EntityRecord &record, ComponentId componentType) {
    ArchetypeNode *toNode = moveForAddedComponent(record, componentType);
    bool ok = toNode->components_[componentType]->appendDefaultRow();
    IR_ASSERT(
        ok,
        "addComponentDynamic: impl for componentId={} does not support appendDefaultRow — "
        "use the templated setComponent<T>(entity, value) path for C++-typed components",
        static_cast<int>(componentType)
    );
    IR_ASSERT(
        toNode->components_[componentType]->size() == toNode->length_,
        "addComponentDynamic: column out of sync with archetype row count"
    );
}

void EntityManager::addComponentDynamic(EntityId entity, ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    if (isRestrictedAttach(componentType)) {
        IRE_LOG_ERROR(
            "addComponentDynamic: componentId={} is engine-owned and cannot be attached by id",
            static_cast<int>(componentType)
        );
        IR_ASSERT(false, "addComponentDynamic with an engine-owned component");
        return;
    }
    EntityRecord &record = getRecord(entity);
    if (record.archetypeNode->type_.contains(componentType)) {
        return;
    }
    addComponentByIdImpl(record, componentType);
}

std::pair<IComponentData *, int>
EntityManager::getComponentDataAndRow(EntityId entity, ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    const EntityRecord *record = findRecord(entity);
    if (record == nullptr || record->archetypeNode == nullptr) {
        return {nullptr, -1};
    }
    auto it = record->archetypeNode->components_.find(componentType);
    if (it == record->archetypeNode->components_.end()) {
        return {nullptr, -1};
    }
    return {it->second.get(), record->row};
}

bool EntityManager::hasComponent(EntityId entity, ComponentId componentType) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    // An honest `false` for a dead or not-yet-placed id, in one lookup.
    const EntityRecord *record = findRecord(entity);
    if (record == nullptr || record->archetypeNode == nullptr) {
        return false;
    }
    return record->archetypeNode->type_.contains(componentType);
}

void EntityManager::pushCopyData(
    IComponentData *fromStructure, unsigned int fromIndex, IComponentData *toStructure
) {
    fromStructure->pushCopyData(toStructure, fromIndex);
}

int EntityManager::moveEntityByArchetype(
    EntityRecord &record, const Archetype &type, ArchetypeNode *fromNode, ArchetypeNode *toNode
) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);

    if (fromNode == toNode) {
        return record.row;
    }
    assertRestrictedMove(fromNode, toNode);

    IR_ASSERT(
        std::includes(fromNode->type_.begin(), fromNode->type_.end(), type.begin(), type.end()),
        "Entity move type is not a subset of fromNode type"
    );
    IR_ASSERT(
        std::includes(toNode->type_.begin(), toNode->type_.end(), type.begin(), type.end()),
        "Entity move type is not a subset of to node type"
    );
    // EntityRecord& record = getRecord(entity);
    for (auto itr = type.begin(); itr != type.end(); itr++) {
        handleComponentMove(*itr, fromNode, toNode, record.row);
    }
    toNode->entities_.push_back(fromNode->entities_.at(record.row));
    updateBackEntityPosition(fromNode, record.row);
    // updateRecord
    record.archetypeNode = toNode;
    record.row = toNode->length_;
    toNode->length_++;
    fromNode->length_--;
    return record.row;
}

void EntityManager::removeComponentById(
    EntityRecord &record,
    EntityId entity,
    ComponentId componentType,
    ArchetypeNode *fromNode,
    ArchetypeNode *toNode
) {
    unsigned int row = record.row;

    moveEntityByArchetype(record, toNode->type_, fromNode, toNode);

    fromNode->components_[componentType]->removeDataAndPack(row);
    if (fromNode->hasForeignCleared_) {
        removeForeignClearedRows(fromNode, toNode, componentType, row, entity);
        // Removing a cleared component by name is logged like a foreign
        // drop, so its consumer re-judges the entity either way.
        if (isClearedByForeignMove(componentType)) {
            recordTrackedChange(entity);
        }
    }

    IRE_LOG_DEBUG(
        "Removed component type={} from entity={} (new row={})",
        componentType,
        entity,
        record.row
    );
}

// TODO: Be able to move things in batches (when performance requires it)
void EntityManager::handleComponentMove(
    const ComponentId component,
    ArchetypeNode *fromNode,
    ArchetypeNode *toNode,
    const unsigned int row
) {
    if (!isPureComponent(component)) {
        // IR_ASSERT(false, "non pure components not supported rn");
        return; // Like for relation components with no data, tags maybe, etc
    }
    fromNode->components_.at(component)->moveDataAndPack(
        toNode->components_.at(component).get(),
        row
    );
}

void EntityManager::removeEntityFromArchetypeNode(ArchetypeNode *node, unsigned int index) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    for (auto itr = node->type_.begin(); itr != node->type_.end(); itr++) {
        handleComponentRemove(*itr, node, index);
    }
    updateBackEntityPosition(node, index);
    node->length_--;
}

void EntityManager::handleComponentRemove(
    const ComponentId component, ArchetypeNode *node, const unsigned int row
) {

    if (!isPureComponent(component)) {
        return;
        IR_ASSERT(false, "non pure components not supported rn");
    }
    node->components_[component]->removeDataAndPack(row);
}

void EntityManager::updateBackEntityPosition(ArchetypeNode *node, unsigned int newPos) {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
    EntityId backEntity = node->entities_.back();
    // Swap-remove bookkeeping: a node's back entity must have an index record,
    // because the node's entity list and the index are two views of the same
    // placement. Probing it with `operator[]` would satisfy the write by
    // MINTING one — a `{nullptr, row}` record that then answers `entityExists`
    // with `true` and crashes every later reader.
    EntityRecord *backRecord = findRecord(backEntity);
    IR_ASSERT(
        backRecord != nullptr,
        "updateBackEntityPosition: archetype node id={} holds entity id={} in "
        "its back row with no index record — the node's entity list has "
        "drifted from the entity index",
        node->id_,
        backEntity
    );
    if (backRecord != nullptr) {
        backRecord->row = newPos;
    }
    node->entities_[newPos] = node->entities_.back();
    node->entities_.pop_back();
    IRE_LOG_DEBUG("Entity={} moved to row={}", backEntity, newPos);
}

void EntityManager::updateRecord(EntityId entity, ArchetypeNode *node, unsigned int row) {
    // Placement writer: the record legitimately still carries a null
    // archetypeNode here (allocateEntity / insertReservedEntity seed
    // `{nullptr, -1}`), so this asserts existence only — not getRecord's
    // stronger placed-ness contract.
    EntityRecord *record = findRecord(entity);
    IR_ASSERT(
        record != nullptr,
        "updateRecord: no index record for entity id={} (masked={}) — an "
        "entity is being placed into an archetype node without having been "
        "allocated through allocateEntity / insertReservedEntity",
        entity,
        entity & IR_ENTITY_ID_BITS
    );
    if (record == nullptr) {
        return;
    }
    record->archetypeNode = node;
    record->row = row;
}

} // namespace IREntity
