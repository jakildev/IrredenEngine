#include <irreden/render/utf8.hpp>

#include <cstdint>

namespace IRRender {

char32_t decodeUtf8(std::string_view text, std::size_t &index) {
    constexpr char32_t replacement = 0xFFFD;
    if (index >= text.size()) {
        return replacement;
    }

    const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(text[at]); };
    const std::uint8_t first = byte(index++);
    if (first < 0x80) {
        return static_cast<char32_t>(first);
    }

    int continuationCount = 0;
    char32_t codepoint = 0;
    char32_t minimum = 0;
    if ((first & 0xE0) == 0xC0) {
        continuationCount = 1;
        codepoint = first & 0x1F;
        minimum = 0x80;
    } else if ((first & 0xF0) == 0xE0) {
        continuationCount = 2;
        codepoint = first & 0x0F;
        minimum = 0x800;
    } else if ((first & 0xF8) == 0xF0) {
        continuationCount = 3;
        codepoint = first & 0x07;
        minimum = 0x10000;
    } else {
        return replacement;
    }

    for (int offset = 0; offset < continuationCount; ++offset) {
        if (index >= text.size() || (byte(index) & 0xC0) != 0x80) {
            return replacement;
        }
        codepoint = (codepoint << 6) | (byte(index++) & 0x3F);
    }

    if (codepoint < minimum || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        return replacement;
    }
    return codepoint;
}

} // namespace IRRender
