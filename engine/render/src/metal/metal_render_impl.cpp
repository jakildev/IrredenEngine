#include <irreden/render/metal/metal_render_impl.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/gpu_encoder_intervals.hpp>
#include <irreden/render/input_latency.hpp>
#include <irreden/render/metal/metal_cocoa_bridge.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/offscreen_frame_pacer.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/texture.hpp>

#include <irreden/profile/profile_report.hpp>
#include <irreden/profile/scope_timer.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mach/mach_time.h>
#include <memory>
#include <pthread.h>
#include <string>
#include <thread>
#include <time.h>
#include <unordered_map>
#include <vector>

namespace IRRender {

namespace {

constexpr std::uint32_t kMaxMetalBindings = 32;
constexpr NS::UInteger kTimestampAttachmentIndex = 0;
// Sample pairs per stage counter buffer. The device caps how many counter sample
// buffers exist, so a stage grows its own buffer instead of taking one per
// encoder. The largest stage at the million rotated control creates 72 encoders.
constexpr NS::UInteger kTimestampEncoderPairCapacity = 128;
constexpr double kShortCpuOverlapFraction = 0.19;
constexpr double kLongCpuOverlapFraction = 0.55;
constexpr double kLongCpuEnterRatio = 0.07;
constexpr double kLongCpuExitRatio = 0.05;
constexpr double kShortLeadMissStepSeconds = 0.000005;
constexpr double kShortLeadHitStepSeconds = 0.0000005;
constexpr double kMaxShortLeadAdjustmentSeconds = 0.0001;
constexpr double kShortInputLeadSeconds = 0.00002;
constexpr double kPacingSpinSeconds = 0.002;

std::int16_t currentCpuNumber() {
    std::size_t cpu = 0;
    if (pthread_cpu_number_np(&cpu) != 0) {
        return -1;
    }
    return static_cast<std::int16_t>(cpu);
}

double threadCpuSeconds() {
    return static_cast<double>(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)) * 1e-9;
}

float toMs(double seconds) {
    return static_cast<float>(seconds * 1000.0);
}

bool isFinished(MTL::CommandBufferStatus status) {
    return status == MTL::CommandBufferStatusCompleted ||
           status == MTL::CommandBufferStatusError;
}

// Host time in seconds: the timebase of a command buffer's GPUStartTime and
// GPUEndTime. steady_clock's epoch on macOS is not guaranteed to be the same.
double hostTimeSeconds() {
    static const double secondsPerTick = [] {
        mach_timebase_info_data_t timebase{};
        mach_timebase_info(&timebase);
        return static_cast<double>(timebase.numer) / static_cast<double>(timebase.denom) * 1e-9;
    }();
    return static_cast<double>(mach_absolute_time()) * secondsPerTick;
}

// A finished command buffer's GPU end on the steady clock. The host-to-steady
// offset is read between two host reads; half their gap bounds its error.
void reportFrameEnd(FrameCompletionQueue &queue, MTL::CommandBuffer *commandBuffer) {
    if (!queue.enabled()) {
        return;
    }
    const double hostBefore = hostTimeSeconds();
    const double steadyNow = steadyClockSeconds();
    const double hostAfter = hostTimeSeconds();
    const double offset = steadyNow - 0.5 * (hostBefore + hostAfter);
    const double gpuEnd = commandBuffer->GPUEndTime();
    queue.finished(
        gpuEnd + offset,
        steadyNow,
        0.5 * (hostAfter - hostBefore),
        commandBuffer->status() == MTL::CommandBufferStatusCompleted && gpuEnd > 0.0
    );
}

struct MetalTimestampPair {
    MTL::CounterSampleBuffer *sampleBuffer_ = nullptr;
    bool hasStart_ = false;
    bool hasEnd_ = false;
    MTL::CommandBuffer *completionBuffer_ = nullptr;
    MTL::CommandBufferStatus completionStatus_ = MTL::CommandBufferStatusNotEnqueued;
    std::uint64_t previousBoundary_ = 0;
    NS::UInteger encoderCount_ = 0;
    bool loggedInvalid_ = false;
};

// The stage now between writeTimestamp START and END. Its GPU encoders execute
// concurrently with other stages' encoders, so each encoder samples its own
// start and end; the stage's cost is the union of those intervals.
struct MetalTimestampSampleAttachment {
    MTL::CounterSampleBuffer *sampleBuffer_ = nullptr;
    NS::UInteger encoderCount_ = 0;
};

MetalTimestampSampleAttachment g_nextComputeTimestampAttachment;

struct MetalEncoderSampleIndices {
    NS::UInteger start_ = MTL::CounterDontSample;
    NS::UInteger end_ = MTL::CounterDontSample;
};

// Encoders past the capacity share the last pair: the first of them writes its
// start and each re-writes the end, so that pair still bounds the window.
MetalEncoderSampleIndices claimEncoderSampleIndices() {
    auto &attachment = g_nextComputeTimestampAttachment;
    const NS::UInteger encoder = attachment.encoderCount_++;
    const NS::UInteger pair = IRMath::min(encoder, kTimestampEncoderPairCapacity - 1);
    return {
        encoder <= kTimestampEncoderPairCapacity - 1 ? pair * 2 : MTL::CounterDontSample,
        pair * 2 + 1
    };
}

MTL::PrimitiveType toMetalPrimitiveType(DrawMode drawMode) {
    switch (drawMode) {
        case DrawMode::TRIANGLES:
            return MTL::PrimitiveTypeTriangle;
        case DrawMode::LINES:
            return MTL::PrimitiveTypeLine;
    }
    return MTL::PrimitiveTypeTriangle;
}

MTL::IndexType toMetalIndexType(IndexType indexType) {
    switch (indexType) {
        case IndexType::UNSIGNED_SHORT:
            return MTL::IndexTypeUInt16;
    }
    return MTL::IndexTypeUInt16;
}

// Uniform and storage bindings share a slot index; a storage binding wins.
// Vertex slot 0 holds the vertex layout's buffer instead.
void bindRenderResources(MTL::RenderCommandEncoder *encoder, MTL::Buffer *vertexBuffer) {
    static_assert(MetalRenderPassBindings::kSlots == kMaxMetalBindings);
    auto &bound = metalRenderPassBindings();
    for (std::uint32_t i = 0; i < kMaxMetalBindings; ++i) {
        const auto &uniform = boundMetalBuffer(BufferTarget::UNIFORM, i);
        const auto &storage = boundMetalBuffer(BufferTarget::SHADER_STORAGE, i);
        markMetalBufferEncoded(uniform.buffer_);
        markMetalBufferEncoded(storage.buffer_);
        const MetalBufferBinding buffer = storage.buffer_ != nullptr   ? storage
                                          : uniform.buffer_ != nullptr ? uniform
                                                                       : MetalBufferBinding{};
        const MetalBufferBinding vertex = i == 0 ? MetalBufferBinding{vertexBuffer, 0} : buffer;
        if (bound.vertexBuffers_[i] != vertex) {
            encoder->setVertexBuffer(vertex.buffer_, vertex.offset_, i);
            bound.vertexBuffers_[i] = vertex;
        }
        if (bound.fragmentBuffers_[i] != buffer) {
            encoder->setFragmentBuffer(buffer.buffer_, buffer.offset_, i);
            bound.fragmentBuffers_[i] = buffer;
        }

        MTL::Texture *texture = boundMetalTexture(i);
        if (bound.textures_[i] != texture) {
            encoder->setVertexTexture(texture, i);
            encoder->setFragmentTexture(texture, i);
            bound.textures_[i] = texture;
        }
    }
    markMetalBufferEncoded(vertexBuffer);
}

void bindComputeResources(MTL::ComputeCommandEncoder *encoder) {
    for (std::uint32_t i = 0; i < kMaxMetalBindings; ++i) {
        const auto &uniform = boundMetalBuffer(BufferTarget::UNIFORM, i);
        if (uniform.buffer_ != nullptr) {
            encoder->setBuffer(uniform.buffer_, uniform.offset_, i);
            markMetalBufferEncoded(uniform.buffer_);
        }

        const auto &storage = boundMetalBuffer(BufferTarget::SHADER_STORAGE, i);
        if (storage.buffer_ != nullptr) {
            encoder->setBuffer(storage.buffer_, storage.offset_, i);
            markMetalBufferEncoded(storage.buffer_);
        }

        // Sampler and image binds are mutually exclusive per unit (bindMetalTexture
        // / bindMetalImageTexture evict each other), so at most one of these is
        // non-null and the flush order no longer picks a winner — the most recent
        // bind does. Keep the else-if: an unconditional second setTexture would
        // make flush order decide the winner again if the tables diverge.
        if (MTL::Texture *texture = boundMetalTexture(i); texture != nullptr) {
            encoder->setTexture(texture, i);
        } else if (MTL::Texture *imageTexture = boundMetalImageTexture(i);
                   imageTexture != nullptr) {
            encoder->setTexture(imageTexture, i);
        }
    }

    // Image atomic scratch buffer (mirrors the canvas distance R32I texture).
    // See metal_runtime.hpp for the rationale; binding slot is fixed. Bound
    // ONLY for kernels registered as scratch consumers: the scratch pointer is
    // sticky (set by every R32I bindAsImage, never cleared), and slot 16
    // doubles as kBufferIndex_RevoxelizeDetachedParams — an unconditional bind
    // clobbered c_revoxelize_detached's params UBO on every encode after the
    // first distance-image bind.
    if (MTL::Buffer *scratch = currentImageAtomicScratch(); scratch != nullptr) {
        const MetalPipelineStateProvider *pipeline = activeMetalPipeline();
        if (pipeline != nullptr && pipeline->usesImageAtomicScratch()) {
            encoder->setBuffer(scratch, 0, kMetalImageAtomicScratchSlot);
            markMetalBufferEncoded(scratch);
        }
    }
}

// A compute or blit encoder. When a timestamp attachment is active (a
// per-system observer pair or an intra-tick GpuSubStageScope) the encoder
// samples its own start/end pair, so a blit-only stage — the per-frame
// distance-texture clear that backs the `canvasClear` sub-row — still
// resolves; otherwise it is a plain encoder.
template <typename Encoder, typename PassDescriptor>
Encoder *createSampledEncoder(
    MTL::CommandBuffer *commandBuffer,
    Encoder *(MTL::CommandBuffer::*createPlain)(),
    Encoder *(MTL::CommandBuffer::*createWithPass)(const PassDescriptor *)
) {
    if (commandBuffer == nullptr) {
        return nullptr;
    }
    endMetalRenderPass();
    if (g_nextComputeTimestampAttachment.sampleBuffer_ == nullptr) {
        return (commandBuffer->*createPlain)();
    }

    const MetalEncoderSampleIndices indices = claimEncoderSampleIndices();
    auto *descriptor = PassDescriptor::alloc()->init();
    auto *attachment = descriptor->sampleBufferAttachments()->object(kTimestampAttachmentIndex);
    attachment->setSampleBuffer(g_nextComputeTimestampAttachment.sampleBuffer_);
    attachment->setStartOfEncoderSampleIndex(indices.start_);
    attachment->setEndOfEncoderSampleIndex(indices.end_);
    auto *encoder = (commandBuffer->*createWithPass)(descriptor);
    descriptor->release();
    return encoder;
}

MTL::ComputeCommandEncoder *createComputeEncoder(MTL::CommandBuffer *commandBuffer) {
    return createSampledEncoder<MTL::ComputeCommandEncoder, MTL::ComputePassDescriptor>(
        commandBuffer,
        &MTL::CommandBuffer::computeCommandEncoder,
        &MTL::CommandBuffer::computeCommandEncoder
    );
}

MTL::BlitCommandEncoder *createBlitEncoder(MTL::CommandBuffer *commandBuffer) {
    return createSampledEncoder<MTL::BlitCommandEncoder, MTL::BlitPassDescriptor>(
        commandBuffer,
        &MTL::CommandBuffer::blitCommandEncoder,
        &MTL::CommandBuffer::blitCommandEncoder
    );
}

void attachTimestampSamples(MTL::RenderPassDescriptor *descriptor) {
    if (descriptor == nullptr || g_nextComputeTimestampAttachment.sampleBuffer_ == nullptr) {
        return;
    }

    const MetalEncoderSampleIndices indices = claimEncoderSampleIndices();
    auto *attachment = descriptor->sampleBufferAttachments()->object(kTimestampAttachmentIndex);
    attachment->setSampleBuffer(g_nextComputeTimestampAttachment.sampleBuffer_);
    attachment->setStartOfVertexSampleIndex(indices.start_);
    attachment->setEndOfFragmentSampleIndex(indices.end_);
}

MetalRenderPassAttachments currentRenderAttachments() {
    if (metalUsesDefaultRenderTarget()) {
        return {.color_ = metalDefaultColorTexture(), .entityId_ = metalCurrentEntityIdTexture()};
    }
    return {
        .color_ = metalCurrentColorTexture(),
        .depth_ = metalCurrentDepthTexture(),
        .entityId_ = metalCurrentEntityIdTexture()
    };
}

bool drawSamplesOpenPassAttachment() {
    for (std::uint32_t i = 0; i < kMaxMetalBindings; ++i) {
        if (metalRenderPassAttaches(boundMetalTexture(i))) {
            return true;
        }
    }
    return false;
}

// The open render pass when the draw's attachments match it, otherwise a new
// pass that stays open for the draws after this one.
MTL::RenderCommandEncoder *renderEncoderForDraw() {
    auto *commandBuffer = metalCommandBuffer();
    if (commandBuffer == nullptr) {
        return nullptr;
    }
    const MetalRenderPassAttachments attachments = currentRenderAttachments();
    MTL::Texture *colorTexture = attachments.color_;
    MTL::Texture *depthTexture = attachments.depth_;
    if (colorTexture == nullptr) {
        return nullptr;
    }
    if (auto *open = openMetalRenderPass(attachments);
        open != nullptr && !metalRenderTargetClearPending() && !drawSamplesOpenPassAttachment()) {
        return open;
    }
    endMetalRenderPass();

    const bool clearTarget = consumeMetalRenderTargetClear();

    auto *renderPassDescriptor = MTL::RenderPassDescriptor::alloc()->init();
    attachTimestampSamples(renderPassDescriptor);
    auto *colorAttachment = renderPassDescriptor->colorAttachments()->object(0);
    colorAttachment->setTexture(colorTexture);
    colorAttachment->setLoadAction(clearTarget ? MTL::LoadActionClear : MTL::LoadActionLoad);
    colorAttachment->setStoreAction(MTL::StoreActionStore);
    if (metalUsesDefaultRenderTarget()) {
        colorAttachment->setClearColor(MTL::ClearColor(0.15, 0.0, 0.25, 1.0));
    } else {
        colorAttachment->setClearColor(MTL::ClearColor(0.0, 0.0, 0.0, 1.0));
    }

    if (auto *ids = attachments.entityId_) {
        auto *attachment = renderPassDescriptor->colorAttachments()->object(1);
        attachment->setTexture(ids);
        attachment->setLoadAction(MTL::LoadActionLoad);
        attachment->setStoreAction(MTL::StoreActionStore);
    }
    if (depthTexture != nullptr) {
        auto *depthAttachment = renderPassDescriptor->depthAttachment();
        depthAttachment->setTexture(depthTexture);
        depthAttachment->setLoadAction(clearTarget ? MTL::LoadActionClear : MTL::LoadActionLoad);
        depthAttachment->setStoreAction(MTL::StoreActionStore);
        depthAttachment->setClearDepth(1.0);
    }

    auto *encoder = commandBuffer->renderCommandEncoder(renderPassDescriptor);
    renderPassDescriptor->release();
    const double viewportWidth = static_cast<double>(colorTexture->width());
    const double viewportHeight = static_cast<double>(colorTexture->height());
    encoder->setViewport(MTL::Viewport(0.0, 0.0, viewportWidth, viewportHeight, 0.0, 1.0));
    encoder->setScissorRect(MTL::ScissorRect(
        0,
        0,
        static_cast<NS::UInteger>(colorTexture->width()),
        static_cast<NS::UInteger>(colorTexture->height())
    ));
    beginMetalRenderPass(encoder, attachments);
    return encoder;
}

MTL::CounterSet *findTimestampCounterSet(MTL::Device *device) {
    if (device == nullptr) {
        return nullptr;
    }
    auto *counterSets = device->counterSets();
    if (counterSets == nullptr) {
        return nullptr;
    }
    for (NS::UInteger i = 0; i < counterSets->count(); ++i) {
        auto *counterSet = static_cast<MTL::CounterSet *>(counterSets->object(i));
        if (counterSet != nullptr &&
            counterSet->name() != nullptr &&
            counterSet->name()->isEqualToString(MTL::CommonCounterSetTimestamp)) {
            return counterSet;
        }
    }
    return nullptr;
}

class MetalRenderDevice final : public RenderDevice {
  public:
    void init(MTL::Device *device, CA::MetalLayer *layer) {
        m_loadingScreenPending = true;
        m_overlap = false;
        m_timingStarted = false;
        m_cpuSeconds = 0.0;
        m_latestCpuSeconds = 0.0;
        m_submitToEndSeconds = 0.0;
        m_cpuStartSeconds = 0.0;
        m_longCpuLead = false;
        m_cpuBound = false;
        m_shortLeadAdjustmentSeconds = 0.0;
        initializeMetalRuntime(device, layer);
        bindMetalDefaultRenderTarget();
        m_timestampCounterSet = findTimestampCounterSet(device);
        m_supportsTimestampPairs =
            m_timestampCounterSet != nullptr &&
            device->supportsCounterSampling(MTL::CounterSamplingPointAtStageBoundary);
        if (!m_supportsTimestampPairs) {
            IR_LOG_WARN(
                "Metal timestamp counter sampling is unavailable; GPU stage timing will use legacy finish() fallback."
            );
        }
    }

