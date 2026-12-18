#ifndef SYSTEM_FRAMEBUFFER_TO_SCREEN_H
#define SYSTEM_FRAMEBUFFER_TO_SCREEN_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/vao.hpp>

#include <irreden/common/components/component_world_transform.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_name.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_texture_scroll.hpp>
#include <irreden/render/framebuffer_screen_math.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>
#include <irreden/render/presented_frame.hpp>

#include <cstdint>
#include <vector>

using namespace IRMath;

namespace IRSystem {

// The GPU work of one blit tick, and everything it reads from the
// RenderManager. `beginFrame` issues one `beginScreen`, then `encodeBlit` one
// draw per framebuffer: `drawPresentedOutput` for the main framebuffer on a
// RENDER tick a screen pass (glitch, post effects) published an output, else
// `drawFramebuffer`.
// `ScreenBlitGpuEncoder` encodes them; the headless probes record them.
class ScreenBlitEncoder {
  public:
    // Binds and clears the default target, then binds the blit's program,
    // frame data and quad.
    virtual void beginScreen() = 0;
    // Places @p framebuffer on screen from its own colour.
    virtual void drawFramebuffer(
        const C_TrixelCanvasFramebuffer &framebuffer, vec3 cameraPosition, bool isMainFramebuffer
    ) = 0;
    // Places the main @p framebuffer on screen from @p output, a screen
    // pass's same-size twin of it drawn this tick.
    virtual void drawPresentedOutput(
        const C_TrixelCanvasFramebuffer &framebuffer,
        const IRRender::Texture2D *output,
        vec3 cameraPosition
    ) = 0;

  protected:
    ~ScreenBlitEncoder() = default;
};

class ScreenBlitGpuEncoder final : public ScreenBlitEncoder {
  public:
    ScreenBlitGpuEncoder(
        IRRender::Buffer &frameDataBuf,
        IRRender::ShaderProgram &program,
        IRRender::VAO &quadVao,
        vec2 &cameraScreenResidual
    )
        : m_frameDataBuf{frameDataBuf}
        , m_program{program}
        , m_quadVao{quadVao}
        , m_cameraScreenResidual{cameraScreenResidual} {}

    void beginScreen() override {
        m_cameraScreenResidual = vec2(
            IRPrefab::Camera::screenResidual(
                IRRender::getEffectiveCameraIso(),
                IRRender::getCameraZoom(),
                IRRender::getOutputScaleFactor()
            )
        );
        IRRender::device()->bindDefaultFramebuffer();
        IRRender::device()->clearDefaultFramebuffer();
        // Slot 2 is shared with GUI_CANVAS_TO_SCREEN's UBO; each screen pass
        // re-asserts its own binding before it draws.
        m_frameDataBuf.bindBase(
            IRRender::BufferTarget::UNIFORM,
            IRRender::kBufferIndex_FramebufferFrameDataUniform
        );
        m_program.use();
        m_quadVao.bind();
    }

    void drawFramebuffer(
        const C_TrixelCanvasFramebuffer &framebuffer, vec3 cameraPosition, bool isMainFramebuffer
    ) override {
        draw(framebuffer, framebuffer.getTextureColor(), cameraPosition, isMainFramebuffer);
    }

    void drawPresentedOutput(
        const C_TrixelCanvasFramebuffer &framebuffer,
        const IRRender::Texture2D *output,
        vec3 cameraPosition
    ) override {
        IR_ASSERT(output != nullptr, "a published screen pass owns its output image");
        draw(framebuffer, *output, cameraPosition, true);
    }

  private:
    void draw(
        const C_TrixelCanvasFramebuffer &framebuffer,
        const IRRender::Texture2D &color,
        vec3 cameraPosition,
        bool isMainFramebuffer
    ) {
        color.bind(0);
        framebuffer.getTextureDepth().bind(1);
        IRRender::FrameDataFramebuffer frameData{};
        frameData.mvpMatrix = detail::framebufferScreenMvp(
            framebuffer.getResolutionPlusBuffer(),
            cameraPosition,
            m_cameraScreenResidual,
            isMainFramebuffer
        );
        m_frameDataBuf.subData(0, sizeof(IRRender::FrameDataFramebuffer), &frameData);
        IRRender::device()->setPolygonMode(IRRender::PolygonMode::FILL);
        IRRender::device()->drawArrays(IRRender::DrawMode::TRIANGLES, 0, 6);
    }

