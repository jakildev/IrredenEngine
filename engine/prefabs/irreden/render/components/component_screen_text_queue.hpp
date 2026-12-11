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

struct C_ScreenTextQueue {
    std::vector<ScreenTextInstance> instances_;
    std::vector<IRPrefab::GuiRect> runBounds_;
    std::vector<IRRender::GlyphDrawCommand> latticeCommands_;
    IRMath::vec2 canvasOriginPx_{};
    IRMath::vec2 texelScreenPx_{1.0f};
    IRMath::ivec2 canvasSize_{};
    // Instances the last SCREEN_TEXT tick drew.
    std::size_t drawnInstances_ = 0;
    // The most instances and runs any frame has queued.
    std::size_t peakInstances_ = 0;
    std::size_t peakRuns_ = 0;
    bool nativeEnabled_ = false;
    bool warnedFallback_ = false;
};

} // namespace IRComponents

#endif /* COMPONENT_SCREEN_TEXT_QUEUE_H */
