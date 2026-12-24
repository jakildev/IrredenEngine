#include <irreden/render/texture.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/ir_profile.hpp>

#include <cstring>

namespace IRRender {

namespace {

MTL::PixelFormat toMetalTextureFormat(TextureFormat format) {
    switch (format) {
        case TextureFormat::R8:
            return MTL::PixelFormatR8Unorm;
        case TextureFormat::RGBA8:
            return MTL::PixelFormatRGBA8Unorm;
        case TextureFormat::RGBA16F:
            return MTL::PixelFormatRGBA16Float;
        case TextureFormat::RGBA32F:
            return MTL::PixelFormatRGBA32Float;
        case TextureFormat::R32I:
            return MTL::PixelFormatR32Sint;
        case TextureFormat::RG32UI:
            return MTL::PixelFormatRG32Uint;
        // Depth-only despite the enum name: the stencil aspect is unused
        // engine-wide, and Metal disallows `getBytes` on a combined
        // depth-stencil format — which the composite-depth readback behind
        // the default camera pivot performs every frame. The depth aspect is
        // 32-bit float either way, so precision is unchanged. (The enum name
        // is GL's `GL_DEPTH24_STENCIL8` and was already approximate here.)
        case TextureFormat::DEPTH24_STENCIL8:
            return MTL::PixelFormatDepth32Float;
    }
    return MTL::PixelFormatRGBA8Unorm;
}

std::size_t pixelSizeBytes(PixelDataFormat format, PixelDataType type) {
    const std::size_t typeSize = [&]() -> std::size_t {
        switch (type) {
            case PixelDataType::UNSIGNED_BYTE:
                return 1;
            case PixelDataType::INT32:
            case PixelDataType::UINT32:
            case PixelDataType::FLOAT32:
                return 4;
        }
        return 4;
    }();

    const std::size_t components = [&]() -> std::size_t {
        switch (format) {
            case PixelDataFormat::RED:
                return 1;
            case PixelDataFormat::RGBA:
                return 4;
            case PixelDataFormat::RED_INTEGER:
            case PixelDataFormat::DEPTH_COMPONENT:
                return 1;
            case PixelDataFormat::RG_INTEGER:
                return 2;
        }
        return 4;
    }();

    return typeSize * components;
}

MTL::TextureUsage defaultTextureUsage(TextureFormat format) {
    if (format == TextureFormat::DEPTH24_STENCIL8) {
        // Shader-readable so a screen pass can select by composite depth.
        return static_cast<MTL::TextureUsage>(
            MTL::TextureUsageRenderTarget | MTL::TextureUsageShaderRead
        );
    }
    MTL::TextureUsage usage = static_cast<MTL::TextureUsage>(
        MTL::TextureUsageShaderRead |
        MTL::TextureUsageShaderWrite |
        MTL::TextureUsageRenderTarget
    );
    if (format == TextureFormat::R32I) {
        usage = static_cast<MTL::TextureUsage>(usage | MTL::TextureUsageShaderAtomic);
    }
    return usage;
}

} // namespace

class MetalTexture2DImpl final : public Texture2DImpl {
  public:
    MetalTexture2DImpl(unsigned int width, unsigned int height, TextureFormat format)
        : m_size(width, height)
        , m_pixelFormat(toMetalTextureFormat(format)) {
        auto *descriptor = MTL::TextureDescriptor::alloc()->init();
        descriptor->setTextureType(MTL::TextureType2D);
        descriptor->setWidth(width);
        descriptor->setHeight(height);
        descriptor->setDepth(1);
        descriptor->setMipmapLevelCount(1);
        descriptor->setArrayLength(1);
        descriptor->setSampleCount(1);
        descriptor->setPixelFormat(m_pixelFormat);
        descriptor->setUsage(defaultTextureUsage(format));
        descriptor->setStorageMode(MTL::StorageModeShared);

        try {
            m_texture = newMetalTexture(
                descriptor, MetalAllocationKind::TEXTURE_2D, "2D texture"
            );
        } catch (...) {
            descriptor->release();
            throw;
        }
        descriptor->release();
    }

    ~MetalTexture2DImpl() override {
        releaseImageAtomicScratchBuffer(m_texture);
        removeClearSourceBuffer(m_texture);
        // Drop any sticky sampler/image bind slot that still references this
        // handle so a later dispatch's bind pass can't re-bind the freed
        // texture.
        untrackMetalTexture(m_texture);
        if (m_texture != nullptr) {
            m_texture->release();
            m_texture = nullptr;
        }
    }

    uvec2 getSize() const override {
        return m_size;
    }

    std::uint32_t getHandle() const override {
        return 0;
    }

    void *getNativeTexture() const override {
        return m_texture;
    }

    std::uint32_t getNativePixelFormat() const override {
        return static_cast<std::uint32_t>(m_pixelFormat);
    }

