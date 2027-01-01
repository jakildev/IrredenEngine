#include <irreden/render/font_data.hpp>

#include <irreden/asset/json_reader.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/system/ir_assert_main_thread.hpp>

#include <charconv>
#include <fstream>

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

namespace IRRender {

namespace {

constexpr std::uintmax_t kMaxBdfBytes = 16 * 1024 * 1024;
constexpr int kMaxGlyphs = 65536;
constexpr int kMaxGlyphDimension = 256;
static_assert(
    kMaxOutlineStrikePixelSize <= kMaxGlyphDimension,
    "an outline strike's glyphs must fit the glyph dimension limit"
);
constexpr char32_t kMissingGlyphCodepoint = 0x110000;

std::uint16_t readU16(std::string_view bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(
        (static_cast<std::uint8_t>(bytes[offset])) << 8 |
        static_cast<std::uint8_t>(bytes[offset + 1])
    );
}

std::uint32_t readU32(std::string_view bytes, std::size_t offset) {
    return (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[offset])) << 24) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[offset + 1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[offset + 2])) << 8) |
           static_cast<std::uint8_t>(bytes[offset + 3]);
}

std::expected<void, std::string> validateOutlineDirectory(std::string_view bytes) {
    if (bytes.size() < 12) {
        return std::unexpected("outline font is truncated before the table directory");
    }
    const std::uint32_t signature = readU32(bytes, 0);
    if (signature != 0x00010000 && signature != 0x4f54544f && signature != 0x74727565) {
        return std::unexpected("outline font has an unsupported sfnt signature");
    }
    const std::size_t tableCount = readU16(bytes, 4);
    if (tableCount == 0 || tableCount > (bytes.size() - 12) / 16) {
        return std::unexpected("outline font table directory is out of bounds");
    }
    for (std::size_t table = 0; table < tableCount; ++table) {
        const std::size_t entry = 12 + table * 16;
        const std::size_t offset = readU32(bytes, entry + 8);
        const std::size_t length = readU32(bytes, entry + 12);
        if (offset > bytes.size() || length > bytes.size() - offset) {
            return std::unexpected("outline font table is out of bounds");
        }
    }
    return {};
}

std::expected<std::string, std::string>
readFile(const std::filesystem::path &path, std::uintmax_t maxBytes = kMaxBdfBytes) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return std::unexpected("cannot read " + path.string() + ": " + error.message());
    }
    if (size > maxBytes) {
        return std::unexpected("file exceeds 16 MB limit: " + path.string());
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::unexpected("cannot open " + path.string());
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream && !text.empty()) {
        return std::unexpected("cannot read complete file: " + path.string());
    }
    return text;
}

std::vector<std::string_view> linesOf(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find('\n', begin);
        const std::size_t count = end == std::string_view::npos ? text.size() - begin : end - begin;
        std::string_view line = text.substr(begin, count);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return lines;
}

std::expected<int, std::string> parseInt(std::string_view text, std::string_view field) {
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return std::unexpected("invalid " + std::string(field));
    }
    return value;
}

std::vector<std::string_view> words(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t offset = 0;
    while (offset < line.size()) {
        offset = line.find_first_not_of(" \t", offset);
        if (offset == std::string_view::npos) {
            break;
        }
        const std::size_t end = line.find_first_of(" \t", offset);
        result.push_back(
            line.substr(offset, end == std::string_view::npos ? line.size() - offset : end - offset)
        );
        if (end == std::string_view::npos) {
            break;
        }
        offset = end;
    }
    return result;
}

int hexNibble(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

std::expected<std::vector<std::uint8_t>, std::string>
decodeBitmapRow(std::string_view row, int width) {
    const int byteCount = (width + 7) / 8;
    if (row.size() != static_cast<std::size_t>(byteCount * 2)) {
        return std::unexpected("bitmap row has the wrong width");
    }
    std::vector<std::uint8_t> coverage;
    coverage.reserve(static_cast<std::size_t>(width));
    for (int byteIndex = 0; byteIndex < byteCount; ++byteIndex) {
        const int high = hexNibble(row[static_cast<std::size_t>(byteIndex * 2)]);
        const int low = hexNibble(row[static_cast<std::size_t>(byteIndex * 2 + 1)]);
        if (high < 0 || low < 0) {
            return std::unexpected("bitmap row contains non-hex data");
        }
        const int packed = (high << 4) | low;
        for (int bit = 0; bit < 8 && byteIndex * 8 + bit < width; ++bit) {
            coverage.push_back((packed & (0x80 >> bit)) != 0 ? 255 : 0);
        }
    }
    return coverage;
}

std::string jsonLocation(const IRAsset::JsonValue &value) {
    return " at " + std::to_string(value.line()) + ":" + std::to_string(value.column());
}

} // namespace

