#ifndef SYSTEM_MANAGER_H
#define SYSTEM_MANAGER_H

#include <irreden/ir_profile.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/system/ir_system_types.hpp>
#include <irreden/system/system_access.hpp>
#include <irreden/system/static_exclusion.hpp>
#include <irreden/system/ir_assert_main_thread.hpp>

// Not used here: system headers across the engine and its creations name
// `C_Name` through this include.
#include <irreden/common/components/component_name.hpp>
#include <irreden/system/components/component_cadence_class.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>
#include <unordered_map>
#include <memory>
#include <optional>
#include <string>
#include <list>
#include <type_traits>
#include <utility>

using namespace IRComponents;

namespace IRSystem {

class ISystemParams {
  public:
    virtual ~ISystemParams() = default;
};

template <typename Params> class ISystemParamsImpl : public ISystemParams {
  public:
    explicit ISystemParamsImpl(std::unique_ptr<Params> params)
        : params_(std::move(params)) {}

    std::unique_ptr<Params> params_;
};

/// Observer hook fired before and after each system tick from the main
/// thread. Used by the render layer to bracket GPU-stage timing samples
/// around per-system work without inlining `device()->finish()` blocks
/// into every tick lambda. Generic on purpose: trace capture or
/// per-system telemetry can plug in using the same hook without
/// touching SystemManager again.
///
/// **Singleton-group only.** Observer fires bracket each
/// `executeSystem` call ONLY for single-system pipeline groups. Systems
/// scheduled inside a multi-system parallel group dispatch from worker
/// threads (`IRJob::parallelFor`), where the observer surface is
/// undefined: GPU APIs like `device()->finish()` and `writeTimestamp`
/// require main-thread context, and per-system CPU-time samples are
/// meaningless when sibling systems run concurrently. Any system that
/// needs observer brackets must live in a singleton group.
class TickObserver {
  public:
    virtual ~TickObserver() = default;
    virtual void onBeforeTick(SystemId system) = 0;
    virtual void onAfterTick(SystemId system) = 0;
};

struct TickObserverId {
    std::uint32_t value_;
};

class SystemManager {
  public:
    using ErasedParamsPtr = std::unique_ptr<ISystemParams>;

    /// Per-system timing accumulator, populated when timing is enabled.
    struct TimingAccum {
        uint64_t totalNs_ = 0;
        uint64_t minNs_ = UINT64_MAX;
        uint64_t maxNs_ = 0;
        uint32_t callCount_ = 0;
        /// Rows in the archetype nodes the system matched, summed over calls.
        uint64_t totalEntityCount_ = 0;
        /// Rows the system iterated, summed over calls. Equal to
        /// `totalEntityCount_` unless a whole-node tick reported otherwise
        /// through `reportRowsWalked`.
        uint64_t totalWalkedCount_ = 0;
    };

    SystemManager();
    ~SystemManager();

    template <
        typename... Components,
        typename... RelationComponents,
        typename FunctionTick,
        typename FunctionBeginTick = std::nullptr_t,
        typename FunctionEndTick = std::nullptr_t,
        typename FunctionRelationTick = std::nullptr_t>
    SystemId createSystem(
        std::string name,
        FunctionTick functionTick,
        FunctionBeginTick functionBeginTick = nullptr,
        FunctionEndTick functionEndTick = nullptr,
        RelationParams<RelationComponents...> extraParams = {},
        FunctionRelationTick functionRelationTick = nullptr,
        Archetype excludeArchetype = {},
        Concurrency concurrency = Concurrency::SERIAL,
        int grainSize = kDefaultGrainSize,
        std::uint32_t cadence = 1,
        std::uint32_t offset = 0,
        SystemAccess accessDescriptor = {},
        IREntity::StaticGuard writeGuard = IREntity::StaticGuard::NONE
    ) {
        SystemRecord newRecord;
        newRecord.name_ = std::move(name);
        newRecord.beginTick_ = wrapHook(functionBeginTick);
        bindTick<Components...>(newRecord, functionTick, extraParams);
        newRecord.includeArchetype_ = getArchetype<Components...>();
        newRecord.declaredExcludeArchetype_ = std::move(excludeArchetype);
        newRecord.endTick_ = wrapHook(functionEndTick);
        newRecord.relationTick_ = bindRelationTick<RelationComponents...>(functionRelationTick);
        newRecord.relation_ = extraParams.relation_;
        newRecord.concurrency_ = concurrency;
        newRecord.grainSize_ = grainSize;
        newRecord.access_ = accessDescriptor;
        newRecord.writeGuard_ = writeGuard;
        newRecord.gatesSettled_ = accessDescriptor.gatesSettled_;
        newRecord.cadence_ = cadence;
        newRecord.cadenceOffset_ = offset;
        return addSystem(std::move(newRecord));
    }

    /// Read by `executeSystem` to branch between serial dispatch and the
    /// `IRJob::parallelFor` worker fan-out.
    Concurrency getConcurrency(SystemId system) const {
        return record(system).concurrency_;
    }

