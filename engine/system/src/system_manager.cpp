#include <irreden/ir_system.hpp>
#include <irreden/system/system_manager.hpp>

#include <irreden/ir_job.hpp>

#include <algorithm>
#include <chrono>
#include <string>

namespace IRSystem {

namespace {
// Rows a whole-node tick reported for the dispatch executing on this
// thread. Null outside executeSystem.
struct WalkReport {
    std::uint64_t rows_ = 0;
    bool reported_ = false;
};
thread_local WalkReport *t_walkReport = nullptr;

const char *pipelineEventName(IRTime::Events event) {
    switch (event) {
    case IRTime::UPDATE:
        return "UPDATE";
    case IRTime::RENDER:
        return "RENDER";
    case IRTime::INPUT:
        return "INPUT";
    case IRTime::START:
        return "START";
    case IRTime::END:
        return "END";
    }
    return "UNKNOWN";
}

// Installs a report for the dispatch running on this thread and restores the
// outer one on every exit, a throwing tick included.
struct WalkReportScope {
    WalkReport report_;
    WalkReport *const outer_ = t_walkReport;

    WalkReportScope() {
        t_walkReport = &report_;
    }
    ~WalkReportScope() {
        t_walkReport = outer_;
    }
    WalkReportScope(const WalkReportScope &) = delete;
    WalkReportScope &operator=(const WalkReportScope &) = delete;
};

struct ExecutingEventScope {
    std::optional<IRTime::Events> &slot_;
    const std::optional<IRTime::Events> outer_;

    ExecutingEventScope(std::optional<IRTime::Events> &slot, IRTime::Events event)
        : slot_(slot)
        , outer_(slot) {
        slot_ = event;
    }
    ~ExecutingEventScope() {
        slot_ = outer_;
    }
    ExecutingEventScope(const ExecutingEventScope &) = delete;
    ExecutingEventScope &operator=(const ExecutingEventScope &) = delete;
};

// Names the classed system being dispatched and restores the outer dispatch on
// every exit, so a classed pass nested in a hook, or a throwing hook, leaves the
// outer system reading its own class.
struct DispatchContextScope {
    SystemId &system_;
    CadenceClassId &class_;
    const SystemId outerSystem_;
    const CadenceClassId outerClass_;