    void bind(std::uint32_t unit) const override {
        bindMetalTexture(unit, m_texture);
    }

    void bindImage(
        std::uint32_t unit,
        TextureAccess,
        TextureFormat,
        int,
        bool,
        int
    ) const override {
        bindMetalImageTexture(unit, m_texture);
        // R32I distance images participate in atomic image-min operations
        // through a sibling scratch buffer; see metal_runtime.hpp.
        if (m_pixelFormat == MTL::PixelFormatR32Sint) {
            setCurrentImageAtomicScratch(ensureImageAtomicScratchBuffer(m_texture));
        }
    }

    void uploadSubImage2D(
        int xoffset,
        int yoffset,
        int width,
        int height,
        PixelDataFormat format,
        PixelDataType type,
        const void *data
    ) override {
        if (data == nullptr || width <= 0 || height <= 0) {
            return;
        }
        const std::size_t bytesPerRow =
            static_cast<std::size_t>(width) * pixelSizeBytes(format, type);
        const std::size_t totalSize = bytesPerRow * static_cast<std::size_t>(height);

        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer == nullptr) {
            // No frame command buffer (startup / one-off init): no GPU work is
            // queued against this texture, so a direct CPU write is safe and
            // skips the transient staging buffer.
            m_texture->replaceRegion(
                MTL::Region::Make2D(xoffset, yoffset, width, height),
                0,
                data,
                static_cast<NS::UInteger>(bytesPerRow)
            );
            return;
        }

        // CPU texture writes are not ordered against queued encoders. Arena
        // slices keep each upload immutable until the command buffer drains,
        // while the blit preserves ordering with earlier clear/compute work.
        const MetalStagingBufferSlice staging = stageMetalUpload(data, totalSize);

        auto *blit = createMetalBlitEncoder();
        blit->copyFromBuffer(
            staging.buffer_,
            staging.offset_,
            static_cast<NS::UInteger>(bytesPerRow),
            static_cast<NS::UInteger>(totalSize),
            MTL::Size::Make(width, height, 1),
            m_texture,
            0,
            0,
            MTL::Origin::Make(xoffset, yoffset, 0)
        );
        blit->endEncoding();
    }

    void readSubImage2D(
        int xoffset,
        int yoffset,
        int width,
        int height,
        PixelDataFormat format,
        PixelDataType type,
        void *data
    ) const override {
        if (data == nullptr || width <= 0 || height <= 0) {
            return;
        }
        const std::size_t bytesPerRow =
            static_cast<std::size_t>(width) * pixelSizeBytes(format, type);
        device()->waitForSubmittedWork();
        m_texture->getBytes(
            data,
            static_cast<NS::UInteger>(bytesPerRow),
            MTL::Region::Make2D(xoffset, yoffset, width, height),
            0
        );
    }

    void clear(PixelDataFormat format, PixelDataType type, const void *data) override {
        const std::size_t pixelSize = pixelSizeBytes(format, type);
        const std::size_t totalSize =
            static_cast<std::size_t>(m_size.x) * static_cast<std::size_t>(m_size.y) * pixelSize;

        // Atomic image-min runs against a sibling scratch buffer, so an R32I
        // clear has to leave both copies holding the same starting state.
        //
        // ensure, not lookup: bindImage creates the scratch lazily, and a
        // canvas's tick clears its distance texture before it ever binds it. A
        // lookup would find nothing on that first tick and leave the scratch at
        // its zero fill. Zero is the NEAREST depth, not the empty sentinel, so
        // every atomicMin would lose against it (stage 2's `scratch == depth`
        // winner tap then matches nothing) and resolveImageAtomicScratch would
        // blit a solid nearest-depth surface over the whole texture. A texture
        // that is cleared but never image-bound pays for one scratch it does
        // not use, released with the texture.
        MTL::Buffer *scratch = nullptr;
        if (m_pixelFormat == MTL::PixelFormatR32Sint) {
            IR_ASSERT(
                pixelSize == sizeof(std::int32_t),
                "Texture2D::clear: an R32I texture takes one 4-byte pixel (RED_INTEGER, INT32)"
            );
            scratch = ensureImageAtomicScratchBuffer(m_texture);
        }

        MTL::Buffer *clearSource = metalTextureClearSource(m_texture, pixelSize, data);

        auto *commandBuffer = metalCommandBuffer();
        if (commandBuffer != nullptr) {
            // Unchanged patterns reuse their source without a CPU texture-write stall.
            auto *blit = createMetalBlitEncoder();
            blit->copyFromBuffer(
                clearSource,
                0,
                static_cast<NS::UInteger>(m_size.x * pixelSize),
                totalSize,
                MTL::Size::Make(m_size.x, m_size.y, 1),
                m_texture,
                0,
                0,
                MTL::Origin::Make(0, 0, 0)
            );
            blit->endEncoding();
            if (scratch != nullptr) {
                auto *scratchBlit = createMetalBlitEncoder();
                scratchBlit->copyFromBuffer(clearSource, 0, scratch, 0, totalSize);
                scratchBlit->endEncoding();
            }
        } else {
            // No command buffer (e.g. during startup init): fall back to replaceRegion.
            uploadSubImage2D(
                0, 0, m_size.x, m_size.y, format, type,
                clearSource->contents()
            );
            if (scratch != nullptr) {
                std::memcpy(scratch->contents(), clearSource->contents(), totalSize);
            }
        }
    }