    /// Per-system chunk size for `Concurrency::PARALLEL_FOR`. Tunable
    /// per-system via the trailing `grainSize` parameter to
    /// `createSystem`; defaults to `kDefaultGrainSize` (512).
    int getGrainSize(SystemId system) const {
        return record(system).grainSize_;
    }

    /// Constexpr access descriptor recorded at registration time.
    /// `Concurrency::PARALLEL_FOR` only validates well if this is
    /// populated (the entry-point wrapper in `ir_system.hpp` derives it
    /// from the tick function's signature). Empty for dynamic systems.
    const SystemAccess &getSystemAccess(SystemId system) const {
        return record(system).access_;
    }

    /// Per-system update cadence — run the system on 1-in-N phase
    /// ticks of the pipeline it belongs to. `cadence == 1` (default) is
    /// every tick (0 is normalized to 1). Takes effect on the next phase
    /// tick with no re-registration; the change re-phases from the
    /// system's last run (a shorter cadence fires sooner, a longer one
    /// later). Off-cadence ticks skip the ENTIRE dispatch — no
    /// `beginTick`, no archetype query, no per-entity iteration — so the
    /// saving is real, not an in-body early return.
    void setSystemCadence(SystemId system, std::uint32_t cadence);
    std::uint32_t getSystemCadence(SystemId system) const {
        return record(system).cadence_;
    }

    /// Initial phase stagger, `0..cadence-1`. Sibling
    /// systems registered together at cadence N with distinct offsets fire
    /// on distinct ticks (smoothed load) instead of spiking on the same
    /// tick. Setting it at runtime re-phases the system so the offset takes
    /// effect as a fresh stagger from the current phase tick.
    void setSystemCadenceOffset(SystemId system, std::uint32_t offset);
    std::uint32_t getSystemCadenceOffset(SystemId system) const {
        return record(system).cadenceOffset_;
    }

    /// Phase ticks covered by the system's current / most-recent
    /// execution — the multiplier a throttled integrator reads so its
    /// per-tick-rate math stays correct at the reduced rate. `>= 1` once
    /// the system has run; `0` before its first execution. For UPDATE-
    /// phase systems the accumulated fixed-step delta is this value times
    /// `IRTime::deltaTime(UPDATE)` (see `IRSystem::accumulatedDeltaTime`).
    /// A classed system reads the interval of the class being dispatched.
    std::uint64_t getAccumulatedTicks(SystemId system) const {
        return record(system).accumulatedTicks_;
    }

    /// Number of `executePipeline(event)` passes started so far — the clock
    /// the cadence gate runs on. It advances once at the top of a pass and
    /// holds until the next pass of the same event begins, so a value stamped
    /// by one system identifies that pass to every later reader. `0` before
    /// the event's first pass; an event with no registered pipeline never
    /// advances.
    std::uint64_t getEventTickCount(IRTime::Events event) const {
        return m_eventTickCounts[event];
    }

    /// Event whose pipeline is currently executing. Empty between passes.
    /// Nested passes restore the outer event when they return.
    std::optional<IRTime::Events> executingEvent() const {
        return m_executingEvent;
    }

    /// Cadence of class `cls`, 1 to 3: due on 1-in-`cadence` passes of each
    /// event, staggered by `offset`. Class 0 asserts. Values normalize as the
    /// per-system setters do. A cadence change re-phases from the class's last
    /// due tick; an offset change re-phases from each event's tick count.
    void setCadenceClass(CadenceClassId cls, std::uint32_t cadence, std::uint32_t offset = 0);
    std::uint32_t getCadenceClassCadence(CadenceClassId cls) const {
        return cls < kCadenceClassCount ? m_classCadence[cls] : 1u;
    }

    /// Whether `cls` is due in the current (or latest) pass of `event`. Class 0
    /// always is. The clock belongs to the class, so every system reads the
    /// same answer whenever it joined the pipeline.
    bool cadenceClassDue(IRTime::Events event, CadenceClassId cls) const {
        return cls == kDefaultCadenceClass || (cls < kCadenceClassCount && m_classDue[event][cls]);
    }

    /// Event ticks covered by `cls`'s current or most recent due pass of
    /// `event`: its cadence in steady state, 0 before it was first due.
    std::uint64_t cadenceClassTicks(IRTime::Events event, CadenceClassId cls) const {
        return cls < kCadenceClassCount ? m_classTicks[event][cls] : 0u;
    }

    /// Opts `system` into one dispatch per due class. A classed system keeps
    /// per-system cadence 1 and is neither deriving, relation-form, a frame
    /// system nor a member of a multi-system group; each is asserted here and
    /// where it could later be broken.
    void setSystemCadenceClassed(SystemId system, bool classed);
    bool isSystemCadenceClassed(SystemId system) const {
        return record(system).cadenceClassed_;
    }

    /// Turns one class's dispatch of a classed system off or on: no hooks and
    /// no rows while off. Every class is on by default.
    void setSystemClassEnabled(SystemId system, CadenceClassId cls, bool enabled);
    bool isSystemClassEnabled(SystemId system, CadenceClassId cls) const {
        return cls < kCadenceClassCount && (record(system).classEnabledMask_ & (1u << cls)) != 0;
    }