    DispatchContextScope(SystemId &system, CadenceClassId &cls, SystemId dispatching)
        : system_(system)
        , class_(cls)
        , outerSystem_(system)
        , outerClass_(cls) {
        system_ = dispatching;
        class_ = kDefaultCadenceClass;
    }
    ~DispatchContextScope() {
        system_ = outerSystem_;
        class_ = outerClass_;
    }
    DispatchContextScope(const DispatchContextScope &) = delete;
    DispatchContextScope &operator=(const DispatchContextScope &) = delete;
};

// Holds a member scratch vector for one dispatch and hands it back on every
// exit. A dispatch nested in a hook finds the member empty and fills its own
// buffer, so it never reallocates or overwrites the one the outer is walking.
template <typename T> struct ScratchLease {
    std::vector<T> &slot_;
    std::vector<T> buffer_;

    explicit ScratchLease(std::vector<T> &slot)
        : slot_(slot)
        , buffer_(std::move(slot)) {
        slot_.clear();
    }
    ~ScratchLease() {
        slot_ = std::move(buffer_);
    }
    ScratchLease(const ScratchLease &) = delete;
    ScratchLease &operator=(const ScratchLease &) = delete;
};
} // namespace

void SystemManager::reportRowsWalked(std::uint64_t rows) {
    if (t_walkReport != nullptr) {
        t_walkReport->rows_ += rows;
        t_walkReport->reported_ = true;
    }
}

SystemManager::SystemManager() {
    g_systemManager = this;
    IRE_LOG_INFO("Created SystemManager");
}

SystemManager::~SystemManager() {
    if (g_systemManager == this) {
        g_systemManager = nullptr;
    }
}

void SystemManager::resetTimingStats() {
    for (SystemRecord &system : m_records) {
        system.timing_ = TimingAccum{};
        system.classTiming_.fill(TimingAccum{});
    }
}

std::string SystemManager::getTimingRowName(SystemId id, CadenceClassId cls) const {
    IR_ASSERT(cls < kCadenceClassCount, "getTimingRowName: class {} out of range", cls);
    if (cls == kDefaultCadenceClass) {
        return getSystemName(id);
    }
    return getSystemName(id) + '[' + std::to_string(cls) + ']';
}

TickObserverId SystemManager::registerTickObserver(std::unique_ptr<TickObserver> observer) {
    TickObserverId id{m_nextObserverId++};
    m_observers.emplace_back(id, std::move(observer));
    return id;
}

void SystemManager::unregisterTickObserver(TickObserverId id) {
    for (auto it = m_observers.begin(); it != m_observers.end(); ++it) {
        if (it->first.value_ == id.value_) {
            m_observers.erase(it);
            return;
        }
    }
}

void SystemManager::clearTickObservers() {
    m_observers.clear();
}

SystemId SystemManager::createSystemDynamic(
    std::string name,
    Archetype includeArchetype,
    Archetype excludeArchetype,
    std::function<void(ArchetypeNode *)> body,
    Concurrency concurrency,
    std::uint32_t cadence,
    std::uint32_t offset,
    Archetype readOnly
) {
    // A runtime-typed system cannot say which columns its body writes, so
    // every included component counts as written unless listed read-only.
    Archetype writes;
    for (ComponentId component : includeArchetype) {
        if (!readOnly.contains(component)) {
            writes.insert(component);
        }
    }
    // Dynamic systems are PARALLEL_FOR-ineligible (the body is opaque to
    // row-level chunking, so `prepareRangedTick_` is never populated). They
    // still accept SERIAL / MAIN_THREAD so the Lua surface can tag EVAL
    // systems as MAIN_THREAD to opt them out of pipeline-group parallelism
    // (the sol2 / LuaJIT GC singletons are not thread-safe). PARALLEL_FOR is
    // normalized to MAIN_THREAD by the Lua-side `IRSystem.registerSystem`
    // shim before reaching here; the assert is a defence in depth for any
    // future direct C++ caller.
    IR_ASSERT(
        concurrency != Concurrency::PARALLEL_FOR,
        "createSystemDynamic: PARALLEL_FOR not supported for runtime-typed "
        "systems (no row-level ranged tick). Use SERIAL or MAIN_THREAD."
    );
    SystemRecord newRecord;
    newRecord.name_ = std::move(name);
    newRecord.beginTick_ = []() {};
    newRecord.endTick_ = []() {};
    newRecord.tick_ = std::move(body);
    newRecord.includeArchetype_ = std::move(includeArchetype);
    newRecord.declaredExcludeArchetype_ = std::move(excludeArchetype);
    newRecord.relationTick_ = [](EntityRecord) {};
    newRecord.concurrency_ = concurrency;
    newRecord.writeGuard_ = detail::writeGuardOf(writes);
    newRecord.cadence_ = cadence;
    newRecord.cadenceOffset_ = offset;
    return addSystem(std::move(newRecord));
}

SystemId SystemManager::createFrameSystem(
    std::string name, std::function<void()> beginTick, std::function<void()> endTick
) {
    SystemRecord newRecord;
    newRecord.name_ = std::move(name);
    newRecord.beginTick_ = beginTick ? std::move(beginTick) : std::function<void()>{[]() {}};
    newRecord.endTick_ = endTick ? std::move(endTick) : std::function<void()>{[]() {}};
    newRecord.relationTick_ = [](EntityRecord) {};
    newRecord.frame_ = true;
    newRecord.concurrency_ = Concurrency::MAIN_THREAD;
    newRecord.access_.mainThreadOnly_ = true;
    return addSystem(std::move(newRecord));
}

SystemId SystemManager::addSystem(SystemRecord newRecord) {
    newRecord.grainSize_ = newRecord.grainSize_ > 0 ? newRecord.grainSize_ : 1;
    newRecord.cadence_ = newRecord.cadence_ == 0 ? 1u : newRecord.cadence_;
    newRecord.cadenceOffset_ =
        newRecord.cadence_ <= 1 ? 0u : newRecord.cadenceOffset_ % newRecord.cadence_;
    IR_ASSERT(
        !detail::derivingWritesPoseInput(
            newRecord.declaredExcludeArchetype_,
            newRecord.writeGuard_,
            newRecord.gatesSettled_
        ),
        "System '{}' is a deriving system (it excludes C_Settled or carries GatesSettled) "
        "and declares a write to a pose input (C_LocalTransform or C_Modifiers). A pose "
        "writer never matches a static entity, so it could not derive the rows it claims. "
        "Declare the input const.",
        newRecord.name_
    );
    applyStaticPolicy(newRecord);
    const SystemId newSystemId = static_cast<SystemId>(m_records.size());
    m_records.push_back(std::move(newRecord));
    return newSystemId;
}

// Static-resident matching policy and rounds -----------------------------

void SystemManager::applyStaticPolicy(SystemRecord &system) {
    system.excludeArchetype_ = detail::applyStaticExclusion(
        system.declaredExcludeArchetype_,
        system.writeGuard_,
        detail::isDeriving(system.declaredExcludeArchetype_, system.gatesSettled_)
    );
}

void SystemManager::rebuildEffectiveExclude(SystemRecord &system) {
    IR_ASSERT(
        !system.cadenceClassed_ ||
            !detail::isDeriving(system.declaredExcludeArchetype_, system.gatesSettled_),
        "System '{}' is cadence-classed and would become a deriving system. A round counts "
        "complete dispatches, and a classed dispatch can skip a class.",
        system.name_
    );
    applyStaticPolicy(system);
    abandonRound();
}

bool SystemManager::isDerivingSystem(SystemId system) const {
    const SystemRecord &checked = record(system);
    return detail::isDeriving(checked.declaredExcludeArchetype_, checked.gatesSettled_);
}

void SystemManager::seedRoundCountersForTest(std::uint64_t value) {
    m_roundsOpened = value;
    m_roundsCompleted = value;
    abandonRound();
}

void SystemManager::abandonRound() {
    m_roundOpen = false;
    m_derivingGroupsStale = true;
}

void SystemManager::rebuildDerivingGroups() {
    m_derivingGroups.clear();
    for (IRTime::Events event : {IRTime::INPUT, IRTime::UPDATE, IRTime::RENDER}) {
        const auto it = m_systemPipelineGroups.find(event);
        if (it == m_systemPipelineGroups.end()) {
            continue;
        }
        for (std::size_t groupIndex = 0; groupIndex < it->second.size(); ++groupIndex) {
            DerivingGroup deriving{event, groupIndex, {}};
            for (SystemId system : it->second[groupIndex]) {
                if (isDerivingSystem(system)) {
                    deriving.members_.push_back(system);
                }
            }
            if (!deriving.members_.empty()) {
                m_derivingGroups.push_back(std::move(deriving));
            }
        }
    }
    m_derivingGroupsStale = false;
}

void SystemManager::openRoundAtPipelineStart() {
    IR_ASSERT_MAIN_THREAD();
    if (m_roundOpen) {
        return;
    }
    if (m_derivingGroupsStale) {
        rebuildDerivingGroups();
    }
    ++m_roundsOpened;
    m_roundOpen = true;
    m_roundCursor = 0;
    m_roundPending.clear();
    if (!m_derivingGroups.empty()) {
        m_roundPending = m_derivingGroups[0].members_;
    }
    closeRoundIfCursorPastEnd();
}

void SystemManager::closeRoundIfCursorPastEnd() {
    if (m_roundCursor >= m_derivingGroups.size()) {
        m_roundOpen = false;
        m_roundsCompleted = m_roundsOpened;
    }
}

void SystemManager::advanceRoundAfterGroup(
    IRTime::Events event, std::size_t groupIndex, const SystemId *dispatched, std::size_t count
) {
    IR_ASSERT_MAIN_THREAD();
    if (!m_roundOpen || m_roundCursor >= m_derivingGroups.size()) {
        return;
    }
    const DerivingGroup &underCursor = m_derivingGroups[m_roundCursor];
    if (underCursor.event_ != event || underCursor.groupIndex_ != groupIndex) {
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto it = std::find(m_roundPending.begin(), m_roundPending.end(), dispatched[i]);
        if (it != m_roundPending.end()) {
            m_roundPending.erase(it);
        }
    }
    if (!m_roundPending.empty()) {
        return;
    }
    ++m_roundCursor;
    if (m_roundCursor < m_derivingGroups.size()) {
        m_roundPending = m_derivingGroups[m_roundCursor].members_;
    }
    closeRoundIfCursorPastEnd();
}

// Per-system update cadence -------------------------------------

namespace {
// True if `system` appears in any group of `groups`. Used to reject a
// double-add: appending / inserting a system already in the pipeline
// would tick it twice per frame.
bool pipelineGroupsContain(const std::vector<std::vector<SystemId>> &groups, SystemId system) {
    for (const auto &group : groups) {
        for (SystemId id : group) {
            if (id == system) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

bool SystemManager::pollCadenceDue(SystemRecord &system, std::uint64_t now) {
    // Additive comparison (`now >= lastRun + cadence`), NOT `now - lastRun >=
    // cadence`: a nonzero offset seeds `lastRun > now` on the first few ticks,
    // where the unsigned subtraction would underflow and read as "hugely due".
    // An un-offset cadence-1 system has `lastRun == now - 1`, so it fires
    // every tick through the same check.
    if (now < system.lastRunTick_ + system.cadence_) {
        return false; // off-cadence — skip the whole dispatch.
    }
    // Due: `now >= lastRun` holds here, so the subtraction is safe.
    system.accumulatedTicks_ = now - system.lastRunTick_;
    system.lastRunTick_ = now;
    return true;
}

void SystemManager::advanceCadenceClasses(IRTime::Events event, std::uint64_t now) {
    for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
        std::uint64_t &lastDue = m_classLastDueTick[event][cls];
        // Additive, as in pollCadenceDue: an offset seeds `lastDue > now`.
        const bool due = now >= lastDue + m_classCadence[cls];
        m_classDue[event][cls] = due;
        if (due) {
            m_classTicks[event][cls] = now - lastDue;
            lastDue = now;
        }
    }
}

void SystemManager::setCadenceClass(
    CadenceClassId cls, std::uint32_t cadence, std::uint32_t offset
) {
    IR_ASSERT(
        cls != kDefaultCadenceClass && cls < kCadenceClassCount,
        "setCadenceClass: class {} is not settable. Class 0 runs at cadence 1; classes are 0 "
        "to {}.",
        cls,
        kCadenceClassCount - 1
    );
    const std::uint32_t normCadence = cadence == 0 ? 1u : cadence;
    const std::uint32_t normOffset = normCadence <= 1 ? 0u : offset % normCadence;
    m_classCadence[cls] = normCadence;
    if (normOffset == m_classOffset[cls]) {
        return;
    }
    m_classOffset[cls] = normOffset;
    for (std::size_t event = 0; event < m_classLastDueTick.size(); ++event) {
        m_classLastDueTick[event][cls] = m_eventTickCounts[event] + normOffset;
    }
}

void SystemManager::assertClassable(SystemId system) const {
    const SystemRecord &classed = record(system);
    IR_ASSERT(
        classed.cadence_ == 1,
        "System '{}' is cadence-classed and has per-system cadence {}. Its classes are its "
        "cadence; set the class cadence instead.",
        classed.name_,
        classed.cadence_
    );
    IR_ASSERT(
        !isDerivingSystem(system),
        "System '{}' is a deriving system (it excludes C_Settled or carries GatesSettled) and "
        "cannot be cadence-classed: a round counts complete dispatches, and a classed dispatch "
        "can skip a class.",
        classed.name_
    );
    IR_ASSERT(
        !classed.frame_ && classed.relation_ == Relation::NONE,
        "System '{}' is a frame or relation-form system and cannot be cadence-classed: a frame "
        "system matches no node, and a relation tick is keyed to the node order of one walk.",
        classed.name_
    );
    for (const auto &[event, groups] : m_systemPipelineGroups) {
        for (const auto &group : groups) {
            IR_ASSERT(
                group.size() <= 1 || std::find(group.begin(), group.end(), system) == group.end(),
                "System '{}' is cadence-classed and shares a multi-system pipeline group. Its "
                "class and accumulated ticks are published between class dispatches, so it "
                "runs in its own group.",
                classed.name_
            );
        }
    }
}

void SystemManager::setSystemCadenceClassed(SystemId system, bool classed) {
    if (classed) {
        assertClassable(system);
    }
    record(system).cadenceClassed_ = classed;
}

void SystemManager::setSystemClassEnabled(SystemId system, CadenceClassId cls, bool enabled) {
    IR_ASSERT(cls < kCadenceClassCount, "setSystemClassEnabled: class {} out of range", cls);
    std::uint8_t &mask = record(system).classEnabledMask_;
    const auto bit = static_cast<std::uint8_t>(1u << cls);
    mask = enabled ? (mask | bit) : (mask & ~bit);
}

bool SystemManager::isInPipeline(IRTime::Events event, SystemId system) const {
    const auto it = m_systemPipelineGroups.find(event);
    return it != m_systemPipelineGroups.end() && pipelineGroupsContain(it->second, system);
}

bool SystemManager::isStillLiveInPriorPipeline(IRTime::Events priorEvent, SystemId system) const {
    return isInPipeline(priorEvent, system);
}

void SystemManager::stampCadenceJoin(IRTime::Events event, SystemId system) {
    SystemRecord &joined = record(system);
    if (joined.cadenceEvent_ != event) {
        // Re-joining to a different event is fine on its own (e.g. a scene
        // transition re-purposes the SystemId after clearing its old
        // pipeline, or this is the system's first-ever join to an event
        // other than the inert UPDATE placeholder) — only assert if the
        // system is STILL listed in the old event's pipeline, i.e. it would
        // be live in two pipelines at once and thrash lastRunTick_ between
        // two counters that advance at different rates. A never-joined system isn't
        // listed in any pipeline yet, so isStillLiveInPriorPipeline is false
        // and this never false-fires on a genuine first join.
        IR_ASSERT(
            !isStillLiveInPriorPipeline(joined.cadenceEvent_, system),
            "stampCadenceJoin: system '{}' is still registered in its prior event's pipeline "
            "and is now being joined to a different event — listing the same system in two "
            "pipelines simultaneously thrashes its cadence clock between two counters that "
            "advance at different rates. Remove it from the old pipeline first.",
            joined.name_
        );
    }
    joined.cadenceEvent_ = event; // bind the runtime re-phase clock to this event.
    // Seed `lastRun = now + offset`. The additive due check then first fires
    // at `now + offset + cadence`, so siblings with distinct offsets stagger
    // across consecutive ticks; the first accumulated delta is exactly the
    // cadence regardless of offset.
    joined.lastRunTick_ = m_eventTickCounts[event] + joined.cadenceOffset_;
    joined.accumulatedTicks_ = 0;
}

void SystemManager::setSystemCadence(SystemId system, std::uint32_t cadence) {
    SystemRecord &throttled = record(system);
    const std::uint32_t normCadence = cadence == 0 ? 1u : cadence;
    IR_ASSERT(
        normCadence == 1 || !throttled.cadenceClassed_,
        "setSystemCadence: system '{}' is cadence-classed; its classes are its cadence.",
        throttled.name_
    );
    throttled.cadence_ = normCadence;
    // Keep the stored offset in range if the cadence shrank below it. No
    // re-seed of lastRunTick_: the additive due check re-phases from the last
    // run automatically on the next tick (a shorter cadence fires sooner).
    if (throttled.cadenceOffset_ >= normCadence) {
        throttled.cadenceOffset_ = normCadence <= 1 ? 0u : throttled.cadenceOffset_ % normCadence;
    }
}

void SystemManager::setSystemCadenceOffset(SystemId system, std::uint32_t offset) {
    SystemRecord &throttled = record(system);
    const std::uint32_t cadence = throttled.cadence_;
    const std::uint32_t normOffset = cadence <= 1 ? 0u : offset % cadence;
    throttled.cadenceOffset_ = normOffset;
    // Re-phase against the system's OWN event clock (bound at pipeline-join
    // by stampCadenceJoin), not some other event's counter — events advance
    // at different rates (e.g. RENDER is uncapped, UPDATE is fixed-step), so
    // seeding from a foreign clock can put `lastRun` far ahead of this
    // system's `now` and silently stall it until its own counter catches up.
    // Mirrors the stamp-time seed: next fire lands at now + offset + cadence.
    throttled.lastRunTick_ = m_eventTickCounts[throttled.cadenceEvent_] + normOffset;
    throttled.accumulatedTicks_ = 0;
}

void SystemManager::replaceSystemBody(SystemId system, std::function<void(ArchetypeNode *)> body) {
    SystemRecord &replaced = record(system);
    IR_ASSERT(static_cast<bool>(body), "replaceSystemBody: body must be a non-empty std::function");
    IR_ASSERT(
        !replaced.frame_,
        "replaceSystemBody: '{}' is a frame system and matches no archetype node",
        replaced.name_
    );
    IR_ASSERT(
        !static_cast<bool>(replaced.prepareRangedTick_),
        "replaceSystemBody: row-iterating systems use prepareRangedTick_, not tick_"
    );
    replaced.tick_ = std::move(body);
}

void SystemManager::registerPipeline(IRTime::Events event, std::list<SystemId> pipeline) {
    // Legacy single-list form becomes a per-system group
    // sequence. Each system runs as its own one-element group, which
    // dispatches serially through the same code path as before —
    // bit-for-bit equivalent to the previous behavior for existing
    // call sites.
    std::vector<std::vector<SystemId>> groups;
    groups.reserve(pipeline.size());
    for (SystemId s : pipeline) {
        groups.push_back({s});
    }
    registerPipelineGroups(event, std::move(groups));
}

void SystemManager::clearPipeline(IRTime::Events event) {
    // Empties the event's pipeline (no groups). The scene-transition
    // counterpart to registerPipeline: clear, then register the next
    // scene's systems. Reuses the replace semantics of registerPipeline.
    registerPipeline(event, {});
}

void SystemManager::registerPipelineGroups(
    IRTime::Events event, std::vector<std::vector<SystemId>> groups
) {
    for (const auto &group : groups) {
        for (SystemId system : group) {
            IR_ASSERT(
                group.size() <= 1 || !isSystemCadenceClassed(system),
                "registerPipelineGroups: system '{}' is cadence-classed and cannot share a "
                "multi-system group. Its class and accumulated ticks are published between "
                "class dispatches, so it runs in its own group.",
                getSystemName(system)
            );
        }
    }
    m_systemPipelineGroups[event] = std::move(groups);
    m_flattenedPipelinesDirty = true;
    abandonRound();
    // Seed each listed system's cadence phase from the current event
    // tick (+ its offset), so a mid-run re-registration measures elapsed
    // from here rather than from counter zero.
    for (const auto &group : m_systemPipelineGroups[event]) {
        for (SystemId system : group) {
            stampCadenceJoin(event, system);
        }
    }
}

void SystemManager::appendToPipeline(IRTime::Events event, SystemId system) {
    // operator[] default-constructs an empty group sequence when the
    // event has no pipeline yet, so the first append becomes its sole
    // singleton group.
    auto &groups = m_systemPipelineGroups[event];
    IR_ASSERT(
        !pipelineGroupsContain(groups, system),
        "appendToPipeline: system '{}' is already registered for this event — "
        "a second append would tick it twice. Append each system once.",
        getSystemName(system)
    );
    groups.push_back({system});
    m_flattenedPipelinesDirty = true;
    abandonRound();
    stampCadenceJoin(event, system); // seed phase from the join tick.
}

void SystemManager::insertIntoPipelineBefore(
    IRTime::Events event, SystemId system, SystemId anchor
) {
    insertSingletonGroupRelativeTo(event, system, anchor, /*after=*/false);
}

void SystemManager::insertIntoPipelineAfter(
    IRTime::Events event, SystemId system, SystemId anchor
) {
    insertSingletonGroupRelativeTo(event, system, anchor, /*after=*/true);
}

void SystemManager::insertSingletonGroupRelativeTo(
    IRTime::Events event, SystemId system, SystemId anchor, bool after
) {
    auto it = m_systemPipelineGroups.find(event);
    IR_ASSERT(
        it != m_systemPipelineGroups.end(),
        "insertIntoPipeline{}: no pipeline registered for this event — register "
        "the anchor's pipeline (registerPipeline / registerPipelineGroups) or use "
        "appendToPipeline first.",
        after ? "After" : "Before"
    );
    auto &groups = it->second;
    IR_ASSERT(
        !pipelineGroupsContain(groups, system),
        "insertIntoPipeline{}: system '{}' is already registered for this event — "
        "a second insert would tick it twice.",
        after ? "After" : "Before",
        getSystemName(system)
    );
    std::size_t anchorGroup = 0;
    bool found = false;
    for (std::size_t gi = 0; gi < groups.size() && !found; ++gi) {
        for (SystemId id : groups[gi]) {
            if (id == anchor) {
                anchorGroup = gi;
                found = true;
                break;
            }
        }
    }
    IR_ASSERT(
        found,
        "insertIntoPipeline{}: anchor system '{}' is not in this event's pipeline.",
        after ? "After" : "Before",
        getSystemName(anchor)
    );
    const std::size_t pos = after ? anchorGroup + 1 : anchorGroup;
    groups.insert(groups.begin() + static_cast<std::ptrdiff_t>(pos), std::vector<SystemId>{system});
    m_flattenedPipelinesDirty = true;
    abandonRound();
    stampCadenceJoin(event, system); // seed phase from the join tick.
}

void SystemManager::refreshFlattenedPipelines() const {
    if (!m_flattenedPipelinesDirty) {
        return;
    }
    m_flattenedPipelines.clear();
    for (const auto &[event, groups] : m_systemPipelineGroups) {
        std::list<SystemId> flat;
        for (const auto &group : groups) {
            for (SystemId id : group) {
                flat.push_back(id);
            }
        }
        m_flattenedPipelines.emplace(event, std::move(flat));
    }
    m_flattenedPipelinesDirty = false;
}

void SystemManager::validateAllPipelineGroups() const {
    for (const auto &[event, groups] : m_systemPipelineGroups) {
        for (std::size_t gi = 0; gi < groups.size(); ++gi) {
            const auto &group = groups[gi];
            if (group.size() <= 1) {
                continue;
            }
            // Reject PARALLEL_FOR members in multi-system groups: the inner
            // IRJob::parallelFor they drive cannot fan out from a worker
            // thread (main-thread assert, potential deadlock under full-pool
            // saturation). Each PARALLEL_FOR system must run in its own
            // singleton group.
            for (std::size_t mi = 0; mi < group.size(); ++mi) {
                const SystemId mid = group[mi];
                IR_ASSERT(
                    !isFrameSystem(mid),
                    "registerPipelineGroups: '{}' (group {}) is a frame system. Its hooks "
                    "declare no access and can touch anything, so it runs in its own group.",
                    getSystemName(mid),
                    gi
                );
                if (getConcurrency(mid) == Concurrency::PARALLEL_FOR) {
                    IR_ASSERT(
                        false,
                        "registerPipelineGroups: system '{}' (group {}) has "
                        "Concurrency::PARALLEL_FOR and cannot share a parallel group "
                        "with siblings — its inner IRJob::parallelFor cannot fan out "
                        "from a worker thread. Move it to its own singleton group.",
                        getSystemName(mid),
                        gi
                    );
                }
            }
            std::vector<SystemAccess> accesses;
            accesses.reserve(group.size());
            for (SystemId id : group) {
                accesses.push_back(getSystemAccess(id));
            }
            GroupConflict c = findPipelineGroupConflict(accesses.data(), accesses.size());
            if (c.kind_ == GroupConflictKind::NONE) {
                continue;
            }
            const std::string &nameA = getSystemName(group[c.indexA_]);
            const std::string &nameB = getSystemName(group[c.indexB_]);
            switch (c.kind_) {
            case GroupConflictKind::MAIN_THREAD_IN_GROUP:
                IR_ASSERT(
                    false,
                    "registerPipelineGroups: system '{}' (group {}) carries the "
                    "IRSystem::MainThread tag and cannot share a parallel group "
                    "with another system. Move it to its own group.",
                    nameA,
                    gi
                );
                break;
            case GroupConflictKind::TWO_SPAWNERS:
                // Per-worker deferred-mutation buffers make this kind
                // unreachable. Keep it as an exhaustive-switch sentinel.
                break;
            case GroupConflictKind::MUTATOR_IN_PARALLEL_GROUP:
                // Per-worker deferred-mutation buffers make mutators safe in
                // parallel groups.
                // Kept as exhaustive-switch sentinel; unreachable in practice.
                break;
            case GroupConflictKind::WRITE_WRITE:
                IR_ASSERT(
                    false,
                    "registerPipelineGroups: systems '{}' and '{}' (group {}) both "
                    "write the same component column. Concurrent writes are a "
                    "data race; split them across groups.",
                    nameA,
                    nameB,
                    gi
                );
                break;
            case GroupConflictKind::WRITE_READ:
                IR_ASSERT(
                    false,
                    "registerPipelineGroups: system '{}' writes a component that "
                    "system '{}' reads (group {}). The reader would observe a "
                    "torn snapshot; split them across groups.",
                    nameA,
                    nameB,
                    gi
                );
                break;
            case GroupConflictKind::READ_WRITE:
                IR_ASSERT(
                    false,
                    "registerPipelineGroups: system '{}' reads a component that "
                    "system '{}' writes (group {}). The reader would observe a "
                    "torn snapshot; split them across groups.",
                    nameA,
                    nameB,
                    gi
                );
                break;
            case GroupConflictKind::NONE:
                break;
            }
        }
    }
}

void SystemManager::logPipelineListing(IRTime::Events event) const {
    std::string listing;
    for (const auto &group : m_systemPipelineGroups.at(event)) {
        for (SystemId id : group) {
            listing += ' ';
            listing += getSystemName(id);
            listing += '#';
            listing += std::to_string(id);
        }
    }
    IRE_LOG_INFO("PIPELINE {}:{}", pipelineEventName(event), listing);
}

void SystemManager::executePipeline(IRTime::Events event) {
    const ExecutingEventScope executingEventScope{m_executingEvent, event};
    IREntity::flushStructuralChanges();
    auto it = m_systemPipelineGroups.find(event);
    if (it == m_systemPipelineGroups.end()) {
        return;
    }
    // Bump this event's phase-tick counter once, so every cadence
    // gate in this pass compares against the same `now`.
    const std::uint64_t now = ++m_eventTickCounts[event];
    advanceCadenceClasses(event, now);
    if (!m_pipelineListed[event]) {
        m_pipelineListed[event] = true;
        logPipelineListing(event);
    }
    openRoundAtPipelineStart();
    const auto &groups = it->second;
    for (std::size_t groupIndex = 0; groupIndex < groups.size(); ++groupIndex) {
        const auto &group = groups[groupIndex];
        if (group.size() == 1) {
            // Observer bracket fires on the main thread around
            // each singleton system — the only group shape that
            // preserves per-system timing semantics. The bracket lives
            // here (not in executeSystem) because executeSystem is
            // reached from worker threads on multi-system groups, and
            // the engine's GpuStageTimingObserver writes shared state
            // + drives main-thread-only GPU APIs (device()->finish(),
            // writeTimestamp). See registerTickObserver doc + the
            // multi-system note below.
            //
            // a throttled system skips its entire dispatch
            // (observers + executeSystem) on off-cadence ticks; the
            // per-group flushStructuralChanges still runs, so deferred
            // changes queued by other systems keep flushing on schedule.
            const SystemId id = group[0];
            if (pollCadenceDue(record(id), now)) {
                for (auto &entry : m_observers) {
                    entry.second->onBeforeTick(id);
                }
                executeSystem(id);
                for (auto &entry : m_observers) {
                    entry.second->onAfterTick(id);
                }
                advanceRoundAfterGroup(event, groupIndex, &id, 1);
            }
        } else if (!group.empty()) {
            // Parallel group — fan out across the worker pool.
            // grainSize=1 makes each task one system; the validator
            // already guarantees no two members conflict.
            //
            // Observer bracketing is intentionally skipped for
            // multi-system parallel groups: per-system timing is
            // meaningless when the systems run concurrently (their
            // wall-time windows overlap), and the GpuStageTimingObserver
            // writes shared per-stage state from main-thread-only GPU
            // APIs. The validator already rejects MAIN_THREAD-tagged
            // members, so any caller that needs per-system observer
            // brackets must put the observed system in its own
            // singleton group.
            //
            // Keep this on the fixed-grain IRJob path. It fans out *systems*
            // at grain=1 (one system per task). Auto-grain would batch the group onto
            // ~tasksPerWorker tasks and collapse a small group onto a
            // single worker, killing the parallelism. It shares only the
            // null-pool serial guard with the helper, not the
            // chunk-planning boilerplate the helper consolidates.
            // filter the due members on the main thread before
            // fan-out — a throttled member simply doesn't dispatch on its
            // off-cadence ticks. The gate MUST run here, not inside the
            // worker lambda: pollCadenceDue writes accumulatedTicks_ /
            // lastRunTick_, and those must be resolved before any worker
            // (or a tick body) reads them. m_dueScratch is main-thread-
            // owned and read-only during the fan-out.
            m_dueScratch.clear();
            for (SystemId id : group) {
                if (pollCadenceDue(record(id), now)) {
                    m_dueScratch.push_back(id);
                }
            }
            if (!m_dueScratch.empty()) {
                if (g_jobManager != nullptr) {
                    IRJob::parallelFor(
                        0,
                        static_cast<int>(m_dueScratch.size()),
                        1,
                        [this](int begin, int end) {
                            for (int k = begin; k < end; ++k) {
                                executeSystem(m_dueScratch[k]);
                            }
                        }
                    );
                } else {
                    // No worker pool (unit tests, pre-World init) — fall
                    // back to serial dispatch in declaration order so the
                    // pipeline still runs.
                    for (SystemId id : m_dueScratch) {
                        executeSystem(id);
                    }
                }
                advanceRoundAfterGroup(event, groupIndex, m_dueScratch.data(), m_dueScratch.size());
            }
        }
        IREntity::flushStructuralChanges();
    }
}

namespace {
using TimingClock = std::chrono::steady_clock;

void recordTiming(
    SystemManager::TimingAccum &acc,
    TimingClock::time_point t0,
    std::uint64_t entityCount,
    const WalkReport &walkReport,
    bool wholeNodeTick
) {
    const auto ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(TimingClock::now() - t0).count()
    );
    acc.totalNs_ += ns;
    if (ns < acc.minNs_)
        acc.minNs_ = ns;
    if (ns > acc.maxNs_)
        acc.maxNs_ = ns;
    acc.callCount_++;
    acc.totalEntityCount_ += entityCount;
    acc.totalWalkedCount_ += wholeNodeTick && walkReport.reported_ ? walkReport.rows_ : entityCount;
}
} // namespace

void SystemManager::executeSystem(SystemId system) {
    // Reachable from a worker thread when called inside a multi-system
    // parallel group dispatch (executePipeline's IRJob::parallelFor
    // body). The CPU profile block and the per-system Clock::now()
    // pair are thread-safe (easy_profiler partitions per-thread; the
    // timing_ write is per-record and only one worker handles any given
    // SystemId per group), so the only mutations that need a thread context
    // are the observer fires (in executePipeline) and the nested
    // IRJob::parallelFor fan-out (guarded).
    //
    // `executed` lives across the node loop: a tick that created a system
    // would reallocate `m_records` under it. Ticks never register systems.
    SystemRecord &executed = record(system);
    IR_PROFILE_BLOCK(executed.name_.c_str(), IR_PROFILER_COLOR_SYSTEMS);

    if (executed.cadenceClassed_) {
        executeClassedSystem(system, executed);
        return;
    }

    TimingClock::time_point t0;
    if (m_timingEnabled) {
        t0 = TimingClock::now();
    }

    const WalkReportScope walkScope;

    executed.beginTick_();
    const std::vector<ArchetypeNode *> nodes = queryMatchedNodes(executed);
    const std::uint64_t entityCount = tickNodes(executed, nodes.data(), nodes.size());
    executed.endTick_();

    if (m_timingEnabled) {
        recordTiming(
            executed.timing_,
            t0,
            entityCount,
            walkScope.report_,
            !static_cast<bool>(executed.prepareRangedTick_)
        );
    }

    // Observer fires moved to executePipeline (singleton groups
    // only) — they need a main-thread context that executeSystem can
    // no longer guarantee. structural-changes flush also runs there,
    // per-group rather than per-system.
}

void SystemManager::executeClassedSystem(SystemId system, SystemRecord &executed) {
    IR_ASSERT_MAIN_THREAD();
    const IRTime::Events event = executed.cadenceEvent_;
    const std::uint8_t enabledMask = executed.classEnabledMask_;
    const bool wholeNodeTick = !static_cast<bool>(executed.prepareRangedTick_);

    // Order the matched nodes by class, probing each node once per tag. A tag
    // no entity ever carried is unregistered, and no node can hold it.
    const std::vector<ArchetypeNode *> nodes = queryMatchedNodes(executed);
    std::array<ComponentId, kCadenceClassCount> tagIds{};
    EntityManager &entities = IREntity::getEntityManager();
    tagIds[0] = entities.findComponentType<C_CadenceClass<0>>();
    tagIds[1] = entities.findComponentType<C_CadenceClass<1>>();
    tagIds[2] = entities.findComponentType<C_CadenceClass<2>>();
    tagIds[3] = entities.findComponentType<C_CadenceClass<3>>();
    static_assert(kCadenceClassCount == 4, "probe one tag per class");
    ScratchLease<CadenceClassId> nodeClassLease{m_nodeClassScratch};
    ScratchLease<ArchetypeNode *> classNodeLease{m_classNodeScratch};
    std::vector<CadenceClassId> &nodeClasses = nodeClassLease.buffer_;
    std::vector<ArchetypeNode *> &classNodes = classNodeLease.buffer_;
    std::array<std::size_t, kCadenceClassCount + 1> classBegin{};
    nodeClasses.resize(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        // No tag and an explicit C_CadenceClass<0> both classify to 0, so
        // `tagged` rather than nodeClass says whether a tag was already seen.
        CadenceClassId nodeClass = kDefaultCadenceClass;
        bool tagged = false;
        for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
            if (tagIds[cls] == kNullComponent || !nodes[i]->type_.contains(tagIds[cls])) {
                continue;
            }
            IR_ASSERT(
                !tagged,
                "{}: a row carries C_CadenceClass<{}> and C_CadenceClass<{}>; a row "
                "takes at most one class",
                getSystemName(system),
                nodeClass,
                cls
            );
            if (!tagged) {
                nodeClass = cls;
                tagged = true;
            }
        }
        nodeClasses[i] = nodeClass;
        ++classBegin[nodeClass + 1];
    }
    for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
        classBegin[cls + 1] += classBegin[cls];
    }
    classNodes.resize(nodes.size());
    std::array<std::size_t, kCadenceClassCount> cursor{};
    std::copy_n(classBegin.begin(), kCadenceClassCount, cursor.begin());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        classNodes[cursor[nodeClasses[i]]++] = nodes[i];
    }

