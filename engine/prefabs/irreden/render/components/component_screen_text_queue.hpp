#ifndef COMPONENT_SCREEN_TEXT_QUEUE_H
#define COMPONENT_SCREEN_TEXT_QUEUE_H

#include <irreden/ir_math.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/ir_render_types.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace IRComponents {

enum class ScreenTextKind : std::uint32_t { GLYPH, COVER };

struct ScreenTextInstance {
    IRMath::ivec2 origin_{};
    IRMath::ivec2 size_{};
    IRMath::ivec2 atlasOrigin_{};
    IRMath::ivec2 atlasSize_{};
    std::uint32_t color_ = 0;
    ScreenTextKind kind_ = ScreenTextKind::GLYPH;
    std::uint32_t scale_ = 1;
    std::uint32_t page_ = 0;
};
static_assert(
    sizeof(ScreenTextInstance) == 48, "Screen text instance layout must match GLSL and Metal"
);

// `instances_` and `runBounds_` never grow while a frame is queued: what does
// not fit the reserve `IRPrefab::Text::resetScreenQueue` made at the frame
// boundary is counted in the demand fields and dropped.
struct C_ScreenTextQueue {
    std::vector<ScreenTextInstance> instances_;
    std::vector<IRPrefab::GuiRect> runBounds_;
    // Holds every cover queued this frame.
    IRPrefab::GuiRect coverBounds_{};
    std::vector<IRRender::GlyphDrawCommand> latticeCommands_;
    // Where GUI texel (0, 0) lands and how many target pixels one texel spans:
    // device pixels on the screen route, main-framebuffer pixels on the
    // framebuffer route.
    IRMath::vec2 canvasOriginPx_{};
    IRMath::vec2 texelScreenPx_{1.0f};
    IRMath::ivec2 canvasSize_{};
    // Target pixels per style pixel this frame, latched at the frame boundary
    // by `IRPrefab::Text::latchRoute`.
    int textScale_ = 1;
    // Instances the last native text pass drew.
    std::size_t drawnInstances_ = 0;
    // Instances and runs this frame asked to queue, dropped and erased ones
    // included: never below the room the frame needs.
    std::size_t demandInstances_ = 0;
    std::size_t demandRuns_ = 0;
    // Instances lost for want of room; an erased instance is not one.
    std::size_t droppedInstances_ = 0;
    // The largest demand of any frame.
    std::size_t peakInstances_ = 0;
    std::size_t peakRuns_ = 0;
    // Native text is drawn this frame; by SCREEN_TEXT_TO_FRAMEBUFFER into the
    // main framebuffer when `drawsToFramebuffer_`, else by SCREEN_TEXT.
    bool nativeEnabled_ = false;
    bool drawsToFramebuffer_ = false;
    bool warnedFallback_ = false;
};

} // namespace IRComponents

#endif /* COMPONENT_SCREEN_TEXT_QUEUE_H */