    /// The class whose dispatch of `system` is running; 0 for an unclassed
    /// system and outside a dispatch.
    CadenceClassId dispatchClass(SystemId system) const {
        return system == m_dispatchingSystem ? m_dispatchingClass : kDefaultCadenceClass;
    }

    template <typename Tag> void addSystemTag(SystemId system) {
        SystemRecord &tagged = record(system);
        tagged.includeArchetype_.insert(IREntity::getComponentType<Tag>());
        rebuildEffectiveExclude(tagged);
    }

    /// Adds to the system's declared exclusions and rebuilds the effective
    /// filter from them. Excluding `C_Settled` turns a derived-pose writer
    /// into a deriving system, which then matches settling rows and joins
    /// the round; an exclusion the author declared is never dropped.
    template <typename Tag> void addSystemExcludeTag(SystemId system) {
        SystemRecord &tagged = record(system);
        tagged.declaredExcludeArchetype_.insert(IREntity::getComponentType<Tag>());
        rebuildEffectiveExclude(tagged);
    }

    template <typename Params>
    void setSystemParams(SystemId system, std::unique_ptr<Params> params) {
        record(system).params_ = std::make_unique<ISystemParamsImpl<Params>>(std::move(params));
    }

    template <typename Params> Params *getSystemParams(SystemId system) {
        auto *paramsImpl = static_cast<ISystemParamsImpl<Params> *>(record(system).params_.get());
        return paramsImpl == nullptr ? nullptr : paramsImpl->params_.get();
    }

    /// Runtime-archetype-typed parallel of `createSystem<...>`. The
    /// include / exclude archetypes are passed as resolved `Archetype`
    /// values (sets of `ComponentId`) rather than C++ template
    /// parameters, and the body is a `std::function` that receives the
    /// matched `ArchetypeNode*` directly. Used by the Lua-driven path
    /// (`LuaScript::registerSystem`) where the component types are
    /// known only at runtime; the body fires once per matched
    /// archetype per tick (no per-entity dispatch by SystemManager —
    /// caller's body decides whether to iterate the columns row-wise
    /// or batch-process them).
    SystemId createSystemDynamic(
        std::string name,
        Archetype includeArchetype,
        Archetype excludeArchetype,
        std::function<void(ArchetypeNode *)> body,
        Concurrency concurrency = Concurrency::SERIAL,
        std::uint32_t cadence = 1,
        std::uint32_t offset = 0,
        Archetype readOnly = {}
    );

    /// A system with no component pack: `beginTick` and `endTick` run once
    /// per dispatch and no archetype node is matched, so they run whether
    /// or not any entity exists. It declares no component access and is
    /// `MAIN_THREAD`, because its closures can touch anything; the group
    /// validator keeps it out of multi-system groups.
    SystemId createFrameSystem(
        std::string name, std::function<void()> beginTick, std::function<void()> endTick
    );

    bool isFrameSystem(SystemId system) const {
        return record(system).frame_;
    }

    /// Replace the per-archetype tick body of an existing system in place.
    /// The system's `SystemId`, archetype filter, exclude archetype,
    /// `SystemParams`, and any pipeline registrations are unchanged —
    /// only the function invoked per matched `ArchetypeNode` is swapped.
    /// In-flight entities continue using the new body on the next
    /// pipeline tick with no special handling. The body must be non-empty
    /// (an empty `std::function` would crash on the next dispatch).
    void replaceSystemBody(SystemId system, std::function<void(ArchetypeNode *)> body);

    void registerPipeline(IRTime::Events event, std::list<SystemId> pipeline);

    /// Empty `event`'s pipeline (no systems run for it). The
    /// scene-transition counterpart to `registerPipeline` — a scene machine
    /// clears the previous scene's pipeline, then registers the next scene's.
    /// Equivalent to `registerPipeline(event, {})`.
    void clearPipeline(IRTime::Events event);

    /// Pipeline-groups API. Each inner vector is a "parallel
    /// group" of systems that the cross-system validator (see
    /// `validateAllPipelineGroups`) has cleared to co-execute on the
    /// worker pool. Groups themselves run sequentially in declaration
    /// order; `flushStructuralChanges` runs between groups, never
    /// between systems within a group (group members are required to
    /// be structurally clean by the validator). Replaces any prior
    /// registration for `event`.
    void registerPipelineGroups(IRTime::Events event, std::vector<std::vector<SystemId>> groups);

    /// Append `system` to the END of `event`'s pipeline as its
    /// own singleton (serial) group, leaving every previously-registered
    /// group untouched. This is the composition primitive for a runtime
    /// where the C++ pipeline is built before a script runs (e.g. the
    /// midi runtime's `initSystems()` runs before `main.lua`): a Lua-
    /// authored system can join the live UPDATE/RENDER pipeline without
    /// re-listing — and double-creating — the existing C++ systems that
    /// `registerPipeline` / `registerPipelineGroups` would otherwise
    /// REPLACE. Creates the event's first group if none was registered
    /// yet. Asserts if `system` already appears in `event`'s pipeline (a
    /// second add would tick it twice per frame).
    void appendToPipeline(IRTime::Events event, SystemId system);

