#include <irreden/render/glyph_atlas.hpp>

#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/texture.hpp>

#include <stdexcept>

namespace IRRender {

GlyphAtlas::GlyphAtlas(int pageSize, bool gpuBacked)
    : m_pageSize(pageSize)
    , m_gpuBacked(gpuBacked) {
    IR_ASSERT(pageSize > 2, "Glyph atlas page must leave room for padding");
}

std::size_t GlyphAtlas::KeyHash::operator()(GlyphAtlasKey key) const {
    return (static_cast<std::size_t>(key.strikeId_) << 32) ^
           static_cast<std::size_t>(key.codepoint_);
}

void GlyphAtlas::addPage() {
    Page page;
    if (m_gpuBacked) {
        auto [id, texture] = createResource<Texture2D>(
            TextureKind::TEXTURE_2D,
            static_cast<unsigned int>(m_pageSize),
            static_cast<unsigned int>(m_pageSize),
            TextureFormat::R8,
            TextureWrap::CLAMP_TO_EDGE,
            TextureFilter::NEAREST,
            1
        );
        const std::uint8_t zero = 0;
        texture->clear(PixelDataFormat::RED, PixelDataType::UNSIGNED_BYTE, &zero);
        page.texture_ = id;
    }
    m_pages.push_back(page);
}

// An exact fit first, so re-registering an unchanged layout reclaims every
// slot; otherwise the smallest slot that holds the glyph.
std::optional<GlyphAtlasRegion> GlyphAtlas::reuseFreeSlot(int width, int height) {
    std::size_t best = m_freeSlots.size();
    for (std::size_t index = 0; index < m_freeSlots.size(); ++index) {
        const GlyphAtlasRegion &slot = m_freeSlots[index];
        if (slot.width_ < width || slot.height_ < height) {
            continue;
        }
        if (slot.width_ == width && slot.height_ == height) {
            best = index;
            break;
        }
        if (best == m_freeSlots.size() ||
            slot.width_ * slot.height_ < m_freeSlots[best].width_ * m_freeSlots[best].height_) {
            best = index;
        }
    }
    if (best == m_freeSlots.size()) {
        return std::nullopt;
    }
    const GlyphAtlasRegion slot = m_freeSlots[best];
    m_freeSlots[best] = m_freeSlots.back();
    m_freeSlots.pop_back();
    return slot;
}

std::optional<GlyphAtlasRegion> GlyphAtlas::place(int width, int height) {
    for (std::size_t pageIndex = 0; pageIndex < m_pages.size(); ++pageIndex) {
        Page &page = m_pages[pageIndex];
        if (page.shelfX_ + width + 1 > m_pageSize) {
            page.shelfX_ = 1;
            page.shelfY_ += page.shelfHeight_ + 1;
            page.shelfHeight_ = 0;
        }
        if (page.shelfY_ + height + 1 > m_pageSize) {
            continue;
        }
        GlyphAtlasRegion region{pageIndex, page.shelfX_, page.shelfY_, width, height};
        page.shelfX_ += width + 1;
        if (height > page.shelfHeight_) {
            page.shelfHeight_ = height;
        }
        return region;
    }
    return std::nullopt;
}

const GlyphAtlasRegion &GlyphAtlas::insert(
    GlyphAtlasKey key, int width, int height, std::span<const std::uint8_t> coverage
) {
    if (const auto found = m_regions.find(key); found != m_regions.end()) {
        return found->second.region_;
    }
    if (width < 0 || height < 0 || width + 2 > m_pageSize || height + 2 > m_pageSize) {
        throw std::invalid_argument("glyph does not fit in an atlas page");
    }
    if (!coverage.empty() && coverage.size() != static_cast<std::size_t>(width) * height) {
        throw std::invalid_argument("glyph coverage size does not match its dimensions");
    }

    std::optional<GlyphAtlasRegion> slot = reuseFreeSlot(width, height);
    if (!slot) {
        slot = place(width, height);
    }
    if (!slot) {
        addPage();
        slot = place(width, height);
    }
    IR_ASSERT(slot.has_value(), "A bounded glyph must fit on a fresh atlas page");
    const GlyphAtlasRegion region{slot->page_, slot->x_, slot->y_, width, height};
    auto [entry, inserted] = m_regions.emplace(key, Entry{region, *slot});
    IR_ASSERT(inserted, "A live glyph atlas key is write-once");

    const Page &page = m_pages[region.page_];
    if (page.texture_ && !coverage.empty()) {
        getResource<Texture2D>(*page.texture_)
            ->subImage2D(
                region.x_,
                region.y_,
                width,
                height,
                PixelDataFormat::RED,
                PixelDataType::UNSIGNED_BYTE,
                coverage.data()
            );
    }
    return entry->second.region_;
}

const GlyphAtlasRegion *GlyphAtlas::find(GlyphAtlasKey key) const {
    const auto found = m_regions.find(key);
    return found == m_regions.end() ? nullptr : &found->second.region_;
}

void GlyphAtlas::evict(std::uint32_t strikeId) {
    std::erase_if(m_regions, [&](const auto &entry) {
        if (entry.first.strikeId_ != strikeId) {
            return false;
        }
        m_freeSlots.push_back(entry.second.slot_);
        return true;
    });
}

std::size_t GlyphAtlas::pageCount() const {
    return m_pages.size();
}

ResourceId GlyphAtlas::pageTexture(std::size_t page) const {
    IR_ASSERT(page < m_pages.size(), "Glyph atlas page index must be in range");
    IR_ASSERT(m_pages[page].texture_.has_value(), "Headless glyph atlas pages have no GPU texture");
    return *m_pages[page].texture_;
}

void GlyphAtlas::release() {
    for (Page &page : m_pages) {
        if (page.texture_) {
            destroyResource<Texture2D>(*page.texture_);
            page.texture_.reset();
        }
    }
}

} // namespace IRRender
