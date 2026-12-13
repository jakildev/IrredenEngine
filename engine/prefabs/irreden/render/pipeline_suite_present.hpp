#ifndef PIPELINE_SUITE_PRESENT_H
#define PIPELINE_SUITE_PRESENT_H

// `IRPrefab::Pipeline::present()`: the RENDER present tail from `kPresent`.

#include <irreden/render/pipeline_suite_create.hpp>

#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>

#include <list>

namespace IRPrefab::Pipeline {

/// Creates `kPresent`'s stages that @p options selects (by default
/// `TRIXEL_TO_FRAMEBUFFER`, `FRAMEBUFFER_TO_SCREEN`, `GUI_CANVAS_TO_SCREEN`) in
/// table order and returns them in that order, for the caller to splice into
/// its RENDER list. Call it where the stages belong in create order: each
/// stage is created here.
inline std::list<IRSystem::SystemId> present(const StageOptions &options = {}) {
    return detail::createSuite<kPresent>(options);
}

} // namespace IRPrefab::Pipeline

#endif /* PIPELINE_SUITE_PRESENT_H */