    void shutdown() {
        finish();
        releaseOffscreenTarget();
        for (auto &pair : m_timestamps) {
            releaseTimestampPair(pair);
        }
        m_timestamps.clear();
        // counterSets() returns a non-owning pointer (the MTL::Device owns
        // the set), so we clear the reference without ->release().
        m_timestampCounterSet = nullptr;
        m_supportsTimestampPairs = false;
        for (auto &[texture, buf] : m_clearSourceBuffers) {
            if (buf != nullptr) {
                buf->release();
            }
        }
        m_clearSourceBuffers.clear();
        shutdownMetalRuntime();
    }

    MTL::Buffer *ensureClearSourceBuffer(
        MTL::Texture *texture, std::size_t pixelBytes, const void *data
    ) {
        const std::array<std::uint8_t, 16> zero{};
        IR_ASSERT(texture != nullptr, "Metal clear source requires a texture");
        IR_ASSERT(
            pixelBytes > 0 && pixelBytes <= zero.size(),
            "Metal clear pixel size must be between 1 and 16 bytes"
        );
        const std::size_t totalBytes = texture->width() * texture->height() * pixelBytes;
        const void *pattern = data == nullptr ? zero.data() : data;
        auto &buffer = m_clearSourceBuffers[texture];
        if (buffer != nullptr && buffer->length() == totalBytes &&
            std::memcmp(buffer->contents(), pattern, pixelBytes) == 0) {
            return buffer;
        }

        auto *replacement = newMetalBuffer(
            totalBytes, MTL::ResourceStorageModeShared, "texture clear-source buffer"
        );
        auto *bytes = static_cast<std::uint8_t *>(replacement->contents());
        if (data == nullptr) {
            std::memset(bytes, 0, totalBytes);
        } else {
            for (std::size_t offset = 0; offset < totalBytes; offset += pixelBytes) {
                std::memcpy(bytes + offset, pattern, pixelBytes);
            }
        }
        if (buffer != nullptr) {
            // Earlier blits retain their pattern until the command buffer drains.
            if (metalCommandBuffer() != nullptr) {
                deferReleaseMetalBuffer(buffer);
            } else {
                buffer->release();
            }
        }
        buffer = replacement;
        return buffer;
    }

