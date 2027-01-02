#ifndef ENTITY_MANAGER_H
#define ENTITY_MANAGER_H

#include <irreden/ir_profile.hpp>

#include <irreden/job/dispatch_order.hpp>

#include <irreden/entity/ir_entity_types.hpp>
#include <irreden/entity/archetype_node.hpp>
#include <irreden/entity/archetype_graph.hpp>
#include <irreden/entity/archetype.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

// TODO: a component should be registered with a size so it
// can be copied around generically just as data.

// Entities can be grouped in their archetype nodes with
// a ChildOf ____ component, where a child of a particular parent
// is a unique component type.

namespace IREntity {

struct EntityRecord {
    ArchetypeNode *archetypeNode;
    int row;
};

struct PendingComponentRemoval {
    EntityId entity_;
    ComponentId componentType_;
};

using PreDestroyHook = std::function<void(EntityId)>;
using PreDestroyHookId = std::uint32_t;
inline constexpr PreDestroyHookId kInvalidPreDestroyHookId = 0;
using TrackedChangeHook = std::function<void(EntityId)>;
using TrackedChangeHookId = std::uint32_t;
inline constexpr TrackedChangeHookId kInvalidTrackedChangeHookId = 0;

struct PreDestroyHookEntry {
    PreDestroyHookId id_;
    PreDestroyHook hook_;
};

struct TrackedChangeHookEntry {
    TrackedChangeHookId id_;
    TrackedChangeHook hook_;
};

// Per-worker staging buffer for deferred structural mutations
// produced from a `PARALLEL_FOR` system body. One instance per worker
// (index 0 == main thread, 1..N == IRJob worker threads). Workers
// write only their own slot, so no lock is needed on the producer side.
// The scheduler decides which worker runs which chunk, so the slot of an
// item says nothing about its place: every lane drains on the main thread
// in dispatch order, the order a serial run would have staged the items.
struct WorkerStaging {
    // Staged items in push order. A run is a stretch of them pushed from one
    // dispatch position. A thread can pick chunks up out of range order, so
    // the runs of one lane are not sorted.
    template <typename T> struct Lane {
        struct Run {
            IRJob::detail::DispatchOrder order_;
            std::size_t begin_;
        };
        std::vector<T> items_;
        std::vector<Run> runs_;

        // The item vector, ready for appends from the calling thread's
        // current dispatch position.
        std::vector<T> &openRun() {
            const IRJob::detail::DispatchOrder order = IRJob::detail::currentDispatchOrder();
            if (runs_.empty() || runs_.back().order_ != order) {
                runs_.push_back({order, items_.size()});
            }
            return items_;
        }
        void push(T value) {
            openRun().push_back(std::move(value));
        }
        void clear() {
            items_.clear();
            runs_.clear();
        }
    };

    Lane<PendingComponentRemoval> componentRemovals_;
    Lane<std::function<void()>> structuralChanges_;
    Lane<EntityId> markedForDeletion_;
    // Members of deferred tree cascades. Drained before every plain mark,
    // deepest first, so no plain mark of a member can kill a parent ahead of
    // its children.
    Lane<EntityId> markedTreesForDeletion_;
    // Opaque 8-byte notes for a main-thread consumer (`stageEntityNote`).
    Lane<EntityId> entityNotes_;
};

class EntityManager {
  public:
    EntityManager();
    ~EntityManager();

    /// Size the per-worker staging vector to `workerSlots` entries
    /// (slot 0 == main thread, slots 1..N == IRJob workers, so the
    /// caller passes `IRJob::workerCount() + 1`). Must be called
    /// once, on the main thread, after `JobManager` is constructed
    /// and before any worker dispatches into the staging path. Safe
    /// to call before — the manager initialises with a single
    /// main-thread slot so pre-`JobManager` deferred ops keep
    /// working unmodified.
    void resizeWorkerStaging(std::size_t workerSlots);

    inline Archetype &getEntityArchetype(EntityId e) {
        return getRecord(e).archetypeNode->type_;
    }
    /// Non-inserting record lookup: `nullptr` when `entity` has no index
    /// entry (never allocated, or already destroyed). Every probe that must
    /// tolerate a dead id goes through this — never `m_entityIndex[...]`,
    /// whose `operator[]` mints a value-initialised `{nullptr, 0}` record on
    /// a miss. That mint is what turned one bad-id read into store
    /// corruption: the minted record makes `entityExists` answer
    /// `true` for the dead id from then on, so the next path that guards
    /// with `entityExists` and derefs `archetypeNode` crashes on an id it
    /// had every reason to trust.
    ///
    /// A non-null return does NOT imply the entity is placed in an archetype
    /// node — `allocateEntity` / `insertReservedEntity` seed
    /// `{nullptr, -1}` before placement, so check `archetypeNode` too
    /// wherever an unplaced record is reachable.
    EntityRecord *findRecord(EntityId entity);
    const EntityRecord *findRecord(EntityId entity) const;
    inline ArchetypeNode *findArchetypeNode(const Archetype &type) {
        return m_archetypeGraph.findArchetypeNode(type);
    }
    inline const std::vector<smart_ArchetypeNode> &getArchetypeNodes() {
        return m_archetypeGraph.getArchetypeNodes();
    }
    inline const ArchetypeGraph *getArchetypeGraph() const {
        return &m_archetypeGraph;
    }
    inline EntityId entityBits(EntityId entity) {
        return entity & IR_ENTITY_ID_BITS;
    }

    [[nodiscard]] bool entityExists(EntityId entity) const {
        return m_entityIndex.contains(entity & IR_ENTITY_ID_BITS);
    }

    // --- World-snapshot restore surface ---
    // Public wrapper over the archetype graph's node creation. The loader
    // must materialize the target node for a restored archetype that no
    // live entity currently occupies — findArchetypeNode alone can only
    // find an existing one.
    inline ArchetypeNode *findCreateArchetypeNode(const Archetype &type) {
        return m_archetypeGraph.findCreateArchetypeNode(type);
    }

