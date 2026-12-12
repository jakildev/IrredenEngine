#include <irreden/ir_system.hpp>

#include <algorithm>
#include <iterator>
#include <list>

namespace IRSystem {

SystemManager *g_systemManager = nullptr;

SystemManager &getSystemManager() {
    return *g_systemManager;
}

void registerPipeline(IRTime::Events event, std::list<SystemId> pipeline) {
    getSystemManager().registerPipeline(event, pipeline);
}

void registerPipelineGroups(IRTime::Events event, std::vector<std::vector<SystemId>> groups) {
    getSystemManager().registerPipelineGroups(event, std::move(groups));
}

void appendToPipeline(IRTime::Events event, SystemId system) {
    getSystemManager().appendToPipeline(event, system);
}

void insertIntoPipelineBefore(IRTime::Events event, SystemId system, SystemId anchor) {
    getSystemManager().insertIntoPipelineBefore(event, system, anchor);
}

void insertIntoPipelineAfter(IRTime::Events event, SystemId system, SystemId anchor) {
    getSystemManager().insertIntoPipelineAfter(event, system, anchor);
}

namespace {

std::list<SystemId>::iterator findAnchor(std::list<SystemId> &list, SystemName anchor) {
    const SystemId anchorId = findSystem(anchor);
    IR_ASSERT(
        anchorId != kNullSystemId,
        "insertBefore / insertAfter: anchor SystemName {} is not registered",
        static_cast<int>(anchor)
    );
    const auto it = std::find(list.begin(), list.end(), anchorId);
    IR_ASSERT(
        it != list.end(),
        "insertBefore / insertAfter: anchor '{}' is not in the list",
        getSystemManager().getSystemName(anchorId)
    );
    return it;
}

} // namespace

void insertBefore(std::list<SystemId> &list, SystemName anchor, SystemId system) {
    list.insert(findAnchor(list, anchor), system);
}

void insertAfter(std::list<SystemId> &list, SystemName anchor, SystemId system) {
    list.insert(std::next(findAnchor(list, anchor)), system);
}

void validateAllPipelineGroups() {
    getSystemManager().validateAllPipelineGroups();
}

void clearPipeline(IRTime::Events event) {
    getSystemManager().clearPipeline(event);
}

void executePipeline(IRTime::Events event) {
    getSystemManager().executePipeline(event);
}
} // namespace IRSystem