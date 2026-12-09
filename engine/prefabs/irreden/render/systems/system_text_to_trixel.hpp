#ifndef SYSTEM_TEXT_TO_TRIXEL_H
#define SYSTEM_TEXT_TO_TRIXEL_H

#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_constants.hpp>

#include <irreden/render/trixel_font.hpp>
#include <irreden/render/trixel_text.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_text_segment.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>

#include <vector>

using namespace IRComponents;
using namespace IRRender;
using namespace IRMath;

namespace IRSystem {

// Glyph layout + the batched compute-dispatch helpers now live in
// irreden/render/gui_text_batch.hpp (IRPrefab::GuiText) so the widget render
// systems share the same path. This system owns the GPU resources
// (TextToTrixelProgram / FontDataBuffer / GlyphDrawCommandBuffer) and renders
// free-text entities; dispatchGuiText reuses those resources for widget text,
// which is why TEXT_TO_TRIXEL must run first. It also clears the GUI canvas
// each beginTick, the other half of that ordering contract.
//
// The runtime command list is rendered by `System<HELP_OVERLAY>`, not here.
template <> struct System<TEXT_TO_TRIXEL> {
    ShaderProgram *textProgram_ = nullptr;
    Buffer *fontDataBuf_ = nullptr;
    Buffer *glyphCmdBuf_ = nullptr;
    std::vector<GlyphDrawCommand> drawCommands_;
    IRPrefab::WidgetText::StyledTextScratch styledScratch_;
    bool fontUploaded_ = false;

    // Cached once per frame in beginTick; the gui canvas entity is permanent so
    // the pointer remains valid through endTick without re-resolving.
    EntityId guiCanvas_ = IREntity::kNullEntity;
    C_TriangleCanvasTextures *canvasTextures_ = nullptr;
    C_ScreenTextQueue *screenQueue_ = nullptr;
    C_FontLibrary *fontLibrary_ = nullptr;
    bool warnedNativeFallback_ = false;

    void tick(
        const C_TextSegment &text,
        const C_GuiPosition &guiPos,
        const C_GuiElement &,
        const C_TextStyle &style
    ) {
        if (style.font_ != IRRender::kInvalidFontId && !IRRender::isVoxelTextStyle(style.voxel_)) {
            const IRPrefab::Text::TextSpec spec{
                style.textSize_,
                style.fontSize_,
                style.wrapWidth_,
                style.font_,
                style.sizePx_
            };
            if (screenQueue_ != nullptr && fontLibrary_ != nullptr &&
                IRPrefab::Text::detail::queueNative(
                    *screenQueue_,
                    *fontLibrary_,
                    text.text_,
                    guiPos.pos_,
                    spec,
                    style.color_,
                    style.alignH_,
                    style.alignV_,
                    {style.boxWidth_, style.boxHeight_}
                )) {
                return;
            }
            IRPrefab::Text::detail::warnFallback(warnedNativeFallback_);
            C_TextStyle fallback = style;
            fallback.textSize_ = TextSize::LARGE;
            IRPrefab::WidgetText::queueStyledText(
                drawCommands_,
                text.text_,
                guiPos.pos_,
                canvasTextures_->size_,
                fallback,
                styledScratch_
            );
            return;
        }
        IRPrefab::WidgetText::queueStyledText(
            drawCommands_,
            text.text_,
            guiPos.pos_,
            canvasTextures_->size_,
            style,
            styledScratch_
        );
    }

    void beginTick() {
        textProgram_->use();

        if (!fontUploaded_) {
            auto fontData = IRPrefab::GuiText::buildFontBuffer();
            fontDataBuf_->subData(0, fontData.size() * sizeof(uint32_t), fontData.data());
            fontUploaded_ = true;
        }

        guiCanvas_ = IRRender::getCanvas("gui");
        canvasTextures_ = &IREntity::getComponent<C_TriangleCanvasTextures>(guiCanvas_);
        canvasTextures_->clear();

        screenQueue_ = IREntity::singletonOrNull<C_ScreenTextQueue>();
        fontLibrary_ = IREntity::singletonOrNull<C_FontLibrary>();
        if (screenQueue_ != nullptr) {
            screenQueue_->instances_.clear();
            screenQueue_->runBounds_.clear();
            screenQueue_->canvasSize_ = canvasTextures_->size_;
            screenQueue_->nativeEnabled_ = IRPrefab::GuiCanvas::compositesOnScreen() &&
                                           findSystem(GUI_CANVAS_TO_SCREEN) != kNullSystemId &&
                                           findSystem(SCREEN_TEXT) != kNullSystemId;
            const auto &framebuffer =
                IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer");
            const vec2 quadPixels = vec2(framebuffer.getResolutionPlusBuffer()) *
                                    vec2(IRRender::getOutputScaleFactor());
            screenQueue_->canvasOriginPx_ = (vec2(IRRender::getViewport()) - quadPixels) * 0.5f;
            screenQueue_->texelScreenPx_ = quadPixels / vec2(canvasTextures_->size_);
        }

        drawCommands_.clear();
    }

    void endTick() {
        if (drawCommands_.empty())
            return;

        IRPrefab::GuiText::stampGlyphLayout(drawCommands_, *canvasTextures_);
        canvasTextures_->getTextureColorsForGeometryWrite()
            ->bindAsImage(0, TextureAccess::WRITE_ONLY, TextureFormat::RGBA8);
        canvasTextures_
            ->bindDistancesForWrite(1, TextureAccess::WRITE_ONLY, CanvasDistanceContent::QUERIED);
        IRPrefab::GuiText::dispatchGlyphCommands(*glyphCmdBuf_, drawCommands_);
    }

    static SystemId create() {
        IRRender::createNamedResource<ShaderProgram>(
            "TextToTrixelProgram",
            std::vector{ShaderStage{IRRender::kFileCompTextToTrixel, ShaderType::COMPUTE}}
        );
        IRRender::createNamedResource<Buffer>(
            "FontDataBuffer",
            nullptr,
            IRPrefab::GuiText::kFontBufferSize * sizeof(uint32_t),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_FontData
        );
        IRRender::createNamedResource<Buffer>(
            "GlyphDrawCommandBuffer",
            nullptr,
            IRPrefab::GuiText::kMaxGlyphCommands * sizeof(GlyphDrawCommand),
            BUFFER_STORAGE_DYNAMIC,
            BufferTarget::SHADER_STORAGE,
            kBufferIndex_GlyphDrawCommands
        );

        SystemId systemId = registerSystem<
            TEXT_TO_TRIXEL,
            C_TextSegment,
            C_GuiPosition,
            C_GuiElement,
            C_TextStyle,
            AlsoWrites<C_ScreenTextQueue, C_FontLibrary>,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("TextToTrixel");
        auto *p = getSystemParams<System<TEXT_TO_TRIXEL>>(systemId);
        p->textProgram_ = IRRender::getNamedResource<ShaderProgram>("TextToTrixelProgram");
        p->fontDataBuf_ = IRRender::getNamedResource<Buffer>("FontDataBuffer");
        p->glyphCmdBuf_ = IRRender::getNamedResource<Buffer>("GlyphDrawCommandBuffer");
        IRRender::tagGpuStage(systemId, "textToTrixel");
        return systemId;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_TEXT_TO_TRIXEL_H */
