#ifndef RENDER_DEVICE_H
#define RENDER_DEVICE_H

#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/gpu_frame_timing.hpp>
#include <irreden/render/input_latency.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace IRRender {

class Buffer;
class Texture2D;

struct GpuMemoryStats {
    std::size_t processAllocatedBytes_ = 0;
    std::size_t deviceCapacityBytes_ = 0;
    std::size_t deviceAvailableBytes_ = 0;
};

// CPU writes through Buffer::subData / subDataRanges, cumulative since the
// device was created; a reader takes differences between two samples.
struct BufferWriteStats {
    // Backing allocations made because a write covered only part of a buffer
    // the GPU may still read, and the bytes those allocations hold.
    std::uint64_t partialWriteAllocations_ = 0;
    std::uint64_t partialWriteAllocatedBytes_ = 0;
    // Partial writes copied into the buffer on the GPU timeline from staging.
    std::uint64_t stagedPatches_ = 0;
    std::uint64_t stagedBytes_ = 0;
    // GPU operations used by staged patches: one per blit or scatter dispatch,
    // plus the bytes occupied by scatter destination indices.
    std::uint64_t stagedGpuCopies_ = 0;
    std::uint64_t stagedIndexBytes_ = 0;
    // Writes covering the whole buffer, served by a fresh backing.
    std::uint64_t fullReplacements_ = 0;
    // Writes that waited for the GPU to drain before landing.
    std::uint64_t midFrameWaits_ = 0;
};

struct DeviceErrorStats {
    std::uint64_t commandBufferErrors_ = 0;
    std::uint64_t skippedFrames_ = 0;
    std::uint64_t firstCommandBufferErrorFrame_ = 0;
    std::string_view firstCommandBufferError_;
};

// Draw calls and the render passes that encoded them, cumulative since the
// device was created. Consecutive draws to one target share a pass on a
// backend that keeps it open, so passes can fall well below draws.
struct RenderPassStats {
    std::uint64_t renderPasses_ = 0;
    std::uint64_t draws_ = 0;
};

// Backend counters. `supported_` false means the backend counts none of
// them, so every zero is unknown rather than measured.
struct RenderDeviceStats {
    bool supported_ = false;
    BufferWriteStats bufferWrites_;
    DeviceErrorStats errors_;
    RenderPassStats renderPasses_;
    std::uint64_t midFrameDrains_ = 0;
};

using GpuTimestampHandle = std::uint32_t;
constexpr GpuTimestampHandle kInvalidGpuTimestampHandle = 0;

enum class TimestampSlot {
    START,
    END,
};

enum class TimestampReadStatus {
    PENDING,
    READY,
    INVALID,
};

using DrawCounterHandle = std::uint32_t;
constexpr DrawCounterHandle kInvalidDrawCounterHandle = 0;

// Diagnostic counters bracketing draws. At most one counter of each kind is
// active at a time.
enum class DrawCounter {
    FRAGMENT_INVOCATIONS,
    SAMPLES_PASSED,
};

// One resolved stage invocation. `exclusiveMs_` is time during which the
// stage's own encoders were executing; `windowMs_` runs from its first encoder's
// start to its last encoder's end and can contain other stages' work. A backend
// whose pair cannot overlap earlier work reports the same value in both.
// `exclusiveValid_` is false when only the window is known for this invocation.
struct GpuTimestampSample {
    float exclusiveMs_ = 0.0f;
    float windowMs_ = 0.0f;
    bool exclusiveValid_ = false;
};

// Which lead mode an overlapping backend's predictor uses; PREDICTED chooses
// from its estimates.
enum class OverlapLeadOverride : std::uint8_t {
    PREDICTED,
    SHORT,
    LONG,
};

// Measurement only: GPU frames made artificially long. Frames count from 0 at
// the first frame after frame timing is enabled, so an index is a row of the
// profile report's per-frame records; without frame timing nothing is injected.
struct GpuDelayInjection {
    // Zero injects nothing.
    double delayMs_ = 0.0;
    std::uint32_t firstFrame_ = 0;
    // Frames between injections; zero injects once.
    std::uint32_t frameInterval_ = 0;

    bool appliesTo(std::uint32_t frame) const {
        if (delayMs_ <= 0.0 || frame < firstFrame_) {
            return false;
        }
        return frameInterval_ == 0 ? frame == firstFrame_
                                   : (frame - firstFrame_) % frameInterval_ == 0;
    }
};

class RenderDevice {
  public:
    virtual ~RenderDevice() = default;

