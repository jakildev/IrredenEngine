#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#include <windows.h>
#endif

#include <irreden/render/opengl/opengl_render_impl.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/frame_start_pacing.hpp>
#include <irreden/render/gpu_submission_fences.hpp>
#include <irreden/render/ir_gl_api.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/texture.hpp>
#include <irreden/render/opengl/opengl_types.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <ratio>
#include <thread>
#include <unordered_map>
#include <vector>

namespace IRRender {

namespace {
#ifdef _WIN32
struct CloseFrameTimer {
    void operator()(HANDLE timer) const {
        CloseHandle(timer);
    }
};
#endif

struct OpenGLTimestampPair {
    GLuint startQuery_ = 0;
    GLuint endQuery_ = 0;
    bool hasStart_ = false;
    bool hasEnd_ = false;
};

bool hasGLExtension(const char *name) {
    GLint extensionCount = 0;
    ENG_API->glGetIntegerv(GL_NUM_EXTENSIONS, &extensionCount);
    for (GLint index = 0; index < extensionCount; ++index) {
        const auto *extension = reinterpret_cast<const char *>(
            ENG_API->glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(index))
        );
        if (extension != nullptr && std::strcmp(extension, name) == 0) {
            return true;
        }
    }
    return false;
}

GLenum toGLDrawCounterTarget(DrawCounter counter) {
    return counter == DrawCounter::FRAGMENT_INVOCATIONS ? GL_FRAGMENT_SHADER_INVOCATIONS
                                                        : GL_SAMPLES_PASSED;
}

class OpenGLRenderDevice final : public RenderDevice {
  public:
    GpuMemoryStats gpuMemoryStats() const override {
        constexpr GLenum kDedicatedVideoMemory = 0x9047;
        constexpr GLenum kCurrentAvailableVideoMemory = 0x9049;
        if (!m_checkedNvxMemoryInfo) {
            m_hasNvxMemoryInfo = hasGLExtension("GL_NVX_gpu_memory_info");
            m_checkedNvxMemoryInfo = true;
        }
        if (!m_hasNvxMemoryInfo) {
            return {};
        }
        GLint capacityKiB = 0;
        GLint availableKiB = 0;
        ENG_API->glGetIntegerv(kDedicatedVideoMemory, &capacityKiB);
        ENG_API->glGetIntegerv(kCurrentAvailableVideoMemory, &availableKiB);
        return {
            .deviceCapacityBytes_ = static_cast<std::size_t>(capacityKiB) * 1024u,
            .deviceAvailableBytes_ = static_cast<std::size_t>(availableKiB) * 1024u,
        };
    }

    void prepareCpuFrame(bool pacing) override {
        m_pacingEnabled = pacing && m_maxFramesInFlight == 1;
        const bool probed = m_frameCompletions.enabled();
        IRProfile::FrameStartPacingSample sample;
        IRProfile::FrameOverlapRecord record;
        if (m_pacingEnabled) {
            if (probed && m_submissions.inFlight() > 0) {
                record.cpuEstimateMs_ = toMs(m_pacing.cpuEstimateSeconds());
                record.gpuEstimateMs_ = toMs(m_pacing.gpuEstimateSeconds());
                record.hasEstimates_ = record.cpuEstimateMs_ > 0.0f && record.gpuEstimateMs_ > 0.0f;
            }
            const auto delay = m_pacing.prepareCpuFrame(
                m_lastSubmitSeconds,
                steadyClockSeconds,
                [this](double seconds) { sleepForFrame(seconds); },
                [this] { return previousFrameCompleted(); }
            );
            sample.active_ = delay.has_value();
            sample.delayMs_ = toMs(delay.value_or(0.0));
            if (delay) {
                record.start_ = m_pacing.longLead() ? IRProfile::FrameOverlapStart::LONG_LEAD
                                                    : IRProfile::FrameOverlapStart::SHORT_LEAD;
                record.leadMs_ = toMs(m_pacing.leadSeconds());
                record.startWaitMs_ = sample.delayMs_;
                record.startWaitEndedByCompletion_ = m_submissions.inFlight() == 0;
            }
        }
        if (probed) {
            completedSubmissionSerial();
            m_frameStartPacingSample = sample;
            if (!sample.active_ && m_submissions.inFlight() > 0) {
                record.start_ = IRProfile::FrameOverlapStart::UNPACED;
            }
            m_pendingOverlapRecord = record;
            markFrameBegin();
        }
        m_inputHoldSeconds = 0.0;
        m_cpuStartSeconds = m_pacingEnabled || probed ? steadyClockSeconds() : 0.0;
    }

