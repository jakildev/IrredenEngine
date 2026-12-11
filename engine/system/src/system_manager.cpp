#include <irreden/ir_system.hpp>
#include <irreden/system/system_manager.hpp>

#include <irreden/common/components/component_name.hpp>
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
} // namespace

void SystemManager::reportRowsWalked(std::uint64_t rows) {
    if (t_walkReport != nullptr) {
        t_walkReport->rows_ += rows;
        t_walkReport->reported_ = true;
    }
}

SystemManager::SystemManager()
    : m_nextSystemId{0} {
    g_systemManager = this;
    IRE_LOG_INFO("Created SystemManager");
}

SystemManager::~SystemManager() {
    if (g_systemManager == this) {
        g_systemManager = nullptr;
    }
}

void SystemManager::resetTimingStats() {
    for (auto &acc : m_timingAccum) {
        acc = TimingAccum{};
    }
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
    const IREntity::StaticGuard writeGuard = detail::writeGuardOf(writes);
    m_systemNames.emplace_back(C_Name{std::move(name)});
    SystemId newSystemId = m_nextSystemId++;

    m_beginTicks.emplace_back(C_SystemEvent<BEGIN_TICK>{[]() {}});
    m_ticks.emplace_back(
        C_SystemEvent<TICK>{
            std::move(body),
            std::move(includeArchetype),
            std::move(excludeArchetype),
        }
    );
    m_endTicks.emplace_back(C_SystemEvent<END_TICK>{[]() {}});
    m_relationTicks.emplace_back(C_SystemEvent<RELATION_TICK>{[](EntityRecord) {}});

    m_relations.emplace_back(C_SystemRelation{Relation::NONE});
    m_systemParams.emplace_back(nullptr);
    m_timingAccum.emplace_back();
    // Dynamic systems are PARALLEL_FOR-ineligible (the body is
    // opaque to row-level chunking — `m_ticks[…].prepareRangedTick_` is
    // never populated). They still accept SERIAL / MAIN_THREAD so the
    // Lua surface can tag EVAL systems as MAIN_THREAD to opt them out of
    // pipeline-group parallelism (the sol2 / LuaJIT GC singletons are
    // not thread-safe). PARALLEL_FOR is normalized to MAIN_THREAD by the
    // Lua-side `IRSystem.registerSystem` shim before reaching here; the
    // assert is a defence in depth for any future direct C++ caller.
    IR_ASSERT(
        concurrency != Concurrency::PARALLEL_FOR,
        "createSystemDynamic: PARALLEL_FOR not supported for runtime-typed "
        "systems (no row-level ranged tick). Use SERIAL or MAIN_THREAD."
    );
    m_concurrency.emplace_back(concurrency);
    m_grainSize.emplace_back(kDefaultGrainSize);
    m_systemAccess.emplace_back();
    emplaceCadenceState(cadence, offset);
    emplaceStaticPolicy(newSystemId, writeGuard, false);
    return newSystemId;
}

SystemId SystemManager::createFrameSystem(
    std::string name, std::function<void()> beginTick, std::function<void()> endTick
) {
    m_systemNames.emplace_back(C_Name{std::move(name)});
    SystemId newSystemId = m_nextSystemId++;

    m_beginTicks.emplace_back(
        C_SystemEvent<BEGIN_TICK>{beginTick ? std::move(beginTick) : std::function<void()>{[]() {}}}
    );
    C_SystemEvent<TICK> &tick = m_ticks.emplace_back();
    tick.frame_ = true;
    m_endTicks.emplace_back(
        C_SystemEvent<END_TICK>{endTick ? std::move(endTick) : std::function<void()>{[]() {}}}
    );
    m_relationTicks.emplace_back(C_SystemEvent<RELATION_TICK>{[](EntityRecord) {}});

    m_relations.emplace_back(C_SystemRelation{Relation::NONE});
    m_systemParams.emplace_back(nullptr);
    m_timingAccum.emplace_back();
    m_concurrency.emplace_back(Concurrency::MAIN_THREAD);
    m_grainSize.emplace_back(kDefaultGrainSize);
    SystemAccess access{};
    access.mainThreadOnly_ = true;
    m_systemAccess.emplace_back(access);
    emplaceCadenceState(1, 0);
    emplaceStaticPolicy(newSystemId, IREntity::StaticGuard::NONE, false);
    return newSystemId;
}