    void releaseClearSourceBuffer(MTL::Texture *texture) {
        if (texture == nullptr) {
            return;
        }
        const auto it = m_clearSourceBuffers.find(texture);
        if (it == m_clearSourceBuffers.end()) {
            return;
        }
        if (it->second != nullptr) {
            it->second->release();
        }
        m_clearSourceBuffers.erase(it);
    }

    void setGpuFrameTimingEnabled(bool enabled) override {
        collectSubmittedFrame(true);
        m_midFrameDrains = 0;
        m_timingStarted = false;
        m_gpuFrameTiming.reset(enabled, true);
        m_frameCompletions.reset(enabled, FrameEndEvent::GPU_COMPLETE);
    }

    GpuMemoryStats gpuMemoryStats() const override {
        auto *gpu = metalDevice();
        return {.processAllocatedBytes_ = gpu == nullptr ? 0 : gpu->currentAllocatedSize()};
    }

    RenderDeviceStats deviceStats() const override {
        return {
            .supported_ = true,
            .bufferWrites_ = metalBufferWriteStats(),
            .errors_ = metalDeviceErrorStats(),
            .renderPasses_ = metalRenderPassStats(),
            .midFrameDrains_ = m_midFrameDrains
        };
    }

    void recordCompletedFrameBuffer(
        MTL::CommandBuffer *commandBuffer, std::uint64_t frameNumber
    ) {
        const MTL::CommandBufferStatus status = commandBuffer->status();
        m_gpuFrameTiming.addCompletedBuffer(
            commandBuffer->GPUStartTime(),
            commandBuffer->GPUEndTime(),
            status == MTL::CommandBufferStatusCompleted
        );
        if (status != MTL::CommandBufferStatusError) {
            return;
        }
        NS::Error *error = commandBuffer->error();
        const std::int64_t errorCode = error == nullptr ? 0 : error->code();
        const char *description =
            error != nullptr && error->localizedDescription() != nullptr
                ? error->localizedDescription()->utf8String()
                : "<no Metal error description>";
        recordMetalCommandBufferCompletion(
            status, errorCode, description, frameNumber
        );
    }

    void setOverlapCpuBoundFrames(bool overlap) override {
        m_overlapCpuBoundFrames = overlap;
    }

    void setOverlapStartWaitSpinOnly(bool spinOnly) override {
        m_overlapStartWaitSpinOnly = spinOnly;
    }

    void setOverlapStartSleepSliceMs(double sliceMs) override {
        m_overlapStartSleepSliceSeconds = IRMath::max(sliceMs, 0.0) / 1000.0;
    }

    void setOverlapLeadOverride(OverlapLeadOverride leadOverride) override {
        m_leadOverride = leadOverride;
    }

    void prepareCpuFrame(bool overlap) override {
        m_overlap = overlap;
        const bool recordOverlap = m_frameCompletions.enabled();
        IRProfile::FrameOverlapRecord record;
        const double waitStartSeconds = recordOverlap ? steadyClockSeconds() : 0.0;
        if (m_submittedFrame != nullptr && overlap) {
            record.start_ = IRProfile::FrameOverlapStart::UNPACED;
            record.hasEstimates_ = m_cpuSeconds > 0.0 && m_submitToEndSeconds > 0.0;
            record.cpuEstimateMs_ = toMs(m_cpuSeconds);
            record.gpuEstimateMs_ = toMs(m_submitToEndSeconds);
        }
        if (!overlap) {
            collectSubmittedFrame(true);
        } else if (m_submittedFrame != nullptr && m_submitToEndSeconds > m_cpuSeconds &&
                   m_cpuSeconds > 0.0) {
            if (m_leadOverride != OverlapLeadOverride::PREDICTED) {
                m_longCpuLead = m_leadOverride == OverlapLeadOverride::LONG;
            } else {
                // The smoothed estimate alone lags a placement change by many
                // frames: an efficiency-core sample, or the settle frames'
                // estimate, would keep it above the threshold. Long lead also
                // needs the latest frame's own CPU time to support it.
                const double threshold = m_longCpuLead ? kLongCpuExitRatio : kLongCpuEnterRatio;
                m_longCpuLead = m_cpuSeconds / m_submitToEndSeconds >= threshold &&
                                m_latestCpuSeconds / m_submitToEndSeconds >= threshold;
            }
            const double cpuOverlapFraction =
                m_longCpuLead ? kLongCpuOverlapFraction : kShortCpuOverlapFraction;
            const double cpuLead = cpuOverlapFraction * m_cpuSeconds +
                                   (m_longCpuLead ? 0.0 : m_shortLeadAdjustmentSeconds);
            const double deadline = m_submitSeconds + m_submitToEndSeconds - cpuLead;
            const double delay = deadline - steadyClockSeconds();
            record.start_ = m_longCpuLead ? IRProfile::FrameOverlapStart::LONG_LEAD
                                          : IRProfile::FrameOverlapStart::SHORT_LEAD;
            record.leadMs_ = toMs(cpuLead);
            // Coalesced sleeps can overshoot a sub-millisecond CPU frame, so
            // bounded spinning trades a little CPU time for input timing.
            if (delay > kPacingSpinSeconds && !m_overlapStartWaitSpinOnly) {
                const double sleepUntil = deadline - kPacingSpinSeconds;
                double remaining = sleepUntil - steadyClockSeconds();
                while (remaining > 0.0) {
                    const double duration = m_overlapStartSleepSliceSeconds > 0.0
                                                ? IRMath::min(
                                                      remaining, m_overlapStartSleepSliceSeconds
                                                  )
                                                : remaining;
                    std::this_thread::sleep_for(std::chrono::duration<double>(duration));
                    remaining = sleepUntil - steadyClockSeconds();
                }
            }
            while (steadyClockSeconds() < deadline) {
                const auto status = m_submittedFrame->status();
                if (isFinished(status)) {
                    record.startWaitEndedByCompletion_ = true;
                    break;
                }
            }
            if (!m_longCpuLead) {
                const auto status = m_submittedFrame->status();
                const bool completed = isFinished(status);
                m_shortLeadAdjustmentSeconds = completed
                    ? IRMath::min(
                          m_shortLeadAdjustmentSeconds + kShortLeadMissStepSeconds,
                          kMaxShortLeadAdjustmentSeconds
                      )
                    : IRMath::max(
                          m_shortLeadAdjustmentSeconds - kShortLeadHitStepSeconds, 0.0
                      );
            }
        }
        collectSubmittedFrame(false);
        m_cpuStartSeconds = steadyClockSeconds();
        if (recordOverlap) {
            record.startWaitMs_ = toMs(m_cpuStartSeconds - waitStartSeconds);
            record.startCore_ = currentCpuNumber();
            m_cpuStartThreadSeconds = threadCpuSeconds();
        }
        m_pendingOverlapRecord = record;
        if (overlap) {
            prepareFrameCommands();
        }
    }

    void prepareFrameCommands() override {
        if (metalCommandBuffer() == nullptr) {
            setMetalCommandBuffer(metalCommandQueue()->commandBuffer());
        }
    }

