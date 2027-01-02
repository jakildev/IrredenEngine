#pragma once

#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/metal/metal_types.hpp>
#include <irreden/render/vao.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <string_view>

namespace IRRender {

class RenderDevice;
struct BufferWriteStats;
struct DeviceErrorStats;
struct RenderPassStats;

enum class MetalAllocationKind {
    BUFFER,
    TEXTURE_2D,
    TEXTURE_3D,
};

// Creates a windowless Metal device, initializes the runtime with a null layer,
// wires IRRender::device(), and opens an initial command buffer — everything a
// compute test needs to drive dispatchCompute + readback without a swapchain.
// Returns nullptr when no Metal device is available so the caller can skip.
RenderDevice *bootstrapHeadlessRenderDevice();

struct MetalVertexAttributeSignature {
    MTL::VertexFormat format_ = MTL::VertexFormatInvalid;
    std::uint32_t offset_ = 0;
    std::uint32_t bufferIndex_ = 0;

    bool operator==(const MetalVertexAttributeSignature &) const = default;
};

// The contents of a vertex layout's MTL::VertexDescriptor. Slots past
// attributeCount_ stay value-initialized so equal layouts compare equal.
// Holds every layout the shared VertexLayout contract admits.
struct MetalVertexLayoutSignature {
    static constexpr std::uint32_t kMaxAttributes = kMaxVertexAttributes;

    std::array<MetalVertexAttributeSignature, kMaxAttributes> attributes_{};
    std::uint32_t attributeCount_ = 0;
    std::uint32_t stride_ = 0;

    bool operator==(const MetalVertexLayoutSignature &) const = default;
};

// Every input an MTLRenderPipelineState bakes besides the program's shader
// functions. Two draws with equal keys share one pipeline state.
struct MetalRenderPipelineKey {
    MTL::PixelFormat colorPixelFormat_ = MTL::PixelFormatInvalid;
    MTL::PixelFormat depthPixelFormat_ = MTL::PixelFormatInvalid;
    // Invalid when no entity-id attachment is bound.
    MTL::PixelFormat entityIdPixelFormat_ = MTL::PixelFormatInvalid;
    bool blendingEnabled_ = false;
    MetalVertexLayoutSignature vertexLayout_{};

    bool operator==(const MetalRenderPipelineKey &) const = default;
};

static_assert(
    std::is_trivially_copyable_v<MetalRenderPipelineKey>,
    "The render-pipeline cache key must be a plain value: no owned or pointed-to state"
);

struct MetalRenderPipelineKeyHash {
    std::size_t operator()(const MetalRenderPipelineKey &key) const noexcept;
};

class MetalPipelineStateProvider {
  public:
    virtual ~MetalPipelineStateProvider() = default;
    virtual bool isComputePipeline() const = 0;
    virtual MTL::Size getThreadsPerThreadgroup() const = 0;
    // True only for compute kernels registered in metal_pipeline.cpp's
    // functionUsesImageAtomicScratch — the kernels that declare the R32I
    // image-atomic scratch at kMetalImageAtomicScratchSlot. Gates the
    // scratch bind in bindComputeResources so the slot stays free for
    // kernels that declare unrelated data there.
    virtual bool usesImageAtomicScratch() const = 0;
    // Cached per key. On a miss the state is built from `vertexDescriptor`,
    // which must be the descriptor `key.vertexLayout_` describes; the cache
    // keeps no pointer to it.
    virtual MTL::RenderPipelineState *getRenderPipelineState(
        const MetalRenderPipelineKey &key,
        const MTL::VertexDescriptor *vertexDescriptor
    ) = 0;
    virtual std::size_t renderPipelineStateCount() const = 0;
    virtual MTL::ComputePipelineState *getComputePipelineState() = 0;
};

struct MetalBufferBinding {
    MTL::Buffer *buffer_ = nullptr;
    NS::UInteger offset_ = 0;

