#ifndef IR_TEST_NULL_RENDER_DEVICE_H
#define IR_TEST_NULL_RENDER_DEVICE_H

#include <irreden/render/render_device.hpp>

namespace IRTest {

class NullRenderDevice : public IRRender::RenderDevice {
  public:
    void beginFrame() override {}
    void present() override {}
    void dispatchCompute(std::uint32_t, std::uint32_t, std::uint32_t) override {}
    void dispatchComputeIndirect(const IRRender::Buffer *, std::ptrdiff_t) override {}
    void memoryBarrier(IRRender::BarrierType) override {}
    void unbindBufferBase(IRRender::BufferTarget, std::uint32_t) override {}
    void drawElements(IRRender::DrawMode, int, IRRender::IndexType) override {}
    void drawElementsInstanced(IRRender::DrawMode, int, IRRender::IndexType, int) override {}
    void drawElementsInstancedIndirect(
        IRRender::DrawMode, IRRender::IndexType, const IRRender::Buffer *, std::ptrdiff_t
    ) override {}
    void drawArrays(IRRender::DrawMode, int, int) override {}
    void drawArraysInstanced(IRRender::DrawMode, int, int, int) override {}
    void copyImageSubData(
        std::uint32_t, int, int, int, int, std::uint32_t, int, int, int, int, int, int, int
    ) override {}
    void copyTexture2D(const IRRender::Texture2D &, IRRender::Texture2D &) override {}
    void setPolygonMode(IRRender::PolygonMode) override {}
    void bindDefaultFramebuffer() override {}
    void clearDefaultFramebuffer() override {}
    bool readDefaultFramebuffer(int, int, int, int, void *) override {
        return false;
    }
    void enableBlending() override {}
    void disableBlending() override {}
    void setDepthTest(bool) override {}
    void setDepthWrite(bool) override {}
    void clearTexImage(const IRRender::Texture2D *, int, const void *) override {}
    void fillBuffer(const IRRender::Buffer *, std::size_t, std::size_t, std::uint8_t) override {}
    void copyBufferSubData(
        const IRRender::Buffer *,
        std::ptrdiff_t,
        const IRRender::Buffer *,
        std::ptrdiff_t,
        std::size_t
    ) override {}
    void finish() override {}
    std::uint64_t submissionSerial() const override {
        return 0;
    }
    std::uint64_t completedSubmissionSerial() override {
        return 0;
    }
};

} // namespace IRTest

#endif /* IR_TEST_NULL_RENDER_DEVICE_H */