    void beginFrame() override {
        ++m_frameNumber;
        collectSubmittedFrame(false);
        // Keep the recording buffer even without a drawable: updates and
        // readback copies still need ordering against the executing frame.
        prepareFrameCommands();
        auto *layer = metalLayer();
        CA::MetalDrawable *drawable = nullptr;
        m_drawableWaitSeconds.reset();
        if (!isOffscreen() && layer != nullptr) {
            const double acquireStartSeconds = steadyClockSeconds();
            drawable = layer->nextDrawable();
            // A null return acquired nothing: the frame is skipped, and its
            // wait is absent rather than a sample.
            if (drawable == nullptr) {
                recordMetalSkippedFrame();
            } else {
                m_drawableWaitSeconds = steadyClockSeconds() - acquireStartSeconds;
            }
        }
        setMetalDrawable(drawable);
    }

    void prepareInput() override {
        if (!m_overlap || m_longCpuLead || m_submittedFrame == nullptr ||
            m_submitToEndSeconds <= 0.0 || (m_overlapCpuBoundFrames && m_cpuBound)) {
            return;
        }
        const double deadline = m_submitSeconds + m_submitToEndSeconds - kShortInputLeadSeconds;
        const double holdStartSeconds = steadyClockSeconds();
        double now = holdStartSeconds;
        while (now < deadline) {
            const auto status = m_submittedFrame->status();
            if (isFinished(status)) {
                break;
            }
            now = steadyClockSeconds();
        }
        if (m_frameCompletions.enabled()) {
            m_pendingOverlapRecord.inputWaitMs_ += toMs(steadyClockSeconds() - holdStartSeconds);
            ++m_pendingOverlapRecord.inputWaits_;
        }
    }

    void present() override {
        auto *commandBuffer = metalCommandBuffer();
        const double cpuSeconds = steadyClockSeconds() - m_cpuStartSeconds;
        const bool recordOverlap = m_frameCompletions.enabled();
        IRProfile::FrameOverlapRecord &record = m_pendingOverlapRecord;
        m_frameOverlapRecord.reset();
        if (recordOverlap) {
            record.presented_ = m_cpuStartSeconds > 0.0;
            record.cpuSampleMs_ = toMs(cpuSeconds);
            record.cpuOnCpuMs_ = toMs(threadCpuSeconds() - m_cpuStartThreadSeconds);
            record.presentCore_ = currentCpuNumber();
        }
        if (m_cpuStartSeconds > 0.0) {
            m_cpuSeconds = m_cpuSeconds == 0.0 ? cpuSeconds : 0.9 * m_cpuSeconds + 0.1 * cpuSeconds;
            m_latestCpuSeconds = cpuSeconds;
        }
        const double joinStartSeconds = recordOverlap ? steadyClockSeconds() : 0.0;
        collectSubmittedFrame(true);
        if (recordOverlap) {
            record.cpuEstimateAfterMs_ = toMs(m_cpuSeconds);
            record.submitJoinMs_ = toMs(steadyClockSeconds() - joinStartSeconds);
        }
        beginFrameTiming();
        if (commandBuffer == nullptr) {
            m_gpuFrameTiming.endFrame();
            m_timingStarted = false;
            return;
        }
        endMetalRenderPass();
        if (auto *drawable = metalDrawable(); drawable != nullptr) {
            if (m_loadingScreenPending) {
                m_loadingScreenPending = dismissMetalLoadingScreenOnPresent(drawable);
            }
            commandBuffer->presentDrawable(drawable);
        }
        m_frameCompletions.submitted(steadyClockSeconds);
        m_submitSeconds = steadyClockSeconds();
        commandBuffer->retain();
        m_submittedFrame = commandBuffer;
        m_submittedFrameNumber = m_frameNumber;
        m_submittedSerial = m_submissionSerial++;
        submitMetalResources();
        commandBuffer->commit();
        setMetalDrawable(nullptr);
        setMetalCommandBuffer(nullptr);
        // A CPU-bound frame keeps the serialized cadence: otherwise more frames
        // reuse the preceding fixed update's input poll and input latency rises.
        // prepareInput() reads the same classification, so both hooks treat
        // the frame alike.
        m_cpuBound = m_submitToEndSeconds > 0.0 && m_cpuSeconds >= m_submitToEndSeconds;
        const bool serialize = !m_overlap || (m_cpuBound && !m_overlapCpuBoundFrames);
        const double serializeStartSeconds = recordOverlap ? steadyClockSeconds() : 0.0;
        if (serialize) {
            collectSubmittedFrame(true);
        } else {
            setMetalCommandBuffer(metalCommandQueue()->commandBuffer());
        }
        if (recordOverlap) {
            record.serializeJoinMs_ =
                serialize ? toMs(steadyClockSeconds() - serializeStartSeconds) : 0.0f;
            record.cpuBound_ = m_cpuBound;
            record.leftInFlight_ = !serialize;
            m_frameOverlapRecord = record;
        }
        paceOffscreenFrame();
    }

    // OFFSCREEN window mode: an engine-owned BGRA8 texture at the window's
    // framebuffer size stands in for the swapchain drawable. Same pixel format
    // and no depth attachment, so every pipeline state and the default-target
    // clear are exactly the ones a presented frame uses.
    void initOffscreenTarget(int width, int height, int refreshHz) {
        releaseOffscreenTarget();
        auto *descriptor = MTL::TextureDescriptor::texture2DDescriptor(
            MTL::PixelFormatBGRA8Unorm,
            static_cast<NS::UInteger>(width),
            static_cast<NS::UInteger>(height),
            false
        );
        descriptor->setUsage(
            static_cast<MTL::TextureUsage>(
                MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead
            )
        );
        descriptor->setStorageMode(MTL::StorageModeShared);
        try {
            m_offscreenTarget = newMetalTexture(
                descriptor, MetalAllocationKind::TEXTURE_2D, "offscreen screen target"
            );
        } catch (...) {
            descriptor->release();
            throw;
        }
        descriptor->release();
        setMetalOffscreenColorTexture(m_offscreenTarget);
        m_offscreenRefreshHz = refreshHz;
        m_offscreenPacer.reset(
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(1.0 / static_cast<double>(refreshHz))
            ),
            std::chrono::steady_clock::now()
        );
    }

    void resizeOffscreenTarget(int width, int height) {
        initOffscreenTarget(width, height, m_offscreenRefreshHz);
    }

    void releaseOffscreenTarget() {
        if (m_offscreenTarget == nullptr) {
            return;
        }
        setMetalOffscreenColorTexture(nullptr);
        m_offscreenTarget->release();
        m_offscreenTarget = nullptr;
    }

    bool isOffscreen() const {
        return m_offscreenTarget != nullptr;
    }

    void clearDefaultFramebuffer() override {
        bindMetalDefaultRenderTarget();
        requestMetalRenderTargetClear();
    }

    void bindDefaultFramebuffer() override {
        bindMetalDefaultRenderTarget();
    }

    bool readDefaultFramebuffer(int x, int y, int width, int height, void *rgbaData) override {
        if (rgbaData == nullptr || width <= 0 || height <= 0) {
            return false;
        }

        MTL::Texture *texture = metalDefaultColorTexture();
        if (texture == nullptr) {
            return false;
        }

        if (x < 0 || y < 0 || x + width > static_cast<int>(texture->width()) ||
            y + height > static_cast<int>(texture->height())) {
            return false;
        }

        // Readback precedes presentation, so encoded work must complete before
        // getBytes() can observe this frame. finish() also renews the command
        // buffer for subsequent encoders and presentation.
        finish();

        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4U;
        std::vector<std::uint8_t> bgraData(static_cast<std::size_t>(height) * rowBytes);
        texture->getBytes(
            bgraData.data(),
            static_cast<NS::UInteger>(rowBytes),
            MTL::Region::Make2D(x, y, width, height),
            0
        );

        auto *rgbaPixels = static_cast<std::uint8_t *>(rgbaData);
        const bool needsBgraToRgbaSwizzle = texture->pixelFormat() == MTL::PixelFormatBGRA8Unorm ||
                                            texture->pixelFormat() == MTL::PixelFormatBGRA8Unorm_sRGB;

        if (!needsBgraToRgbaSwizzle) {
            std::memcpy(rgbaPixels, bgraData.data(), bgraData.size());
            return true;
        }

        for (std::size_t i = 0; i < bgraData.size(); i += 4U) {
            rgbaPixels[i + 0] = bgraData[i + 2];
            rgbaPixels[i + 1] = bgraData[i + 1];
            rgbaPixels[i + 2] = bgraData[i + 0];
            rgbaPixels[i + 3] = bgraData[i + 3];
        }

        return true;
    }

    void dispatchCompute(std::uint32_t x, std::uint32_t y, std::uint32_t z) override {
        auto *commandBuffer = metalCommandBuffer();
        auto *pipeline = activeMetalPipeline();
        if (commandBuffer == nullptr || pipeline == nullptr || !pipeline->isComputePipeline()) {
            return;
        }

        auto *encoder = prepareDispatch(commandBuffer, pipeline);
        if (encoder == nullptr) {
            return;
        }
        encoder->dispatchThreadgroups(
            MTL::Size(x, y, z),
            pipeline->getThreadsPerThreadgroup()
        );
        encoder->endEncoding();
    }