    MTL::Texture *texture() const {
        return m_texture;
    }

    MTL::PixelFormat pixelFormat() const {
        return m_pixelFormat;
    }

  private:
    uvec2 m_size;
    MTL::Texture *m_texture = nullptr;
    MTL::PixelFormat m_pixelFormat = MTL::PixelFormatInvalid;
};

class MetalTexture3DImpl final : public Texture3DImpl {
  public:
    MetalTexture3DImpl(
        unsigned int width,
        unsigned int height,
        unsigned int depth,
        TextureFormat format
    ) {
        auto *descriptor = MTL::TextureDescriptor::alloc()->init();
        descriptor->setTextureType(MTL::TextureType3D);
        descriptor->setWidth(width);
        descriptor->setHeight(height);
        descriptor->setDepth(depth);
        descriptor->setMipmapLevelCount(1);
        descriptor->setPixelFormat(toMetalTextureFormat(format));
        descriptor->setUsage(defaultTextureUsage(format));
        descriptor->setStorageMode(MTL::StorageModeShared);
        try {
            m_texture = newMetalTexture(
                descriptor, MetalAllocationKind::TEXTURE_3D, "3D texture"
            );
        } catch (...) {
            descriptor->release();
            throw;
        }
        descriptor->release();
    }

    ~MetalTexture3DImpl() override {
        // Drop any sticky bind slot referencing this handle.
        untrackMetalTexture(m_texture);
        if (m_texture != nullptr) {
            m_texture->release();
            m_texture = nullptr;
        }
    }

    std::uint32_t getHandle() const override {
        return 0;
    }

    void *getNativeTexture() const override {
        return m_texture;
    }

    std::uint32_t getNativePixelFormat() const override {
        return static_cast<std::uint32_t>(m_texture->pixelFormat());
    }

    void bind(std::uint32_t unit) override {
        bindMetalTexture(unit, m_texture);
    }

    void bindImage(
        std::uint32_t unit,
        TextureAccess,
        TextureFormat,
        int,
        bool,
        int
    ) const override {
        // Metal flattens sample/image bindings into one slot space; the
        // shader-side `texture3d<…, access::*>` declaration carries the
        // R/W intent, so we just route through the image-binding table
        // (mirrors `MetalTexture2DImpl::bindImage`).
        bindMetalImageTexture(unit, m_texture);
    }

    void uploadSubImage3D(
        int width,
        int height,
        int depth,
        PixelDataFormat format,
        PixelDataType type,
        const void *data
    ) override {
        if (data == nullptr || width <= 0 || height <= 0 || depth <= 0) {
            return;
        }
        const std::size_t bytesPerPixel = pixelSizeBytes(format, type);
        const auto bytesPerRow = static_cast<NS::UInteger>(width * bytesPerPixel);
        const auto bytesPerImage = bytesPerRow * height;
        if (metalCommandBuffer() != nullptr) {
            const auto staging = stageMetalUpload(data, bytesPerImage * depth);
            auto *blit = createMetalBlitEncoder();
            blit->copyFromBuffer(
                staging.buffer_, staging.offset_, bytesPerRow, bytesPerImage,
                MTL::Size::Make(width, height, depth), m_texture, 0, 0,
                MTL::Origin::Make(0, 0, 0)
            );
            blit->endEncoding();
            return;
        }
        m_texture->replaceRegion(
            MTL::Region(0, 0, 0, width, height, depth), 0, 0,
            data, bytesPerRow, bytesPerImage
        );
    }

  private:
    MTL::Texture *m_texture = nullptr;
};

std::unique_ptr<Texture2DImpl> createTexture2DImpl(
    TextureKind,
    unsigned int width,
    unsigned int height,
    TextureFormat internalFormat,
    TextureWrap,
    TextureFilter,
    int
) {
    return std::make_unique<MetalTexture2DImpl>(width, height, internalFormat);
}

std::unique_ptr<Texture3DImpl> createTexture3DImpl(
    TextureKind,
    unsigned int width,
    unsigned int height,
    unsigned int depth,
    TextureFormat internalFormat,
    TextureWrap,
    TextureFilter
) {
    return std::make_unique<MetalTexture3DImpl>(width, height, depth, internalFormat);
}

} // namespace IRRender
