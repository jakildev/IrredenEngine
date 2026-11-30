#ifndef FONT_DATA_H
#define FONT_DATA_H

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace IRRender {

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
    std::vector<std::uint8_t> coverage_;

    const FontGlyph *glyph(char32_t codepoint) const;
    std::span<const std::uint8_t> bitmap(const FontGlyph &glyph) const;
};

struct FontFamily {
    std::string name_;
    std::vector<FontStrike> strikes_;
    std::vector<std::string> fallback_;
};

std::expected<FontStrike, std::string>
loadBdf(const std::filesystem::path &path, FontWeight weight = FontWeight::REGULAR);
std::expected<FontFamily, std::string> loadFontFamily(const std::filesystem::path &path);

} // namespace IRRender

#endif /* FONT_DATA_H */