struct OutlineFontData {
    std::string bytes_;
};

namespace {

bool initializeOutline(const OutlineFontData &outline, stbtt_fontinfo &info) {
    const auto *bytes = reinterpret_cast<const unsigned char *>(outline.bytes_.data());
    const int offset = stbtt_GetFontOffsetForIndex(bytes, 0);
    return offset >= 0 && stbtt_InitFont(&info, bytes, offset) != 0;
}

FontGlyph *rasterizeGlyph(FontStrike &strike, char32_t codepoint) {
    stbtt_fontinfo info{};
    if (!strike.outline_ || !initializeOutline(*strike.outline_, info)) {
        return nullptr;
    }
    IR_ASSERT_MAIN_THREAD();
    const int value = static_cast<int>(codepoint);
    if (stbtt_FindGlyphIndex(&info, value) == 0) {
        strike.absentCodepoints_.insert(codepoint);
        return nullptr;
    }

    const float scale =
        stbtt_ScaleForMappingEmToPixels(&info, static_cast<float>(strike.pixelSize_));
    int advance = 0;
    int leftBearing = 0;
    stbtt_GetCodepointHMetrics(&info, value, &advance, &leftBearing);
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    stbtt_GetCodepointBitmapBox(&info, value, scale, scale, &x0, &y0, &x1, &y1);
    const int width = x1 - x0;
    const int height = y1 - y0;
    if (width < 0 || height < 0 || width > kMaxGlyphDimension || height > kMaxGlyphDimension) {
        return nullptr;
    }

    FontGlyph glyph{
        codepoint,
        width,
        height,
        x0,
        -y0,
        IRMath::round(static_cast<float>(advance) * scale),
        static_cast<std::uint32_t>(strike.coverage_.size())
    };
    strike.coverage_.resize(strike.coverage_.size() + static_cast<std::size_t>(width) * height);
    if (width > 0 && height > 0) {
        stbtt_MakeCodepointBitmap(
            &info,
            strike.coverage_.data() + glyph.bitmapOffset_,
            width,
            height,
            width,
            scale,
            scale,
            value
        );
    }
    strike.glyphMap_.emplace(codepoint, strike.glyphs_.size());
    strike.glyphs_.push_back(glyph);
    return &strike.glyphs_.back();
}

} // namespace

FontGlyph *FontStrike::glyph(char32_t codepoint) {
    const auto found = glyphMap_.find(codepoint);
    if (found != glyphMap_.end()) {
        return &glyphs_[found->second];
    }
    if (absentCodepoints_.contains(codepoint)) {
        return nullptr;
    }
    return rasterizeGlyph(*this, codepoint);
}

const FontGlyph *FontStrike::glyph(char32_t codepoint) const {
    const auto found = glyphMap_.find(codepoint);
    return found == glyphMap_.end() ? nullptr : &glyphs_[found->second];
}

FontGlyph &FontStrike::missingGlyph() {
    if (missingGlyphIndex_ != static_cast<std::size_t>(-1)) {
        return glyphs_[missingGlyphIndex_];
    }
    const int height = IRMath::max(capHeight_, 3);
    const int width = IRMath::max(height / 2, 3);
    FontGlyph glyph{
        kMissingGlyphCodepoint,
        width,
        height,
        0,
        height,
        width + 1,
        static_cast<std::uint32_t>(coverage_.size())
    };
    coverage_.resize(coverage_.size() + static_cast<std::size_t>(width) * height, 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (x == 0 || y == 0 || x == width - 1 || y == height - 1) {
                coverage_[glyph.bitmapOffset_ + static_cast<std::size_t>(y * width + x)] = 255;
            }
        }
    }
    missingGlyphIndex_ = glyphs_.size();
    glyphs_.push_back(glyph);
    return glyphs_.back();
}

