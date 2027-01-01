#ifndef FONT_DATA_H
#define FONT_DATA_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace IRRender {

struct OutlineFontData;

using FontId = std::uint32_t;
inline constexpr FontId kInvalidFontId = 0;

enum class FontWeight : std::uint8_t { REGULAR = 0, BOLD };

struct FontGlyph {
    char32_t codepoint_ = 0;
    int width_ = 0;
    int height_ = 0;
    int bearingX_ = 0;
    int bearingY_ = 0;
    int advance_ = 0;
    std::uint32_t bitmapOffset_ = 0;
};

struct FontStrike {
    int pixelSize_ = 0;
    int ascent_ = 0;
    int descent_ = 0;
    int capHeight_ = 0;
    int xHeight_ = 0;
    FontWeight weight_ = FontWeight::REGULAR;
    std::vector<FontGlyph> glyphs_;
    std::unordered_map<char32_t, std::size_t> glyphMap_;
    // Codepoints the outline confirmed it lacks; `glyph` returns nullptr for
    // them without probing the outline again.
    std::unordered_set<char32_t> absentCodepoints_;
    std::vector<std::uint8_t> coverage_;
    std::shared_ptr<const OutlineFontData> outline_;
    std::uint32_t atlasId_ = 0;
    std::uint64_t queuedSerial_ = 0;
    std::size_t missingGlyphIndex_ = static_cast<std::size_t>(-1);

    FontGlyph *glyph(char32_t codepoint);
    const FontGlyph *glyph(char32_t codepoint) const;
    FontGlyph &missingGlyph();
    std::span<const std::uint8_t> bitmap(const FontGlyph &glyph) const;
};

struct FontFamily {
    std::string name_;
    std::deque<FontStrike> strikes_;
    std::vector<std::string> fallback_;
    std::vector<FontId> fallbackFonts_;
    std::shared_ptr<const OutlineFontData> outline_;
};

std::expected<FontStrike, std::string>
loadBdf(const std::filesystem::path &path, FontWeight weight = FontWeight::REGULAR);
std::expected<std::shared_ptr<const OutlineFontData>, std::string>
loadOutlineFont(const std::filesystem::path &path);
// The largest pixel size `rasterizeOutlineStrike` draws. A larger one is an
// error, and text that asked for it falls back to the lattice sets.
constexpr int kMaxOutlineStrikePixelSize = 256;

std::expected<FontStrike, std::string> rasterizeOutlineStrike(
    std::shared_ptr<const OutlineFontData> outline,
    int pixelSize,
    FontWeight weight = FontWeight::REGULAR
);
std::expected<FontFamily, std::string> loadFontFamily(const std::filesystem::path &path);

} // namespace IRRender

#endif /* FONT_DATA_H */