    // Encoder boundaries order work that shares resources: every dispatch has
    // its own encoder, and ending the open render pass orders the draws before
    // the barrier against everything after it.
    void memoryBarrier(BarrierType) override {
        endMetalRenderPass();
    }

    void unbindBufferBase(BufferTarget target, std::uint32_t index) override {
        bindMetalBuffer(target, index, nullptr, 0);
    }

    void dispatchComputeIndirect(const Buffer *indirectBuffer, std::ptrdiff_t offset) override {
        auto *commandBuffer = metalCommandBuffer();
        auto *pipeline = activeMetalPipeline();
        if (commandBuffer == nullptr || pipeline == nullptr || !pipeline->isComputePipeline()) {
            return;
        }
        if (indirectBuffer == nullptr) {
            return;
        }
        auto *mtlIndirectBuffer = static_cast<MTL::Buffer *>(indirectBuffer->getNativeBuffer());
        if (mtlIndirectBuffer == nullptr) {
            return;
        }

        auto *encoder = prepareDispatch(commandBuffer, pipeline);
        if (encoder == nullptr) {
            return;
        }
        markMetalBufferEncoded(mtlIndirectBuffer);
        encoder->dispatchThreadgroups(
            mtlIndirectBuffer,
            static_cast<NS::UInteger>(offset),
            pipeline->getThreadsPerThreadgroup()
        );
        encoder->endEncoding();
    }
    void drawElements(DrawMode drawMode, int count, IndexType indexType) override {
        auto *pipeline = activeMetalPipeline();
        const auto &layout = activeMetalVertexLayout();
        if (pipeline == nullptr || pipeline->isComputePipeline() || layout.indexBuffer_ == nullptr) {
            return;
        }

        auto *encoder = prepareDraw(pipeline, layout);
        if (encoder == nullptr) {
            return;
        }
        markMetalBufferEncoded(layout.indexBuffer_);
        encoder->drawIndexedPrimitives(
            toMetalPrimitiveType(drawMode),
            static_cast<NS::UInteger>(count),
            toMetalIndexType(indexType),
            layout.indexBuffer_,
            0
        );
    }

    void drawElementsInstanced(DrawMode drawMode, int count, IndexType indexType, int instanceCount) override {
        if (instanceCount <= 0) {
            return;
        }
        auto *pipeline = activeMetalPipeline();
        const auto &layout = activeMetalVertexLayout();
        if (pipeline == nullptr || pipeline->isComputePipeline() || layout.indexBuffer_ == nullptr) {
            return;
        }

        auto *encoder = prepareDraw(pipeline, layout);
        if (encoder == nullptr) {
            return;
        }
        markMetalBufferEncoded(layout.indexBuffer_);
        encoder->drawIndexedPrimitives(
            toMetalPrimitiveType(drawMode),
            static_cast<NS::UInteger>(count),
            toMetalIndexType(indexType),
            layout.indexBuffer_,
            0,
            static_cast<NS::UInteger>(instanceCount)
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
        auto *pipeline = activeMetalPipeline();
        const auto &layout = activeMetalVertexLayout();
        if (pipeline == nullptr || pipeline->isComputePipeline() || layout.indexBuffer_ == nullptr) {
            return;
        }
        auto *mtlIndirect = static_cast<MTL::Buffer *>(indirectBuffer->getNativeBuffer());
        if (mtlIndirect == nullptr) {
            return;
        }

        auto *encoder = prepareDraw(pipeline, layout);
        if (encoder == nullptr) {
            return;
        }
        markMetalBufferEncoded(layout.indexBuffer_);
        markMetalBufferEncoded(mtlIndirect);
        // Index/instance counts come from the GPU-written indirect args; the
        // leading five uints match MTLDrawIndexedPrimitivesIndirectArguments.
        encoder->drawIndexedPrimitives(
            toMetalPrimitiveType(drawMode),
            toMetalIndexType(indexType),
            layout.indexBuffer_,
            0,
            mtlIndirect,
            static_cast<NS::UInteger>(indirectOffset)
        );
    }

    void copyImageSubData(
        std::uint32_t, int, int, int, int,
        std::uint32_t, int, int, int, int,
        int, int, int
    ) override {
        // Metal texture copy - stub.
    }

    void copyTexture2D(const Texture2D &source, Texture2D &destination) override {
        IR_ASSERT(
            source.getSize() == destination.getSize() &&
                source.getNativePixelFormat() == destination.getNativePixelFormat(),
            "copyTexture2D: source and destination must match in size and native pixel format"
        );
        auto *src = static_cast<MTL::Texture *>(source.getNativeTexture());
        auto *dst = static_cast<MTL::Texture *>(destination.getNativeTexture());
        auto *commandBuffer = metalCommandBuffer();
        if (src == nullptr || dst == nullptr || commandBuffer == nullptr) {
            return;
        }
        // createBlitEncoder so an enclosing GpuSubStageScope samples the copy.
        auto *blit = createBlitEncoder(commandBuffer);
        blit->copyFromTexture(
            src,
            0,
            0,
            MTL::Origin::Make(0, 0, 0),
            MTL::Size::Make(src->width(), src->height(), 1),
            dst,
            0,
            0,
            MTL::Origin::Make(0, 0, 0)
        );
        blit->endEncoding();
    }

    void drawArrays(DrawMode drawMode, int first, int count) override {
        auto *pipeline = activeMetalPipeline();
        const auto &layout = activeMetalVertexLayout();
        if (pipeline == nullptr || pipeline->isComputePipeline()) {
            return;
        }

        auto *encoder = prepareDraw(pipeline, layout);
        if (encoder == nullptr) {
            return;
        }
        encoder->drawPrimitives(
            toMetalPrimitiveType(drawMode),
            static_cast<NS::UInteger>(first),
            static_cast<NS::UInteger>(count)
        );
    }

    void drawArraysInstanced(
        DrawMode drawMode, int first, int count, int instanceCount
    ) override {
        if (instanceCount <= 0) {
            return;
        }
        auto *pipeline = activeMetalPipeline();
        const auto &layout = activeMetalVertexLayout();
        if (pipeline == nullptr || pipeline->isComputePipeline()) {
            return;
        }

        auto *encoder = prepareDraw(pipeline, layout);
        if (encoder == nullptr) {
            return;
        }
        encoder->drawPrimitives(
            toMetalPrimitiveType(drawMode),
            static_cast<NS::UInteger>(first),
            static_cast<NS::UInteger>(count),
            static_cast<NS::UInteger>(instanceCount)
        );
    }

    void setPolygonMode(PolygonMode) override {}

    void enableBlending() override {
        m_blendingEnabled = true;
    }
    void disableBlending() override {
        m_blendingEnabled = false;
    }
    void setDepthTest(bool enabled) override {
        setMetalDepthTestEnabled(enabled);
    }
    void setDepthWrite(bool enabled) override {
        setMetalDepthWriteEnabled(enabled);
    }
    void clearTexImage(const Texture2D *textureWrapper, int level, const void *data) override {
        if (textureWrapper == nullptr) {
            return;
        }
        auto *texture = static_cast<MTL::Texture *>(textureWrapper->getNativeTexture());
        if (texture == nullptr) {
            return;
        }
        const NS::UInteger width = texture->width();
        const NS::UInteger height = texture->height();
        if (width == 0 || height == 0) {
            return;
        }
        std::size_t bytesPerPixel = 4;
        const auto pixelFormat = texture->pixelFormat();
        if (pixelFormat == MTL::PixelFormatRG32Uint ||
            pixelFormat == MTL::PixelFormatRGBA16Float) {
            bytesPerPixel = 8;
        } else if (pixelFormat == MTL::PixelFormatRGBA32Float) {
            bytesPerPixel = 16;
        }
        const std::size_t totalBytes =
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * bytesPerPixel;

        MTL::Buffer *clearBuf = ensureClearSourceBuffer(texture, bytesPerPixel, data);

        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer != nullptr) {
            // GPU-side blit: no per-frame allocation, no replaceRegion stall.
            // Routed through createBlitEncoder so an active GpuSubStageScope
            // samples this clear.
            auto *blit = createBlitEncoder(commandBuffer);
            blit->copyFromBuffer(
                clearBuf,
                0,
                static_cast<NS::UInteger>(width * bytesPerPixel),
                totalBytes,
                MTL::Size::Make(width, height, 1),
                texture,
                0,
                static_cast<NS::UInteger>(level),
                MTL::Origin::Make(0, 0, 0)
            );
            blit->endEncoding();

            // Mirror the clear into the image atomic scratch buffer so atomic
            // image-min sees the same starting state as the texture itself.
            //
            // ensure, not lookup: bindAsImage creates the scratch lazily, and a
            // canvas's tick clears its distance texture before it ever binds it,
            // so a lookup finds nothing on the first tick and skips the mirror —
            // leaving the freshly allocated scratch at its zero fill. Zero is the
            // NEAREST depth, not the empty sentinel, so every atomicMin loses
            // against it (stage 2's `scratch == depth` winner tap then matches
            // nothing) and resolveImageAtomicScratch blits a solid nearest-depth
            // surface over the whole texture. Ensuring the buffer here is what
            // makes this mirror unconditional, which is what both consumers of
            // that property already assume. Canvas distance textures
            // cleared here are image-bound later in the same frame, so the
            // ensure only moves their allocation earlier. The exception is the
            // per-axis resolveDepth_, cleared at (yaw-gated) allocation but
            // image-bound only when a consumer stage is registered — a rotating
            // creation with neither consumer pays one main-canvas-sized scratch
            // it never binds. Bounded, one-time, torn down with the texture.
            if (pixelFormat == MTL::PixelFormatR32Sint) {
                if (MTL::Buffer *scratch = ensureImageAtomicScratchBuffer(texture);
                    scratch != nullptr) {
                    auto *blit2 = createBlitEncoder(commandBuffer);
                    blit2->copyFromBuffer(clearBuf, 0, scratch, 0, totalBytes);
                    blit2->endEncoding();
                }
            }
        } else {
            // No command buffer (e.g. during startup init): fall back to replaceRegion.
            texture->replaceRegion(
                MTL::Region::Make2D(0, 0, width, height),
                static_cast<NS::UInteger>(level),
                clearBuf->contents(),
                static_cast<NS::UInteger>(width * bytesPerPixel)
            );
            // Same ensure-not-lookup contract as the GPU blit path: a startup-init
            // clear must leave the scratch holding the sentinel too, or the mirror
            // is unconditional on only one of the two branches.
            if (pixelFormat == MTL::PixelFormatR32Sint) {
                if (MTL::Buffer *scratch = ensureImageAtomicScratchBuffer(texture);
                    scratch != nullptr) {
                    std::memcpy(scratch->contents(), clearBuf->contents(), totalBytes);
                }
            }
        }
    }