    /// Insert `system` as its own singleton group immediately
    /// before / after the group that contains `anchor` in `event`'s
    /// pipeline. The position-aware sibling of `appendToPipeline` for
    /// when ordering relative to an existing system matters. Asserts if
    /// no pipeline is registered for `event`, `anchor` is absent, or
    /// `system` is already present.
    void insertIntoPipelineBefore(IRTime::Events event, SystemId system, SystemId anchor);
    void insertIntoPipelineAfter(IRTime::Events event, SystemId system, SystemId anchor);

    /// Validate every registered pipeline group against the
    /// cross-system access rules in `system_access.hpp`. Call once
    /// after all systems and pipelines are registered, before the
    /// loop starts. FATALs on the first conflict found, naming both
    /// systems + the offending component. A group of size <= 1 is
    /// trivially clean and skipped.
    void validateAllPipelineGroups() const;

    void executePipeline(IRTime::Events event);
    void executeSystem(SystemId system);

    void setTimingEnabled(bool enabled) {
        m_timingEnabled = enabled;
    }
    bool isTimingEnabled() const {
        return m_timingEnabled;
    }
    void resetTimingStats();

    /// Take ownership of an observer; fires `onBeforeTick`/`onAfterTick`
    /// from the main thread around each singleton-group `executeSystem`
    /// call (see `TickObserver` for the multi-system parallel-group
    /// caveat). Returns an id usable with `unregisterTickObserver`. If
    /// `m_observers` is empty the dispatch is a single bool check, so
    /// unregistered systems pay nothing.
    TickObserverId registerTickObserver(std::unique_ptr<TickObserver> observer);
    void unregisterTickObserver(TickObserverId id);
    void clearTickObservers();

    /// First matching observer, borrowed until unregister, clear or manager teardown.
    template <typename Observer> Observer *findTickObserver() {
        static_assert(
            std::is_base_of_v<TickObserver, Observer>,
            "Observer must derive from TickObserver"
        );
        IR_ASSERT_MAIN_THREAD();
        for (const auto &entry : m_observers) {
            if (auto *observer = dynamic_cast<Observer *>(entry.second.get())) {
                return observer;
            }
        }
        return nullptr;
    }

    const std::string &getSystemName(SystemId id) const {
        return record(id).name_;
    }
    SystemId getSystemCount() const {
        return static_cast<SystemId>(m_records.size());
    }

    /// Record `name -> id` in the engine-system registry. Called by
    /// the enum-templated registration paths (`IRSystem::createSystem<N>` /
    /// `IRSystem::registerSystem<N, ...>`), the only two entry points that
    /// have the `SystemName` statically. Dynamic systems
    /// (`createSystemDynamic`, Lua-defined) carry no enum and are absent
    /// from the registry.
    ///
    /// Recording the same id twice is expected, not an error: the two
    /// enum-aware entry points nest (`createSystem<N>` calls
    /// `System<N>::create()`, whose body often calls `registerSystem<N,
    /// ...>`), so a single registration legitimately reports itself from
    /// both. Ids are handed out in creation order, so a genuinely duplicate
    /// registration always carries a *different* id — which is what the
    /// assert catches. In release (assert stripped) the newest id wins, so a
    /// duplicate degrades to last-call-wins rather than to a stale mapping.
    void recordEngineSystemId(SystemName name, SystemId id) {
        SystemId &slot = m_engineSystemIds.try_emplace(name, id).first->second;
        IR_ASSERT(
            slot == id,
            "SystemName is already registered as system '{}' (id {}) and is now being "
            "registered again as '{}' (id {}). A SystemName maps to exactly one system; "
            "create it once and share the id.",
            getSystemName(slot),
            slot,
            getSystemName(id),
            id
        );
        slot = id;
    }

    /// Resolve a `SystemName` to the `SystemId` it was registered
    /// under, or `kNullSystemId` when it was never registered. The sentinel
    /// is unreachable as a real id, so a system registered first in
    /// the process — id 0 — reads back as registered rather than as a miss.
    SystemId findEngineSystem(SystemName name) const {
        const auto it = m_engineSystemIds.find(name);
        return it == m_engineSystemIds.end() ? kNullSystemId : it->second;
    }
    const TimingAccum &getTimingAccum(SystemId id) const {
        return record(id).timing_;
    }
    /// Class `cls`'s dispatches of a classed system. Class 0 is the system's
    /// own accumulator.
    const TimingAccum &getTimingAccum(SystemId id, CadenceClassId cls) const {
        IR_ASSERT(cls < kCadenceClassCount, "getTimingAccum: class {} out of range", cls);
        const SystemRecord &timed = record(id);
        return cls == kDefaultCadenceClass ? timed.timing_ : timed.classTiming_[cls - 1];
    }
    /// The profile-report row name of class `cls`'s dispatches: the system's
    /// name for class 0, `Name[c]` for class c.
    std::string getTimingRowName(SystemId id, CadenceClassId cls) const;
    /// Flattened, declaration-order view of every pipeline's systems —
    /// preserved for callers that iterate pipelines for timing /
    /// telemetry (perf overlay, profile report) and don't care about
    /// the group partition. Groups are inlined in declaration order:
    /// `[[a,b], [c]]` reads as `[a, b, c]`. Built lazily from
    /// `m_systemPipelineGroups` on first read after a registration.
    const std::unordered_map<IRTime::Events, std::list<SystemId>> &getPipelines() const {
        refreshFlattenedPipelines();
        return m_flattenedPipelines;
    }

