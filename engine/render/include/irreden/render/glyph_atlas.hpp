#ifndef GLYPH_ATLAS_H
#define GLYPH_ATLAS_H

#include <irreden/render/ir_render_types.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace IRRender {

struct GlyphAtlasKey {
    std::uint32_t strikeId_ = 0;
    char32_t codepoint_ = 0;

    bool operator==(const GlyphAtlasKey &) const = default;
};

struct GlyphAtlasRegion {
    std::size_t page_ = 0;
    int x_ = 0;
    int y_ = 0;
    int width_ = 0;
    int height_ = 0;
};

class GlyphAtlas {
  public:
    explicit GlyphAtlas(int pageSize = 1024, bool gpuBacked = false);

    const GlyphAtlasRegion &
    insert(GlyphAtlasKey key, int width, int height, std::span<const std::uint8_t> coverage = {});
    const GlyphAtlasRegion *find(GlyphAtlasKey key) const;
    // Drops every region of `strikeId`; later inserts reuse their space. No
    // queued instance or retained strike, glyph, region, or resolved-face
    // pointer may refer to the strike when it is evicted.
    void evict(std::uint32_t strikeId);
    std::size_t pageCount() const;
    ResourceId pageTexture(std::size_t page) const;
    void release();

  private:
    struct Page {
        int shelfX_ = 1;
        int shelfY_ = 1;
        int shelfHeight_ = 0;
        std::optional<ResourceId> texture_;
    };

    // A placed rectangle: `region_` is the glyph's extent, `slot_` the space
    // reserved for it, which a reused slot can exceed.
    struct Entry {
        GlyphAtlasRegion region_;
        GlyphAtlasRegion slot_;
    };

    struct KeyHash {
        std::size_t operator()(GlyphAtlasKey key) const;
    };

    std::optional<GlyphAtlasRegion> reuseFreeSlot(int width, int height);
    std::optional<GlyphAtlasRegion> place(int width, int height);
    void addPage();

    int m_pageSize;
    bool m_gpuBacked;
    std::vector<Page> m_pages;
    std::vector<GlyphAtlasRegion> m_freeSlots;
    std::unordered_map<GlyphAtlasKey, Entry, KeyHash> m_regions;
};

} // namespace IRRender

#endif /* GLYPH_ATLAS_H */
