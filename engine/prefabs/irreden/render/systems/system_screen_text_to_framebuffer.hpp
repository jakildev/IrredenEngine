#ifndef SYSTEM_SCREEN_TEXT_TO_FRAMEBUFFER_H
#define SYSTEM_SCREEN_TEXT_TO_FRAMEBUFFER_H

// SCREEN_TEXT_TO_FRAMEBUFFER — RENDER pipeline, after TRIXEL_TO_FRAMEBUFFER
// and the other main-framebuffer producers (ENTITY_CANVAS_TO_FRAMEBUFFER,
// IMAGE_TO_FRAMEBUFFER), before every framebuffer overlay and reader.
//
// On frames whose GUI canvas composites through the main framebuffer (the
// pixelated GUI, or no GUI_CANVAS_TO_SCREEN), draws the screen text queue into
// that framebuffer in game pixels at text scale 1: the GUI's own resolution,
// so the text upscales with it. Covers sample the GUI canvas at the gather's
// texel footprint. SCREEN_TEXT, when registered, empties the queue later in
// the frame; TEXT_TO_TRIXEL empties it at the next frame boundary otherwise.

#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/systems/system_screen_text.hpp>

namespace IRSystem {

template <> struct System<SCREEN_TEXT_TO_FRAMEBUFFER> {
    static constexpr Concurrency kConcurrency = Concurrency::MAIN_THREAD;

    IRPrefab::Text::detail::ScreenTextPass pass_{};
    IRComponents::C_FontLibrary *fonts_ = nullptr;
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    IRComponents::C_TrixelCanvasFramebuffer *framebuffer_ = nullptr;

    void beginTick() {
        fonts_ = &IRPrefab::Text::library();
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
            IRRender::getCanvas("gui")
        );
        framebuffer_ =
            &IREntity::getComponent<IRComponents::C_TrixelCanvasFramebuffer>("mainFramebuffer");
    }

    static bool draws(const IRComponents::C_ScreenTextQueue &queue) {
        return queue.nativeEnabled_ && queue.drawsToFramebuffer_;
    }

    void tick(IRComponents::C_ScreenTextQueue &queue) {
        if (!draws(queue)) {
            return;
        }
        queue.drawnInstances_ = queue.instances_.size();
        if (queue.instances_.empty()) {
            return;
        }
        IR_PROFILE_SCOPE("screenTextToFb");
        framebuffer_->bindFramebuffer();
        pass_.draw(
            queue,
            *fonts_,
            *canvas_,
            IRMath::vec2(framebuffer_->getResolutionPlusBuffer()),
            true
        );
    }

    static SystemId create() {
        IRPrefab::Text::screenQueue();
        IRPrefab::Text::library();
        auto pass = IRPrefab::Text::detail::ScreenTextPass::create("ScreenTextToFramebuffer");
        const SystemId id = registerSystem<
            SCREEN_TEXT_TO_FRAMEBUFFER,
            IRComponents::C_ScreenTextQueue,
            AlsoReads<
                IRComponents::C_FontLibrary,
                IRComponents::C_TriangleCanvasTextures,
                IRComponents::C_TrixelCanvasFramebuffer>>("ScreenTextToFramebuffer");
        getSystemParams<System<SCREEN_TEXT_TO_FRAMEBUFFER>>(id)->pass_ = pass;
        IRRender::tagGpuStage(id, "screenTextToFb");
        return id;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SCREEN_TEXT_TO_FRAMEBUFFER_H */