    /// Read the group partition for `event` directly (one
    /// vector per parallel group, in declaration order). Empty if
    /// no pipeline was registered for `event`.
    const std::vector<std::vector<SystemId>> &getPipelineGroups(IRTime::Events event) const {
        static const std::vector<std::vector<SystemId>> kEmpty;
        auto it = m_systemPipelineGroups.find(event);
        return it == m_systemPipelineGroups.end() ? kEmpty : it->second;
    }

    /// Whether `system` is in `event`'s live pipeline. Registration alone
    /// never runs a system; a contract that needs one ticking checks this.
    bool isInPipeline(IRTime::Events event, SystemId system) const;

    /// Whether `system` is a deriving system for static residents: its
    /// declared exclusions contain `C_Settled`, or it carries `GatesSettled`.
    bool isDerivingSystem(SystemId system) const;

    /// What the author declared for `system`, without the policy's entry.
    const Archetype &getDeclaredExcludeArchetype(SystemId system) const {
        return record(system).declaredExcludeArchetype_;
    }

    /// Round counters for static residents. A round is one completed
    /// dispatch of every deriving group of every registered pipeline, in
    /// INPUT, UPDATE, RENDER order. `roundsOpened` advances when a pipeline
    /// starts and no round is open; `roundsCompleted` takes its value when
    /// the last deriving group has dispatched. Neither is ever reset.
    std::uint64_t roundsOpened() const {
        return m_roundsOpened;
    }
    std::uint64_t roundsCompleted() const {
        return m_roundsCompleted;
    }

    /// The global-modifier floor of the static-resident transition: no
    /// settling row is promoted before `roundsCompleted` reaches it. Only
    /// `IRSystem::raiseSettleFloor` writes it, and never lowers it.
    std::uint64_t settleFloor() const {
        return m_settleFloor;
    }

    /// Tests only: start both round counters at `value` and close any open
    /// round, so a test can run the transitions across a width boundary.
    void seedRoundCountersForTest(std::uint64_t value);

    /// Called from a whole-node tick on the thread that entered it: adds
    /// `rows` to the rows the executing system walked this dispatch. A
    /// system that never calls it is counted at its matched length.
    static void reportRowsWalked(std::uint64_t rows);

  private:
    /// Whole-node dispatch — body iterates `[0, node->length_)` internally.
    using TickFn = std::function<void(ArchetypeNode *)>;
    /// Main-thread binder — invoked once per dispatched archetype node to
    /// resolve component vectors and return a worker closure that covers
    /// `[rangeBegin, rangeEnd)` of the resolved rows.
    using PrepareRangedTickFn = std::function<std::function<void(int, int)>(ArchetypeNode *)>;

    /// Everything the manager holds for one system. A `SystemId` is the
    /// record's index in `m_records`; `addSystem` is the only writer of a
    /// new record and normalises it.
    struct SystemRecord {
        std::string name_;

        /// Run once per dispatch, before / after the matched nodes. Never
        /// empty: a system without the hook stores a no-op.
        std::function<void()> beginTick_;
        std::function<void()> endTick_;

        /// Exactly one of the two is populated. `tick_` serves the
        /// per-archetype batch form and dynamic systems; `prepareRangedTick_`
        /// serves every row-iterating form, SERIAL / MAIN_THREAD and
        /// PARALLEL_FOR alike. `executeSystem` calls the binder once per node
        /// on the main thread: it resolves the component vectors through
        /// `EntityManager::getComponentType<>` (a hash lookup that is not safe
        /// under concurrent reads), and the closure it returns iterates only
        /// captured references, so workers can run it. The registration
        /// validator rejects PARALLEL_FOR when the binder is empty.
        TickFn tick_;
        PrepareRangedTickFn prepareRangedTick_;

        Archetype includeArchetype_;
        /// The filter `executeSystem` matches against: the declared
        /// exclusions plus what the static-resident matching policy adds.
        /// Written only by `applyStaticPolicy`.
        Archetype excludeArchetype_;
        /// What the author declared: the `Exclude<...>` pack or the lane's
        /// exclude list, plus every later `addSystemExcludeTag`.
        Archetype declaredExcludeArchetype_;

        /// Runs once per related entity before the tick on its children.
        /// Never empty.
        std::function<void(EntityRecord)> relationTick_;
        Relation relation_ = Relation::NONE;
        /// A frame system matches no archetype node: only its begin and end
        /// hooks run, once per dispatch.
        bool frame_ = false;

        ErasedParamsPtr params_;
        TimingAccum timing_;

        Concurrency concurrency_ = Concurrency::SERIAL;
        int grainSize_ = kDefaultGrainSize;
        /// Empty for dynamic systems.
        SystemAccess access_;