    const DispatchContextScope dispatchScope{m_dispatchingSystem, m_dispatchingClass, system};
    for (CadenceClassId cls = 0; cls < kCadenceClassCount; ++cls) {
        const std::size_t count = classBegin[cls + 1] - classBegin[cls];
        if ((enabledMask & (1u << cls)) == 0 || !cadenceClassDue(event, cls) ||
            (cls != kDefaultCadenceClass && count == 0)) {
            continue;
        }
        TimingClock::time_point t0;
        if (m_timingEnabled) {
            t0 = TimingClock::now();
        }
        const WalkReportScope walkScope;
        m_dispatchingClass = cls;
        executed.accumulatedTicks_ = m_classTicks[event][cls];
        executed.beginTick_();
        const std::uint64_t entityCount =
            tickNodes(executed, classNodes.data() + classBegin[cls], count);
        executed.endTick_();
        if (m_timingEnabled) {
            TimingAccum &acc =
                cls == kDefaultCadenceClass ? executed.timing_ : executed.classTiming_[cls - 1];
            recordTiming(acc, t0, entityCount, walkScope.report_, wholeNodeTick);
        }
    }
}

std::vector<ArchetypeNode *> SystemManager::queryMatchedNodes(const SystemRecord &system) {
    // A frame system's empty include archetype would match every node.
    if (system.relation_ == Relation::NONE && !system.frame_) {
        return IREntity::queryArchetypeNodesSimple(
            system.includeArchetype_,
            system.excludeArchetype_
        );
    }
    if (system.relation_ == Relation::CHILD_OF) {
        return IREntity::queryArchetypeNodesRelational(
            system.relation_,
            system.includeArchetype_,
            system.excludeArchetype_
        );
    }
    return {};
}