    bool operator==(const MetalBufferBinding &) const = default;
};

struct MetalVertexLayoutBinding {
    MTL::Buffer *vertexBuffer_ = nullptr;
    MTL::Buffer *indexBuffer_ = nullptr;
    MTL::VertexDescriptor *vertexDescriptor_ = nullptr;
    MetalVertexLayoutSignature signature_{};
};

struct MetalStagingBufferSlice {
    MTL::Buffer *buffer_ = nullptr;
    NS::UInteger offset_ = 0;
    // Bytes of arena storage this reservation allocated; 0 when it reused a chunk.
    std::size_t allocatedBytes_ = 0;

    std::uint8_t *contents() const {
        return static_cast<std::uint8_t *>(buffer_->contents()) + offset_;
    }
};

void initializeMetalRuntime(MTL::Device *device, CA::MetalLayer *layer);
void setMetalBootstrapDevice(MTL::Device *device);
void shutdownMetalRuntime();
void resizeMetalDrawable(int width, int height);

MTL::Device *metalDevice();
CA::MetalLayer *metalLayer();
MTL::CommandQueue *metalCommandQueue();
MTL::CommandBuffer *metalCommandBuffer();
// Includes the active GPU timing scope; the caller ends the encoder.
MTL::BlitCommandEncoder *createMetalBlitEncoder();
MTL::ComputeCommandEncoder *createMetalComputeEncoder();
MTL::ComputePipelineState *metalSparsePatchPipeline(std::size_t elementBytes);
CA::MetalDrawable *metalDrawable();
MTL::DepthStencilState *currentMetalDepthStencilState();

MTL::Buffer *newMetalBuffer(
    std::size_t byteCount,
    MTL::ResourceOptions options,
    std::string_view resourceKind
);
MTL::Texture *newMetalTexture(
    MTL::TextureDescriptor *descriptor,
    MetalAllocationKind kind,
    std::string_view resourceKind
);
void failNextMetalAllocationForTesting(MetalAllocationKind kind);
// Installs a presentation layer without re-creating the queue; the caller
// owns the layer and clears it (nullptr) before releasing it.
void setMetalLayerForTesting(CA::MetalLayer *layer);
void recordMetalCommandBufferCompletion(
    MTL::CommandBufferStatus status,
    std::int64_t errorCode,
    std::string_view errorText,
    std::uint64_t frameNumber
);
void recordMetalSkippedFrame();
void resetMetalDeviceErrorStatsForTesting();
DeviceErrorStats &metalDeviceErrorStats();
void compileMetalRenderPipelineForTesting(
    const char *vertexShaderPath, const char *fragmentShaderPath
);
void failNextMetalRenderPipelineForTesting();
bool consumeMetalRenderPipelineFailureForTesting();

void setMetalCommandBuffer(MTL::CommandBuffer *commandBuffer);
// Retains the drawable until it is replaced or cleared, so a frame that never
// presents leaves no dangling pointer once its FrameObjectScope closes.
void setMetalDrawable(CA::MetalDrawable *drawable);
void setMetalDepthTestEnabled(bool enabled);
void setMetalDepthWriteEnabled(bool enabled);

void setActiveMetalPipeline(MetalPipelineStateProvider *pipeline);
MetalPipelineStateProvider *activeMetalPipeline();

void setActiveMetalVertexLayout(
    MTL::Buffer *vertexBuffer,
    MTL::Buffer *indexBuffer,
    MTL::VertexDescriptor *vertexDescriptor,
    const MetalVertexLayoutSignature &signature
);
const MetalVertexLayoutBinding &activeMetalVertexLayout();
// The key for a draw with the bound render target, the active vertex layout
// and the given blend setting.
MetalRenderPipelineKey currentMetalRenderPipelineKey(bool blendingEnabled);

void bindMetalBuffer(BufferTarget target, std::uint32_t index, MTL::Buffer *buffer, NS::UInteger offset);
const MetalBufferBinding &boundMetalBuffer(BufferTarget target, std::uint32_t index);

void bindMetalTexture(std::uint32_t unit, MTL::Texture *texture);
MTL::Texture *boundMetalTexture(std::uint32_t unit);

void bindMetalImageTexture(std::uint32_t unit, MTL::Texture *texture);
MTL::Texture *boundMetalImageTexture(std::uint32_t unit);

// Null every sticky sampler/image bind slot that still points at @p texture.
// Bindings are sticky (set on bind, never cleared), so a destroyed texture
// otherwise lingers as a dangling pointer that bindRenderResources /
// bindComputeResources re-binds on a later dispatch — setTexture on the freed
// handle can dereference freed storage. Call this before releasing the handle.
void untrackMetalTexture(MTL::Texture *texture);

// OFFSCREEN window mode: the engine-owned texture that stands in for the
// swapchain drawable as the default render target (same BGRA8 / no-depth
// shape, so every pipeline state and clear is the one a presented frame
// uses). nullptr — the normal case — means the current drawable's texture.
// Non-owning: MetalRenderDevice creates and releases the texture.
void setMetalOffscreenColorTexture(MTL::Texture *texture);
// The texture `bindMetalDefaultRenderTarget` renders into this frame: the
// offscreen target when one is set, else the current drawable's texture,
// else nullptr (no drawable this frame).
MTL::Texture *metalDefaultColorTexture();

void bindMetalDefaultRenderTarget();
void bindMetalFramebufferRenderTarget(
    MTL::Texture *colorTexture,
    MTL::Texture *depthTexture,
    MTL::PixelFormat colorPixelFormat,
    MTL::PixelFormat depthPixelFormat,
    MTL::Texture *entityIdTexture = nullptr
);
void requestMetalRenderTargetClear();
bool consumeMetalRenderTargetClear();
bool metalRenderTargetClearPending();
bool metalUsesDefaultRenderTarget();
MTL::Texture *metalCurrentColorTexture();
MTL::Texture *metalCurrentDepthTexture();
MTL::Texture *metalCurrentEntityIdTexture();
MTL::PixelFormat metalCurrentColorPixelFormat();
MTL::PixelFormat metalCurrentDepthPixelFormat();

struct MetalRenderPassAttachments {
    MTL::Texture *color_ = nullptr;
    MTL::Texture *depth_ = nullptr;
    MTL::Texture *entityId_ = nullptr;