    // Reverse of the clearTexImage scratch mirror above: copy the R32I
    // image-atomic scratch back over the texture so a later sampler /
    // access::read pass sees what the atomic passes wrote. Same geometry as
    // that mirror blit, opposite direction. Textures with no paired scratch
    // (every non-R32I format — R32I pairs at whichever comes first, this
    // clearTexImage or MetalTexture2DImpl's bindImage) return early, so this
    // stays a no-op wherever it can't apply.
    void resolveImageAtomicScratch(const Texture2D *textureWrapper) override {
        if (textureWrapper == nullptr) {
            return;
        }
        auto *texture = static_cast<MTL::Texture *>(textureWrapper->getNativeTexture());
        MTL::Buffer *scratch = lookupImageAtomicScratchBuffer(texture);
        if (scratch == nullptr) {
            return;
        }
        // No CPU fallback here, deliberately — unlike clearTexImage above, which
        // falls back to replaceRegion/memcpy because it runs during startup init
        // before any command buffer exists. The scratch only ever holds state a
        // mid-frame atomic pass wrote, so a pre-beginFrame() resolve would have
        // nothing to materialize; a future caller reaching this early return is
        // asking at the wrong point in the frame, not hitting a missing path.
        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer == nullptr) {
            return;
        }
        const NS::UInteger width = texture->width();
        const NS::UInteger height = texture->height();
        if (width == 0 || height == 0) {
            return;
        }
        // Sized to match by construction: ensureImageAtomicScratchBuffer
        // (metal_runtime.cpp) allocates width * height * sizeof(int32) for the
        // very texture it is keyed on, and the texture's destructor releases the
        // entry, so a live scratch always spans its whole texture.
        const std::size_t bytesPerRow = static_cast<std::size_t>(width) * sizeof(std::int32_t);
        const std::size_t totalBytes = bytesPerRow * static_cast<std::size_t>(height);

