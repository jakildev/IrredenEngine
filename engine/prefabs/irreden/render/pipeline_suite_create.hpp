#ifndef PIPELINE_SUITE_CREATE_H
#define PIPELINE_SUITE_CREATE_H

// Creates a suite's default-on rows in table order. Shared by the creating
// headers; a caller of a suite includes that suite's header, not this one.
//
// Each row is a compile-time `if constexpr`, so a default-off row never
// instantiates its `System<N>::create()` and its header stays out of scope.

#include <irreden/ir_system.hpp>
#include <irreden/render/pipeline_suite_registry.hpp>

#include <cstddef>
#include <iterator>
#include <list>
#include <utility>

namespace IRPrefab::Pipeline::detail {

template <const auto &Table, std::size_t Row>
void appendIfDefaultOn(std::list<IRSystem::SystemId> &ids) {
    if constexpr (Table[Row].defaultOn_) {
        ids.push_back(IRSystem::createSystem<Table[Row].name_>());
    }
}

template <const auto &Table, std::size_t... Rows>
std::list<IRSystem::SystemId> createDefaultOn(std::index_sequence<Rows...>) {
    std::list<IRSystem::SystemId> ids;
    (appendIfDefaultOn<Table, Rows>(ids), ...);
    return ids;
}

template <const auto &Table> std::list<IRSystem::SystemId> createDefaultOn() {
    return createDefaultOn<Table>(std::make_index_sequence<std::size(Table)>{});
}

} // namespace IRPrefab::Pipeline::detail

#endif /* PIPELINE_SUITE_CREATE_H */
