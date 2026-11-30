#include <irreden/render/font_data.hpp>

#include <irreden/asset/json_reader.hpp>

#include <charconv>
#include <fstream>

namespace IRRender {

namespace {

constexpr std::uintmax_t kMaxBdfBytes = 16 * 1024 * 1024;
constexpr int kMaxGlyphs = 65536;
constexpr int kMaxGlyphDimension = 256;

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

const FontGlyph *FontStrike::glyph(char32_t codepoint) const {
    const auto found = glyphMap_.find(codepoint);
    return found == glyphMap_.end() ? nullptr : &glyphs_[found->second];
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
    if (versionValue == nullptr || versionValue->asInt() != 1) {
        return std::unexpected("font manifest version must be 1");
    }
    if (familyValue == nullptr || familyValue->asString() == nullptr) {
        return std::unexpected("font manifest family must be a string");
    }
    if (strikesValue == nullptr || strikesValue->asArray() == nullptr) {
        return std::unexpected("font manifest strikes must be an array");
    }

    FontFamily family;
    family.name_ = *familyValue->asString();
    for (const IRAsset::JsonValue &entry : *strikesValue->asArray()) {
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