        // Static-resident matching policy inputs: the highest guard over the
        // lane's write set, and whether the system carries GatesSettled.
        IREntity::StaticGuard writeGuard_ = IREntity::StaticGuard::NONE;
        bool gatesSettled_ = false;

        /// Run 1-in-N phase ticks (1 = every tick).
        std::uint32_t cadence_ = 1;
        /// Initial phase stagger, `0..cadence_-1`.
        std::uint32_t cadenceOffset_ = 0;
        /// Event tick counter at the last run, seeded at pipeline-join by
        /// `stampCadenceJoin` so the first accumulated delta measures from
        /// the join point, not counter zero. A system never listed in a
        /// pipeline is unreachable by `executePipeline`, so the 0 seed is
        /// inert.
        std::uint64_t lastRunTick_ = 0;
        /// Phase ticks covered by the current / most-recent execution.
        std::uint64_t accumulatedTicks_ = 0;
        /// The event whose tick counter `lastRunTick_` is measured against,
        /// bound at pipeline-join. A runtime re-phase
        /// (`setSystemCadenceOffset`) must seed from this clock, not another
        /// event's: the events advance at different rates (RENDER is
        /// uncapped, UPDATE is fixed-step), so mixing clocks seeds
        /// `lastRunTick_` far ahead of `now`. UPDATE is a placeholder until
        /// the first join.
        IRTime::Events cadenceEvent_ = IRTime::UPDATE;

        /// Dispatched once per due cadence class instead of once per pass.
        bool cadenceClassed_ = false;
        /// Bit c set: class c's dispatch runs. Every class is on by default.
        std::uint8_t classEnabledMask_ = (1u << kCadenceClassCount) - 1;
        /// Timing of the dispatches of classes 1 to 3; class 0 is `timing_`.
        std::array<TimingAccum, kCadenceClassCount - 1> classTiming_{};
    };

    std::vector<SystemRecord> m_records;

    const SystemRecord &record(SystemId id) const {
        IR_ASSERT(
            id < m_records.size(),
            "SystemId {} out of range (have {} systems)",
            id,
            m_records.size()
        );
        return m_records[id];
    }
    SystemRecord &record(SystemId id) {
        return const_cast<SystemRecord &>(std::as_const(*this).record(id));
    }

    /// Normalises `newRecord` (grain size >= 1, cadence 0 -> 1, offset into
    /// `0..cadence-1`), appends it, and applies the static-resident matching
    /// policy to its declared exclusions. Both creation paths end here.
    SystemId addSystem(SystemRecord newRecord);

    /// `SystemName -> SystemId` for enum-registered engine systems.
    /// Written by `recordEngineSystemId`, read by `findEngineSystem`.
    /// Owned by the manager, so it dies with the World — never cleared by
    /// `clearPipeline`, since systems outlive pipeline registration and
    /// scene transitions re-register pipelines, not systems.
    std::unordered_map<SystemName, SystemId> m_engineSystemIds;

    /// Canonical pipeline storage is per-group. The legacy
    /// `registerPipeline(list<SystemId>)` translates each system into
    /// its own one-element group so existing call sites are
    /// unchanged.
    std::unordered_map<IRTime::Events, std::vector<std::vector<SystemId>>> m_systemPipelineGroups;

    /// Lazy mirror for `getPipelines()`'s flattened view. Rebuilt by
    /// `refreshFlattenedPipelines` after any group registration; the
    /// flag tracks whether the mirror is current.
    mutable std::unordered_map<IRTime::Events, std::list<SystemId>> m_flattenedPipelines;
    mutable bool m_flattenedPipelinesDirty{true};

    void refreshFlattenedPipelines() const;

    /// Shared impl for `insertIntoPipelineBefore` / `insertIntoPipelineAfter`.
    /// `after == false` inserts the new singleton group at the anchor's
    /// group index; `after == true` inserts immediately past it.
    void insertSingletonGroupRelativeTo(
        IRTime::Events event, SystemId system, SystemId anchor, bool after
    );

    bool m_timingEnabled = false;

    std::uint32_t m_nextObserverId = 1;
    std::vector<std::pair<TickObserverId, std::unique_ptr<TickObserver>>> m_observers;

    // Round tracking. Main-thread state: written at pipeline start and once
    // per group after its dispatch has joined, never from a tick.
    struct DerivingGroup {
        IRTime::Events event_;
        std::size_t groupIndex_;
        std::vector<SystemId> members_;
    };
    std::vector<DerivingGroup> m_derivingGroups;
    bool m_derivingGroupsStale{true};
    std::uint64_t m_roundsOpened{0};
    std::uint64_t m_roundsCompleted{0};
    std::uint64_t m_settleFloor{0};
    friend class detail::SettlePromoter;
    bool m_roundOpen{false};
    std::size_t m_roundCursor{0};
    std::vector<SystemId> m_roundPending;

    // Rebuilds excludeArchetype_ from the declared set and the recorded
    // inputs. A new record takes the policy alone; every later mutation of a
    // system's filters goes through rebuildEffectiveExclude, which also
    // abandons the open round.
    static void applyStaticPolicy(SystemRecord &system);
    void rebuildEffectiveExclude(SystemRecord &system);
    // A change to which systems a round covers abandons the open round.
    void abandonRound();
    void rebuildDerivingGroups();
    void openRoundAtPipelineStart();
    void closeRoundIfCursorPastEnd();
    void advanceRoundAfterGroup(
        IRTime::Events event, std::size_t groupIndex, const SystemId *dispatched, std::size_t count
    );

