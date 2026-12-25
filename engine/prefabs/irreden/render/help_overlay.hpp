#ifndef IR_PREFAB_HELP_OVERLAY_H
#define IR_PREFAB_HELP_OVERLAY_H

// Adoption surface for the registry-driven command help overlay.
//
// A creation adopts the overlay with two calls — one in its pipeline setup,
// one in its command setup:
//
//   // initSystems(), at the point the overlay should draw — after
//   // TEXT_TO_TRIXEL (required, see `systems()` below), before the composite:
//   renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
//   renderPipeline.splice(renderPipeline.end(), IRPrefab::HelpOverlay::systems());
//   renderPipeline.push_back(IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>());
//
//   // initCommands():
//   IRPrefab::HelpOverlay::registerToggleCommand();   // F1 by default
//
// Content is whatever the creation actually registered: every
// `IRCommand::createCommand<NAME>(...)` records its display name and
// description automatically, so the camera-control bundle appears described
// with no per-creation wiring, and a demo's own keys appear as soon as they
// are registered through the named path.

#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/commands/command_toggle_help_overlay.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/help_overlay_state.hpp>
#include <irreden/render/prefab_system_probe.hpp>
#include <irreden/render/systems/system_help_overlay.hpp>

#include <cstddef>
#include <list>
#include <string>
#include <string_view>