    void prepareInput() override {
        if (m_pacingEnabled && m_submissions.inFlight() > 0) {
            const double hold =
                m_pacing.prepareInput(m_lastSubmitSeconds, steadyClockSeconds, [this] {
                    return previousFrameCompleted();
                });
            m_inputHoldSeconds += hold;
            if (m_frameCompletions.enabled() && m_frameStartPacingSample) {
                m_frameStartPacingSample->inputHoldMs_ = toMs(m_inputHoldSeconds);
                m_pendingOverlapRecord.inputWaitMs_ = toMs(m_inputHoldSeconds);
                m_pendingOverlapRecord.inputWaits_ += hold > 0.0;
            }
        }
    }

    void beginFrame() override {}

    void present() override {
        const bool probed = m_frameCompletions.enabled();
        const double cpuSeconds =
            m_pacingEnabled || probed ? steadyClockSeconds() - m_cpuStartSeconds : 0.0;
        if (m_pacingEnabled) {
            m_pacing.recordCpuTime(cpuSeconds, m_inputHoldSeconds);
        }
        endSubmission();
        if (isOffscreen()) {
            // Nothing to show. A flush keeps the submission cadence of an
            // unthrottled swap (swapInterval 0) without blocking on the GPU.
            ENG_API->glFlush();
        } else {
            IRWindow::getWindow().swapBuffers();
        }
        const double joinStartSeconds = probed ? steadyClockSeconds() : 0.0;
        m_submissions
            .throttle(m_maxFramesInFlight, isFenceAvailable, waitForFence, frameEndReporter());
        m_frameOverlapRecord.reset();
        if (probed) {
            recordPresent(cpuSeconds, steadyClockSeconds() - joinStartSeconds);
        }
    }

    // OFFSCREEN window mode: an engine-owned framebuffer stands in for the
    // default framebuffer — the same RGBA8 colour + 24/8 depth-stencil shape
    // the window's has, at its framebuffer size — so the final composite,
    // the overlays, and the screenshot readback never touch a surface the GL
    // spec leaves undefined for an unmapped window.
    void initOffscreenTarget(int width, int height) {
        exitIfBeyondTargetLimits(width, height);
        releaseOffscreenTarget();
        ENG_API->glCreateTextures(GL_TEXTURE_2D, 1, &m_offscreenColor);
        ENG_API->glTextureStorage2D(m_offscreenColor, 1, GL_RGBA8, width, height);
        ENG_API->glCreateTextures(GL_TEXTURE_2D, 1, &m_offscreenDepth);
        ENG_API->glTextureStorage2D(m_offscreenDepth, 1, GL_DEPTH24_STENCIL8, width, height);
        ENG_API->glCreateFramebuffers(1, &m_offscreenFbo);
        ENG_API
            ->glNamedFramebufferTexture(m_offscreenFbo, GL_COLOR_ATTACHMENT0, m_offscreenColor, 0);
        ENG_API->glNamedFramebufferTexture(
            m_offscreenFbo,
            GL_DEPTH_STENCIL_ATTACHMENT,
            m_offscreenDepth,
            0
        );
        const GLenum status =
            ENG_API->glCheckNamedFramebufferStatus(m_offscreenFbo, GL_FRAMEBUFFER);
        IR_ASSERT(status == GL_FRAMEBUFFER_COMPLETE, "Offscreen screen target is incomplete");
    }