    bool operator==(const MetalRenderPassAttachments &) const = default;
};

// At most one render pass stays open, so consecutive draws to the same
// attachments share it. A command buffer has one active encoder at a time:
// creating a compute or blit encoder, committing or swapping the command
// buffer, a GPU timing boundary, a device memory barrier, and destroying one of
// the pass's attachments each end the open pass first. A pass's load action
// and its timing sample attachment are fixed when it begins, so a pending
// clear or a sampled attachment makes the next draw begin a new pass.
//
// The open pass when its attachments match, else nullptr.
MTL::RenderCommandEncoder *openMetalRenderPass(const MetalRenderPassAttachments &attachments);
// Ends any open pass, then holds @p encoder open and counts it.
void beginMetalRenderPass(
    MTL::RenderCommandEncoder *encoder, const MetalRenderPassAttachments &attachments
);
void endMetalRenderPass();
bool metalRenderPassOpen();
// What the open pass's encoder holds at each slot; all empty while no pass is
// open. A shared encoder keeps every binding an earlier draw set, so a draw
// sets each slot whose value differs from this record, nil included, leaving
// the encoder as a fresh one bound for that draw alone. Comparing raw pointers
// is sound: the command buffer retains everything its encoders were given, so
// no recorded address can be reused while the pass is open.
struct MetalRenderPassBindings {
    static constexpr std::uint32_t kSlots = 32;
    std::array<MetalBufferBinding, kSlots> vertexBuffers_{};
    std::array<MetalBufferBinding, kSlots> fragmentBuffers_{};
    std::array<MTL::Texture *, kSlots> textures_{};
};
MetalRenderPassBindings &metalRenderPassBindings();
bool metalRenderPassAttaches(MTL::Texture *texture);
// The counters RenderDevice::deviceStats() reports for draws and passes.
RenderPassStats &metalRenderPassStats();

// A CPU write to a buffer in either encoded set must not land before queued GPU
// work that reads it. Word-aligned partial writes are staged and copied in
// command order; unaligned ones wait; full writes swap in a fresh backing whose
// predecessor is released after its submission completes. Unencoded buffers
// are written directly. Encoder bindings and copy destinations enter the
// recording set; the submitted set stays live until GPU completion.
void deferReleaseMetalBuffer(MTL::Buffer *buffer);
// Call only after draining both the submitted and recording command buffers.
void releaseDeferredMetalBuffers();
// One executing submission; recording storage remains writable and disjoint.
void submitMetalResources();
void completeMetalSubmission();
// Retired backings awaiting the next wait point. Diagnostic only: tests read
// the delta across one upload to count backing swaps.
std::size_t deferredMetalBufferReleaseCount();
// Arena slices for texture and buffer uploads, 256-byte aligned. A slice stays
// valid and unwritten until its submission completes. Completion recycles only
// submitted storage; a full drain also recycles recording storage. Chunks persist
// across frames, an upload larger than a standard chunk included, and are
// released after a long run of drains that left them unused.
MetalStagingBufferSlice reserveMetalStaging(std::size_t byteCount);
MetalStagingBufferSlice stageMetalUpload(const void *data, std::size_t byteCount);
std::size_t metalStagingBufferAllocationCount();
// The counters RenderDevice::deviceStats() reports for buffer writes.
BufferWriteStats &metalBufferWriteStats();
void replaceMetalBufferInBindings(MTL::Buffer *oldBuffer, MTL::Buffer *newBuffer);

// Null every sticky uniform/storage bind slot (and the active vertex-layout
// slots) that still points at @p buffer, and drop it from the encoded-set.
// The buffer twin of untrackMetalTexture: bindings are sticky, so a destroyed
// buffer otherwise lingers as a dangling pointer that bindRenderResources /
// bindComputeResources re-binds on a later dispatch — setBuffer objc_retains
// the freed handle and EXC_BAD_ACCESSes. GL needs no equivalent —
// deleting a GL buffer detaches it from every binding point. Call from the
// Metal buffer destructor before releasing the handle.
void untrackMetalBuffer(MTL::Buffer *buffer);

void markMetalBufferEncoded(MTL::Buffer *buffer);
bool wasMetalBufferEncoded(MTL::Buffer *buffer);
bool wasMetalBufferSubmitted(MTL::Buffer *buffer);

// Per-texture scratch buffer mirroring an R32I distance texture, used as
// the target for `device atomic_int*` min ops because MSL has no portable
// image-atomic syntax across macOS versions. See metal_runtime.cpp.
//
// Slot 16 deliberately ALIASES kBufferIndex_RevoxelizeDetachedParams. On Metal,
// UNIFORM and SHADER_STORAGE share one index space (unlike GL's separate bind-point
// spaces). The alias is safe ONLY because the scratch is bound per-kernel:
// bindComputeResources consults
// MetalPipelineStateProvider::usesImageAtomicScratch(), resolved from the
// explicit kernel list in metal_pipeline.cpp. A new kernel that consumes
// the scratch MUST be added to functionUsesImageAtomicScratch there — and
// like the threadgroupSizeForFunctionName map, that list is checked by
// cmake/run_metal_scratch_consumer_check.cmake through the header-checks and
// lint targets. The build fails if membership drifts
// from what the kernel sources actually declare at this slot. That checker
// reads this constant's value rather than carrying its own copy of 16, so
// re-slotting the scratch is a one-line change here.
constexpr std::uint32_t kMetalImageAtomicScratchSlot = 16;
MTL::Buffer *ensureImageAtomicScratchBuffer(MTL::Texture *texture);
MTL::Buffer *lookupImageAtomicScratchBuffer(MTL::Texture *texture);
void releaseImageAtomicScratchBuffer(MTL::Texture *texture);
void setCurrentImageAtomicScratch(MTL::Buffer *buffer);
MTL::Buffer *currentImageAtomicScratch();

// The texture clear borrows this immutable repeated-pixel source.
// Identical values reuse it; changed values retire the old buffer after queued
// GPU work completes. Null data denotes zero. The current source stays owned
// until replacement, texture destruction or device shutdown.
MTL::Buffer *metalTextureClearSource(
    MTL::Texture *texture, std::size_t pixelBytes, const void *data
);
// Texture destruction removes the cache entry before its address can be reused.
void removeClearSourceBuffer(MTL::Texture *texture);

} // namespace IRRender
