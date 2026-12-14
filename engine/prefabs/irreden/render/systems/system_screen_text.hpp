#ifndef SYSTEM_SCREEN_TEXT_H
#define SYSTEM_SCREEN_TEXT_H

#include <irreden/ir_render.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/vao.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>

#include <string>

namespace IRPrefab::Text::detail {

// Draws a frame's screen text queue as one ordered list of instanced quads
// into the bound target. SCREEN_TEXT and SCREEN_TEXT_TO_FRAMEBUFFER each own
// one, with their own instance and frame buffers over the shared program.
struct ScreenTextPass {
    static constexpr std::size_t kInitialCapacity = 256;

    struct FrameData {
        IRMath::vec2 viewport_{};
        IRMath::vec2 canvasOrigin_{};
        IRMath::vec2 texelScreenPx_{};
        int sampleLayout_ = 0;
        std::uint32_t firstInstance_ = 0;
        int framebufferTarget_ = 0;
        int padding_[3] = {};
    };
    static_assert(sizeof(FrameData) == 48, "Screen text uniforms must match GLSL and Metal");

    IRRender::Buffer *instances_ = nullptr;
    IRRender::Buffer *frameBuffer_ = nullptr;
    IRRender::ShaderProgram *program_ = nullptr;
    IRRender::VAO *quad_ = nullptr;
    std::size_t capacity_ = kInitialCapacity;

    // Makes the program on first use and this pass's buffers under `prefix`.
    static ScreenTextPass create(const std::string &prefix) {
        using namespace IRRender;
        if (getNamedResourceOrNull<ShaderProgram>("ScreenTextProgram") == nullptr) {
            createNamedResource<ShaderProgram>(
                "ScreenTextProgram",
                std::vector{
                    ShaderStage{kFileVertScreenText, ShaderType::VERTEX},
                    ShaderStage{kFileFragScreenText, ShaderType::FRAGMENT}
                }
            );
        }
        ScreenTextPass pass;
        pass.instances_ = createNamedResource<Buffer>(
                              prefix + "Instances",
                              nullptr,
                              kInitialCapacity * sizeof(IRComponents::ScreenTextInstance),
                              BUFFER_STORAGE_DYNAMIC
        )
                              .second;
        pass.frameBuffer_ = createNamedResource<Buffer>(
                                prefix + "FrameData",
                                nullptr,
                                sizeof(FrameData),
                                BUFFER_STORAGE_DYNAMIC
        )
                                .second;
        pass.program_ = getNamedResource<ShaderProgram>("ScreenTextProgram");
        pass.quad_ = getNamedResource<VAO>("QuadVAO");
        return pass;
    }

    // `targetPx` is the bound target's size; positions in `queue` are pixels of
    // it, rows counted down the screen.
    void draw(
        const IRComponents::C_ScreenTextQueue &queue,
        IRComponents::C_FontLibrary &fonts,
        const IRComponents::C_TriangleCanvasTextures &canvas,
        IRMath::vec2 targetPx,
        bool framebufferTarget
    ) {
        using namespace IRRender;
        if (queue.instances_.size() > capacity_) {
            capacity_ = IRMath::max(capacity_ * 2, queue.instances_.size());
            instances_->resize(capacity_ * sizeof(IRComponents::ScreenTextInstance));
        }
        instances_->subData(
            0,
            queue.instances_.size() * sizeof(IRComponents::ScreenTextInstance),
            queue.instances_.data()
        );
        instances_->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_GlyphDrawCommands);
        frameBuffer_->bindBase(BufferTarget::UNIFORM, kBufferIndex_GuiCanvasToScreenFrameData);
        FrameData frame{
            targetPx,
            queue.canvasOriginPx_,
            queue.texelScreenPx_,
            static_cast<int>(canvas.renderedSampleLayout_),
            0,
            framebufferTarget ? 1 : 0
        };
        program_->use();
        quad_->bind();
        canvas.getTextureColors()->bind(0);
        auto *renderDevice = device();
        renderDevice->setDepthTest(false);
        renderDevice->setDepthWrite(false);
        renderDevice->enableBlending();
        renderDevice->setPolygonMode(PolygonMode::FILL);

        // Page changes split contiguous runs only; sorting by page would change painter order.
        for (std::size_t first = 0; first < queue.instances_.size();) {
            const auto page = queue.instances_[first].page_;
            std::size_t end = first + 1;
            while (end < queue.instances_.size() &&
                   (queue.instances_[end].kind_ == IRComponents::ScreenTextKind::COVER ||
                    queue.instances_[end].page_ == page)) {
                ++end;
            }
            getResource<Texture2D>(fonts.atlas_.pageTexture(page))->bind(1);
            frame.firstInstance_ = static_cast<std::uint32_t>(first);
            frameBuffer_->subData(0, sizeof(frame), &frame);
            renderDevice->drawElementsInstanced(
                DrawMode::TRIANGLES,
                IRShapes2D::kQuadIndicesLength,
                IndexType::UNSIGNED_SHORT,
                static_cast<int>(end - first)
            );
            first = end;
        }
        getNamedResource<Buffer>("GlyphDrawCommandBuffer")
            ->bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_GlyphDrawCommands);
        getNamedResource<Buffer>("GuiCanvasToScreenFrameData")
            ->bindBase(BufferTarget::UNIFORM, kBufferIndex_GuiCanvasToScreenFrameData);
        renderDevice->disableBlending();
        renderDevice->setDepthTest(true);
        renderDevice->setDepthWrite(true);
    }
};

} // namespace IRPrefab::Text::detail

namespace IRSystem {

// Draws native text on the default framebuffer after GUI_CANVAS_TO_SCREEN, on
// frames whose GUI composites on screen. Every frame it empties the queue.
template <> struct System<SCREEN_TEXT> {
    static constexpr Concurrency kConcurrency = Concurrency::MAIN_THREAD;

    IRPrefab::Text::detail::ScreenTextPass pass_{};
    IRComponents::C_FontLibrary *fonts_ = nullptr;
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;

    void beginTick() {
        fonts_ = &IRPrefab::Text::library();
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
            IRRender::getCanvas("gui")
        );
    }

    // The queue this pass draws this frame: native, and not routed through
    // the main framebuffer.
    static bool draws(const IRComponents::C_ScreenTextQueue &queue) {
        return queue.nativeEnabled_ && !queue.drawsToFramebuffer_;
    }

    void tick(IRComponents::C_ScreenTextQueue &queue) {
        if (draws(queue)) {
            queue.drawnInstances_ = 0;
            if (!queue.instances_.empty()) {
                IRRender::device()->bindDefaultFramebuffer();
                pass_.draw(queue, *fonts_, *canvas_, IRMath::vec2(IRRender::getViewport()), false);
                queue.drawnInstances_ = queue.instances_.size();
            }
        }
        if (!queue.instances_.empty()) {
            IRPrefab::Text::resetScreenQueue(queue, fonts_);
        }
    }

    static SystemId create() {
        IRPrefab::Text::screenQueue();
        IRPrefab::Text::library();
        auto pass = IRPrefab::Text::detail::ScreenTextPass::create("ScreenText");
        const SystemId id = registerSystem<
            SCREEN_TEXT,
            IRComponents::C_ScreenTextQueue,
            AlsoReads<IRComponents::C_FontLibrary, IRComponents::C_TriangleCanvasTextures>>(
            "ScreenText"
        );
        getSystemParams<System<SCREEN_TEXT>>(id)->pass_ = pass;
        IRRender::tagGpuStage(id, "screenText");
        return id;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SCREEN_TEXT_H */
