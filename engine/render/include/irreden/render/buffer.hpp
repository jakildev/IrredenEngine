#ifndef BUFFER_H
#define BUFFER_H

#include <irreden/render/ir_render_enums.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace IRRender {

// One span of a sparse batched write. `data_` must stay valid for the
// duration of the `subDataRanges` call only.
struct BufferUploadRange {
    std::ptrdiff_t offset_ = 0;
    std::size_t size_ = 0;
    const void *data_ = nullptr;
};

class BufferImpl {
  public:
    virtual ~BufferImpl() = default;
    virtual std::uint32_t getHandle() const = 0;
    // Native backend object (MTL::Buffer* on Metal, nullptr on OpenGL where
    // getHandle is canonical). Mirrors Texture2DImpl::getNativeTexture.
    virtual void *getNativeBuffer() const = 0;
    virtual void subData(std::ptrdiff_t offset, std::size_t size, const void *data) const = 0;
    virtual void subDataRanges(std::span<const BufferUploadRange> ranges) const = 0;
    virtual void getSubData(std::ptrdiff_t offset, std::size_t size, void *data) const = 0;
    virtual void bindRange(BufferTarget target, std::uint32_t index, std::ptrdiff_t offset, std::size_t size) = 0;
    virtual void bindBase(BufferTarget target, std::uint32_t index) = 0;
    virtual void *mapRange(std::ptrdiff_t offset, std::size_t length, std::uint32_t accessFlags) = 0;
    virtual void unmap() = 0;
    virtual void resize(std::size_t size) = 0;
};

class Buffer {
  public:
    Buffer(const void *data, std::size_t size, std::uint32_t flags);
    Buffer(
        const void *data,
        std::size_t size,
        std::uint32_t flags,
        BufferTarget target,
        std::uint32_t index
    );
    ~Buffer();
    Buffer(Buffer &&other) noexcept;
    Buffer &operator=(Buffer &&other) noexcept;
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;

    std::uint32_t getHandle() const;
    void *getNativeBuffer() const;
    void subData(std::ptrdiff_t offset, std::size_t size, const void *data) const;
    // One logical upload of several disjoint spans: bytes outside them keep
    // their contents, including queued GPU writes. `ranges` must be sorted by
    // offset, non-overlapping, and inside the buffer. On Metal a partial write
    // to an encoded buffer uses bounded blits for a small batch and one scatter
    // dispatch for a larger batch.
    void subDataRanges(std::span<const BufferUploadRange> ranges) const;
    void getSubData(std::ptrdiff_t offset, std::size_t size, void *data) const;
    void bindRange(BufferTarget target, std::uint32_t index, std::ptrdiff_t offset, std::size_t size);
    void bindBase(BufferTarget target, std::uint32_t index);
    void *mapRange(std::ptrdiff_t offset, std::size_t length, std::uint32_t accessFlags);
    void unmap();
    // Replaces the storage with @p size undefined bytes behind the same Buffer.
    // Queued GPU work keeps the old storage until it completes; consumers that
    // bind through this object see the new storage on their next bind, and
    // the caller initializes it before the first dispatch that reads it.
    void resize(std::size_t size);

  private:
    std::unique_ptr<BufferImpl> m_impl;
};

} // namespace IRRender

#endif /* BUFFER_H */