    virtual void setGpuFrameTimingEnabled(bool enabled) {
        m_gpuFrameTiming.reset(enabled, false);
    }
    const GpuFrameTimingStats &gpuFrameTimingStats() const {
        return m_gpuFrameTiming.stats();
    }
    // Frame ends for the input latency probe. A backend that times them arms
    // the queue from setGpuFrameTimingEnabled; any other reports
    // NOT_MEASURED, never a zero reading. The frame loop names the frame the
    // next present() belongs to; that is not submissionSerial(), which a
    // mid-frame finish() also advances.
    FrameEndEvent frameEndEvent() const {
        return m_frameCompletions.endEvent();
    }
    void setPresentingFrame(std::uint64_t frameId) {
        m_frameCompletions.setFrameId(frameId);
    }
    std::uint64_t presentingFrameId() const {
        return m_frameCompletions.frameId();
    }
    std::uint64_t profiledSubmissions() const {
        return m_frameCompletions.submittedCount();
    }
    std::optional<IRProfile::FrameStartPacingSample> frameStartPacingSample() const {
        return m_frameStartPacingSample;
    }
    // The overlap scheduling of the frame whose present() ran last, while
    // frame timing is on; empty on a backend that does not overlap frames.
    std::optional<IRProfile::FrameOverlapRecord> frameOverlapRecord() const {
        return m_frameOverlapRecord;
    }
    // Never blocks: false when no finished frame is waiting.
    bool pollFrameCompletion(FrameCompletion &out) {
        return m_frameCompletions.poll(out);
    }
    // Submitted frames whose end has not been reported.
    std::uint32_t framesInFlight() const {
        return m_frameCompletions.inFlight();
    }
    // Seconds the frame whose beginFrame() ran last spent in its presentation
    // drawable acquisition; empty when that frame acquired none (OFFSCREEN, no
    // layer, an acquisition that returned no drawable, or a backend that does
    // not time it). This is display pacing, not CPU work.
    std::optional<double> drawableWaitSeconds() const {
        return m_drawableWaitSeconds;
    }
    // How many presented frames may still be executing when present()
    // returns. A backend whose present() waits for its frame ignores it.
    virtual void setMaxFramesInFlight(std::uint32_t maxFramesInFlight) {
        static_cast<void>(maxFramesInFlight);
    }
    // Measurement only: a frame the backend classifies as CPU-bound skips the
    // waits that keep it serialized and overlaps the GPU frame before it. A
    // backend without that classification ignores it.
    virtual void setOverlapCpuBoundFrames(bool overlap) {
        static_cast<void>(overlap);
    }
    // Measurement only: the overlap pacing wait before a frame's CPU start
    // spins for its whole length instead of sleeping first. A backend without
    // that wait ignores it.
    virtual void setOverlapStartWaitSpinOnly(bool spinOnly) {
        static_cast<void>(spinOnly);
    }
    // Measurement only: splits the sleep portion of the overlap start wait
    // into slices of this many milliseconds. Zero keeps one sleep.
    virtual void setOverlapStartSleepSliceMs(double sliceMs) {
        static_cast<void>(sliceMs);
    }
    // Measurement only: pins the overlap predictor's lead mode instead of
    // choosing it from the CPU/GPU estimate ratio. The estimates, the CPU-bound
    // classification and admission are unchanged. A backend without lead
    // modes ignores it.
    virtual void setOverlapLeadOverride(OverlapLeadOverride leadOverride) {
        static_cast<void>(leadOverride);
    }
    // Measurement only: holds the chosen frames' GPU work back so they read as
    // long GPU frames. A backend that cannot hold its queue ignores it.
    virtual void setGpuDelayInjection(const GpuDelayInjection &injection) {
        static_cast<void>(injection);
    }
    virtual GpuMemoryStats gpuMemoryStats() const {
        return {};
    }
    virtual RenderDeviceStats deviceStats() const {
        return {};
    }

    // Before frame work begins; a backend may delay CPU admission while the
    // previous GPU frame is still executing. prepareInput() may then preserve
    // late input sampling independently of that admission point.
    virtual void prepareCpuFrame(bool) {}
    virtual void prepareInput() {}
    // Makes a backend command stream available without acquiring a drawable.
    // INPUT-side GPU work must preserve the normal beginFrame() acquire point.
    virtual void prepareFrameCommands() {}
    // Presents the current frame inside the host window's live-resize
    // transaction when supported. Call before beginFrame() and clear after
    // present(); backends without such a transaction ignore it.
    virtual void setLiveResizePresent(bool enabled) {
        static_cast<void>(enabled);
    }
    virtual void beginFrame() = 0;
    virtual void present() = 0;

