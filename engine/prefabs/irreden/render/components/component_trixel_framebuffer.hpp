#ifndef COMPONENT_TRIANGLE_FRAMEBUFFER_H
#define COMPONENT_TRIANGLE_FRAMEBUFFER_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/rendering_rm.hpp>
#include <irreden/render/framebuffer.hpp>

namespace IRComponents {

struct C_TrixelCanvasFramebuffer {
    std::pair<IRRender::ResourceId, IRRender::Framebuffer *> framebuffer_;

    C_TrixelCanvasFramebuffer(
        IRMath::ivec2 size, IRMath::ivec2 extraPixelBuffer = IRMath::ivec2(0, 0)
    )
        : framebuffer_{IRRender::createResource<IRRender::Framebuffer>(
              size,
              extraPixelBuffer,
              IRRender::TextureFormat::RGBA8,
              IRRender::TextureFormat::DEPTH24_STENCIL8
          )} {}

    C_TrixelCanvasFramebuffer() {}

    void onDestroy() {
        IRRender::destroyResource<IRRender::Framebuffer>(framebuffer_.first);
    }

    void bindFramebuffer() const {
        framebuffer_.second->bind();
    }

    void clear() const {
        framebuffer_.second->clear();
    }

    void draw() {}

    void bindTextures(int bindingColor, int bindingDepth) const {
        framebuffer_.second->getTextureColor().bind(bindingColor);
        framebuffer_.second->getTextureDepth().bind(bindingDepth);
    }

    // The composite depth attachment, for CPU readback (the depth probe).
    const IRRender::Texture2D &getTextureDepth() const {
        return framebuffer_.second->getTextureDepth();
    }

    // The composite color attachment, for CPU readback (the detached_probe
    // placement-parity harness); mirrors getTextureDepth.
    const IRRender::Texture2D &getTextureColor() const {
        return framebuffer_.second->getTextureColor();
    }

    IRRender::Texture2D &getTextureColorForWrite() {
        return framebuffer_.second->getTextureColorForWrite();
    }

    const IRMath::ivec2 getResolution() const {
        return framebuffer_.second->getResolution();
    }
    const IRMath::ivec2 getResolutionPlusBuffer() const {
        return framebuffer_.second->getResolutionPlusBuffer();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_RENDERING_TRIANGLE_CANVAS_TEXTURES_H */
