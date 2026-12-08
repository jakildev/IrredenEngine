#ifndef SYSTEM_SCREEN_TEXT_H
#define SYSTEM_SCREEN_TEXT_H

#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/gpu_stage_timing_observer.hpp>

namespace IRSystem {

template <> struct System<SCREEN_TEXT> {
    static constexpr Concurrency kConcurrency = Concurrency::MAIN_THREAD;
    static constexpr std::size_t kInitialCapacity = 256;

    struct FrameData {
        IRMath::vec2 viewport_{};
        IRMath::vec2 canvasOrigin_{};
        IRMath::vec2 texelScreenPx_{};
        int sampleLayout_ = 0;
        std::uint32_t firstInstance_ = 0;
    };
    static_assert(sizeof(FrameData) == 32, "Screen text uniforms must match GLSL and Metal");

    IRRender::Buffer *instances_ = nullptr;
    IRRender::Buffer *frameBuffer_ = nullptr;
    IRRender::ShaderProgram *program_ = nullptr;
    IRRender::VAO *quad_ = nullptr;
    IRComponents::C_FontLibrary *fonts_ = nullptr;
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    std::size_t capacity_ = kInitialCapacity;

    void beginTick() {
        fonts_ = &IRPrefab::Text::library();
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
            IRRender::getCanvas("gui")
        );
    }

    void tick(IRComponents::C_ScreenTextQueue &queue) {
        queue.drawnInstances_ = 0;
        if (queue.instances_.empty()) {
            return;
        }
        if (queue.nativeEnabled_) {
            draw(queue);
            queue.drawnInstances_ = queue.instances_.size();
        }
        queue.instances_.clear();
        queue.runBounds_.clear();
    }

    void draw(const IRComponents::C_ScreenTextQueue &queue) {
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
            IRMath::vec2(getViewport()),
            queue.canvasOriginPx_,
            queue.texelScreenPx_,
            static_cast<int>(canvas_->renderedSampleLayout_),
            0
        };
        program_->use();
        quad_->bind();
        canvas_->getTextureColors()->bind(0);
        auto *renderDevice = device();
        renderDevice->bindDefaultFramebuffer();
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
            getResource<Texture2D>(fonts_->atlas_.pageTexture(page))->bind(1);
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

    static SystemId create() {
        using namespace IRRender;
        IRPrefab::Text::screenQueue();
        IRPrefab::Text::library();
        createNamedResource<ShaderProgram>(
            "ScreenTextProgram",
            std::vector{
                ShaderStage{kFileVertScreenText, ShaderType::VERTEX},
                ShaderStage{kFileFragScreenText, ShaderType::FRAGMENT}
            }
        );
        createNamedResource<Buffer>(
            "ScreenTextInstances",
            nullptr,
            kInitialCapacity * sizeof(IRComponents::ScreenTextInstance),
            BUFFER_STORAGE_DYNAMIC
        );
        createNamedResource<Buffer>(
            "ScreenTextFrameData",
            nullptr,
            sizeof(FrameData),
            BUFFER_STORAGE_DYNAMIC
        );
        const SystemId id = registerSystem<
            SCREEN_TEXT,
            IRComponents::C_ScreenTextQueue,
            AlsoReads<IRComponents::C_FontLibrary, IRComponents::C_TriangleCanvasTextures>>(
            "ScreenText"
        );
        auto *system = getSystemParams<System<SCREEN_TEXT>>(id);
        system->instances_ = getNamedResource<Buffer>("ScreenTextInstances");
        system->frameBuffer_ = getNamedResource<Buffer>("ScreenTextFrameData");
        system->program_ = getNamedResource<ShaderProgram>("ScreenTextProgram");
        system->quad_ = getNamedResource<VAO>("QuadVAO");
        tagGpuStage(id, "screenText");
        return id;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SCREEN_TEXT_H */