std::span<const std::uint8_t> FontStrike::bitmap(const FontGlyph &glyph) const {
    const std::size_t size = static_cast<std::size_t>(glyph.width_) * glyph.height_;
    if (glyph.bitmapOffset_ > coverage_.size() || size > coverage_.size() - glyph.bitmapOffset_) {
        return {};
    }
    return std::span<const std::uint8_t>(coverage_).subspan(glyph.bitmapOffset_, size);
}

std::expected<FontStrike, std::string>
loadBdf(const std::filesystem::path &path, FontWeight weight) {
    auto textResult = readFile(path);
    if (!textResult) {
        return std::unexpected(textResult.error());
    }
    const std::vector<std::string_view> lines = linesOf(*textResult);
    if (lines.empty() || lines.front() != "STARTFONT 2.1") {
        return std::unexpected("BDF must begin with STARTFONT 2.1");
    }

    FontStrike strike;
    strike.weight_ = weight;
    int declaredGlyphs = -1;
    bool foundEndFont = false;

    for (std::size_t lineIndex = 1; lineIndex < lines.size(); ++lineIndex) {
        const auto tokens = words(lines[lineIndex]);
        if (tokens.empty()) {
            continue;
        }
        const auto property = [&](int &target) -> std::expected<void, std::string> {
            if (tokens.size() != 2) {
                return std::unexpected("invalid property on line " + std::to_string(lineIndex + 1));
            }
            auto parsed = parseInt(tokens[1], tokens[0]);
            if (!parsed) {
                return std::unexpected(
                    parsed.error() + " on line " + std::to_string(lineIndex + 1)
                );
            }
            target = *parsed;
            return {};
        };

        if (tokens[0] == "PIXEL_SIZE") {
            if (auto result = property(strike.pixelSize_); !result)
                return std::unexpected(result.error());
        } else if (tokens[0] == "FONT_ASCENT") {
            if (auto result = property(strike.ascent_); !result)
                return std::unexpected(result.error());
        } else if (tokens[0] == "FONT_DESCENT") {
            if (auto result = property(strike.descent_); !result)
                return std::unexpected(result.error());
        } else if (tokens[0] == "CAP_HEIGHT") {
            if (auto result = property(strike.capHeight_); !result)
                return std::unexpected(result.error());
        } else if (tokens[0] == "X_HEIGHT") {
            if (auto result = property(strike.xHeight_); !result)
                return std::unexpected(result.error());
        } else if (tokens[0] == "CHARS") {
            if (auto result = property(declaredGlyphs); !result)
                return std::unexpected(result.error());
            if (declaredGlyphs < 0 || declaredGlyphs > kMaxGlyphs) {
                return std::unexpected("CHARS exceeds the 65536 glyph limit");
            }
            strike.glyphs_.reserve(static_cast<std::size_t>(declaredGlyphs));
        } else if (tokens[0] == "STARTCHAR") {
            int encoding = -1;
            int advance = 0;
            int width = -1;
            int height = -1;
            int bearingX = 0;
            int offsetY = 0;
            bool foundEndChar = false;
            std::vector<std::uint8_t> bitmap;

            for (++lineIndex; lineIndex < lines.size(); ++lineIndex) {
                const auto glyphTokens = words(lines[lineIndex]);
                if (glyphTokens.empty())
                    continue;
                if (glyphTokens[0] == "ENCODING") {
                    if (glyphTokens.size() != 2)
                        return std::unexpected("invalid ENCODING");
                    auto value = parseInt(glyphTokens[1], "ENCODING");
                    if (!value)
                        return std::unexpected(value.error());
                    encoding = *value;
                } else if (glyphTokens[0] == "DWIDTH") {
                    if (glyphTokens.size() < 2)
                        return std::unexpected("invalid DWIDTH");
                    auto value = parseInt(glyphTokens[1], "DWIDTH");
                    if (!value)
                        return std::unexpected(value.error());
                    advance = *value;
                } else if (glyphTokens[0] == "BBX") {
                    if (glyphTokens.size() != 5)
                        return std::unexpected("invalid BBX");
                    auto parsedWidth = parseInt(glyphTokens[1], "BBX width");
                    auto parsedHeight = parseInt(glyphTokens[2], "BBX height");
                    auto parsedX = parseInt(glyphTokens[3], "BBX x offset");
                    auto parsedY = parseInt(glyphTokens[4], "BBX y offset");
                    if (!parsedWidth || !parsedHeight || !parsedX || !parsedY) {
                        return std::unexpected("invalid BBX values");
                    }
                    width = *parsedWidth;
                    height = *parsedHeight;
                    bearingX = *parsedX;
                    offsetY = *parsedY;
                    if (width < 0 || height < 0 || width > kMaxGlyphDimension ||
                        height > kMaxGlyphDimension) {
                        return std::unexpected("BBX dimensions must be between 0 and 256");
                    }
                } else if (glyphTokens[0] == "BITMAP") {
                    if (width < 0 || height < 0)
                        return std::unexpected("BITMAP appears before BBX");
                    bitmap.reserve(static_cast<std::size_t>(width) * height);
                    for (int row = 0; row < height; ++row) {
                        ++lineIndex;
                        if (lineIndex >= lines.size() || lines[lineIndex] == "ENDCHAR") {
                            return std::unexpected("truncated BITMAP");
                        }
                        auto decoded = decodeBitmapRow(lines[lineIndex], width);
                        if (!decoded)
                            return std::unexpected(decoded.error());
                        bitmap.insert(bitmap.end(), decoded->begin(), decoded->end());
                    }
                } else if (glyphTokens[0] == "ENDCHAR") {
                    foundEndChar = true;
                    break;
                }
            }

            if (!foundEndChar || encoding < 0 || width < 0 || height < 0 ||
                bitmap.size() != static_cast<std::size_t>(width) * height) {
                return std::unexpected("incomplete glyph record");
            }
            if (encoding > 0x10FFFF || (encoding >= 0xD800 && encoding <= 0xDFFF)) {
                return std::unexpected("ENCODING is not a Unicode scalar value");
            }
            const char32_t codepoint = static_cast<char32_t>(encoding);
            if (strike.glyphMap_.contains(codepoint)) {
                return std::unexpected("duplicate ENCODING");
            }
            FontGlyph glyph{
                codepoint,
                width,
                height,
                bearingX,
                height + offsetY,
                advance,
                static_cast<std::uint32_t>(strike.coverage_.size())
            };
            strike.glyphMap_.emplace(codepoint, strike.glyphs_.size());
            strike.glyphs_.push_back(glyph);
            strike.coverage_.insert(strike.coverage_.end(), bitmap.begin(), bitmap.end());
        } else if (tokens[0] == "ENDFONT") {
            foundEndFont = true;
            break;
        }
    }

    if (!foundEndFont) {
        return std::unexpected("missing ENDFONT");
    }
    if (declaredGlyphs < 0 || strike.glyphs_.size() != static_cast<std::size_t>(declaredGlyphs)) {
        return std::unexpected("CHARS count does not match glyph records");
    }
    if (strike.pixelSize_ <= 0) {
        return std::unexpected("missing or invalid PIXEL_SIZE");
    }
    return strike;
}

