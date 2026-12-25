#include "screen_probe.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>

#include <cstddef>

namespace IRShapeDebug {

bool ScreenProbe::contains(IRMath::ivec2 px) const {
    return valid_ && px.x >= 0 && px.y >= 0 && px.x < size_.x && px.y < size_.y;
}

Color ScreenProbe::at(IRMath::ivec2 px) const {
    const std::size_t i = (static_cast<std::size_t>(px.y) * static_cast<std::size_t>(size_.x) +
                           static_cast<std::size_t>(px.x)) *
                          4u;
    return Color{rgba_[i], rgba_[i + 1], rgba_[i + 2], rgba_[i + 3]};
}

void readScreenProbe(ShapeDebugState &state) {
    state.screenProbe_.valid_ = false;
    if (!state.screenProbe_.wanted_) {
        return;
    }
    IRWindow::getFramebufferSize(state.screenProbe_.size_);
    if (state.screenProbe_.size_.x <= 0 || state.screenProbe_.size_.y <= 0) {
        return;
    }
    state.screenProbe_.rgba_.resize(
        static_cast<std::size_t>(state.screenProbe_.size_.x) *
        static_cast<std::size_t>(state.screenProbe_.size_.y) * 4u
    );
    state.screenProbe_.valid_ = IRRender::readDefaultFramebuffer(
        0,
        0,
        state.screenProbe_.size_.x,
        state.screenProbe_.size_.y,
        state.screenProbe_.rgba_.data()
    );
}

bool colorsMatch(Color a, Color b, int tolerance) {
    return IRMath::abs(static_cast<int>(a.red_) - static_cast<int>(b.red_)) <= tolerance &&
           IRMath::abs(static_cast<int>(a.green_) - static_cast<int>(b.green_)) <= tolerance &&
           IRMath::abs(static_cast<int>(a.blue_) - static_cast<int>(b.blue_)) <= tolerance;
}

std::string colorString(Color color) {
    return "(" + std::to_string(color.red_) + "," + std::to_string(color.green_) + "," +
           std::to_string(color.blue_) + ")";
}

vec2 guiTrixelToScreenTargetPx(vec2 guiTrixel, IRMath::ivec2 screenTargetSize) {
    const vec2 guiSize =
        vec2(IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui")).size_);
    const vec2 quadSize = vec2(
                              IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer")
                                  .getResolutionPlusBuffer()
                          ) *
                          vec2(IRRender::getOutputScaleFactor());
    return (vec2(screenTargetSize) - quadSize) * 0.5f + guiTrixel / guiSize * quadSize;
}

int countScreenPixels(const ScreenProbe &probe, const IRPrefab::GuiRect &rect, Color color) {
    const vec2 lo = guiTrixelToScreenTargetPx(vec2(rect.pos_), probe.size_);
    const vec2 hi = guiTrixelToScreenTargetPx(vec2(rect.pos_ + rect.size_), probe.size_);
    int count = 0;
    for (int y = static_cast<int>(lo.y); y < static_cast<int>(hi.y); ++y) {
        for (int x = static_cast<int>(lo.x); x < static_cast<int>(hi.x); ++x) {
            const IRMath::ivec2 px(x, y);
            if (probe.contains(px) &&
                colorsMatch(probe.at(px), color, kScreenProbeColorTolerance)) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace IRShapeDebug
