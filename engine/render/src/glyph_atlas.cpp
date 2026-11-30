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
        return found->second;
    }
    if (width < 0 || height < 0 || width + 2 > m_pageSize || height + 2 > m_pageSize) {
        throw std::invalid_argument("glyph does not fit in an atlas page");
    }
    if (!coverage.empty() && coverage.size() != static_cast<std::size_t>(width) * height) {
        throw std::invalid_argument("glyph coverage size does not match its dimensions");
    }

    std::optional<GlyphAtlasRegion> region = place(width, height);
    if (!region) {
        addPage();
        region = place(width, height);
    }
    IR_ASSERT(region.has_value(), "A bounded glyph must fit on a fresh atlas page");
    auto [entry, inserted] = m_regions.emplace(key, *region);
    IR_ASSERT(inserted, "Glyph atlas keys are write-once");

    const Page &page = m_pages[entry->second.page_];
    if (page.texture_ && !coverage.empty()) {
        getResource<Texture2D>(*page.texture_)
            ->subImage2D(
                entry->second.x_,
                entry->second.y_,
                width,
                height,
                PixelDataFormat::RED,
                PixelDataType::UNSIGNED_BYTE,
                coverage.data()
            );
    }
    return entry->second;
}

const GlyphAtlasRegion *GlyphAtlas::find(GlyphAtlasKey key) const {
    const auto found = m_regions.find(key);
    return found == m_regions.end() ? nullptr : &found->second;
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