std::expected<std::shared_ptr<const OutlineFontData>, std::string>
loadOutlineFont(const std::filesystem::path &path) {
    auto bytes = readFile(path);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    if (auto valid = validateOutlineDirectory(*bytes); !valid) {
        return std::unexpected(valid.error());
    }
    auto outline = std::make_shared<OutlineFontData>();
    outline->bytes_ = std::move(*bytes);
    stbtt_fontinfo info{};
    if (!initializeOutline(*outline, info)) {
        return std::unexpected("stb_truetype rejected outline font: " + path.string());
    }
    return outline;
}

std::expected<FontStrike, std::string> rasterizeOutlineStrike(
    std::shared_ptr<const OutlineFontData> outline, int pixelSize, FontWeight weight
) {
    if (!outline) {
        return std::unexpected("outline font data is missing");
    }
    if (pixelSize <= 0 || pixelSize > kMaxOutlineStrikePixelSize) {
        return std::unexpected(
            "outline strike pixel size must be between 1 and " +
            std::to_string(kMaxOutlineStrikePixelSize)
        );
    }
    stbtt_fontinfo info{};
    if (!initializeOutline(*outline, info)) {
        return std::unexpected("stb_truetype rejected outline font data");
    }
    const float scale = stbtt_ScaleForMappingEmToPixels(&info, static_cast<float>(pixelSize));
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    FontStrike strike;
    strike.pixelSize_ = pixelSize;
    strike.ascent_ = IRMath::round(static_cast<float>(ascent) * scale);
    strike.descent_ = IRMath::round(static_cast<float>(-descent) * scale);
    strike.capHeight_ = strike.ascent_;
    strike.xHeight_ = IRMath::max(strike.ascent_ / 2, 1);
    strike.weight_ = weight;
    strike.outline_ = std::move(outline);
    if (FontGlyph *cap = strike.glyph(U'H'); cap != nullptr && cap->bearingY_ > 0) {
        strike.capHeight_ = cap->bearingY_;
    }
    if (FontGlyph *x = strike.glyph(U'x'); x != nullptr && x->bearingY_ > 0) {
        strike.xHeight_ = x->bearingY_;
    }
    return strike;
}