    IRRender::Buffer &m_frameDataBuf;
    IRRender::ShaderProgram &m_program;
    IRRender::VAO &m_quadVao;
    vec2 &m_cameraScreenResidual;
};

template <> struct System<FRAMEBUFFER_TO_SCREEN> {
    IRRender::Buffer *frameDataBuf_ = nullptr;
    IRRender::ShaderProgram *program_ = nullptr;
    IRRender::VAO *quadVao_ = nullptr;
    // Screen-pixel half of the camera's sub-pixel decomposition for this
    // frame; the main framebuffer's blit is the only one that carries it.
    vec2 cameraScreenResidual_{0.0f};
    // The image presented for the main framebuffer this RENDER tick: the
    // composite, or the output of the last screen pass that drew one.
    IRPrefab::PresentedFrame::MainColor presented_{};
    // Main-framebuffer blits drawn since registration, by the image they
    // presented; the headless probes that prove which image the screen shows
    // read them.
    std::uint64_t ordinaryBlitCount_ = 0;
    std::uint64_t glitchOutputBlitCount_ = 0;
    std::uint64_t postEffectsOutputBlitCount_ = 0;

    void beginFrame(ScreenBlitEncoder &encoder) {
        presented_ = IRPrefab::PresentedFrame::mainColor();
        encoder.beginScreen();
    }

    void encodeBlit(
        ScreenBlitEncoder &encoder,
        const C_TrixelCanvasFramebuffer &framebuffer,
        const C_WorldTransform &cameraWorldXform,
        const C_Name &name
    ) {
        const bool isMainFramebuffer = name.name_ == "mainFramebuffer";
        if (isMainFramebuffer && !presented_.isComposite()) {
            encoder
                .drawPresentedOutput(framebuffer, presented_.color_, cameraWorldXform.translation_);
            ++(presented_.source_ == IRPrefab::PresentedFrame::Source::GLITCH
                   ? glitchOutputBlitCount_
                   : postEffectsOutputBlitCount_);
            return;
        }
        encoder.drawFramebuffer(framebuffer, cameraWorldXform.translation_, isMainFramebuffer);
        if (isMainFramebuffer) {
            ++ordinaryBlitCount_;
        }
    }

    void beginTick() {
        ScreenBlitGpuEncoder encoder = gpuEncoder();
        beginFrame(encoder);
    }

    void tick(
        const C_TrixelCanvasFramebuffer &framebuffer,
        const C_WorldTransform &cameraWorldXform,
        const C_Name &name
    ) {
        ScreenBlitGpuEncoder encoder = gpuEncoder();
        encodeBlit(encoder, framebuffer, cameraWorldXform, name);
    }

    ScreenBlitGpuEncoder gpuEncoder() {
        return ScreenBlitGpuEncoder{*frameDataBuf_, *program_, *quadVao_, cameraScreenResidual_};
    }

    static SystemId create() {
        IRRender::createNamedResource<IRRender::ShaderProgram>(
            "FramebufferToScreenProgram",
            std::vector{
                IRRender::ShaderStage{
                    IRRender::kFileVertFramebufferToScreen,
                    IRRender::ShaderType::VERTEX
                },
                IRRender::ShaderStage{
                    IRRender::kFileFragFramebufferToScreen,
                    IRRender::ShaderType::FRAGMENT
                }
            }
        );
        IRRender::createNamedResource<IRRender::Buffer>(
            "FramebufferToScreenFrameData",
            nullptr,
            sizeof(IRRender::FrameDataFramebuffer),
            IRRender::BUFFER_STORAGE_DYNAMIC,
            IRRender::BufferTarget::UNIFORM,
            IRRender::kBufferIndex_FramebufferFrameDataUniform
        );

        SystemId id = registerSystem<
            FRAMEBUFFER_TO_SCREEN,
            C_TrixelCanvasFramebuffer,
            const C_WorldTransform,
            C_Name>("FramebufferToScreen");
        auto *sys = getSystemParams<System<FRAMEBUFFER_TO_SCREEN>>(id);
        sys->frameDataBuf_ =
            IRRender::getNamedResource<IRRender::Buffer>("FramebufferToScreenFrameData");
        sys->program_ =
            IRRender::getNamedResource<IRRender::ShaderProgram>("FramebufferToScreenProgram");
        sys->quadVao_ = IRRender::getNamedResource<IRRender::VAO>("QuadVAOArrays");
        IRRender::tagGpuStage(id, "fbToScreen");
        return id;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_FRAMEBUFFER_TO_SCREEN_H */
