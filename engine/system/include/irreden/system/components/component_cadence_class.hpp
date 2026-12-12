#ifndef COMPONENT_CADENCE_CLASS_H
#define COMPONENT_CADENCE_CLASS_H

#include <irreden/system/ir_system_types.hpp>

// The cadence class tags live in the system layer because the scheduler
// dispatches a classed system once per class and has to name them
// (docs/design/cadence-classes.md).

namespace IRComponents {

/// Puts a row in cadence class `N`. A row with no class tag is in class 0, as
/// is a row carrying `C_CadenceClass<0>`. A row carries at most one tag; a
/// classed dispatch asserts on a row carrying two.
template <IRSystem::CadenceClassId N> struct C_CadenceClass {
    static_assert(N < IRSystem::kCadenceClassCount, "cadence class out of range");
};

} // namespace IRComponents

#endif /* COMPONENT_CADENCE_CLASS_H */