    // The offscreen target exists so a capture is the size it asked for; a
    // size the driver cannot allocate, attach or rasterize must end the run
    // rather than hand back a smaller or incomplete frame. An explicit branch,
    // not IR_ASSERT, because IR_RELEASE drops the assert's condition. Exits
    // without unwinding: a resize can arrive with the world alive, and
    // static-destruction teardown of a live world is unsupported.
    static void exitIfBeyondTargetLimits(int width, int height) {
        GLint maxTextureSize = 0;
        GLint maxFramebufferWidth = 0;
        GLint maxFramebufferHeight = 0;
        GLint maxViewportDims[2] = {0, 0};
        ENG_API->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
        ENG_API->glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &maxFramebufferWidth);
        ENG_API->glGetIntegerv(GL_MAX_FRAMEBUFFER_HEIGHT, &maxFramebufferHeight);
        ENG_API->glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maxViewportDims);
        const int limitWidth =
            IRMath::min(maxTextureSize, IRMath::min(maxFramebufferWidth, maxViewportDims[0]));
        const int limitHeight =
            IRMath::min(maxTextureSize, IRMath::min(maxFramebufferHeight, maxViewportDims[1]));
        if (width > 0 && height > 0 && width <= limitWidth && height <= limitHeight) {
            return;
        }
        // One formatted block on stdout, the engine logger's stream, so the
        // line lands whole in the run log in every build type (the logger
        // macros compile out under IR_RELEASE).
        char message[512];
        const int length = std::snprintf(
            message,
            sizeof(message),
            "FATAL: OpenGL offscreen screen target %dx%d exceeds the GL limit %dx%d "
            "(GL_MAX_TEXTURE_SIZE %d, GL_MAX_FRAMEBUFFER_WIDTH/HEIGHT %dx%d, "
            "GL_MAX_VIEWPORT_DIMS %dx%d). Request a smaller window; the engine will not "
            "render a smaller frame than requested.\n",
            width,
            height,
            limitWidth,
            limitHeight,
            maxTextureSize,
            maxFramebufferWidth,
            maxFramebufferHeight,
            maxViewportDims[0],
            maxViewportDims[1]
        );
        const int printable = IRMath::min(length, static_cast<int>(sizeof(message)) - 1);
        std::fflush(stdout);
        std::fwrite(message, 1, static_cast<std::size_t>(IRMath::max(printable, 0)), stdout);
        std::fflush(nullptr);
        std::_Exit(EXIT_FAILURE);
    }

    void releaseOffscreenTarget() {
        if (m_offscreenFbo != 0) {
            ENG_API->glDeleteFramebuffers(1, &m_offscreenFbo);
            m_offscreenFbo = 0;
        }
        if (m_offscreenColor != 0) {
            ENG_API->glDeleteTextures(1, &m_offscreenColor);
            m_offscreenColor = 0;
        }
        if (m_offscreenDepth != 0) {
            ENG_API->glDeleteTextures(1, &m_offscreenDepth);
            m_offscreenDepth = 0;
        }
    }

    bool isOffscreen() const {
        return m_offscreenFbo != 0;
    }

    void dispatchCompute(std::uint32_t x, std::uint32_t y, std::uint32_t z) override {
        ENG_API->glDispatchCompute(x, y, z);
    }

    void dispatchComputeIndirect(const Buffer *indirectBuffer, std::ptrdiff_t offset) override {
        if (indirectBuffer == nullptr) {
            return;
        }
        ENG_API->glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, indirectBuffer->getHandle());
        ENG_API->glDispatchComputeIndirect(static_cast<GLintptr>(offset));
        ENG_API->glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, 0);
    }

    void memoryBarrier(BarrierType barrierType) override {
        ENG_API->glMemoryBarrier(toGLBarrierType(barrierType));
    }

    void unbindBufferBase(BufferTarget target, std::uint32_t index) override {
        ENG_API->glBindBufferBase(toGLBufferTarget(target), index, 0);
    }

    void drawElements(DrawMode drawMode, int count, IndexType indexType) override {
        ENG_API->glDrawElements(toGLDrawMode(drawMode), count, toGLIndexType(indexType), nullptr);
    }

    void drawElementsInstanced(
        DrawMode drawMode, int count, IndexType indexType, int instanceCount
    ) override {
        ENG_API->glDrawElementsInstanced(
            toGLDrawMode(drawMode),
            count,
            toGLIndexType(indexType),
            nullptr,
            instanceCount
        );
    }

    void drawElementsInstancedIndirect(
        DrawMode drawMode,
        IndexType indexType,
        const Buffer *indirectBuffer,
        std::ptrdiff_t indirectOffset
    ) override {
        if (indirectBuffer == nullptr) {
            return;
        }
        ENG_API->glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirectBuffer->getHandle());
        ENG_API->glDrawElementsIndirect(
            toGLDrawMode(drawMode),
            toGLIndexType(indexType),
            reinterpret_cast<const void *>(indirectOffset)
        );
        ENG_API->glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    }

    void drawArrays(DrawMode drawMode, int first, int count) override {
        ENG_API->glDrawArrays(toGLDrawMode(drawMode), first, count);
    }

    void drawArraysInstanced(DrawMode drawMode, int first, int count, int instanceCount) override {
        if (instanceCount <= 0) {
            return;
        }
        ENG_API->glDrawArraysInstanced(toGLDrawMode(drawMode), first, count, instanceCount);
    }

    void copyImageSubData(
        std::uint32_t srcHandle,
        int srcLevel,
        int srcX,
        int srcY,
        int srcZ,
        std::uint32_t dstHandle,
        int dstLevel,
        int dstX,
        int dstY,
        int dstZ,
        int width,
        int height,
        int depth
    ) override {
        ENG_API->glCopyImageSubData(
            srcHandle,
            GL_TEXTURE_2D,
            srcLevel,
            srcX,
            srcY,
            srcZ,
            dstHandle,
            GL_TEXTURE_2D_ARRAY,
            dstLevel,
            dstX,
            dstY,
            dstZ,
            width,
            height,
            depth
        );
    }

    void copyTexture2D(const Texture2D &source, Texture2D &destination) override {
        IR_ASSERT(
            source.getSize() == destination.getSize() &&
                source.getNativePixelFormat() == destination.getNativePixelFormat(),
            "copyTexture2D: source and destination must match in size and native pixel format"
        );
        const uvec2 size = source.getSize();
        ENG_API->glCopyImageSubData(
            source.getHandle(),
            GL_TEXTURE_2D,
            0,
            0,
            0,
            0,
            destination.getHandle(),
            GL_TEXTURE_2D,
            0,
            0,
            0,
            0,
            static_cast<GLsizei>(size.x),
            static_cast<GLsizei>(size.y),
            1
        );
    }

    void setPolygonMode(PolygonMode polygonMode) override {
        ENG_API->glPolygonMode(GL_FRONT_AND_BACK, toGLPolygonMode(polygonMode));
    }

    void bindDefaultFramebuffer() override {
        ENG_API->glBindFramebuffer(GL_FRAMEBUFFER, m_offscreenFbo);
        ENG_API->glViewport(0, 0, IRRender::getViewport().x, IRRender::getViewport().y);
        ENG_API->glEnable(GL_DEPTH_TEST);
        ENG_API->glDepthFunc(GL_LESS);
    }

    void clearDefaultFramebuffer() override {
        ENG_API->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        ENG_API->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    bool readDefaultFramebuffer(int x, int y, int width, int height, void *rgbaData) override {
        if (rgbaData == nullptr || width <= 0 || height <= 0) {
            return false;
        }

        ENG_API->glBindFramebuffer(GL_READ_FRAMEBUFFER, m_offscreenFbo);
        ENG_API->glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgbaData);

        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4U;
        auto *pixels = static_cast<std::uint8_t *>(rgbaData);
        std::vector<std::uint8_t> rowBuffer(rowBytes);
        for (int row = 0; row < height / 2; ++row) {
            auto *topRow = pixels + static_cast<std::size_t>(row) * rowBytes;
            auto *bottomRow = pixels + static_cast<std::size_t>(height - 1 - row) * rowBytes;
            std::memcpy(rowBuffer.data(), topRow, rowBytes);
            std::memcpy(topRow, bottomRow, rowBytes);
            std::memcpy(bottomRow, rowBuffer.data(), rowBytes);
        }

        return true;
    }

    void enableBlending() override {
        ENG_API->glEnable(GL_BLEND);
        ENG_API->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    void disableBlending() override {
        ENG_API->glDisable(GL_BLEND);
    }

    void setDepthTest(bool enabled) override {
        if (enabled) {
            ENG_API->glEnable(GL_DEPTH_TEST);
        } else {
            ENG_API->glDisable(GL_DEPTH_TEST);
        }
    }

    void setDepthWrite(bool enabled) override {
        ENG_API->glDepthMask(enabled ? GL_TRUE : GL_FALSE);
    }

    void clearTexImage(const Texture2D *texture, int level, const void *data) override {
        if (texture == nullptr) {
            return;
        }
        ENG_API->glClearTexImage(texture->getHandle(), level, GL_RED_INTEGER, GL_INT, data);
    }

    using RenderDevice::fillBuffer;
    void fillBuffer(
        const Buffer *buffer, std::size_t offsetBytes, std::size_t sizeBytes, std::uint8_t byteValue
    ) override {
        if (buffer == nullptr || sizeBytes == 0) {
            return;
        }
        ENG_API->glClearNamedBufferSubData(
            buffer->getHandle(),
            GL_R8UI,
            static_cast<GLintptr>(offsetBytes),
            static_cast<GLsizeiptr>(sizeBytes),
            GL_RED_INTEGER,
            GL_UNSIGNED_BYTE,
            &byteValue
        );
    }

    void copyBufferSubData(
        const Buffer *source,
        std::ptrdiff_t sourceOffset,
        const Buffer *destination,
        std::ptrdiff_t destinationOffset,
        std::size_t sizeBytes
    ) override {
        if (source == nullptr || destination == nullptr || sizeBytes == 0) {
            return;
        }
        ENG_API->glCopyNamedBufferSubData(
            source->getHandle(),
            destination->getHandle(),
            static_cast<GLintptr>(sourceOffset),
            static_cast<GLintptr>(destinationOffset),
            static_cast<GLsizeiptr>(sizeBytes)
        );
    }

    // Frame ends are the per-frame fence queries' own GPU timestamps, so the
    // probe adds no query and no wait. Frames presented before arming are
    // still queued and are never reported.
    void setGpuFrameTimingEnabled(bool enabled) override {
        RenderDevice::setGpuFrameTimingEnabled(enabled);
        m_frameCompletions.reset(enabled, FrameEndEvent::GPU_COMPLETE);
        m_firstProbedSerial = m_submissions.submissionSerial();
    }

    void setMaxFramesInFlight(std::uint32_t maxFramesInFlight) override {
        m_pacing = detail::FrameStartPacing{detail::kOpenGLFrameStartPacing};
        m_pacingEnabled = false;
        m_maxFramesInFlight =
            IRMath::min<std::size_t>(maxFramesInFlight, detail::kMaxSelectableSubmissionsInFlight);
    }

    void finish() override {
        ENG_API->glFinish();
        m_submissions.completeAll(frameEndReporter());
    }

    std::uint64_t submissionSerial() const override {
        return m_submissions.submissionSerial();
    }

    std::uint64_t completedSubmissionSerial() override {
        return m_submissions.pollCompleted(isFenceAvailable, frameEndReporter());
    }

    GpuTimestampHandle createTimestampPair() override {
        GLuint queries[2] = {0, 0};
        ENG_API->glGenQueries(2, queries);
        const GpuTimestampHandle handle = m_nextTimestampHandle++;
        m_timestamps[handle] = OpenGLTimestampPair{queries[0], queries[1], false, false};
        return handle;
    }

    void destroyTimestampPair(GpuTimestampHandle handle) override {
        auto it = m_timestamps.find(handle);
        if (it == m_timestamps.end()) {
            return;
        }
        GLuint queries[2] = {it->second.startQuery_, it->second.endQuery_};
        ENG_API->glDeleteQueries(2, queries);
        m_timestamps.erase(it);
    }

    bool supportsGpuTimestampPairs() const override {
        return GLAD_GL_VERSION_3_3 != 0;
    }

    void writeTimestamp(GpuTimestampHandle handle, TimestampSlot slot) override {
        auto it = m_timestamps.find(handle);
        if (it == m_timestamps.end()) {
            return;
        }
        OpenGLTimestampPair &pair = it->second;
        if (slot == TimestampSlot::START) {
            ENG_API->glQueryCounter(pair.startQuery_, GL_TIMESTAMP);
            pair.hasStart_ = true;
            pair.hasEnd_ = false;
            return;
        }
        ENG_API->glQueryCounter(pair.endQuery_, GL_TIMESTAMP);
        pair.hasEnd_ = true;
    }

    bool readTimestampPairMs(GpuTimestampHandle handle, float &outMs) override {
        return pollTimestampPairMs(handle, outMs) == TimestampReadStatus::READY;
    }

    TimestampReadStatus pollTimestampPairMs(GpuTimestampHandle handle, float &outMs) override {
        auto it = m_timestamps.find(handle);
        if (it == m_timestamps.end()) {
            return TimestampReadStatus::INVALID;
        }
        const OpenGLTimestampPair &pair = it->second;
        if (!pair.hasStart_ || !pair.hasEnd_) {
            return TimestampReadStatus::PENDING;
        }

        GLint startAvailable = GL_FALSE;
        GLint endAvailable = GL_FALSE;
        ENG_API->glGetQueryObjectiv(pair.startQuery_, GL_QUERY_RESULT_AVAILABLE, &startAvailable);
        ENG_API->glGetQueryObjectiv(pair.endQuery_, GL_QUERY_RESULT_AVAILABLE, &endAvailable);

        GLuint64 startNs = 0;
        GLuint64 endNs = 0;
        if (startAvailable == GL_TRUE && endAvailable == GL_TRUE) {
            ENG_API->glGetQueryObjectui64v(pair.startQuery_, GL_QUERY_RESULT, &startNs);
            ENG_API->glGetQueryObjectui64v(pair.endQuery_, GL_QUERY_RESULT, &endNs);
        }
        return classifyOpenGLTimestampPair(
            startAvailable == GL_TRUE,
            endAvailable == GL_TRUE,
            startNs,
            endNs,
            outMs
        );
    }

    // Fragment-shader invocation statistics are core only from GL 4.6; the
    // engine's 4.5 context needs the ARB extension.
    bool supportsDrawCounters() const override {
        if (!m_checkedPipelineStatistics) {
            m_hasPipelineStatistics = hasGLExtension("GL_ARB_pipeline_statistics_query");
            m_checkedPipelineStatistics = true;
        }
        return m_hasPipelineStatistics;
    }

    DrawCounterHandle createDrawCounter() override {
        GLuint query = 0;
        ENG_API->glGenQueries(1, &query);
        return query;
    }

    void destroyDrawCounter(DrawCounterHandle handle) override {
        if (handle != kInvalidDrawCounterHandle) {
            const GLuint query = handle;
            ENG_API->glDeleteQueries(1, &query);
        }
    }

    void beginDrawCounter(DrawCounterHandle handle, DrawCounter counter) override {
        ENG_API->glBeginQuery(toGLDrawCounterTarget(counter), handle);
    }

    void endDrawCounter(DrawCounter counter) override {
        ENG_API->glEndQuery(toGLDrawCounterTarget(counter));
    }

    std::uint64_t readDrawCounter(DrawCounterHandle handle) override {
        GLuint64 value = 0;
        ENG_API->glGetQueryObjectui64v(handle, GL_QUERY_RESULT, &value);
        return value;
    }

    // The claim test passes while a pixel's stencil is still 0 (1 > 0) and
    // writes 1 only when depth passes too, so a later fragment at the same
    // pixel fails stencil.
    void beginFirstClaimReplay() override {
        ENG_API->glClearStencil(0);
        ENG_API->glClear(GL_STENCIL_BUFFER_BIT);
        ENG_API->glEnable(GL_STENCIL_TEST);
        ENG_API->glStencilFunc(GL_GREATER, 1, 0xFFu);
        ENG_API->glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        ENG_API->glEnable(GL_DEPTH_TEST);
        ENG_API->glDepthFunc(GL_EQUAL);
        ENG_API->glDepthMask(GL_FALSE);
        ENG_API->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    }

    void endFirstClaimReplay() override {
        ENG_API->glDisable(GL_STENCIL_TEST);
        ENG_API->glDepthFunc(GL_LESS);
        ENG_API->glDepthMask(GL_TRUE);
        ENG_API->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }

  private:
    static float toMs(double seconds) {
        return static_cast<float>(seconds * 1000.0);
    }

    // The present-side half of the frame's overlap record. The join is on this
    // frame's own submission when admission serializes and on the preceding one
    // otherwise.
    void recordPresent(double cpuSeconds, double joinSeconds) {
        IRProfile::FrameOverlapRecord &record = m_pendingOverlapRecord;
        record.presented_ = m_cpuStartSeconds > 0.0;
        record.cpuSampleMs_ = toMs(cpuSeconds);
        record.cpuEstimateAfterMs_ = toMs(m_pacing.cpuEstimateSeconds());
        (m_maxFramesInFlight == 0 ? record.serializeJoinMs_ : record.submitJoinMs_) =
            toMs(joinSeconds);
        const double gpuEstimate = m_pacing.gpuEstimateSeconds();
        record.cpuBound_ = gpuEstimate > 0.0 && m_pacing.cpuEstimateSeconds() >= gpuEstimate;
        record.leftInFlight_ = m_submissions.inFlight() > 0;
        m_frameOverlapRecord = record;
    }

    void sleepForFrame(double seconds) {
        using namespace std::chrono;
        const auto deadline = steady_clock::now() + duration<double>(seconds);
#ifdef _WIN32
        // A coarse Windows sleep can overrun the scheduler's entire spin tail.
        // A one-shot high-resolution timer needs no system timer period change.
        if (!m_frameSleepTimer) {
            m_frameSleepTimer.emplace(CreateWaitableTimerExW(
                nullptr,
                nullptr,
                CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                TIMER_MODIFY_STATE | SYNCHRONIZE
            ));
        }
        if (const HANDLE timer = m_frameSleepTimer->get()) {
            const auto remaining = deadline - steady_clock::now();
            if (remaining <= remaining.zero()) {
                return;
            }
            using TimerTicks = duration<std::int64_t, std::ratio<1, 10000000>>;
            LARGE_INTEGER dueTime{};
            dueTime.QuadPart = -ceil<TimerTicks>(remaining).count();
            if (SetWaitableTimer(timer, &dueTime, 0, nullptr, nullptr, FALSE)) {
                const auto timeout =
                    IRMath::min<std::int64_t>(ceil<milliseconds>(remaining).count(), INFINITE - 1);
                if (WaitForSingleObject(timer, static_cast<DWORD>(timeout)) == WAIT_OBJECT_0) {
                    return;
                }
            }
        }
#endif
        std::this_thread::sleep_until(deadline);
    }

    struct SubmissionFence {
        GLuint query_ = 0;
        GLuint beginQuery_ = 0;
        bool hasBegin_ = false;
        double submitSeconds_ = 0.0;
    };

    SubmissionFence takeFence() {
        SubmissionFence fence = m_submissions.takeRetiredFence().value_or(SubmissionFence{});
        fence.hasBegin_ = false;
        return fence;
    }

    // Times the GPU's arrival at the frame's first command. The query rides on
    // the fence that will end this frame, so its result is complete whenever
    // that fence has retired.
    void markFrameBegin() {
        if (!m_recordingFence) {
            m_recordingFence = takeFence();
        }
        if (m_recordingFence->beginQuery_ == 0) {
            ENG_API->glGenQueries(1, &m_recordingFence->beginQuery_);
        }
        ENG_API->glQueryCounter(m_recordingFence->beginQuery_, GL_TIMESTAMP);
        m_recordingFence->hasBegin_ = true;
    }

    bool previousFrameCompleted() {
        completedSubmissionSerial();
        return m_submissions.inFlight() == 0;
    }

    // A timestamp query becomes available only once every command issued
    // before it has completed, so it fences a submission without a sync
    // object. Polling before each new fence keeps the queue bounded when no
    // reader asks for the completed serial.
    void endSubmission() {
        completedSubmissionSerial();
        SubmissionFence fence = m_recordingFence ? *m_recordingFence : takeFence();
        m_recordingFence.reset();
        if (fence.query_ == 0) {
            ENG_API->glGenQueries(1, &fence.query_);
        }
        fence.submitSeconds_ =
            m_pacingEnabled || m_frameCompletions.enabled() ? steadyClockSeconds() : 0.0;
        m_lastSubmitSeconds = fence.submitSeconds_;
        m_frameCompletions.submitted([&] { return fence.submitSeconds_; });
        ENG_API->glQueryCounter(fence.query_, GL_TIMESTAMP);
        m_submissions.endSubmission(fence);
    }

    // Called only for a fence whose submission has finished, so reading its
    // result does not block.
    void reportFrameEnd(const SubmissionFence &fence, std::uint64_t serial) {
        const bool probed = m_frameCompletions.enabled() && serial >= m_firstProbedSerial;
        const bool paced = m_pacingEnabled && fence.submitSeconds_ > 0.0;
        if (!paced && !probed) {
            return;
        }
        GLuint64 endNs = 0;
        ENG_API->glGetQueryObjectui64v(fence.query_, GL_QUERY_RESULT, &endNs);
        const GlClockOffset offset = glClockOffset();
        const double endSeconds = static_cast<double>(endNs) * 1e-9 + offset.glToSteadySeconds_;
        if (paced && endNs != 0) {
            m_pacing.recordGpuTime(endSeconds - fence.submitSeconds_);
        }
        if (probed) {
            std::optional<double> beginSeconds;
            if (fence.hasBegin_) {
                GLuint64 beginNs = 0;
                ENG_API->glGetQueryObjectui64v(fence.beginQuery_, GL_QUERY_RESULT, &beginNs);
                beginSeconds = static_cast<double>(beginNs) * 1e-9 + offset.glToSteadySeconds_;
            }
            m_frameCompletions.finished(
                endSeconds,
                offset.steadyNowSeconds_,
                offset.errorSeconds_,
                endNs != 0,
                beginSeconds
            );
        }
    }

    struct FrameEndReporter {
        OpenGLRenderDevice *device_;
        void operator()(const SubmissionFence &fence, std::uint64_t serial) const {
            device_->reportFrameEnd(fence, serial);
        }
    };

    FrameEndReporter frameEndReporter() {
        return {this};
    }

    struct GlClockOffset {
        double glToSteadySeconds_ = 0.0;
        double steadyNowSeconds_ = 0.0;
        double errorSeconds_ = 0.0;
    };

    // The GL clock's current time, read between two steady-clock reads; half
    // their gap bounds the offset's error. Reading GL_TIMESTAMP does not wait
    // for queued commands.
    static GlClockOffset glClockOffset() {
        GLint64 glNowNs = 0;
        const double steadyBefore = steadyClockSeconds();
        ENG_API->glGetInteger64v(GL_TIMESTAMP, &glNowNs);
        const double steadyAfter = steadyClockSeconds();
        const double steadyMid = 0.5 * (steadyBefore + steadyAfter);
        return {
            .glToSteadySeconds_ = steadyMid - static_cast<double>(glNowNs) * 1e-9,
            .steadyNowSeconds_ = steadyAfter,
            .errorSeconds_ = 0.5 * (steadyAfter - steadyBefore),
        };
    }

    static bool isFenceAvailable(const SubmissionFence &fence) {
        GLint available = GL_FALSE;
        ENG_API->glGetQueryObjectiv(fence.query_, GL_QUERY_RESULT_AVAILABLE, &available);
        return available == GL_TRUE;
    }

    // GL_QUERY_RESULT blocks until every command issued before the query has
    // completed.
    static void waitForFence(const SubmissionFence &fence) {
        GLuint64 ignored = 0;
        ENG_API->glGetQueryObjectui64v(fence.query_, GL_QUERY_RESULT, &ignored);
    }

#ifdef _WIN32
    // Disengaged until first use. An empty handle caches an unsupported timer.
    std::optional<std::unique_ptr<void, CloseFrameTimer>> m_frameSleepTimer;
#endif
    detail::GpuSubmissionFences<SubmissionFence> m_submissions;
    // Holds the fence of the frame being recorded once its begin is marked.
    std::optional<SubmissionFence> m_recordingFence;
    IRProfile::FrameOverlapRecord m_pendingOverlapRecord;
    detail::FrameStartPacing m_pacing{detail::kOpenGLFrameStartPacing};
    double m_inputHoldSeconds = 0.0;
    double m_cpuStartSeconds = 0.0;
    double m_lastSubmitSeconds = 0.0;
    bool m_pacingEnabled = false;
    std::size_t m_maxFramesInFlight = detail::kMaxPresentedSubmissionsInFlight;
    std::uint64_t m_firstProbedSerial = 0;
    GpuTimestampHandle m_nextTimestampHandle = 1;
    std::unordered_map<GpuTimestampHandle, OpenGLTimestampPair> m_timestamps;
    mutable bool m_checkedNvxMemoryInfo = false;
    mutable bool m_hasNvxMemoryInfo = false;
    mutable bool m_checkedPipelineStatistics = false;
    mutable bool m_hasPipelineStatistics = false;
    // 0 = the window's default framebuffer (every mode but OFFSCREEN).
    GLuint m_offscreenFbo = 0;
    GLuint m_offscreenColor = 0;
    GLuint m_offscreenDepth = 0;
};