    // Insert a batch of entities carrying their exact saved EntityIds into
    // `node`, appending to its entity list and advancing length_ / the live
    // count. Component columns are filled separately by the caller (the save
    // registry's per-column readers) in the SAME entity order, so on return
    // each column is one batch short of length_ until the caller appends —
    // the caller mirrors the eager path's end-of-node sync assert. Ids go in
    // masked (no flags): the snapshot walker excludes relation/system
    // entities, so a restored gameplay id never carries flag bits.
    // Main-thread only (load is a frame-boundary op). A node holding a
    // restricted component (`EngineAttach`) is refused: nothing is inserted
    // and an error is logged.
    void restoreEntitiesBatch(ArchetypeNode *node, std::span<const EntityId> entityIds);

    /// Makes room in every column of `node` for `rows` rows. A caller about
    /// to move a known population into the node in several steps calls it
    /// once, so no step pays for regrowing the columns over the rows already
    /// there. Main-thread-only; never shrinks.
    void reserveRows(ArchetypeNode *node, int rows);

    // Read-only view of the singleton cache (ComponentId -> owning entity).
    // The snapshot walker excludes these entities from the ARCH chunk (they
    // ride the SNGL chunk by value) — one arm of the resetGameplay-mirroring
    // save-exclusion set.
    inline const std::unordered_map<ComponentId, EntityId> &singletonEntityCache() const {
        return m_singletonEntityByComponent;
    }

    // True if `entity` is a component-TYPE backing entity (each registered
    // component is itself an entity id). Another arm of the save-exclusion
    // set mirroring destroyAllExceptPreserved.
    inline bool isComponentBackingEntity(EntityId entity) const {
        return m_pureComponentVectors.contains(entity & IR_ENTITY_ID_BITS);
    }

    // The next-EntityId watermark (the id a subsequent createEntity would
    // allocate). Written to the snapshot META chunk; a load pushes the
    // allocator past every restored id via advanceEntityIdWatermark. Ids
    // never recycle, so this is the whole of restore collision safety.
    inline EntityId entityIdWatermark() const {
        return m_nextEntityId.load(std::memory_order_relaxed);
    }

    // Advance the allocator watermark to at least `watermark` — never
    // backwards, since this session's infrastructure entities may already
    // sit above a cross-session saved watermark. Main-thread only.
    void advanceEntityIdWatermark(EntityId watermark);
    /// Record lookup for read/mutate paths: asserts the entity has an index
    /// record AND that the record is placed in an archetype node, naming the
    /// offending id in both messages. Callers that legitimately reach an
    /// unplaced or dead id use `findRecord` and answer honestly instead.
    EntityRecord &getRecord(EntityId entity);
    EntityId setFlags(EntityId entity, EntityId flags);
    bool isPureComponent(ComponentId component);
    bool isChildOfRelation(RelationId relation);
    smart_ComponentData createComponentDataVector(ComponentId component);
    void removeComponentById(EntityId entity, ComponentId componentType);
    void destroyEntity(EntityId entity);
    void destroyAllEntities();
    /// Scene-transition teardown: destroy every live entity EXCEPT
    /// (1) singleton entities (everything in `m_singletonEntityByComponent`)
    /// and (2) entities holding any of the `preserveMarkers` component types.
    /// Unlike `destroyAllEntities`, the singleton cache is NOT cleared — the
    /// preserved singletons stay valid for the next scene. Eager + snapshot-
    /// based (mirrors `destroyAllEntities`): main-thread only, must NOT run
    /// mid-iteration (call it at a frame boundary). Stale `m_namedEntities`
    /// entries pointing at destroyed ids are pruned. Generic by design — the
    /// `C_Persistent` policy lives in the `IREntity::resetGameplay` facade so
    /// this low-level module stays free of any prefab-component dependency.
    void destroyAllExceptPreserved(const std::vector<ComponentId> &preserveMarkers);
    void markEntityForDeletion(EntityId &entity);
    /// Destroys every marked entity, tree marks first, and keeps going until
    /// no mark is left, so marks added by pre-destroy hooks go in this call.
    void destroyMarkedEntities();
    NodeId getParentNodeFromRelation(RelationId relation);
    EntityId getRelatedEntityFromArchetype(Archetype type, Relation relation);
    EntityId getParentEntityFromArchetype(const Archetype &type);
    RelationId registerRelation(Relation relation, EntityId relatedEntity);
    void setName(EntityId entity, const std::string &name);
    EntityId getEntityByName(const std::string &name) const;
    // Non-asserting existence check (getEntityByName asserts on a miss).
    bool hasName(const std::string &name) const {
        return m_namedEntities.contains(name);
    }

    template <typename... Components>
        requires(GenericAttachable<Components> && ...)
    EntityId createEntity(const Components &...components) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        // A `createEntity` from a dispatch body routes through the
        // per-worker staging buffer, also when the dispatching thread runs
        // the body itself: the caller cannot tell which thread runs its
        // chunk. The EntityId is allocated atomically so the caller can
        // return it immediately; the archetype-node insertion runs on the
        // main thread at the next `flushStructuralChanges`.
        if (!isMainThreadForDeferred() || IRJob::detail::isInsideDispatch()) {
            EntityId entity = allocateEntityIdAtomic();
            int slot = workerSlotForCurrentThread();
            m_workerStaging[slot].structuralChanges_.push([this, entity, components...]() {
                insertReservedEntity(entity, components...);
            });
            return entity;
        }
        EntityId entity = allocateEntity();
        Archetype archetype = getArchetype<Components...>();
        ArchetypeNode *archetypeNode = m_archetypeGraph.findCreateArchetypeNode(archetype);
        int index = insertEntityToNode(archetypeNode, entity, components...);
        updateRecord(entity, archetypeNode, index);
        IRE_LOG_DEBUG(
            "Created entity={} with archetype={}",
            entity,
            makeComponentStringInternal(archetype).c_str()
        );
        return entity;
    }