        // createBlitEncoder, never a raw blitCommandEncoder: sub-stage timing
        // attribution rides on it, and this blit runs inside the
        // caller's GpuSubStageScope.
        auto *blit = createBlitEncoder(commandBuffer);
        blit->copyFromBuffer(
            scratch,
            0,
            static_cast<NS::UInteger>(bytesPerRow),
            static_cast<NS::UInteger>(totalBytes),
            MTL::Size::Make(width, height, 1),
            texture,
            0,
            0,
            MTL::Origin::Make(0, 0, 0)
        );
        blit->endEncoding();
    }

    using RenderDevice::fillBuffer;
    void fillBuffer(
        const Buffer *buffer, std::size_t offsetBytes, std::size_t sizeBytes, std::uint8_t byteValue
    ) override {
        if (buffer == nullptr || sizeBytes == 0) {
            return;
        }
        auto *mtlBuffer = static_cast<MTL::Buffer *>(buffer->getNativeBuffer());
        if (mtlBuffer == nullptr || offsetBytes >= mtlBuffer->length()) {
            return;
        }
        const std::size_t available = mtlBuffer->length() - offsetBytes;
        const std::size_t clamped = sizeBytes < available ? sizeBytes : available;
        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer != nullptr) {
            auto *blit = createBlitEncoder(commandBuffer);
            blit->fillBuffer(
                mtlBuffer,
                NS::Range::Make(
                    static_cast<NS::UInteger>(offsetBytes), static_cast<NS::UInteger>(clamped)
                ),
                byteValue
            );
            blit->endEncoding();
            markMetalBufferEncoded(mtlBuffer);
        } else {
            // No command buffer (e.g. during startup init) — the GPU can't be
            // reading the buffer yet, so a direct CPU fill is safe. contents()
            // is null for a private-storage-mode buffer (no CPU-visible
            // mapping); this PR's call sites are all shared-storage mid-frame,
            // but guard the pointer so a future private-buffer caller no-ops
            // here instead of memset'ing null.
            if (void *mapped = mtlBuffer->contents()) {
                std::memset(static_cast<std::uint8_t *>(mapped) + offsetBytes, byteValue, clamped);
            }
        }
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
        auto *src = static_cast<MTL::Buffer *>(source->getNativeBuffer());
        auto *dst = static_cast<MTL::Buffer *>(destination->getNativeBuffer());
        if (src == nullptr || dst == nullptr) {
            return;
        }
        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer != nullptr) {
            auto *blit = createBlitEncoder(commandBuffer);
            blit->copyFromBuffer(
                src,
                static_cast<NS::UInteger>(sourceOffset),
                dst,
                static_cast<NS::UInteger>(destinationOffset),
                static_cast<NS::UInteger>(sizeBytes)
            );
            blit->endEncoding();
            markMetalBufferEncoded(src);
            markMetalBufferEncoded(dst);
        } else if (src->contents() != nullptr && dst->contents() != nullptr) {
            // No command buffer yet, so no queued work can touch either side.
            std::memcpy(
                static_cast<std::uint8_t *>(dst->contents()) + destinationOffset,
                static_cast<const std::uint8_t *>(src->contents()) + sourceOffset,
                sizeBytes
            );
        }
    }

    void finish() override {
        collectSubmittedFrame(true);
        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer == nullptr) {
            return;
        }
        endMetalRenderPass();
        ++m_midFrameDrains;
        beginFrameTiming();
        commandBuffer->commit();
        commandBuffer->waitUntilCompleted();
        m_completedSerial = m_submissionSerial++;
        recordCompletedFrameBuffer(commandBuffer, m_frameNumber);
        releaseDeferredMetalBuffers();
        setMetalCommandBuffer(metalCommandQueue()->commandBuffer());
    }

    void waitForSubmittedWork() override {
        // Keep the recording buffer open: callers only need submitted work.
        collectSubmittedFrame(true);
    }

    std::uint64_t submissionSerial() const override {
        return m_submissionSerial;
    }

    std::uint64_t completedSubmissionSerial() override {
        collectSubmittedFrame(false);
        return m_completedSerial;
    }

    GpuTimestampHandle createTimestampPair() override {
        if (!m_supportsTimestampPairs) {
            return kInvalidGpuTimestampHandle;
        }

        auto *descriptor = MTL::CounterSampleBufferDescriptor::alloc()->init();
        descriptor->setCounterSet(m_timestampCounterSet);
        descriptor->setSampleCount(kTimestampEncoderPairCapacity * 2);
        descriptor->setStorageMode(MTL::StorageModeShared);

        NS::Error *error = nullptr;
        MTL::CounterSampleBuffer *sampleBuffer =
            metalDevice()->newCounterSampleBuffer(descriptor, &error);
        descriptor->release();

        if (sampleBuffer == nullptr) {
            // Per-pair failure (quota exhaustion mid-tagStage loop is the
            // common cause) is non-fatal: stages that already got valid
            // pairs keep timing, the observer no-ops on this stage's invalid
            // handles (see `nextAvailableSlot`), and `useLegacyTiming` does
            // not flip — global state matches the constructor probe, not
            // a per-call result. Log once so the operator notices the
            // degradation but doesn't get spammed.
            if (!m_loggedTimestampAllocFailure) {
                const char *description =
                    error != nullptr && error->localizedDescription() != nullptr
                        ? error->localizedDescription()->utf8String()
                        : "<unknown>";
                IR_LOG_WARN(
                    "Failed to create Metal timestamp counter sample buffer "
                    "(quota likely exhausted; later-tagged stages skip per-stage GPU timing): {}",
                    description
                );
                m_loggedTimestampAllocFailure = true;
            }
            return kInvalidGpuTimestampHandle;
        }

        const GpuTimestampHandle handle = m_nextTimestampHandle++;
        m_timestamps.push_back(MetalTimestampPair{sampleBuffer, false, false});
        return handle;
    }

    void destroyTimestampPair(GpuTimestampHandle handle) override {
        MetalTimestampPair *pair = findTimestampPair(handle);
        if (pair == nullptr) {
            return;
        }
        releaseTimestampPair(*pair);
    }

    bool supportsGpuTimestampPairs() const override {
        return m_supportsTimestampPairs;
    }

    int recommendedTimestampPairsInFlight() const override {
        // A pending slot is skipped by the timing observer, never overwritten.
        // Keeping one pair per stage stays within the device counter-buffer limit.
        return 1;
    }

    void writeTimestamp(GpuTimestampHandle handle, TimestampSlot slot) override {
        MetalTimestampPair *pair = findTimestampPair(handle);
        if (pair == nullptr || pair->sampleBuffer_ == nullptr) {
            return;
        }
        // A render pass samples the attachment active when it began, so one
        // straddling this boundary would charge its draws to the wrong stage.
        endMetalRenderPass();

        if (slot == TimestampSlot::START) {
            releaseTimestampCompletion(*pair);
            g_nextComputeTimestampAttachment = {pair->sampleBuffer_, 0};
            pair->hasStart_ = true;
            pair->hasEnd_ = false;
            pair->encoderCount_ = 0;
        } else {
            pair->encoderCount_ = g_nextComputeTimestampAttachment.encoderCount_;
            pair->completionBuffer_ = metalCommandBuffer();
            pair->completionStatus_ = MTL::CommandBufferStatusError;
            if (pair->completionBuffer_ != nullptr) {
                pair->completionStatus_ = pair->completionBuffer_->status();
                pair->completionBuffer_->retain();
            }
            // Encoders created before the next START stay untracked.
            g_nextComputeTimestampAttachment = {};
            pair->hasEnd_ = true;
        }
    }

    bool readTimestampPairMs(GpuTimestampHandle handle, float &outMs) override {
        return pollTimestampPairMs(handle, outMs) == TimestampReadStatus::READY;
    }

    TimestampReadStatus pollTimestampPairMs(GpuTimestampHandle handle, float &outMs) override {
        GpuTimestampSample sample;
        const TimestampReadStatus status = pollTimestampSample(handle, sample);
        if (status == TimestampReadStatus::READY) {
            outMs = sample.exclusiveValid_ ? sample.exclusiveMs_ : sample.windowMs_;
        }
        return status;
    }

    TimestampReadStatus
    pollTimestampSample(GpuTimestampHandle handle, GpuTimestampSample &out) override {
        MetalTimestampPair *pair = findTimestampPair(handle);
        if (pair == nullptr || pair->sampleBuffer_ == nullptr) {
            return TimestampReadStatus::INVALID;
        }
        if (!pair->hasStart_ || !pair->hasEnd_) {
            return TimestampReadStatus::PENDING;
        }
        if (pair->encoderCount_ == 0) {
            releaseTimestampCompletion(*pair);
            return TimestampReadStatus::INVALID;
        }
        const auto status = pair->completionBuffer_ != nullptr
                                ? pair->completionBuffer_->status()
                                : pair->completionStatus_;
        pair->completionStatus_ = status;
        if (status == MTL::CommandBufferStatusError) {
            releaseTimestampCompletion(*pair);
            return TimestampReadStatus::INVALID;
        }
        if (status != MTL::CommandBufferStatusCompleted) {
            return TimestampReadStatus::PENDING;
        }
        releaseTimestampCompletion(*pair);
        const NS::UInteger pairCount =
            IRMath::min(pair->encoderCount_, kTimestampEncoderPairCapacity);
        NS::Data *data =
            pair->sampleBuffer_->resolveCounterRange(NS::Range::Make(0, pairCount * 2));
        if (data == nullptr ||
            data->length() < sizeof(MTL::CounterResultTimestamp) * pairCount * 2) {
            return TimestampReadStatus::INVALID;
        }
        auto *samples = static_cast<const std::uint64_t *>(data->mutableBytes());
        if (samples == nullptr) {
            return TimestampReadStatus::INVALID;
        }
        static_assert(sizeof(MTL::CounterResultTimestamp) == sizeof(std::uint64_t));
        static_assert(MTL::CounterErrorValue == kGpuCounterErrorValue);
        std::array<GpuEncoderInterval, kTimestampEncoderPairCapacity> scratch{};
        const GpuEncoderIntervalResult resolved = resolveGpuEncoderIntervals(
            std::span<const std::uint64_t>(samples, pairCount * 2),
            pair->encoderCount_,
            kTimestampEncoderPairCapacity,
            pair->previousBoundary_,
            scratch
        );
        const auto previousBoundary = pair->previousBoundary_;
        for (NS::UInteger i = 0; i < pairCount * 2; ++i) {
            if (samples[i] != kGpuCounterErrorValue) {
                pair->previousBoundary_ = IRMath::max(pair->previousBoundary_, samples[i]);
            }
        }
        if (!resolved.valid_) {
            if (!pair->loggedInvalid_) {
                IR_LOG_WARN(
                    "Discarded Metal GPU timestamp pair {}: {} encoders, first start={}, "
                    "first end={}, previousBoundary={}",
                    handle,
                    pair->encoderCount_,
                    samples[0],
                    samples[1],
                    previousBoundary
                );
                pair->loggedInvalid_ = true;
            }
            return TimestampReadStatus::INVALID;
        }
        out.exclusiveMs_ = static_cast<float>(resolved.exclusiveTicks_) / 1'000'000.0f;
        out.windowMs_ = static_cast<float>(resolved.windowTicks_) / 1'000'000.0f;
        out.exclusiveValid_ = resolved.exclusiveValid_;
        return TimestampReadStatus::READY;
    }

  private:
    // The draw's render encoder with its pipeline, depth-stencil state and
    // resources bound, or nullptr when no pass can open. Run every guard
    // before this: renderEncoderForDraw may open a render pass.
    MTL::RenderCommandEncoder *prepareDraw(
        MetalPipelineStateProvider *pipeline, const MetalVertexLayoutBinding &layout
    ) {
        auto *encoder = renderEncoderForDraw();
        if (encoder == nullptr) {
            return nullptr;
        }
        ++metalRenderPassStats().draws_;

        auto *pipelineState = pipeline->getRenderPipelineState(
            currentMetalRenderPipelineKey(m_blendingEnabled),
            layout.vertexDescriptor_
        );
        IR_ASSERT(pipelineState != nullptr, "Failed to get Metal render pipeline state");
        encoder->setRenderPipelineState(pipelineState);
        if (metalCurrentDepthTexture() != nullptr) {
            encoder->setDepthStencilState(currentMetalDepthStencilState());
        }
        bindRenderResources(encoder, layout.vertexBuffer_);
        return encoder;
    }

    // A compute encoder with `pipeline` and the bound resources set, or
    // nullptr. The caller dispatches and ends it.
    static MTL::ComputeCommandEncoder *prepareDispatch(
        MTL::CommandBuffer *commandBuffer, MetalPipelineStateProvider *pipeline
    ) {
        auto *encoder = createComputeEncoder(commandBuffer);
        if (encoder == nullptr) {
            return nullptr;
        }
        encoder->setComputePipelineState(pipeline->getComputePipelineState());
        bindComputeResources(encoder);
        return encoder;
    }

    void beginFrameTiming() {
        if (!m_timingStarted) {
            m_gpuFrameTiming.beginFrame();
            m_timingStarted = true;
        }
    }

    void collectSubmittedFrame(bool wait) {
        if (m_submittedFrame == nullptr) {
            return;
        }
        if (wait) {
            m_submittedFrame->waitUntilCompleted();
        }
        const auto status = m_submittedFrame->status();
        if (!isFinished(status)) {
            return;
        }
        reportFrameEnd(m_frameCompletions, m_submittedFrame);
        recordCompletedFrameBuffer(m_submittedFrame, m_submittedFrameNumber);
        const double submitToEndSeconds = m_submittedFrame->GPUEndTime() - hostTimeSeconds() +
                                          steadyClockSeconds() - m_submitSeconds;
        if (status == MTL::CommandBufferStatusCompleted && submitToEndSeconds > 0.0) {
            m_submitToEndSeconds = m_submitToEndSeconds == 0.0
                ? submitToEndSeconds
                : 0.9 * m_submitToEndSeconds + 0.1 * submitToEndSeconds;
        }
        m_completedSerial = m_submittedSerial;
        completeMetalSubmission();
        m_gpuFrameTiming.endFrame();
        m_timingStarted = false;
        m_submittedFrame->release();
        m_submittedFrame = nullptr;
    }

    static void releaseTimestampCompletion(MetalTimestampPair &pair) {
        if (pair.completionBuffer_ != nullptr) {
            pair.completionBuffer_->release();
            pair.completionBuffer_ = nullptr;
        }
    }

    MetalTimestampPair *findTimestampPair(GpuTimestampHandle handle) {
        if (handle == kInvalidGpuTimestampHandle || handle > m_timestamps.size()) {
            return nullptr;
        }
        return &m_timestamps[handle - 1];
    }

    void releaseTimestampPair(MetalTimestampPair &pair) {
        releaseTimestampCompletion(pair);
        if (pair.sampleBuffer_ != nullptr) {
            pair.sampleBuffer_->release();
            pair.sampleBuffer_ = nullptr;
        }
        pair.hasStart_ = false;
        pair.hasEnd_ = false;
    }

    // A presented frame is paced by the display: nextDrawable blocks until
    // the swapchain has a free drawable, so the loop runs at the refresh
    // rate. OFFSCREEN has no such gate, so the same cadence is reproduced by
    // sleeping to the frame's refresh-interval deadline once the GPU work is
    // complete. Per-second CPU/GPU load — and the --auto-record sim rate —
    // then match a visible run instead of spinning as fast as the GPU allows.
    // A frame that finishes after its deadline does not sleep at all (a
    // sleep there would add a whole interval to every over-budget frame
    // time); the schedule re-anchors at its completion. Every frame records
    // its sleep, 0 ms when late, as the `IRProfile::kOffscreenPacingPhase` CPU phase row
    // of the profile report — in every build type, not behind IR_PROFILE_SCOPE.
    void paceOffscreenFrame() {
        if (!isOffscreen()) {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        const auto deadline = m_offscreenPacer.frameCompleted(now);
        double sleptMs = 0.0;
        if (deadline > now) {
            std::this_thread::sleep_until(deadline);
            sleptMs = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - now
            )
                          .count();
        }
        IRProfile::cpuFrameHistogram().record(IRProfile::kOffscreenPacingPhase, sleptMs);
    }

    // Persists across draws, encoders, and frames until the matching
    // disable, like GL_BLEND; starts off to match the GL default.
    bool m_blendingEnabled = false;
    // The serial assigned to the recording command buffer when it is committed.
    std::uint64_t m_submissionSerial = 1;
    bool m_loadingScreenPending = true;
    std::uint64_t m_frameNumber = 0;
    std::uint64_t m_submittedFrameNumber = 0;
    std::uint64_t m_completedSerial = 0;
    std::uint64_t m_submittedSerial = 0;
    std::uint64_t m_midFrameDrains = 0;
    MTL::CommandBuffer *m_submittedFrame = nullptr;
    bool m_overlap = false;
    bool m_timingStarted = false;
    bool m_longCpuLead = false;
    bool m_cpuBound = false;
    bool m_overlapStartWaitSpinOnly = false;
    OverlapLeadOverride m_leadOverride = OverlapLeadOverride::PREDICTED;
    IRProfile::FrameOverlapRecord m_pendingOverlapRecord;
    double m_cpuStartThreadSeconds = 0.0;
    bool m_overlapCpuBoundFrames = false;
    double m_shortLeadAdjustmentSeconds = 0.0;
    double m_overlapStartSleepSliceSeconds = 0.0;
    double m_submitSeconds = 0.0;
    double m_cpuStartSeconds = 0.0;
    double m_cpuSeconds = 0.0;
    // Qualifies long lead only; the lead size and CPU-bound admission read
    // the smoothed m_cpuSeconds.
    double m_latestCpuSeconds = 0.0;
    double m_submitToEndSeconds = 0.0;
    GpuTimestampHandle m_nextTimestampHandle = 1;
    std::vector<MetalTimestampPair> m_timestamps;
    MTL::CounterSet *m_timestampCounterSet = nullptr;
    bool m_supportsTimestampPairs = false;
    bool m_loggedTimestampAllocFailure = false;
    std::unordered_map<MTL::Texture *, MTL::Buffer *> m_clearSourceBuffers;
    MTL::Texture *m_offscreenTarget = nullptr;
    int m_offscreenRefreshHz = 0;
    OffscreenFramePacer m_offscreenPacer;
};