std::uint64_t SystemManager::tickNodes(
    const SystemRecord &system, ArchetypeNode *const *nodes, std::size_t count
) {
    std::uint64_t entityCount = 0;
    EntityId previousRelatedEntity = kNullEntity;
    const Concurrency concurrency = system.concurrency_;
    const int grainSize = system.grainSize_;

    for (std::size_t n = 0; n < count; ++n) {
        ArchetypeNode *node = nodes[n];
        if (m_timingEnabled) {
            entityCount += static_cast<std::uint64_t>(node->length_);
        }
        previousRelatedEntity = handleRelationTick(node, system, previousRelatedEntity);

        if (concurrency == Concurrency::PARALLEL_FOR &&
            static_cast<bool>(system.prepareRangedTick_) && node->length_ > grainSize &&
            g_jobManager != nullptr && IRJob::isMainThread()) {
            // Worker fan-out: split [0, length) into grainSize chunks
            // and run each on the pool. enkiTS' WaitforTask pumps the
            // main thread, so this blocks until every chunk finishes.
            //
            // the binder resolves all per-component vector refs
            // here on the main thread before any worker is spawned, so
            // `EntityManager::m_pureComponentTypes`-touching code (the
            // `getComponentType<>` hash lookup hidden inside
            // `getComponentData<>`) never runs concurrently from
            // workers. Workers only iterate captured refs.
            //
            // `isMainThread()` guards against nested dispatch:
            // when executeSystem is reached from a worker (multi-system
            // parallel group), IRJob::parallelFor would FATAL on its
            // own main-thread assert. validateAllPipelineGroups rejects
            // PARALLEL_FOR members in multi-system groups at boot, so
            // this path is unreachable in well-formed programs; the
            // guard is kept as a release-build safety net.
            // kept on raw parallelFor with the per-system
            // grainSize, NOT IRJob's auto-grain helper. grainSize here
            // is the system's *explicit* kGrainSize tuning knob (or
            // kDefaultGrainSize) — an author-chosen value, not the
            // re-derived chunk-planning boilerplate the helper folds
            // away — and the main-thread binder resolve above must stay
            // inline. Switching the grainSize-unset case to auto-grain
            // (so one huge node fans out across ~workers×2 tasks instead
            // of length/grain tasks) is a measurable per-system perf
            // change and therefore remains an explicit dispatch choice.
            auto rangedTick = system.prepareRangedTick_(node);
            IRJob::parallelFor(
                0,
                node->length_,
                grainSize,
                [&rangedTick](int rangeBegin, int rangeEnd) { rangedTick(rangeBegin, rangeEnd); }
            );
        } else {
            // SERIAL / MAIN_THREAD path, the small-node / no-pool
            // fallback for PARALLEL_FOR, and the nested-dispatch
            // fallback for worker-side executeSystem calls.
            // Row-iterating forms have prepareRangedTick_ only; batch
            // and dynamic forms have tick_ only.
            if (static_cast<bool>(system.prepareRangedTick_)) {
                auto rangedTick = system.prepareRangedTick_(node);
                rangedTick(0, node->length_);
            } else {
                system.tick_(node);
            }
        }
    }
    return entityCount;
}

EntityId SystemManager::handleRelationTick(
    ArchetypeNode *currentNode, const SystemRecord &system, EntityId previousRelatedEntity
) {
    EntityId relatedEntity = getRelatedEntityFromArchetype(currentNode->type_, system.relation_);
    if (relatedEntity != previousRelatedEntity && relatedEntity != kNullEntity) {
        system.relationTick_(getEntityRecord(relatedEntity));
    }
    return relatedEntity;
}

} // namespace IRSystem