    // Main-thread completion of a createEntity staged from a dispatch body,
    // which has already allocated the EntityId; this call completes archetype
    // placement.
    template <typename... Components>
        requires(GenericAttachable<Components> && ...)
    void insertReservedEntity(EntityId entity, const Components &...components) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        m_entityIndex.emplace(entity & IR_ENTITY_ID_BITS, EntityRecord{nullptr, -1});
        ++m_liveEntityCount;
        Archetype archetype = getArchetype<Components...>();
        ArchetypeNode *archetypeNode = m_archetypeGraph.findCreateArchetypeNode(archetype);
        int index = insertEntityToNode(archetypeNode, entity, components...);
        updateRecord(entity, archetypeNode, index);
    }

    // Deferred dynamic entity creation reserves
    // an id now (so a tick can reference / attach to the entity immediately)
    // and stage the bare-entity insert for the next `flushStructuralChanges`,
    // mirroring the in-dispatch `createEntity` path. The archetype starts
    // empty; components are attached by follow-up `addComponentDynamic` calls
    // staged via `stageStructuralChange` — those drain after this insert
    // because changes staged from one chunk replay in push order. Runtime
    // (Lua-registered) ComponentIds are the intended payload, so the create
    // stays out of the templated `createEntity<...>` path.
    EntityId createEntityDeferred() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        EntityId entity = allocateEntityIdAtomic();
        stageStructuralChange([this, entity]() { insertReservedEntity(entity); });
        return entity;
    }

    template <typename Component, typename... Args> ComponentId registerComponent(Args &&...args) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        const std::size_t slot = componentTypeSlot<std::remove_cv_t<Component>>();
        std::string typeName = typeid(Component).name();
        IR_ASSERT(
            m_pureComponentTypes.find(typeName) == m_pureComponentTypes.end(),
            "Regestering the same component twice"
        );
        ComponentId componentId =
            registerComponentImpl(typeName, std::make_unique<IComponentDataImpl<Component>>());
        cacheComponentType(slot, componentId);
        recordComponentTraits(
            componentId,
            kStaticGuard<std::remove_cv_t<Component>>,
            kSleepVelocityWrite<std::remove_cv_t<Component>>,
            kClearedByForeignMove<std::remove_cv_t<Component>>,
            kTracksInputChanges<std::remove_cv_t<Component>>,
            EngineAttach<std::remove_cv_t<Component>>::kRestricted
        );
        IRE_LOG_INFO(
            "Regestered component type={}, sizeof={} with id={}",
            typeName,
            sizeof(Component),
            static_cast<int>(componentId)
        );
        return componentId;
    }

    // Non-template parallel of registerComponent<T>. Registers a runtime-
    // declared component (typically Lua-defined) given a fully-constructed
    // IComponentData impl. The typeName is the user-visible name used to
    // detect duplicates and to look up the ComponentId by name later.
    // Registration is lazy / one-time: registering the same name twice
    // returns kNullComponent (the caller is expected to surface a clear
    // error to the script). The impl pointer must outlive the EntityManager.
    ComponentId registerComponentDynamic(const std::string &typeName, smart_ComponentData impl);

    // True if `typeName` is already registered (template OR dynamic path).
    bool isComponentRegistered(const std::string &typeName) const {
        return m_pureComponentTypes.contains(typeName);
    }

    ComponentId getComponentTypeByName(const std::string &typeName) const {
        auto it = m_pureComponentTypes.find(typeName);
        if (it == m_pureComponentTypes.end())
            return kNullComponent;
        return it->second;
    }

    // Add a runtime-registered component to `entity` using its impl's
    // appendDefaultRow(). Used by the Lua-driven add path; C++ callers
    // should keep using the templated setComponent<T>(entity, value)
    // form so they pass an explicit value. A restricted id
    // (`EngineAttach`) changes nothing and logs an error.
    void addComponentDynamic(EntityId entity, ComponentId componentType);

    // Remove a runtime-registered component (alias of removeComponentById
    // for symmetry with addComponentDynamic — same machinery as the
    // template removeComponent<T>).
    void removeComponentDynamic(EntityId entity, ComponentId componentType) {
        removeComponentById(entity, componentType);
    }

    // Returns (impl, row) for the given (entity, componentType). nullptr
    // impl if the entity does not currently have this component. Used by
    // dynamic readers/writers (Lua-defined component access path) since
    // the templated getComponent<T>() requires a static C++ type.
    std::pair<IComponentData *, int>
    getComponentDataAndRow(EntityId entity, ComponentId componentType);

    bool hasComponent(EntityId entity, ComponentId componentType);

    /// The guard `registerComponent<T>` recorded for `componentType` from
    /// `kStaticGuard<T>`. `NONE` for a runtime-registered component and for
    /// an id that names no component.
    StaticGuard staticGuard(ComponentId componentType) const {
        const auto it = m_staticGuards.find(componentType);
        return it == m_staticGuards.end() ? StaticGuard::NONE : it->second;
    }

    /// Whether writing this runtime component is a velocity write for the
    /// sleeping-row matching policy.
    bool sleepVelocityWrite(ComponentId componentType) const {
        return m_sleepVelocityWrites.contains(componentType);
    }

    /// Whether `componentType` was registered with `kClearedByForeignMove`.
    bool isClearedByForeignMove(ComponentId componentType) const {
        return std::find(
                   m_foreignClearedComponents.begin(),
                   m_foreignClearedComponents.end(),
                   componentType
               ) != m_foreignClearedComponents.end();
    }

    /// Whether `componentType` was registered with `kTracksInputChanges`.
    bool tracksInputChanges(ComponentId componentType) const {
        return std::find(
                   m_parentChainComponents.begin(),
                   m_parentChainComponents.end(),
                   componentType
               ) != m_parentChainComponents.end();
    }

    /// Whether `componentType` was registered with a restricted
    /// `EngineAttach`: only `attachEngineComponentDeferred` attaches it.
    bool isRestrictedAttach(ComponentId componentType) const {
        return std::find(
                   m_restrictedComponents.begin(),
                   m_restrictedComponents.end(),
                   componentType
               ) != m_restrictedComponents.end();
    }

    /// The one attach lane for a restricted component. Stages the attach of
    /// a default `Component` for the next flush, which applies it after
    /// every other staged change and drops it if the entity is gone, no
    /// longer carries `EngineAttach<Component>::Companion`, or already
    /// carries `Component`. Main thread only.
    template <typename Component>
        requires(EngineAttach<Component>::kRestricted)
    void attachEngineComponentDeferred(EntityId entity, EngineAttachKey<Component>) {
        IR_ASSERT(
            isMainThreadForDeferred(),
            "EntityManager::attachEngineComponentDeferred must run on the main thread"
        );
        m_pendingEngineAttaches.push_back(
            PendingEngineAttach{
                entity,
                getComponentType<Component>(),
                getComponentType<typename EngineAttach<Component>::Companion>(),
                kNullComponent,
                kNullComponent,
                [](IComponentData *column) {
                    castComponentDataPointer<Component>(column)->dataVector.emplace_back();
                },
                {},
                nullptr,
                nullptr
            }
        );
    }

    /// Restricted attach with one atomic transition component and one
    /// removed component. `canApply` is rechecked after all earlier staged
    /// changes; `didApply` runs synchronously after the completed row move.
    template <typename Component, typename TransitionComponent, typename RemovedComponent>
        requires(EngineAttach<Component>::kRestricted)
    void attachEngineComponentDeferred(
        EntityId entity,
        EngineAttachKey<Component>,
        TransitionComponent transition,
        bool (*canApply)(EntityId),
        void (*didApply)(EntityId)
    ) {
        IR_ASSERT(
            isMainThreadForDeferred(),
            "EntityManager::attachEngineComponentDeferred must run on the main thread"
        );
        m_pendingEngineAttaches.push_back(
            PendingEngineAttach{
                entity,
                getComponentType<Component>(),
                getComponentType<typename EngineAttach<Component>::Companion>(),
                getComponentType<TransitionComponent>(),
                getComponentType<RemovedComponent>(),
                [](IComponentData *column) {
                    castComponentDataPointer<Component>(column)->dataVector.emplace_back();
                },
                [value = std::move(transition)](IComponentData *column, int row, bool existed) {
                    auto &data = castComponentDataPointer<TransitionComponent>(column)->dataVector;
                    if (existed) {
                        data[static_cast<std::size_t>(row)] = value;
                    } else {
                        data.push_back(value);
                    }
                },
                canApply,
                didApply
            }
        );
    }

    template <typename Component>
        requires(EngineAttach<Component>::kRestricted)
    void cancelEngineComponentDeferred(EntityId entity, EngineAttachKey<Component>) {
        const ComponentId component = getComponentType<Component>();
        std::erase_if(
            m_pendingEngineAttaches,
            [this, entity, component](const PendingEngineAttach &attach) {
                return entityBits(attach.entity_) == entityBits(entity) &&
                       attach.component_ == component;
            }
        );
    }

    /// Moves the tracked-change log onto the end of `out`: the id of every
    /// entity that lost a cleared-by-foreign-move component to a move that
    /// did not name it, or was handled by the parent-chain rule, since the
    /// last call. Main thread only; every archetype move runs there.
    void takeTrackedChanges(std::vector<EntityId> &out);

    template <typename Component> ComponentId getComponentType() {
        const std::size_t slot = componentTypeSlot<std::remove_cv_t<Component>>();
        if (slot < m_componentTypeCache.size()) {
            const ComponentId cached = m_componentTypeCache[slot];
            if (cached != kNullComponent) {
                return cached;
            }
        }

        std::string typeName = typeid(Component).name();
        const auto registered = m_pureComponentTypes.find(typeName);
        if (registered == m_pureComponentTypes.end()) {
            return registerComponent<Component>();
        }
        cacheComponentType(slot, registered->second);
        return registered->second;
    }

    /// `getComponentType` without the lazy registration: `kNullComponent`
    /// when no code has registered `Component` yet. Never allocates.
    template <typename Component> ComponentId findComponentType() const {
        const std::size_t slot = componentTypeSlot<std::remove_cv_t<Component>>();
        if (slot < m_componentTypeCache.size() && m_componentTypeCache[slot] != kNullComponent) {
            return m_componentTypeCache[slot];
        }
        const auto registered =
            m_pureComponentTypes.find(std::string_view{typeid(Component).name()});
        return registered == m_pureComponentTypes.end() ? kNullComponent : registered->second;
    }

    // Insert (or overwrite) a component on an entity. Does NOT require the
    // component to be default-constructible: the new-archetype path moves
    // the entity, then push_backs the caller's value directly into the
    // new column. Lets components like C_CanvasAOTexture `= delete` their
    // default ctor and force a size-bearing ctor at the call site.
    // Overwriting a component on an entity whose node tracks input changes
    // resettles it in this call, so the returned reference is into the
    // column the entity sits in afterwards.
    template <typename Component>
        requires GenericAttachable<Component>
    Component &setComponent(EntityId entity, const Component &component) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        EntityRecord &record = getRecord(entity);
        ComponentId componentType = getComponentType<Component>();

        if (!record.archetypeNode->type_.contains(componentType)) {
            return insertNewComponent<Component>(record, component);
        }

        // An overwrite moves nothing, so a node that tracks input changes
        // applies the rule here: the entity, and for a pose component the
        // subtree composed under it, is derived again. The handling can
        // move the entity, so the column is resolved after it.
        const EntityRecord *placed = &record;
        if (record.archetypeNode->tracksInputChanges_) {
            handleInputChange(entity, kStaticGuard<Component> != StaticGuard::NONE);
            placed = &getRecord(entity);
        }
        IComponentDataImpl<Component> *data = castComponentDataPointer<Component>(
            placed->archetypeNode->components_[componentType].get()
        );
        Component &c = data->dataVector[placed->row];
        c = component;
        return c;
    }

    /// `CHILD_OF` replaces the entity's current parent, if any, in one
    /// archetype move. A parent that is the entity or one of its descendants
    /// asserts; probe with `isAncestor` first when the pair is untrusted.
    EntityId setRelation(Relation relation, EntityId entity, EntityId relatedEntity);

    // Parent/child hierarchy over `CHILD_OF`. Children are read through the
    // inverse view (the archetype nodes carrying the parent's relation), so
    // `getChildren` is O(archetype nodes), not O(children): keep it out of
    // per-entity ticks. All mutators here are eager and main-thread-only.
    EntityId getParent(EntityId entity);
    void clearParent(EntityId entity);
    std::vector<EntityId> getChildren(EntityId parent);
    /// True when `ancestor` is on `entity`'s parent chain (not `entity` itself).
    bool isAncestor(EntityId ancestor, EntityId entity);
    /// Destroys `root`'s current descendants, then `root`, children before
    /// parents by the hierarchy as it stands at each destroy, so a
    /// pre-destroy hook that re-parents a pending member still sees a live
    /// parent. A tree a hook marks stays queued for the deferred drain.
    void destroyTree(EntityId root);
    /// Marks `root`'s current descendants and `root` for deletion. A child
    /// parented after this call is not in the set. The drain destroys every
    /// tree-marked entity before any plainly marked one, children before
    /// parents by the hierarchy as it stands at the drain, whichever worker or
    /// order the marks came from. A tree marked by a pre-destroy hook during
    /// the drain is destroyed before the drain's next plain mark.
    void markTreeForDeletion(EntityId root);
    /// True while an undrained plain or tree mark names `entity`. A staged
    /// change that would parent a new child to it uses this to skip the child,
    /// which no tree mark taken earlier includes. O(pending marks);
    /// main-thread-only.
    bool isMarkedForDeletion(EntityId entity) const;
    /// Clears the relation on each direct child; grandchildren keep theirs.
    void detachChildren(EntityId parent);

    template <typename... Components>
        requires(GenericAttachable<Components> && ...)
    void setComponents(EntityId entity, const Components &...components) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        /* This solution was found here:
         * https://kubasejdak.com/techniques-of-variadic-templates#non-recursive-argument-evaluation-with-stdinitializer-list
         * Essentially, allows pack expanstion, and the initalizer list ends up full of zeros,
         * and should get optimized away. This is to avoid recursion and the associated overhead
         * of creating extra template specializations.
         */
        std::initializer_list<int>{(setComponent(entity, components), 0)...};
    }

    template <typename... Components> Archetype getArchetype() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        Archetype res{getComponentType<Components>()...};
        return res;
    }

    template <typename Component> void removeComponent(EntityId entity) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        removeComponentById(entity, getComponentType<Component>());
    }

    template <typename Component> void removeComponentDeferred(EntityId entity) {
        removeComponentDeferred(entity, getComponentType<Component>());
    }

    /// Stages the removal of `componentType` for the next flush, which applies
    /// every staged removal before any staged set. An entity that is dead,
    /// unplaced or without the component by then is skipped.
    void removeComponentDeferred(EntityId entity, ComponentId componentType) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        // Route through the per-worker staging buffer so a
        // `PARALLEL_FOR` body in any worker can call this without
        // racing on the shared pending vector.
        int slot = workerSlotForCurrentThread();
        m_workerStaging[slot].componentRemovals_.push({entity, componentType});
    }

    template <typename Component>
        requires GenericAttachable<Component>
    void setComponentDeferred(EntityId entity, const Component &component) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        // Route through the per-worker staging buffer (see
        // `removeComponentDeferred`).
        int slot = workerSlotForCurrentThread();
        m_workerStaging[slot].structuralChanges_.push([this, entity, component]() {
            // `entityExists` alone is not enough: an id allocated but not yet
            // placed in an archetype node reports `true` while its record is
            // still `{nullptr, -1}`, and `setComponent` would deref that
            // Require a placed record; allocated-but-unplaced entities cannot
            // accept components yet.
            const EntityRecord *record = findRecord(entity);
            if (record == nullptr || record->archetypeNode == nullptr) {
                return;
            }
            setComponent<Component>(entity, component);
        });
    }

    /// Stages an attach of `Component` to every row `node` holds now, row
    /// `i` taking `values[i]`. If at the flush the node still holds exactly
    /// those entities in that order, lacks `Component` and carries no
    /// cleared-by-foreign-move component, its rows move to the destination
    /// node in one pass, keeping their order; otherwise each entity is set
    /// as `setComponentDeferred` would set it.
    template <typename Component>
        requires GenericAttachable<Component>
    void setComponentForNodeDeferred(const ArchetypeNode &node, std::vector<Component> values) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        IR_ASSERT(
            values.size() == node.entities_.size(),
            "setComponentForNodeDeferred: one value per row of the node"
        );
        int slot = workerSlotForCurrentThread();
        m_workerStaging[slot].structuralChanges_.push(
            [this, entities = node.entities_, values = std::move(values)]() mutable {
                const ComponentId componentType = getComponentType<Component>();
                const bool moved = moveNodeForAddedComponent(
                    entities,
                    componentType,
                    [&values](IComponentData *column) {
                        std::vector<Component> &data =
                            castComponentDataPointer<Component>(column)->dataVector;
                        data.reserve(data.size() + values.size());
                        for (Component &value : values) {
                            data.push_back(std::move(value));
                        }
                    }
                );
                if (moved) {
                    return;
                }
                for (std::size_t i = 0; i < entities.size(); ++i) {
                    const EntityRecord *record = findRecord(entities[i]);
                    if (record != nullptr && record->archetypeNode != nullptr) {
                        setComponent<Component>(entities[i], values[i]);
                    }
                }
            }
        );
    }

    // Stage an arbitrary structural mutation to run at the next
    // `flushStructuralChanges`, in the current thread's staging slot (slot 0
    // == main thread). The templated `setComponentDeferred` /
    // `removeComponentDeferred` cover C++-typed ops; this generic entry point
    // exists for the Lua deferred-create and -set bindings, which must marshal
    // `sol::table` override values in a lambda the entity module cannot depend
    // on the type of. Ops staged from one chunk replay in push order.
    void stageStructuralChange(std::function<void()> op) {
        m_workerStaging[workerSlotForCurrentThread()].structuralChanges_.push(std::move(op));
    }

    /// Append one opaque 64-bit note to the calling thread's staging slot.
    /// Main or worker thread; it looks nothing up. The manager never reads
    /// a note: one consumer drains them all with `takeEntityNotes` and owns
    /// their encoding.
    void stageEntityNote(EntityId note) {
        m_workerStaging[workerSlotForCurrentThread()].entityNotes_.push(note);
    }

    /// Moves every staged note onto the end of `out`, in the order a serial
    /// run would have staged them. Main thread only.
    void takeEntityNotes(std::vector<EntityId> &out);

    void flushStructuralChanges();

    template <typename Component> Component &getComponent(EntityId entity) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        IR_ASSERT(
            entity != kNullEntity,
            "getComponent<{}> called with kNullEntity — the caller is reading a "
            "cleared or never-initialised EntityId field",
            typeid(Component).name()
        );
        const EntityRecord &record = getRecord(entity);
        ArchetypeNode *node = record.archetypeNode;
        ComponentId componentType = getComponentType<Component>();

        IR_ASSERT(
            node->type_.contains(componentType),
            "Attempted to retrieve non-existant component {} from entity {}",
            componentType,
            entity

        );
        IComponentDataImpl<Component> *data =
            castComponentDataPointer<Component>(node->components_[componentType].get());

        return data->dataVector[record.row];
    }

    template <typename Component> std::optional<Component *> getComponentOptional(EntityId entity) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        if (entity == kNullEntity) {
            return std::nullopt;
        }

        // A dead or not-yet-placed id is an honest `nullopt`, not a crash —
        // and, crucially, not an `operator[]` probe that would mint a poison
        // record for it.
        const EntityRecord *record = findRecord(entity);
        if (record == nullptr || record->archetypeNode == nullptr) {
            return std::nullopt;
        }
        ArchetypeNode *node = record->archetypeNode;
        ComponentId componentType = getComponentType<Component>();

        if (!node->type_.contains(componentType)) {
            return std::nullopt;
        }
        IComponentDataImpl<Component> *data =
            castComponentDataPointer<Component>(node->components_[componentType].get());
        return std::make_optional(&data->dataVector[record->row]);
    }

    template <typename Component> std::vector<Component> &getComponentData(ArchetypeNode *node) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        ComponentId componentType = getComponentType<Component>();