    virtual void dispatchCompute(std::uint32_t x, std::uint32_t y, std::uint32_t z) = 0;
    virtual void dispatchComputeIndirect(const Buffer *indirectBuffer, std::ptrdiff_t offset) = 0;
    virtual void memoryBarrier(BarrierType barrierType) = 0;
    // Clear one indexed UNIFORM or SHADER_STORAGE binding without disturbing
    // the other binding table at the same index.
    virtual void unbindBufferBase(BufferTarget target, std::uint32_t index) = 0;
    virtual void drawElements(DrawMode drawMode, int count, IndexType indexType) = 0;
    virtual void
    drawElementsInstanced(DrawMode drawMode, int count, IndexType indexType, int instanceCount) = 0;
    // Indirect instanced indexed draw: index/instance counts come from a
    // DrawElementsIndirectCommand (GL) / MTLDrawIndexedPrimitivesIndirectArguments
    // (Metal) at @p indirectOffset in @p indirectBuffer, GPU-written by a compute
    // pass earlier in the same frame. The bound element buffer supplies the
    // indices; the contract is symmetric with dispatchComputeIndirect.
    virtual void drawElementsInstancedIndirect(
        DrawMode drawMode,
        IndexType indexType,
        const Buffer *indirectBuffer,
        std::ptrdiff_t indirectOffset
    ) = 0;
    virtual void drawArrays(DrawMode drawMode, int first, int count) = 0;
    virtual void
    drawArraysInstanced(DrawMode drawMode, int first, int count, int instanceCount) = 0;
    // GPU-to-GPU copy of @p source's whole level-0 extent into @p destination,
    // ordered with the surrounding commands, with no CPU wait and no format
    // conversion. Both must be 2D textures of identical size and native pixel
    // format.
    virtual void copyTexture2D(const Texture2D &source, Texture2D &destination) = 0;
    virtual void bindDefaultFramebuffer() = 0;
    virtual void clearDefaultFramebuffer() = 0;
    virtual bool readDefaultFramebuffer(int x, int y, int width, int height, void *rgbaData) = 0;
    virtual void enableBlending() = 0;
    virtual void disableBlending() = 0;
    virtual void setDepthTest(bool enabled) = 0;
    virtual void setDepthWrite(bool enabled) = 0;
    // GPU-side repeating-single-byte fill of @p sizeBytes of a buffer from
    // @p offsetBytes — the semantics Metal's blit fillBuffer offers natively,
    // matched on GL by glClearNamedBufferSubData with an R8UI pattern. Suited
    // to sentinels whose every byte is identical (0x00, 0xFF); a multi-byte
    // pattern like 0x0000FFFF needs a clear dispatch instead (see the
    // GPU-buffer-sentinel gotcha in engine/prefabs/CLAUDE.md).
    virtual void fillBuffer(
        const Buffer *buffer, std::size_t offsetBytes, std::size_t sizeBytes, std::uint8_t byteValue
    ) = 0;
    // The fill of a buffer's first @p sizeBytes.
    void fillBuffer(const Buffer *buffer, std::size_t sizeBytes, std::uint8_t byteValue) {
        fillBuffer(buffer, 0, sizeBytes, byteValue);
    }
    // GPU-timeline copy of @p sizeBytes from @p source into @p destination:
    // glCopyNamedBufferSubData on GL, a blit on Metal. A transfer, not a
    // shader write, so the destination is never tracked as shader-written:
    // NVIDIA GL reads indirect arguments from such a buffer without draining
    // the queue, and unlike subData into a GPU-written buffer the copy never
    // blocks the CPU. Shader writes feeding the copy need a BUFFER_UPDATE
    // barrier first.
    virtual void copyBufferSubData(
        const Buffer *source,
        std::ptrdiff_t sourceOffset,
        const Buffer *destination,
        std::ptrdiff_t destinationOffset,
        std::size_t sizeBytes
    ) = 0;
    virtual void finish() = 0;
    // Wait for work that has already been submitted without committing the
    // recording frame when the backend can keep the two separate.
    virtual void waitForSubmittedWork() {
        finish();
    }
    // GPU completion without a CPU wait. Work encoded now belongs to
    // submissionSerial(); it has finished on the GPU once
    // completedSubmissionSerial() reaches that value, so a CPU read of what
    // it wrote returns the final bytes and never stalls. Metal's getSubData
    // is a plain read of shared storage with no implicit sync, so a readback
    // of GPU-written data must gate on this rather than on call order.
    // Polling never blocks; both serials only increase.
    virtual std::uint64_t submissionSerial() const = 0;
    virtual std::uint64_t completedSubmissionSerial() = 0;