OpenGLRenderDevice g_openGLRenderDevice;
} // namespace

std::unique_ptr<RenderImpl> createRenderer() {
    return std::make_unique<OpenGLRenderImpl>();
}

RenderDevice *bootstrapHeadlessRenderDevice() {
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        return nullptr;
    }
    setDevice(&g_openGLRenderDevice);
    return &g_openGLRenderDevice;
}

void OpenGLRenderImpl::init() {
    IRE_LOG_INFO("Initializing OpenGL renderer implementation.");
    auto *renderDevice = bootstrapHeadlessRenderDevice();
    IR_ASSERT(renderDevice != nullptr, "Failed to initalize GLAD");
    IRWindow::IRGLFWWindow &window = IRWindow::getWindow();
    if (window.getWindowMode() == IRWindow::WindowMode::OFFSCREEN) {
        int width = 0;
        int height = 0;
        window.getFramebufferSize(width, height);
        g_openGLRenderDevice.initOffscreenTarget(width, height);
        IRE_LOG_INFO("OpenGL offscreen screen target attached ({}x{}).", width, height);
    }
    window.setCallbackFramebufferSize(openGLCallback_framebuffer_size);
}

void OpenGLRenderImpl::printInfo() {
    int intAttr;
    ENG_API->glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &intAttr);
    IRE_LOG_INFO("Maximum nr of vertex attributes supported: {}", intAttr);
    ENG_API->glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &intAttr);
    IRE_LOG_INFO("Max 3d texture size: {}", intAttr);
    ENG_API->glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &intAttr);
    IRE_LOG_INFO("Max uniform block size: {}", intAttr);
}

void openGLCallback_framebuffer_size(GLFWwindow *window, int width, int height) {
    if (g_openGLRenderDevice.isOffscreen()) {
        g_openGLRenderDevice.initOffscreenTarget(width, height);
    }
    ENG_API->glViewport(0, 0, width, height);
    IRE_LOG_INFO("Resized viewport to {}x{}", width, height);
}

} // namespace IRRender