// Static-resident matching policy and rounds -----------------------------

void SystemManager::emplaceStaticPolicy(
    SystemId system, IREntity::StaticGuard writeGuard, bool gatesSettled
) {
    m_writeGuard.emplace_back(writeGuard);
    m_gatesSettled.emplace_back(gatesSettled ? 1 : 0);
    IR_ASSERT(
        !detail::derivingWritesPoseInput(
            m_ticks[system].declaredExcludeArchetype_,
            writeGuard,
            gatesSettled
        ),
        "System '{}' is a deriving system (it excludes C_Settled or carries GatesSettled) "
        "and declares a write to a pose input (C_LocalTransform or C_Modifiers). A pose "
        "writer never matches a static entity, so it could not derive the rows it claims. "
        "Declare the input const.",
        m_systemNames[system].name_
    );
    C_SystemEvent<TICK> &tick = m_ticks[system];
    tick.excludeArchetype_ = detail::applyStaticExclusion(
        tick.declaredExcludeArchetype_,
        writeGuard,
        detail::isDeriving(tick.declaredExcludeArchetype_, gatesSettled)
    );
}

void SystemManager::rebuildEffectiveExclude(SystemId system) {
    C_SystemEvent<TICK> &tick = m_ticks[system];
    tick.excludeArchetype_ = detail::applyStaticExclusion(
        tick.declaredExcludeArchetype_,
        m_writeGuard[system],
        detail::isDeriving(tick.declaredExcludeArchetype_, m_gatesSettled[system] != 0)
    );
    abandonRound();
}