    // Make @p texture's **level 0** contents reflect its image-atomic state. A
    // no-op on backends whose image atomics write the texture directly (OpenGL's
    // imageAtomicMin), a scratch-buffer -> texture materialization on Metal,
    // whose atomics land in a sibling buffer instead. Call it wherever a later
    // pass reads the texture through a plain sampler / access::read and must see depth an
    // atomic pass wrote — the backends agree on the texture only after this.
    // Idempotent and value-safe: texels the atomics never touched resolve
    // their own clear value back onto themselves.
    //
    // Level 0 only, like Texture2D::clear: the scratch is allocated per texture
    // at its base dimensions (ensureImageAtomicScratchBuffer), so there is no
    // per-level state to resolve. Every image-atomic texture in the engine is
    // single-mip; a mipped one would need the scratch keyed by level first, not
    // just a level argument here.
    virtual void resolveImageAtomicScratch(const Texture2D *) {}

    virtual GpuTimestampHandle createTimestampPair() {
        return kInvalidGpuTimestampHandle;
    }
    virtual void destroyTimestampPair(GpuTimestampHandle) {}
    virtual bool supportsGpuTimestampPairs() const {
        return false;
    }
    virtual int recommendedTimestampPairsInFlight() const {
        return 3;
    }
    virtual void writeTimestamp(GpuTimestampHandle, TimestampSlot) {}
    virtual bool readTimestampPairMs(GpuTimestampHandle, float &) {
        return false;
    }
    // INVALID completes a sample without a duration; callers must release its
    // ring slot without adding a zero to their timing statistics.
    virtual TimestampReadStatus pollTimestampPairMs(GpuTimestampHandle handle, float &outMs) {
        return readTimestampPairMs(handle, outMs) ? TimestampReadStatus::READY
                                                  : TimestampReadStatus::PENDING;
    }
    // Same completion contract as pollTimestampPairMs.
    virtual TimestampReadStatus
    pollTimestampSample(GpuTimestampHandle handle, GpuTimestampSample &out) {
        float ms = 0.0f;
        const TimestampReadStatus status = pollTimestampPairMs(handle, ms);
        if (status == TimestampReadStatus::READY) {
            out = {ms, ms, true};
        }
        return status;
    }

    // Per-draw diagnostic counters. False when the backend cannot count
    // fragment-shader invocations; the rest of this group is then inert and
    // reads zero, so a caller must check this first.
    virtual bool supportsDrawCounters() const {
        return false;
    }
    virtual DrawCounterHandle createDrawCounter() {
        return kInvalidDrawCounterHandle;
    }
    virtual void destroyDrawCounter(DrawCounterHandle) {}
    virtual void beginDrawCounter(DrawCounterHandle, DrawCounter) {}
    virtual void endDrawCounter(DrawCounter) {}
    // Blocks until the counter's draws have completed.
    virtual std::uint64_t readDrawCounter(DrawCounterHandle) {
        return 0;
    }
    // Ownership replay against the bound framebuffer's final depth: depth
    // EQUAL, no colour or depth writes, and a stencil claim so only the first
    // passing fragment at each pixel counts. Replaying a pass's draws in their
    // original order under it gives each draw the samples it owns when depth
    // ties go to the first draw (LESS). Clobbers the stencil plane.
    virtual void beginFirstClaimReplay() {}
    // Restores depth LESS with writes, colour writes, and stencil off.
    virtual void endFirstClaimReplay() {}

  protected:
    std::optional<IRProfile::FrameStartPacingSample> m_frameStartPacingSample;
    std::optional<IRProfile::FrameOverlapRecord> m_frameOverlapRecord;
    GpuFrameTimingAccumulator m_gpuFrameTiming;
    FrameCompletionQueue m_frameCompletions;
    std::optional<double> m_drawableWaitSeconds;
};

RenderDevice *device();
void setDevice(RenderDevice *renderDevice);

// Overwrite @p bytes of @p target at @p targetOffset from @p seed on the GPU
// timeline, ordered after every queued shader write to @p target. A CPU
// subData there would block until those writes retired.
inline void resetBufferFromSeed(
    const Buffer *seed, const Buffer *target, std::ptrdiff_t targetOffset, std::size_t bytes
) {
    device()->memoryBarrier(BarrierType::BUFFER_UPDATE);
    device()->copyBufferSubData(seed, 0, target, targetOffset, bytes);
}

// Copy shader-written indirect arguments into @p args, a buffer no program
// binds, so the indirect dispatches and draws that follow read them without
// the CPU draining the queue on NVIDIA GL.
inline void publishIndirectArgs(
    const Buffer *source,
    std::ptrdiff_t sourceOffset,
    const Buffer *args,
    std::ptrdiff_t argsOffset,
    std::size_t bytes
) {
    device()->memoryBarrier(BarrierType::BUFFER_UPDATE);
    device()->copyBufferSubData(source, sourceOffset, args, argsOffset, bytes);
    device()->memoryBarrier(BarrierType::COMMAND);
}

} // namespace IRRender

#endif /* RENDER_DEVICE_H */