#ifndef IR_RELEASE
        if (!node->type_.contains(componentType)) {
            IR_ASSERT(
                false,
                "Attempted to retrieve non-existant component vector from node: archetype={}, "
                "componentType={}",
                makeComponentStringInternal(node->type_).c_str(),
                componentType
            );
        }
#endif
        IComponentDataImpl<Component> *data =
            castComponentDataPointer<Component>(node->components_[componentType].get());

        return data->dataVector;
    }

    template <typename... Components>
        requires(GenericAttachable<Components> && ...)
    std::vector<EntityId> createEntitiesBatch(const std::vector<Components> &...componentVectors) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        std::vector<EntityId> res;
        size_t sizes[] = {componentVectors.size()...};
        IR_ASSERT(
            std::all_of(
                std::begin(sizes),
                std::end(sizes),
                [&sizes](size_t cur) { return cur == sizes[0]; }
            ),
            "Create batch entities with different sized component vectors"
        );
        size_t numEntities = sizes[0];
        for (int i = 0; i < numEntities; i++) {
            res.push_back(allocateEntity());
        }
        Archetype archetype = getArchetype<Components...>();
        ArchetypeNode *toNode = m_archetypeGraph.findCreateArchetypeNode(archetype);
        std::vector<int> indices = inserComponentsBatch(toNode, res, componentVectors...);
        for (int i = 0; i < numEntities; i++) {
            updateRecord(res[i], toNode, indices[i]);
        }
        return res;
    }

    EntityId getLiveEntityCount() const {
        return m_liveEntityCount;
    }

    /// Register a hook that fires inside `destroyEntity` BEFORE the
    /// entity's components are torn down. The hook receives the
    /// `EntityId` about to be destroyed; the entity and all its
    /// components are still fully readable, and the hook may iterate
    /// other entities (typical use: framework-level sweeps that strip
    /// references to the dying entity from peer entities — e.g. the
    /// modifier framework's source-attribution sweep).
    ///
    /// The hook MUST NOT mutate the about-to-be-destroyed entity's
    /// archetype (no `setComponent` / `removeComponent` on that id);
    /// peer entities are fine to mutate. Hooks fire in registration
    /// order. Returns a token; pass it to `unregisterPreDestroyHook`
    /// to remove. Token `0` is reserved for "invalid".
    ///
    /// Hooks do not fire during `destroyAllEntities`. That drain destroys
    /// in index order, so a peer a hook would read — the pool storage a
    /// voxel set's span views alias, say — may already be gone, and
    /// everything a hook would sweep dies with the world anyway.
    /// Component-local teardown belongs in `onDestroy()`, which still runs.
    PreDestroyHookId registerPreDestroyHook(PreDestroyHook hook);
    void unregisterPreDestroyHook(PreDestroyHookId id);

    /// Observe the ids appended to the tracked-change log without consuming
    /// that log. Hooks run after the row reaches its destination archetype.
    TrackedChangeHookId registerTrackedChangeHook(TrackedChangeHook hook);
    void unregisterTrackedChangeHook(TrackedChangeHookId id);

    /// Singleton-component support. One entity per component type, cached
    /// by `ComponentId`. The cache is lazily validated: if the cached
    /// entity has been destroyed (e.g. by `destroyAllEntities`), the next
    /// lookup discards the stale entry and either lazy-creates (typed
    /// path) or returns `kNullEntity` (or-null path).
    ///
    /// Typed C++ entry point: `singleton<T>()` (templated). Uses
    /// `createEntity(T{})` so `T` must be default-constructible.
    template <typename Component>
        requires GenericAttachable<Component>
    EntityId getOrCreateSingleton() {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_ENTITY_OPS);
        const ComponentId componentType = getComponentType<Component>();
        auto it = m_singletonEntityByComponent.find(componentType);
        if (it != m_singletonEntityByComponent.end() && entityExists(it->second)) {
            return it->second;
        }
        if (it != m_singletonEntityByComponent.end()) {
            m_singletonEntityByComponent.erase(it);
        }
        EntityId entity = createEntity(Component{});
        m_singletonEntityByComponent[componentType] = entity;
        return entity;
    }

    /// Untyped entry point used by Lua-defined components — the component
    /// is attached via the dynamic-add path so this works uniformly for
    /// both `registerComponent<T>` and `registerComponentDynamic` types.
    /// For typed C++ components, prefer `getOrCreateSingleton<T>()`. A
    /// restricted id creates nothing, logs an error and returns `kNullEntity`.
    EntityId getOrCreateSingletonByComponentId(ComponentId componentType);

    /// No-create variant. Returns the cached singleton entity for this
    /// component type if previously created (and still alive), else
    /// `kNullEntity`. Useful for query sites that should not implicitly
    /// instantiate the singleton when called before initial setup.
    EntityId getSingletonByComponentIdOrNull(ComponentId componentType);

  private:
    struct PendingEngineAttach {
        EntityId entity_;
        ComponentId component_;
        ComponentId companion_;
        ComponentId transitionComponent_;
        ComponentId removedComponent_;
        void (*appendDefaultRow_)(IComponentData *column);
        std::function<void(IComponentData *, int, bool)> applyTransition_;
        bool (*canApply_)(EntityId);
        void (*didApply_)(EntityId);
    };

    // The new-archetype half of `setComponent`, its only caller.
    template <typename Component>
        requires GenericAttachable<Component>
    Component &insertNewComponent(EntityRecord &record, const Component &component) {
        ComponentId componentType = getComponentType<Component>();
        ArchetypeNode *toNode = moveForAddedComponent(record, componentType);

        IComponentDataImpl<Component> *data =
            castComponentDataPointer<Component>(toNode->components_[componentType].get());
        data->dataVector.push_back(component);

        IR_ASSERT(
            static_cast<int>(data->dataVector.size()) == toNode->length_,
            "Component column out of sync with archetype node row count "
            "after push_back into new archetype column."
        );

        IRE_LOG_DEBUG(
            "Added component type={} to entity={}: \n\
                \tnew row={}\n\
                \tnew type={}",
            componentType,
            toNode->entities_[record.row],
            record.row,
            makeComponentStringInternal(toNode->type_).c_str()
        );

        return data->dataVector[record.row];
    }

    // Lets `m_pureComponentTypes` be searched by a view, without building a key string.
    struct ComponentNameHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view name) const {
            return std::hash<std::string_view>{}(name);
        }
    };

    std::unordered_map<EntityId, EntityRecord> m_entityIndex;
    ArchetypeGraph m_archetypeGraph;
    std::vector<ComponentId> m_componentTypeCache;
    std::unordered_map<std::string, ComponentId, ComponentNameHash, std::equal_to<>>
        m_pureComponentTypes;
    std::unordered_map<EntityId, RelationId> m_parentRelations;
    std::unordered_map<RelationId, EntityId> m_childOfRelations;
    // Bumped on every CHILD_OF change so the tree drain can tell when a hook
    // re-parented an entry it has already ranked.
    std::uint64_t m_hierarchyRevision = 0;
    std::unordered_map<ComponentId, smart_ComponentData> m_pureComponentVectors;
    // TODO: Remove when entity is destroyed
    std::unordered_map<std::string, EntityId> m_namedEntities;
    EntityId m_liveEntityCount;
    // Per-worker staging buffers for deferred mutations from
    // worker threads. Sized to `IRJob::workerCount() + 1` by
    // `resizeWorkerStaging` after `JobManager` is constructed. Until
    // then the vector has a single slot for the main thread, so the
    // pre-`JobManager` path (engine init, tests with no worker pool)
    // works unchanged.
    std::vector<WorkerStaging> m_workerStaging;
    // Plain marks `destroyMarkedEntities` has taken out of the staging
    // lanes. Those from `m_nextDrainingMark` on are not destroyed yet, and
    // `isMarkedForDeletion` still reports them.
    std::vector<EntityId> m_drainingMarks;
    std::size_t m_nextDrainingMark = 0;
    // Monotonic atomic counter for cross-thread EntityId allocation.
    // worker threads can `fetch_add` without contending on a mutex.
    // IDs are not recycled; the
    // 25-bit `IR_ENTITY_ID_BITS` space gives ~33M entities per
    // session, plenty for current workloads. If a long-running
    // session ever approaches the cap, switch to a tiered allocator.
    std::atomic<EntityId> m_nextEntityId{IR_RESERVED_ENTITIES};
    std::unordered_map<ComponentId, StaticGuard> m_staticGuards;
    std::unordered_set<ComponentId> m_sleepVelocityWrites;
    std::vector<ComponentId> m_foreignClearedComponents;
    std::vector<ComponentId> m_parentChainComponents;
    std::vector<ComponentId> m_restrictedComponents;
    std::vector<PendingEngineAttach> m_pendingEngineAttaches;
    // True only while the flush applies `m_pendingEngineAttaches`: the one
    // window in which an entity may move into a restricted archetype from
    // one without it.
    bool m_applyingEngineAttach = false;
    std::vector<EntityId> m_trackedChanges;
    std::vector<PreDestroyHookEntry> m_preDestroyHooks;
    PreDestroyHookId m_nextPreDestroyHookId{1};
    bool m_preDestroyHookIterating{false};
    std::vector<TrackedChangeHookEntry> m_trackedChangeHooks;
    TrackedChangeHookId m_nextTrackedChangeHookId{1};
    // Set for the span of `destroyAllEntities`: peers die in index order
    // there, so no hook may run against them (see registerPreDestroyHook).
    bool m_preDestroyHooksSuppressed{false};
    // Singleton-component cache. Key is `ComponentId`, value is the entity
    // owning that component. Stale entries (entity destroyed externally)
    // are evicted lazily via the `entityExists` check on lookup. Cleared
    // unconditionally by `destroyAllEntities`.
    std::unordered_map<ComponentId, EntityId> m_singletonEntityByComponent;

    EntityId allocateEntity();
    EntityId allocateEntityIdAtomic();
    int workerSlotForCurrentThread() const;
    bool isMainThreadForDeferred() const;
    void returnEntityToPool(EntityId entity);
    ComponentId registerComponentImpl(const std::string &typeName, smart_ComponentData impl);
    static std::size_t allocateComponentTypeSlot();
    void cacheComponentType(std::size_t slot, ComponentId componentType);
    void recordComponentTraits(
        ComponentId componentType,
        StaticGuard guard,
        bool sleepVelocityWrite,
        bool foreignCleared,
        bool tracksInputChanges,
        bool restricted
    );
    void applyPendingEngineAttaches();
    // A move into a node holding a restricted component, from a node without
    // one (`fromNode` null for a creation), comes only from
    // `applyPendingEngineAttaches`. No public call reaches this assert; it
    // catches a lane added later without the `GenericAttachable` constraint.
    void assertRestrictedMove(const ArchetypeNode *fromNode, const ArchetypeNode *toNode) const {
        IR_ASSERT(
            !toNode->hasRestricted_ || (fromNode != nullptr && fromNode->hasRestricted_) ||
                m_applyingEngineAttach,
            "An entity moved into an archetype holding an engine-owned component outside "
            "EntityManager::attachEngineComponentDeferred"
        );
    }
    // The parent-chain rule for one entity whose link changed or whose
    // parent died: drops its cleared-by-foreign-move components, logs it,
    // and descends into every child whose node tracks the parent chain.
    /// `entity`'s inputs changed: drops its cleared components and logs it
    /// when its node tracks input changes. `withDescendants` does the same
    /// down the tracked subtree, for a change the descendants compose under.
    void handleInputChange(EntityId entity, bool withDescendants = true);
    void recordTrackedChange(EntityId entity);
    void handleInputChangeOfChildren(EntityId parent);
    // Removes from `type` every cleared-by-foreign-move component of
    // `fromNode` other than `named`. True when it removed one.
    bool
    eraseForeignCleared(const ArchetypeNode *fromNode, ComponentId named, Archetype &type) const;
    // Drops row `row` of each cleared-by-foreign-move column `fromNode` has
    // and `toNode` lacks, other than `named`, whose row the caller removes,
    // and logs `entity` in the tracked-change log.
    void removeForeignClearedRows(
        ArchetypeNode *fromNode,
        const ArchetypeNode *toNode,
        ComponentId named,
        unsigned int row,
        EntityId entity
    );
    // Moves the entity to the node that adds `componentType`, without
    // filling the new column's row.
    ArchetypeNode *moveForAddedComponent(EntityRecord &record, ComponentId componentType);
    /// Moves every row of the node `entities` names, in row order, to the
    /// node with `componentType` added; `appendColumn` then fills the added
    /// column. False, moving nothing, unless `entities` is exactly that
    /// node's entity list, the node lacks `componentType` and it carries no
    /// cleared-by-foreign-move component.
    bool moveNodeForAddedComponent(
        std::span<const EntityId> entities,
        ComponentId componentType,
        const std::function<void(IComponentData *)> &appendColumn
    );

    template <typename Component> static std::size_t componentTypeSlot() {
        static const std::size_t slot = allocateComponentTypeSlot();
        return slot;
    }

    void addComponentByIdImpl(EntityRecord &record, ComponentId componentType);
    void pushCopyData(
        IComponentData *fromStructure, unsigned int fromIndex, IComponentData *toStructure
    );
    int moveEntityByArchetype(
        EntityRecord &entity, const Archetype &type, ArchetypeNode *fromNode, ArchetypeNode *toNode
    );
    void handleComponentMove(
        const ComponentId component,
        ArchetypeNode *fromNode,
        ArchetypeNode *toNode,
        const unsigned int row
    );
    void removeEntityFromArchetypeNode(ArchetypeNode *node, unsigned int index);
    void
    handleComponentRemove(const ComponentId component, ArchetypeNode *node, const unsigned int row);
    void updateBackEntityPosition(ArchetypeNode *node, unsigned int newPos);
    void removeComponentById(
        EntityRecord &record,
        EntityId entity,
        ComponentId componentType,
        ArchetypeNode *fromNode,
        ArchetypeNode *toNode
    );
    void destroyComponents(EntityId entity);
    void destroyComponent(ComponentId component, ArchetypeNode *node, unsigned int row);
    void updateRecord(EntityId entity, ArchetypeNode *node, unsigned int row);
    // Replaces the entity's CHILD_OF relation with `relation`
    // (`kNullRelation` clears it).
    void setChildOfRelation(EntityId entity, RelationId relation);
    RelationId childOfRelationInType(const Archetype &type);
    // Appends every descendant of `root`, children before parents, then `root`.
    void appendTreePostOrder(EntityId root, std::vector<EntityId> &out);
    // Number of live ancestors above `entity`.
    int hierarchyDepth(EntityId entity);
    void destroyMarkedTrees();
    // Destroys `members` in order, re-ranking the remainder deepest first
    // whenever a hook changes CHILD_OF or, with `absorbMarkedTrees`, queues a
    // tree, whose members then join the drain.
    void destroyTreeMembers(const std::vector<EntityId> &members, bool absorbMarkedTrees);

    template <typename... Components>
    int
    insertEntityToNode(ArchetypeNode *toNode, EntityId entity, const Components &...components) {
        assertRestrictedMove(nullptr, toNode);
        int newIndex = toNode->length_;

        std::tuple<IComponentDataImpl<Components> *...> dataPointers = {
            castComponentDataPointer<Components>(
                toNode->components_[getComponentType<Components>()].get()
            )...
        };

        std::apply(
            [&](auto &&...args) { (args->dataVector.emplace_back(components), ...); },
            dataPointers
        );

        toNode->entities_.push_back(entity);
        toNode->length_++;

        return newIndex;
    }

    template <typename... Components>
    std::vector<int> inserComponentsBatch(
        ArchetypeNode *toNode,
        const std::vector<EntityId> &entityIds,
        const std::vector<Components> &...componentVectors
    ) {
        assertRestrictedMove(nullptr, toNode);
        std::vector<int> indices;
        std::tuple<IComponentDataImpl<Components> *...> dataPointers = {
            castComponentDataPointer<Components>(
                toNode->components_[getComponentType<Components>()].get()
            )...
        };
        int numEntities = entityIds.size();
        for (int i = 0; i < numEntities; i++) {
            indices.push_back(toNode->length_);
            toNode->length_++;
            toNode->entities_.push_back(entityIds[i]);
            std::apply(
                [&](auto &&...args) { (args->dataVector.emplace_back(componentVectors[i]), ...); },
                dataPointers
            );
        }
        return indices;
    }
};

} // namespace IREntity

// #include <irreden/entity/entity_manager.tpp>

#endif /* ENTITY_MANAGER_H */