bool SystemManager::isDerivingSystem(SystemId system) const {
    return system < m_ticks.size() && detail::isDeriving(
                                          m_ticks[system].declaredExcludeArchetype_,
                                          m_gatesSettled[system] != 0
                                      );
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

void SystemManager::emplaceCadenceState(std::uint32_t cadence, std::uint32_t offset) {
    const std::uint32_t normCadence = cadence == 0 ? 1u : cadence;
    m_cadence.emplace_back(normCadence);
    m_cadenceOffset.emplace_back(normCadence <= 1 ? 0u : offset % normCadence);
    // Seeded to 0 here; stampCadenceJoin re-seeds to the join tick (+offset)
    // when the system is listed in a pipeline. A system never listed in any
    // pipeline is unreachable by executePipeline, so the 0 seed is inert.
    m_lastRunTick.emplace_back(0);
    m_accumulatedTicks.emplace_back(0);
    // Placeholder until stampCadenceJoin records the system's real pipeline
    // event; a system never listed in any pipeline is unreachable by
    // executePipeline, so the placeholder is inert.
    m_cadenceEvent.emplace_back(IRTime::UPDATE);
}

bool SystemManager::pollCadenceDue(SystemId system, std::uint64_t now) {
    if (system >= m_cadence.size()) {
        return true; // no cadence state recorded — always run (defensive).
    }
    const std::uint32_t cadence = m_cadence[system];
    // Additive comparison (`now >= lastRun + cadence`), NOT `now - lastRun >=
    // cadence`: a nonzero offset seeds `lastRun > now` on the first few ticks,
    // where the unsigned subtraction would underflow and read as "hugely due".
    // Applies uniformly at cadence 1 too — no special-case short-circuit: for
    // an un-offset cadence-1 system `lastRun == now - 1`, so the check is
    // false and it fires every tick, same as before this held only for
    // cadence > 1.
    if (now < m_lastRunTick[system] + cadence) {
        return false; // off-cadence — skip the whole dispatch.
    }
    // Due: `now >= lastRun` holds here, so the subtraction is safe.
    m_accumulatedTicks[system] = now - m_lastRunTick[system];
    m_lastRunTick[system] = now;
    return true;
}

bool SystemManager::isInPipeline(IRTime::Events event, SystemId system) const {
    const auto it = m_systemPipelineGroups.find(event);
    return it != m_systemPipelineGroups.end() && pipelineGroupsContain(it->second, system);
}

bool SystemManager::isStillLiveInPriorPipeline(IRTime::Events priorEvent, SystemId system) const {
    return isInPipeline(priorEvent, system);
}

void SystemManager::stampCadenceJoin(IRTime::Events event, SystemId system) {
    if (system >= m_lastRunTick.size()) {
        return;
    }
    if (m_cadenceEvent[system] != event) {
        // Re-joining to a different event is fine on its own (e.g. a scene
        // transition re-purposes the SystemId after clearing its old
        // pipeline, or this is the system's first-ever join to an event
        // other than the inert UPDATE placeholder) — only assert if the
        // system is STILL listed in the old event's pipeline, i.e. it would
        // be live in two pipelines at once and thrash m_lastRunTick between
        // two counters that advance at different rates. A never-joined system isn't
        // listed in any pipeline yet, so isStillLiveInPriorPipeline is false
        // and this never false-fires on a genuine first join.
        IR_ASSERT(
            !isStillLiveInPriorPipeline(m_cadenceEvent[system], system),
            "stampCadenceJoin: system '{}' is still registered in its prior event's pipeline "
            "and is now being joined to a different event — listing the same system in two "
            "pipelines simultaneously thrashes its cadence clock between two counters that "
            "advance at different rates. Remove it from the old pipeline first.",
            getSystemName(system)
        );
    }
    m_cadenceEvent[system] = event; // bind the runtime re-phase clock to this event.
    const std::uint64_t now = m_eventTickCounts[event];
    const std::uint32_t offset = system < m_cadenceOffset.size() ? m_cadenceOffset[system] : 0u;
    // Seed `lastRun = now + offset`. The additive due check then first fires
    // at `now + offset + cadence`, so siblings with distinct offsets stagger
    // across consecutive ticks; the first accumulated delta is exactly the
    // cadence regardless of offset.
    m_lastRunTick[system] = now + offset;
    m_accumulatedTicks[system] = 0;
}

void SystemManager::setSystemCadence(SystemId system, std::uint32_t cadence) {
    if (system >= m_cadence.size()) {
        return;
    }
    const std::uint32_t normCadence = cadence == 0 ? 1u : cadence;
    m_cadence[system] = normCadence;
    // Keep the stored offset in range if the cadence shrank below it. No
    // re-seed of lastRunTick: the additive due check re-phases from the last
    // run automatically on the next tick (a shorter cadence fires sooner).
    if (m_cadenceOffset[system] >= normCadence) {
        m_cadenceOffset[system] = normCadence <= 1 ? 0u : m_cadenceOffset[system] % normCadence;
    }
}

void SystemManager::setSystemCadenceOffset(SystemId system, std::uint32_t offset) {
    if (system >= m_cadenceOffset.size()) {
        return;
    }
    const std::uint32_t cadence = m_cadence[system];
    const std::uint32_t normOffset = cadence <= 1 ? 0u : offset % cadence;
    m_cadenceOffset[system] = normOffset;
    // Re-phase against the system's OWN event clock (bound at pipeline-join
    // by stampCadenceJoin), not some other event's counter — events advance
    // at different rates (e.g. RENDER is uncapped, UPDATE is fixed-step), so
    // seeding from a foreign clock can put `lastRun` far ahead of this
    // system's `now` and silently stall it until its own counter catches up.
    // Mirrors the stamp-time seed: next fire lands at now + offset + cadence.
    m_lastRunTick[system] = m_eventTickCounts[m_cadenceEvent[system]] + normOffset;
    m_accumulatedTicks[system] = 0;
}

void SystemManager::replaceSystemBody(SystemId system, std::function<void(ArchetypeNode *)> body) {
    IR_ASSERT(
        system < m_nextSystemId,
        "replaceSystemBody: SystemId {} out of range (have {} systems)",
        system,
        m_nextSystemId
    );
    IR_ASSERT(static_cast<bool>(body), "replaceSystemBody: body must be a non-empty std::function");
    IR_ASSERT(
        !m_ticks[system].frame_,
        "replaceSystemBody: '{}' is a frame system and matches no archetype node",
        m_systemNames[system].name_
    );
    IR_ASSERT(
        !static_cast<bool>(m_ticks[system].prepareRangedTick_),
        "replaceSystemBody: row-iterating systems use prepareRangedTick_, not functionTick_"
    );
    m_ticks[system].functionTick_ = std::move(body);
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
                if (mid < m_concurrency.size() && m_concurrency[mid] == Concurrency::PARALLEL_FOR) {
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
            if (pollCadenceDue(id, now)) {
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
            // worker lambda: pollCadenceDue writes m_accumulatedTicks /
            // m_lastRunTick, and those must be resolved before any worker
            // (or a tick body) reads them. m_dueScratch is main-thread-
            // owned and read-only during the fan-out.
            m_dueScratch.clear();
            for (SystemId id : group) {
                if (pollCadenceDue(id, now)) {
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

void SystemManager::executeSystem(SystemId system) {
    // Reachable from a worker thread when called inside a multi-system
    // parallel group dispatch (executePipeline's IRJob::parallelFor
    // body). The CPU profile block and the per-system Clock::now()
    // pair are thread-safe (easy_profiler partitions per-thread; the
    // m_timingAccum write is per-SystemId and only one worker handles
    // any given SystemId per group), so the only mutations that need
    // a thread context are the observer fires (moved to executePipeline)
    // and the nested IRJob::parallelFor below (guarded).
    IR_PROFILE_BLOCK(m_systemNames[system].name_.c_str(), IR_PROFILER_COLOR_SYSTEMS);

    using Clock = std::chrono::steady_clock;
    Clock::time_point t0;
    if (m_timingEnabled) {
        t0 = Clock::now();
    }

    const WalkReportScope walkScope;
    const WalkReport &walkReport = walkScope.report_;

    m_beginTicks[system].functionBeginTick_();
    std::vector<ArchetypeNode *> nodes;
    // A frame system's empty include archetype would match every node.
    if (m_relations[system].relation_ == Relation::NONE && !m_ticks[system].frame_) {
        nodes = IREntity::queryArchetypeNodesSimple(
            m_ticks[system].archetype_,
            m_ticks[system].excludeArchetype_
        );
    }
    if (m_relations[system].relation_ == Relation::CHILD_OF) {
        nodes = IREntity::queryArchetypeNodesRelational(
            m_relations[system].relation_,
            m_ticks[system].archetype_,
            m_ticks[system].excludeArchetype_
        );
    }

    uint64_t entityCount = 0;
    EntityId previousRelatedEntity = kNullEntity;
    const Concurrency concurrency =
        system < m_concurrency.size() ? m_concurrency[system] : Concurrency::SERIAL;
    const int grainSize = (system < m_grainSize.size() && m_grainSize[system] > 0)
                              ? m_grainSize[system]
                              : kDefaultGrainSize;
    const auto &tickEvent = m_ticks[system];

    for (auto node : nodes) {
        if (m_timingEnabled) {
            entityCount += static_cast<uint64_t>(node->length_);
        }
        previousRelatedEntity = handleRelationTick(node, system, previousRelatedEntity);

        if (concurrency == Concurrency::PARALLEL_FOR &&
            static_cast<bool>(tickEvent.prepareRangedTick_) && node->length_ > grainSize &&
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
            auto rangedTick = tickEvent.prepareRangedTick_(node);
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
            // and dynamic forms have functionTick_ only.
            if (static_cast<bool>(tickEvent.prepareRangedTick_)) {
                auto rangedTick = tickEvent.prepareRangedTick_(node);
                rangedTick(0, node->length_);
            } else {
                tickEvent.functionTick_(node);
            }
        }
    }
    m_endTicks[system].functionEndTick_();

    if (m_timingEnabled) {
        auto elapsed = Clock::now() - t0;
        uint64_t ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()
        );
        auto &acc = m_timingAccum[system];
        acc.totalNs_ += ns;
        if (ns < acc.minNs_)
            acc.minNs_ = ns;
        if (ns > acc.maxNs_)
            acc.maxNs_ = ns;
        acc.callCount_++;
        acc.totalEntityCount_ += entityCount;
        const bool wholeNodeTick = !static_cast<bool>(tickEvent.prepareRangedTick_);
        acc.totalWalkedCount_ +=
            wholeNodeTick && walkReport.reported_ ? walkReport.rows_ : entityCount;
    }

    // Observer fires moved to executePipeline (singleton groups
    // only) — they need a main-thread context that executeSystem can
    // no longer guarantee. structural-changes flush also runs there,
    // per-group rather than per-system.
}

EntityId SystemManager::handleRelationTick(
    ArchetypeNode *currentNode, SystemId currentSystem, EntityId previousRelatedEntity
) {
    EntityId relatedEntity =
        getRelatedEntityFromArchetype(currentNode->type_, m_relations[currentSystem].relation_);
    if (relatedEntity != previousRelatedEntity && relatedEntity != kNullEntity) {
        m_relationTicks[currentSystem].functionRelationTick_(getEntityRecord(relatedEntity));
    }
    return relatedEntity;
}

} // namespace IRSystem
