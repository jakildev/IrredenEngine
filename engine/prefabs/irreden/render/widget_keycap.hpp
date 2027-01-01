#ifndef WIDGET_KEYCAP_H
#define WIDGET_KEYCAP_H

#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/gui_rect.hpp>

namespace IRPrefab::Widget {

// The lattice SMALL set; a widget system passes its resolved theme spec
// through `keycapTextSpec` instead.
inline Text::TextSpec keycapTextSpec() {
    return {IRRender::TextSize::SMALL, 1, 0};
}

// The theme's spec when it draws natively, else the SMALL set.
inline Text::TextSpec keycapTextSpec(const Text::TextSpec &themeText) {
    if (Text::isNative(themeText)) {
        return themeText;
    }
    Text::TextSpec spec = keycapTextSpec();
    spec.native_ = themeText.native_;
    return spec;
}

inline IRMath::ivec2
keycapSize(std::string_view shortcut, const Text::TextSpec &spec = keycapTextSpec()) {
    return Text::measure(shortcut, spec).size_ + IRMath::ivec2(4);
}

namespace detail {

inline std::size_t drawKeycapAndCountNativeGlyphs(
    IRComponents::C_TriangleCanvasTextures &canvas,
    IRRender::RectFillScratch &scratch,
    std::vector<IRRender::GlyphDrawCommand> &commands,
    IRMath::ivec2 pos,
    std::string_view shortcut,
    IRMath::Color background,
    IRMath::Color foreground,
    const Text::TextSpec &spec
) {
    const IRMath::ivec2 size = keycapSize(shortcut, spec);
    IRRender::fillRect(canvas, pos, size, background, IRRender::kWidgetBorderDistance, scratch);
    if (spec.native_.queue_ != nullptr) {
        Text::hideUnder(*spec.native_.queue_, {pos, size}, background.alpha_);
    }
    IRRender::drawBorder(
        canvas,
        pos,
        size,
        foreground,
        IRRender::kWidgetBorderDistance,
        1,
        scratch
    );
    if (Text::isNative(spec)) {
        const auto &instances = spec.native_.queue_->instances_;
        const std::size_t first = instances.size();
        Text::detail::queueResolved(shortcut, pos + IRMath::ivec2(2, 2), spec, foreground);
        return instances.size() - first;
    }
    GuiText::queueGuiText(
        commands,
        shortcut,
        pos + IRMath::ivec2(2, 2),
        canvas.size_,
        foreground,
        spec.fontSize_,
        IRComponents::TextAlignH::LEFT,
        IRComponents::TextAlignV::TOP,
        0,
        0,
        0,
        spec.size_
    );
    return 0;
}

} // namespace detail

inline void drawKeycap(
    IRComponents::C_TriangleCanvasTextures &canvas,
    IRRender::RectFillScratch &scratch,
    std::vector<IRRender::GlyphDrawCommand> &commands,
    IRMath::ivec2 pos,
    std::string_view shortcut,
    IRMath::Color background,
    IRMath::Color foreground,
    const Text::TextSpec &spec = keycapTextSpec()
) {
    detail::drawKeycapAndCountNativeGlyphs(
        canvas,
        scratch,
        commands,
        pos,
        shortcut,
        background,
        foreground,
        spec
    );
}

} // namespace IRPrefab::Widget

#endif