// Intentionally leaked so the device state outlives all other statics.
// Mirrors the same pattern in metal_runtime.cpp's `g_runtime()`. Prevents
// use-after-destroy when `World`'s `RenderingResourceManager` destructs
// its `Texture2D` resources at static-destruction time: each
// `~MetalTexture2DImpl` calls `removeClearSourceBuffer(m_texture)`, which
// dereferences `m_clearSourceBuffers` on this device. Static-destruction
// order between this TU and the `inline` `g_world` in `ir_engine.hpp` is
// implementation-defined; without the leak, the device can be destroyed
// before the textures, and `find()` crashes on the corpse of its
// unordered_map.
MetalRenderDevice &metalRenderDevice() {
    static auto *device = new MetalRenderDevice{};
    return *device;
}
} // namespace

MTL::BlitCommandEncoder *createMetalBlitEncoder() {
    return createBlitEncoder(metalCommandBuffer());
}

MTL::Buffer *metalTextureClearSource(
    MTL::Texture *texture, std::size_t pixelBytes, const void *data
) {
    return metalRenderDevice().ensureClearSourceBuffer(texture, pixelBytes, data);
}

void removeClearSourceBuffer(MTL::Texture *texture) {
    metalRenderDevice().releaseClearSourceBuffer(texture);
}

std::unique_ptr<RenderImpl> createRenderer() {
    return std::make_unique<MetalRenderImpl>();
}

// Headless render-device bring-up for GPU unit tests. Wires
// IRRender::device() to a windowless Metal device + command buffer so a test can
// drive the real ShaderProgram / Texture2D / dispatchCompute path without a
// swapchain. Mirrors MetalRenderImpl::init() minus the CAMetalLayer, which is
// only needed for presentation: initializeMetalRuntime stores the layer but
// never dereferences it (only beginFrame's nextDrawable does, and a headless
// test never calls beginFrame). Returns nullptr when no Metal device is
// available (headless CI with no GPU) so the caller can GTEST_SKIP cleanly. Not
// for production frame rendering — there is no drawable and nothing to present.
RenderDevice *bootstrapHeadlessRenderDevice() {
    MTL::Device *device = MTL::CreateSystemDefaultDevice();
    if (device == nullptr) {
        return nullptr;
    }
    metalRenderDevice().init(device, nullptr);
    setDevice(&metalRenderDevice());
    setMetalCommandBuffer(metalCommandQueue()->commandBuffer());
    return &metalRenderDevice();
}

MetalRenderImpl::MetalRenderImpl()
    : m_device{MTL::CreateSystemDefaultDevice()} {
    IRE_LOG_INFO("Initializing Metal render implementation.");
    setMetalBootstrapDevice(m_device);
}

MetalRenderImpl::~MetalRenderImpl() {
    metalRenderDevice().shutdown();
    if (m_device != nullptr) {
        m_device->release();
        m_device = nullptr;
    }
}

namespace {
// What a presented frame is paced to; the OFFSCREEN pacer reproduces it.
constexpr int kFallbackRefreshHz = 60;

int primaryDisplayRefreshHz() {
    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
    return (mode != nullptr && mode->refreshRate > 0) ? mode->refreshRate : kFallbackRefreshHz;
}
} // namespace

void MetalRenderImpl::init() {
    IR_ASSERT(m_device != nullptr, "Failed to create Metal device.");

    IRWindow::IRGLFWWindow &window = IRWindow::getWindow();
    if (window.getWindowMode() == IRWindow::WindowMode::OFFSCREEN) {
        // No CAMetalLayer at all: the engine-owned target replaces the
        // swapchain, so nothing depends on how the OS schedules drawables for
        // an unmapped (or occluded) surface.
        metalRenderDevice().init(m_device, nullptr);
        setDevice(&metalRenderDevice());
        int width = 0;
        int height = 0;
        window.getFramebufferSize(width, height);
        const int refreshHz = primaryDisplayRefreshHz();
        metalRenderDevice().initOffscreenTarget(width, height, refreshHz);
        window.setCallbackFramebufferSize(metalCallback_framebuffer_size);
        IRE_LOG_INFO(
            "Metal offscreen screen target attached ({}x{}, paced at {} Hz).",
            width,
            height,
            refreshHz
        );
        return;
    }

    GLFWwindow *rawWindow = window.getRawWindow();
    void *layerPtr = createMetalLayerForWindow(rawWindow, m_device);
    IR_ASSERT(layerPtr != nullptr, "Failed to create CAMetalLayer");
    m_layer = reinterpret_cast<CA::MetalLayer *>(layerPtr);

    metalRenderDevice().init(m_device, m_layer);
    setDevice(&metalRenderDevice());

    IRWindow::getWindow().setCallbackFramebufferSize(metalCallback_framebuffer_size);
    IRE_LOG_INFO("Metal surface attached to window.");
}

void MetalRenderImpl::printInfo() {
    if (m_device == nullptr) {
        IRE_LOG_WARN("Metal device is not initialized.");
        return;
    }
    auto *deviceName = m_device->name();
    IRE_LOG_INFO(
        "Metal device: {}",
        deviceName != nullptr ? deviceName->utf8String() : "<unknown>"
    );
}

void metalCallback_framebuffer_size(GLFWwindow *, int width, int height) {
    if (metalRenderDevice().isOffscreen()) {
        metalRenderDevice().resizeOffscreenTarget(width, height);
    } else {
        resizeMetalDrawable(width, height);
    }
    IRE_LOG_INFO("Resized Metal viewport to {}x{}", width, height);
}

} // namespace IRRender