namespace IRPrefab::HelpOverlay {

// Default toggle key. F1 is unbound across the engine and every in-tree
// creation, and Escape is CLOSE_WINDOW everywhere (`command_suite_camera.hpp`)
// so it is not available.
inline constexpr int kDefaultToggleButton = IRInput::kKeyButtonF1;

// Splice-ready RENDER-pipeline systems for the overlay.
//
// **Precondition: `TEXT_TO_TRIXEL` must already be in this creation's RENDER
// pipeline, ahead of where this list is spliced.** It clears the GUI canvas
// and owns the shared text GPU resources (`TextToTrixelProgram`,
// `GlyphDrawCommandBuffer`) that the overlay's `dispatchGuiText` reuses — the
// same ordering every `WIDGET_RENDER_*` system requires. A creation that has
// no GUI text yet adds one line before splicing:
//
//   renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
//   renderPipeline.splice(renderPipeline.end(), IRPrefab::HelpOverlay::systems());
//
// This deliberately does NOT auto-detect and prepend `TEXT_TO_TRIXEL`: no
// available probe answers the question that matters. Both are sound about
// *existence*: `getNamedResourceOrNull` reports a missing name as null, and
// `IRSystem::findSystem` reports an unregistered system as the
// unreachable `kNullSystemId`, but `systems` runs while the
// adopter is still assembling its RENDER pipeline. A negative answer there
// cannot distinguish "this creation has no text stage" from "its text stage is
// about to be spliced in", and a positive answer says nothing about ORDER,
// which is the actual precondition. Registering `TEXT_TO_TRIXEL` twice
// re-creates its named GPU resources, so a wrong guess is fatal — an explicit
// precondition is cheaper than a probe that cannot see the pipeline being built
// around it. The list form is kept (rather than returning the bare id) so the
// overlay can grow a second system without touching any adopter.
//
// A mis-ordered adopter draws nothing rather than crashing: `dispatchGuiText`
// probes with `getNamedResourceOrNull` and no-ops when the text stage is
// absent.
inline std::list<IRSystem::SystemId> systems() {
    return {IRSystem::System<IRSystem::HELP_OVERLAY>::create()};
}

// Binds the overlay toggle to @p button (F1 by default), mirroring the shape
// of `IRPrefab::Camera::registerStandardKeyboardCommands()`. The binding
// registers through the named path, so the overlay lists its own toggle key —
// it is self-documenting once open.
inline IRCommand::CommandId registerToggleCommand(int button = kDefaultToggleButton) {
    return Overlay::registerToggleCommand<IRCommand::TOGGLE_HELP_OVERLAY>(button);
}

// --- Headless-test introspection -------------------------------------------
//
// The observables a GUI test needs to prove the overlay actually fired, rather
// than merely believing itself visible: the text it built, how many glyph
// commands it batched on the last frame, and where on the GUI canvas the panel
// and its lines landed. All resolve the running system through
// `detail::systemOrNull` (`prefab_system_probe.hpp`, which owns the sentinel
// contract) and degrade to empty / 0 when it isn't registered. Intended for
// `IRPrefab::GuiTest::predicate` bodies and diagnostics.
inline const IRSystem::System<IRSystem::HELP_OVERLAY> *systemOrNull() {
    return IRPrefab::detail::systemOrNull<IRSystem::HELP_OVERLAY>();
}

// The overlay text as last built from the command registry. Empty when the
// overlay has never been opened (the build is lazy) or the system is absent.
inline std::string builtText() {
    const auto *system = systemOrNull();
    return system == nullptr ? std::string{} : system->layout_.text_ + system->secondColumn_.text_;
}

inline std::string aboutText() {
    const auto *system = systemOrNull();
    return system == nullptr ? std::string{} : system->aboutText_;
}

inline LineRange sectionLineRange(Section section) {
    const auto *system = systemOrNull();
    return system == nullptr ? kEmptyLineRange
                             : system->sectionRanges_[static_cast<std::size_t>(section)];
}

// Glyph draw commands batched on the most recent frame; 0 while hidden.
inline int lastGlyphCommandCount() {
    const auto *system = systemOrNull();
    return system == nullptr ? 0 : system->lastGlyphCommandCount_;
}

// Native glyph instances queued on the most recent frame; 0 for a lattice
// theme or while hidden.
inline int lastNativeInstanceCount() {
    const auto *system = systemOrNull();
    return system == nullptr ? 0 : system->lastNativeInstanceCount_;
}

using GuiRect = IRPrefab::GuiRect;

inline int firstCommandLine() {
    const auto *system = systemOrNull();
    return system == nullptr ? -1 : system->firstCommandLine_;
}

// The background panel as last painted. Zero-sized when the overlay has never
// been drawn or the system is absent.
inline GuiRect panelRect() {
    const auto *system = systemOrNull();
    return system == nullptr ? GuiRect{} : GuiRect{system->panelPos_, system->panelSize_};
}

// The glyph box of line @p line of `builtText()`: where that line's text
// lands on the GUI canvas. Zero-sized when the line is absent or blank.
inline GuiRect textLineRect(int line) {
    const auto *system = systemOrNull();
    if (system == nullptr || system->canvas_ == nullptr || line < 0) {
        return {};
    }
    const bool second = line >= system->layout_.lineCount_;
    if (second)
        line -= system->layout_.lineCount_;
    const auto &column = second ? system->secondColumn_ : system->layout_;
    if (line >= column.lineCount_)
        return {};
    const std::string &text = column.text_;
    std::size_t lineStart = 0;
    for (int i = 0; i < line; ++i) {
        const std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string::npos) {
            return {};
        }
        lineStart = lineEnd + 1;
    }
    const std::size_t lineEnd = text.find('\n', lineStart);
    if (lineEnd == std::string::npos || lineEnd == lineStart) {
        return {};
    }
    const bool title = !second && line == system->titleLine_;
    const IRPrefab::Text::TextSpec &spec = title ? system->titleSpec_ : system->textSpec_;
    const IRMath::ivec2 requestedOrigin =
        IRSystem::kHelpOverlayPadding + IRMath::ivec2(second ? system->secondColumnOffset_ : 0, 0);
    const IRMath::ivec2 textOrigin =
        IRPrefab::Text::isNative(spec)
            ? requestedOrigin
            : IRRender::parityAlignedPosition(requestedOrigin, system->canvas_->size_);
    return GuiRect{
        textOrigin +
            IRMath::ivec2(0, bodyRowOffset(line, IRPrefab::Text::lineHeight(system->textSpec_))),
        IRPrefab::Text::measure(std::string_view(text).substr(lineStart, lineEnd - lineStart), spec)
            .size_
    };
}

} // namespace IRPrefab::HelpOverlay

#endif /* IR_PREFAB_HELP_OVERLAY_H */