    // SystemManager-owned per-event execution counter, bumped once
    // at the top of executePipeline so every cadence gate in a pass sees
    // the same `now`. Self-contained (no TimeManager dependency), so
    // cadence works for INPUT/RENDER phases and is unit-testable in
    // isolation. IRTime::Events is a C-style enum ending at END; size the
    // array END + 1.
    std::array<std::uint64_t, IRTime::END + 1> m_eventTickCounts{};

    std::optional<IRTime::Events> m_executingEvent;

    // Set once an event's pipeline listing has been logged; see
    // `logPipelineListing`.
    std::array<bool, IRTime::END + 1> m_pipelineListed{};

    // Logs `PIPELINE <EVENT>: NAME#id NAME#id ...` in pipeline order. Called
    // on an event's first pass, not at registration, so the
    // `insertIntoPipeline*` / `appendToPipeline` edits a creation makes after
    // `registerPipeline` are in the line. An id is the system's index in
    // `m_records`, so ids order the systems by creation.
    // `scripts/pipeline-verify.py` parses this line.
    void logPipelineListing(IRTime::Events event) const;

    // Cadence classes. The clock belongs to the class, per event: a class is
    // due on a pass of `event` when that event's tick count reaches its last
    // due tick plus its cadence, and the per-system state only selects which
    // systems dispatch per class. Class 0's cadence is fixed at 1.
    std::array<std::uint32_t, kCadenceClassCount> m_classCadence{1, 1, 1, 1};
    std::array<std::uint32_t, kCadenceClassCount> m_classOffset{};
    template <typename T>
    using PerEventClass = std::array<std::array<T, kCadenceClassCount>, IRTime::END + 1>;
    PerEventClass<std::uint64_t> m_classLastDueTick{};
    PerEventClass<std::uint64_t> m_classTicks{};
    PerEventClass<bool> m_classDue{};
    SystemId m_dispatchingSystem = kNullSystemId;
    CadenceClassId m_dispatchingClass = kDefaultCadenceClass;
    // Main-thread scratch for a classed dispatch: each matched node's class,
    // then the nodes ordered by class. A classed system never shares a group.
    std::vector<CadenceClassId> m_nodeClassScratch;
    std::vector<ArchetypeNode *> m_classNodeScratch;

    void advanceCadenceClasses(IRTime::Events event, std::uint64_t now);
    void executeClassedSystem(SystemId system, SystemRecord &executed);
    static std::vector<ArchetypeNode *> queryMatchedNodes(const SystemRecord &system);
    std::uint64_t
    tickNodes(const SystemRecord &system, ArchetypeNode *const *nodes, std::size_t count);
    void assertClassable(SystemId system) const;

    // Reused scratch for filtering the due members of a multi-
    // system group on the main thread before fan-out; reserved lazily,
    // never reallocated per frame in steady state.
    std::vector<SystemId> m_dueScratch;

    // Main-thread cadence gate. Returns true and advances the
    // bookkeeping (accumulated ticks + last-run tick) when `system` is due
    // to run at phase tick `now`; returns false to skip the whole dispatch.
    bool pollCadenceDue(SystemRecord &system, std::uint64_t now);

    // Seed a system's phase when it joins `event`'s pipeline, so its
    // first accumulated delta measures from the join tick (plus its offset
    // stagger), not from counter zero. Also records `event` as the
    // system's cadenceEvent_ so a later runtime re-phase (setSystemCadenceOffset)
    // binds to the same clock.
    void stampCadenceJoin(IRTime::Events event, SystemId system);

    // True if `system` is still listed in `priorEvent`'s pipeline
    // groups. Pure lookup (no side effects), so it's safe to call from an
    // IR_ASSERT condition — used by stampCadenceJoin to guard against a
    // system live in two event pipelines at once, which would thrash its
    // cadence clock between two counters that advance at different rates.
    bool isStillLiveInPriorPipeline(IRTime::Events priorEvent, SystemId system) const;

    // Begin / end hooks: a callable, or `nullptr` for none.
    template <typename FunctionHook>
    static std::function<void()> wrapHook(FunctionHook functionHook) {
        if constexpr (std::is_invocable_v<FunctionHook>) {
            return [functionHook]() { functionHook(); };
        } else {
            return []() {};
        }
    }