std::expected<FontFamily, std::string> loadFontFamily(const std::filesystem::path &path) {
    auto textResult = readFile(path);
    if (!textResult) {
        return std::unexpected(textResult.error());
    }
    auto json = IRAsset::parseJson(*textResult);
    if (!json) {
        return std::unexpected(
            "invalid font manifest at " + std::to_string(json.error().line_) + ":" +
            std::to_string(json.error().column_) + ": " + json.error().message_
        );
    }
    if (!json->isObject()) {
        return std::unexpected("font manifest root must be an object");
    }

    const IRAsset::JsonValue *versionValue = json->find("version");
    const IRAsset::JsonValue *familyValue = json->find("family");
    const IRAsset::JsonValue *strikesValue = json->find("strikes");
    const IRAsset::JsonValue *outlineValue = json->find("outline");
    if (versionValue == nullptr || versionValue->asInt() != 1) {
        return std::unexpected("font manifest version must be 1");
    }
    if (familyValue == nullptr || familyValue->asString() == nullptr) {
        return std::unexpected("font manifest family must be a string");
    }
    if (strikesValue != nullptr && strikesValue->asArray() == nullptr) {
        return std::unexpected("font manifest strikes must be an array");
    }
    if (outlineValue != nullptr && outlineValue->asString() == nullptr) {
        return std::unexpected("font manifest outline must be a string");
    }
    if (strikesValue == nullptr && outlineValue == nullptr) {
        return std::unexpected("font manifest must name strikes or an outline");
    }

    FontFamily family;
    family.name_ = *familyValue->asString();
    if (outlineValue != nullptr) {
        auto outline = loadOutlineFont(path.parent_path() / *outlineValue->asString());
        if (!outline) {
            return std::unexpected(*outlineValue->asString() + ": " + outline.error());
        }
        family.outline_ = std::move(*outline);
    }
    const IRAsset::JsonArray emptyStrikes;
    const auto &strikes = strikesValue != nullptr ? *strikesValue->asArray() : emptyStrikes;
    for (const IRAsset::JsonValue &entry : strikes) {
        const IRAsset::JsonValue *fileValue = entry.find("file");
        const IRAsset::JsonValue *sizeValue = entry.find("pixel_size");
        const IRAsset::JsonValue *weightValue = entry.find("weight");
        if (fileValue == nullptr || fileValue->asString() == nullptr || sizeValue == nullptr ||
            !sizeValue->asInt() || weightValue == nullptr || weightValue->asString() == nullptr) {
            return std::unexpected("invalid strike entry" + jsonLocation(entry));
        }
        FontWeight weight;
        if (*weightValue->asString() == "regular") {
            weight = FontWeight::REGULAR;
        } else if (*weightValue->asString() == "bold") {
            weight = FontWeight::BOLD;
        } else {
            return std::unexpected(
                "strike weight must be regular or bold" + jsonLocation(*weightValue)
            );
        }
        auto strike = loadBdf(path.parent_path() / *fileValue->asString(), weight);
        if (!strike) {
            return std::unexpected(*fileValue->asString() + ": " + strike.error());
        }
        if (strike->pixelSize_ != *sizeValue->asInt()) {
            return std::unexpected(*fileValue->asString() + ": PIXEL_SIZE does not match manifest");
        }
        family.strikes_.push_back(std::move(*strike));
    }

    if (const IRAsset::JsonValue *fallbackValue = json->find("fallback");
        fallbackValue != nullptr) {
        if (fallbackValue->asArray() == nullptr) {
            return std::unexpected("font manifest fallback must be an array");
        }
        for (const IRAsset::JsonValue &entry : *fallbackValue->asArray()) {
            if (entry.asString() == nullptr) {
                return std::unexpected("font manifest fallback entries must be strings");
            }
            family.fallback_.push_back(*entry.asString());
        }
    }
    return family;
}

} // namespace IRRender
