#ifndef PIPELINE_SUITE_CREATE_H
#define PIPELINE_SUITE_CREATE_H

// Options for the creating suites and the shared walk that creates a suite's
// stages. A caller of a suite includes that suite's header, not this one.
//
// Each row is a compile-time `if constexpr`, so a default-off row never
// instantiates its `System<N>::create()` and its header stays out of scope: an
// optional stage is created through the factory its caller's `stage<N>()`
// instantiated.

#include <irreden/ir_profile.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/pipeline_suite_registry.hpp>
#include <irreden/render/startup.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <list>
#include <span>
#include <utility>
#include <vector>

namespace IRPrefab::Pipeline {

/// An optional stage and the factory that creates it.
struct Stage {
    IRSystem::SystemName name_;
    IRSystem::SystemId (*create_)();
};

/// Instantiated by the caller, which therefore includes `System<N>`'s header;
/// the suite only calls the factory, at the stage's table row.
template <IRSystem::SystemName N> Stage stage() {
    return {N, [] { return IRSystem::createSystem<N>(); }};
}

/// `with_` adds default-off rows; `omit_` drops default-on rows. Every name
/// must be a row of the suite's table.
struct StageOptions {
    std::vector<Stage> with_;
    std::vector<IRSystem::SystemName> omit_;
};

/// The stage names @p options selects from @p table, in table order. Pure: it
/// creates nothing. Asserts on a name outside the table and on an omitted
/// provider of @p edges whose consumer remains.
inline std::vector<IRSystem::SystemName> resolve(
    std::span<const StageRow> table,
    const StageOptions &options,
    std::span<const CreateEdge> edges = kCreateEdges
) {
    for (const Stage &added : options.with_) {
        IR_ASSERT(
            rowIndex(table, added.name_) < table.size(),
            "StageOptions::with_ names SystemName {}, which is not a row of this suite",
            static_cast<int>(added.name_)
        );
    }
    for (IRSystem::SystemName omitted : options.omit_) {
        IR_ASSERT(
            rowIndex(table, omitted) < table.size(),
            "StageOptions::omit_ names SystemName {}, which is not a row of this suite",
            static_cast<int>(omitted)
        );
    }

    const auto selected = [&](const StageRow &row) {
        const auto named = [&row](IRSystem::SystemName name) { return name == row.name_; };
        if (row.defaultOn_) {
            return std::none_of(options.omit_.begin(), options.omit_.end(), named);
        }
        return std::any_of(options.with_.begin(), options.with_.end(), [&](const Stage &added) {
            return named(added.name_);
        });
    };

    std::vector<IRSystem::SystemName> names;
    for (const StageRow &row : table) {
        if (selected(row)) {
            names.push_back(row.name_);
        }
    }

    [[maybe_unused]] const auto resolved = [&names](IRSystem::SystemName name) {
        return std::find(names.begin(), names.end(), name) != names.end();
    };
    for (const CreateEdge &edge : edges) {
        IR_ASSERT(
            rowIndex(table, edge.provider_) == table.size() || resolved(edge.provider_) ||
                !resolved(edge.consumer_),
            "SystemName {} is omitted but SystemName {} remains, and its create() looks up "
            "a resource the omitted stage creates",
            static_cast<int>(edge.provider_),
            static_cast<int>(edge.consumer_)
        );
    }
    return names;
}

namespace detail {

template <const auto &Table, std::size_t Row>
void appendIfResolved(
    std::list<IRSystem::SystemId> &ids,
    const std::vector<IRSystem::SystemName> &names,
    const StageOptions &options
) {
    constexpr IRSystem::SystemName kName = Table[Row].name_;
    if (std::find(names.begin(), names.end(), kName) == names.end()) {
        return;
    }
    if constexpr (
        std::data(Table) == std::data(kWorldRender) || std::data(Table) == std::data(kUnlitWorld) ||
        std::data(Table) == std::data(kPresent)
    ) {
        if (auto *startup = IRRender::detail::Startup::active()) {
            startup->pipeline(std::data(Table) == std::data(kPresent), ids.size(), names.size());
        }
    }
    if constexpr (Table[Row].defaultOn_) {
        ids.push_back(IRSystem::createSystem<kName>());
    } else {
        const auto added =
            std::find_if(options.with_.begin(), options.with_.end(), [](const Stage &candidate) {
                return candidate.name_ == kName;
            });
        ids.push_back(added->create_());
    }
}

template <const auto &Table, std::size_t... Rows>
std::list<IRSystem::SystemId>
createSuite(const StageOptions &options, std::index_sequence<Rows...>) {
    const std::vector<IRSystem::SystemName> names = resolve(Table, options);
    std::list<IRSystem::SystemId> ids;
    (appendIfResolved<Table, Rows>(ids, names, options), ...);
    return ids;
}

/// Creates @p Table's stages that `resolve()` selects, in table order.
template <const auto &Table>
std::list<IRSystem::SystemId> createSuite(const StageOptions &options) {
    return createSuite<Table>(options, std::make_index_sequence<std::size(Table)>{});
}

} // namespace detail

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_CREATE_H */