    // Fills `tick_` for the per-archetype batch form and `prepareRangedTick_`
    // for every row-iterating form. The ranged closure captures the resolved
    // vector refs by value, so a node dispatch allocates nothing per row.
    template <typename... Components, typename... RelationComponents, typename FunctionTick>
    static void bindTick(
        SystemRecord &system,
        FunctionTick functionTick,
        RelationParams<RelationComponents...> extraParams
    ) {
        if constexpr (InvocableWithNodeVectors<FunctionTick, Components...>) {
            // Per-archetype batch form: the body sees the whole column,
            // never row-by-row. No ranged variant — chunking would
            // require splitting the vector, which the body's contract
            // disallows.
            auto perNodeFn = [functionTick](ArchetypeNode *node) {
                auto paramTuple = std::make_tuple(
                    node->type_,
                    std::ref(node->entities_),
                    std::ref(getComponentData<Components>(node))...
                );
                std::apply(
                    [&functionTick](auto &&...args) {
                        functionTick(std::forward<decltype(args)>(args)...);
                    },
                    paramTuple
                );
            };
            system.tick_ = std::move(perNodeFn);
            return;
        } else {

            // Row-iterating forms: build a main-thread binder
            // (`prepareRangedTick`) that resolves the per-component
            // vector refs from the node once via `getComponentData<>` —
            // which goes through `EntityManager::m_pureComponentTypes`,
            // unsafe under concurrent reads — and returns a
            // `void(rangeBegin, rangeEnd)` worker closure that captures
            // those refs. The SERIAL / MAIN_THREAD path in `executeSystem`
            // calls the binder once and invokes the returned closure with
            // `[0, length)`; the PARALLEL_FOR dispatcher in `executeSystem`
            // calls the binder once and fans the closure out to worker
            // chunks via `IRJob::parallelFor`. Wrapped in
            // an `else` so the unsupported-signature static_assert below
            // only fires when the batch-form branch above has NOT
            // discarded this code.
            auto prepareRangedTick =
                [functionTick, extraParams](ArchetypeNode *node) -> std::function<void(int, int)> {
                if constexpr (InvocableWithEntityId<FunctionTick, Components...>) {
                    auto componentsTuple = std::make_tuple(
                        std::ref(node->entities_),
                        std::ref(getComponentData<Components>(node))...
                    );
                    return [functionTick, componentsTuple](int rangeBegin, int rangeEnd) {
                        for (int i = rangeBegin; i < rangeEnd; i++) {
                            std::apply(
                                [i, &functionTick](auto &&...components) {
                                    functionTick(components[i]...);
                                },
                                componentsTuple
                            );
                        }
                    };
                } else if constexpr (InvocableWithComponents<FunctionTick, Components...>) {
                    auto componentsTuple =
                        std::make_tuple(std::ref(getComponentData<Components>(node))...);
                    return [functionTick, componentsTuple](int rangeBegin, int rangeEnd) {
                        for (int i = rangeBegin; i < rangeEnd; i++) {
                            std::apply(
                                [i, &functionTick](auto &&...components) {
                                    functionTick(components[i]...);
                                },
                                componentsTuple
                            );
                        }
                    };
                } else if constexpr (
                    std::is_invocable_v<
                        FunctionTick,
                        Components &...,
                        std::optional<RelationComponents *>...>
                ) {
                    // Relation form: the validator rejects
                    // PARALLEL_FOR + relation, so this binder runs only
                    // on the main thread. Resolve component vectors AND
                    // the optional-relation pointers up-front; the
                    // returned closure iterates rows over both.
                    auto componentsTuple =
                        std::make_tuple(std::ref(getComponentData<Components>(node))...);
                    EntityId relatedEntity =
                        getRelatedEntityFromArchetype(node->type_, extraParams.relation_);
                    auto relationComponentTuple =
                        std::make_tuple(getComponentOptional<RelationComponents>(relatedEntity)...);
                    return [functionTick,
                            componentsTuple,
                            relationComponentTuple](int rangeBegin, int rangeEnd) {
                        for (int i = rangeBegin; i < rangeEnd; i++) {
                            std::apply(
                                [&functionTick](auto &&...args) { functionTick(args...); },
                                std::tuple_cat(
                                    std::make_tuple(
                                        std::ref(
                                            std::get<std::vector<Components> &>(componentsTuple)[i]
                                        )...
                                    ),
                                    relationComponentTuple
                                )
                            );
                        }
                    };
                } else {
                    static_assert(false, "Unsupported tick function signature.");
                }
            };
            system.prepareRangedTick_ = std::move(prepareRangedTick);
        }
    }

    template <typename... RelationComponents, typename FunctionRelationTick>
    static std::function<void(EntityRecord)>
    bindRelationTick(FunctionRelationTick functionRelationTick) {
        if constexpr (std::is_invocable_v<FunctionRelationTick, RelationComponents &...>) {
            return [functionRelationTick](EntityRecord entityRecord) {
                auto componentsTuple = std::make_tuple(
                    std::ref(
                        getComponentData<RelationComponents>(
                            entityRecord.archetypeNode
                        )[entityRecord.row]
                    )...
                );
                std::apply(
                    [functionRelationTick](auto &&...components) {
                        functionRelationTick(components...);
                    },
                    componentsTuple
                );
            };
        } else if constexpr (std::is_same_v<FunctionRelationTick, std::nullptr_t>) {
            return [](EntityRecord) {};
        } else {
            static_assert(false, "Unsupported relation tick function signature.");
        }
    }

    static EntityId handleRelationTick(
        ArchetypeNode *currentNode, const SystemRecord &system, EntityId previousRelatedEntity
    );
};

} // namespace IRSystem

#endif /* SYSTEM_MANAGER_H */
