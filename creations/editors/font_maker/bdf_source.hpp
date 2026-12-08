#ifndef FONT_MAKER_BDF_SOURCE_H
#define FONT_MAKER_BDF_SOURCE_H

#include "font_source.hpp"

#include <irreden/render/font_data.hpp>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// A BDF strike as source text: its metrics and every STARTCHAR block, with
// the byte offset of each hex row of the block's BITMAP. Saving rewrites
// only the hex digits of one glyph's rows, or appends one new block and
// raises CHARS; every other byte of the file is kept.
namespace FontMaker {

struct TextSpan {
    std::size_t offset_ = 0;
    std::size_t length_ = 0;
};

struct BdfGlyph {
    char32_t codepoint_ = 0;
    // BBX: the bitmap's size and its offset from the origin, y up.
    int width_ = 0;
    int height_ = 0;
    int offsetX_ = 0;
    int offsetY_ = 0;
    int advance_ = 0;
    // One byte per bitmap pixel, 0 or 1, row-major from the top row.
    std::vector<std::uint8_t> bits_;
    // From STARTCHAR to one past ENDCHAR's line ending.
    TextSpan block_;
    // The STARTCHAR and ENCODING lines, without their line endings.
    TextSpan startChar_;
    TextSpan encoding_;
    // Offset of the first hex digit of each BITMAP row.
    std::vector<std::size_t> rowOffsets_;
    // Empty when the block can be rewritten in place; otherwise why not.
    std::string malformed_;

    int rowDigits() const {
        return (width_ + 7) / 8 * 2;
    }
};

struct BdfSource {
    std::filesystem::path path_;
    std::string text_;
    std::string newline_ = "\n";
    // The case of the bitmap rows' hex letters, which a rewrite keeps:
    // lowercase when any row has a lowercase letter and none an uppercase one.
    bool lowercaseHex_ = false;
    int pixelSize_ = 0;
    int ascent_ = 0;
    int descent_ = 0;
    int capHeight_ = 0;
    int xHeight_ = 0;
    // The digits of the CHARS count.
    TextSpan chars_;
    // Offset of the ENDFONT line, where a new block is inserted.
    std::size_t endFont_ = 0;
    // In file order.
    std::vector<BdfGlyph> glyphs_;

    int find(char32_t codepoint) const {
        for (std::size_t i = 0; i < glyphs_.size(); ++i) {
            if (glyphs_[i].codepoint_ == codepoint) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // The cell every glyph is drawn in: the widest advance by the line height.
    int cellWidth() const {
        int width = 0;
        for (const BdfGlyph &glyph : glyphs_) {
            width = glyph.advance_ > width ? glyph.advance_ : width;
        }
        return width;
    }

    int cellHeight() const {
        return ascent_ + descent_;
    }

    // The well-formed block an added glyph copies its metrics and layout from.
    int templateGlyph() const {
        for (std::size_t i = 0; i < glyphs_.size(); ++i) {
            if (glyphs_[i].malformed_.empty()) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

namespace detail {

struct BdfLine {
    TextSpan span_;
    std::string_view text_;
};

inline std::vector<BdfLine> bdfLines(std::string_view text) {
    std::vector<BdfLine> lines;
    std::size_t begin = 0;
    while (begin < text.size()) {
        const std::size_t newline = text.find('\n', begin);
        const std::size_t end = newline == std::string_view::npos ? text.size() : newline;
        std::size_t contentEnd = end;
        if (contentEnd > begin && text[contentEnd - 1] == '\r') {
            --contentEnd;
        }
        lines.push_back({{begin, contentEnd - begin}, text.substr(begin, contentEnd - begin)});
        begin = end + 1;
    }
    return lines;
}

inline std::vector<std::string_view> bdfWords(std::string_view line) {
    std::vector<std::string_view> words;
    std::size_t at = 0;
    while (at < line.size()) {
        at = line.find_first_not_of(" \t", at);
        if (at == std::string_view::npos) {
            break;
        }
        const std::size_t end = line.find_first_of(" \t", at);
        words.push_back(line.substr(at, (end == std::string_view::npos ? line.size() : end) - at));
        at = end == std::string_view::npos ? line.size() : end;
    }
    return words;
}

inline bool readInt(std::string_view text, int &out) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), out);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

inline int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

inline char hexDigit(int value, bool lowercase) {
    return static_cast<char>(value < 10 ? '0' + value : (lowercase ? 'a' : 'A') + value - 10);
}

inline bool rowsAreLowercase(std::string_view text, const std::vector<BdfGlyph> &glyphs) {
    bool lower = false;
    for (const BdfGlyph &glyph : glyphs) {
        for (std::size_t row : glyph.rowOffsets_) {
            for (char c : text.substr(row, static_cast<std::size_t>(glyph.rowDigits()))) {
                if (c >= 'A' && c <= 'F') {
                    return false;
                }
                lower = lower || (c >= 'a' && c <= 'f');
            }
        }
    }
    return lower;
}

inline std::string hexRow(const std::uint8_t *bits, int width, bool lowercase) {
    std::string row;
    for (int byte = 0; byte < (width + 7) / 8; ++byte) {
        int value = 0;
        for (int bit = 0; bit < 8 && byte * 8 + bit < width; ++bit) {
            value |= bits[byte * 8 + bit] != 0 ? 0x80 >> bit : 0;
        }
        row += hexDigit(value >> 4, lowercase);
        row += hexDigit(value & 0xF, lowercase);
    }
    return row;
}

inline std::string codepointName(char32_t codepoint) {
    std::string digits;
    for (char32_t value = codepoint; value != 0 || digits.size() < 4; value >>= 4) {
        digits.insert(digits.begin(), hexDigit(static_cast<int>(value & 0xF), false));
    }
    return "U+" + digits;
}

// Reads one STARTCHAR block from `lines[at]` through its ENDCHAR. A block
// whose BITMAP cannot be rewritten in place keeps its other fields and says
// why in `malformed_`. Returns an empty string, else why the file cannot be
// read at all.
inline std::string parseBdfGlyph(
    std::string_view text, const std::vector<BdfLine> &lines, std::size_t &at, BdfGlyph &glyph
) {
    glyph.block_.offset_ = lines[at].span_.offset_;
    glyph.startChar_ = lines[at].span_;
    bool hasEncoding = false;
    bool hasBbx = false;
    for (++at; at < lines.size(); ++at) {
        const std::vector<std::string_view> words = bdfWords(lines[at].text_);
        if (words.empty()) {
            continue;
        }
        if (words[0] == "ENCODING") {
            int encoding = -1;
            if (words.size() != 2 || !readInt(words[1], encoding) || encoding < 0) {
                return "unreadable ENCODING on line " + std::to_string(at + 1);
            }
            glyph.codepoint_ = static_cast<char32_t>(encoding);
            glyph.encoding_ = lines[at].span_;
            hasEncoding = true;
        } else if (words[0] == "DWIDTH") {
            if (words.size() < 2 || !readInt(words[1], glyph.advance_)) {
                glyph.malformed_ = "unreadable DWIDTH";
            }
        } else if (words[0] == "BBX") {
            if (words.size() != 5 || !readInt(words[1], glyph.width_) ||
                !readInt(words[2], glyph.height_) || !readInt(words[3], glyph.offsetX_) ||
                !readInt(words[4], glyph.offsetY_) || glyph.width_ < 0 || glyph.height_ < 0) {
                return "unreadable BBX on line " + std::to_string(at + 1);
            }
            hasBbx = true;
        } else if (words[0] == "BITMAP") {
            if (!hasBbx) {
                return "BITMAP before BBX on line " + std::to_string(at + 1);
            }
            glyph.bits_.assign(static_cast<std::size_t>(glyph.width_ * glyph.height_), 0);
            while (at + 1 < lines.size() && lines[at + 1].text_ != "ENDCHAR") {
                ++at;
                const std::string_view row = lines[at].text_;
                const int rowIndex = static_cast<int>(glyph.rowOffsets_.size());
                glyph.rowOffsets_.push_back(lines[at].span_.offset_);
                if (static_cast<int>(row.size()) != glyph.rowDigits()) {
                    glyph.malformed_ = "a BITMAP row is " + std::to_string(row.size()) +
                                       " digits, expected " + std::to_string(glyph.rowDigits());
                    continue;
                }
                for (int col = 0; col < glyph.width_ && rowIndex < glyph.height_; ++col) {
                    const int nibble = hexValue(row[static_cast<std::size_t>(col / 4)]);
                    if (nibble < 0) {
                        glyph.malformed_ = "a BITMAP row is not hex";
                        break;
                    }
                    glyph.bits_[static_cast<std::size_t>(rowIndex * glyph.width_ + col)] =
                        (nibble & (8 >> (col % 4))) != 0 ? 1 : 0;
                }
            }
            if (static_cast<int>(glyph.rowOffsets_.size()) != glyph.height_ &&
                glyph.malformed_.empty()) {
                glyph.malformed_ = "BITMAP has " + std::to_string(glyph.rowOffsets_.size()) +
                                   " rows, expected " + std::to_string(glyph.height_);
            }
        } else if (words[0] == "ENDCHAR") {
            if (!hasEncoding || !hasBbx) {
                return "a glyph block without ENCODING or BBX ends on line " +
                       std::to_string(at + 1);
            }
            const std::size_t lineEnd = lines[at].span_.offset_ + lines[at].span_.length_;
            const std::size_t newline = text.find('\n', lineEnd);
            glyph.block_.length_ = (newline == std::string_view::npos ? text.size() : newline + 1) -
                                   glyph.block_.offset_;
            return {};
        }
    }
    return "a glyph block has no ENDCHAR";
}

} // namespace detail

// Parses `text` as a BDF strike. Returns an empty string on success, else why
// the file cannot be read. `out.path_` is kept.
inline std::string parseBdfSource(std::string text, BdfSource &out) {
    out.text_ = std::move(text);
    out.glyphs_.clear();
    out.chars_ = {};
    out.endFont_ = std::string::npos;
    const std::string_view src = out.text_;
    const std::size_t firstNewline = src.find('\n');
    out.newline_ =
        firstNewline != std::string_view::npos && firstNewline > 0 && src[firstNewline - 1] == '\r'
            ? "\r\n"
            : "\n";
    const std::vector<detail::BdfLine> lines = detail::bdfLines(src);
    if (lines.empty() || !lines[0].text_.starts_with("STARTFONT")) {
        return "not a BDF font: no STARTFONT line";
    }
    int declared = -1;
    for (std::size_t at = 1; at < lines.size(); ++at) {
        const std::vector<std::string_view> words = detail::bdfWords(lines[at].text_);
        if (words.empty()) {
            continue;
        }
        const auto property = [&](int &target) {
            if (words.size() == 2) {
                detail::readInt(words[1], target);
            }
        };
        if (words[0] == "PIXEL_SIZE") {
            property(out.pixelSize_);
        } else if (words[0] == "FONT_ASCENT") {
            property(out.ascent_);
        } else if (words[0] == "FONT_DESCENT") {
            property(out.descent_);
        } else if (words[0] == "CAP_HEIGHT") {
            property(out.capHeight_);
        } else if (words[0] == "X_HEIGHT") {
            property(out.xHeight_);
        } else if (words[0] == "CHARS") {
            if (words.size() != 2 || !detail::readInt(words[1], declared)) {
                return "unreadable CHARS on line " + std::to_string(at + 1);
            }
            out.chars_ = {
                lines[at].span_.offset_ +
                    static_cast<std::size_t>(words[1].data() - lines[at].text_.data()),
                words[1].size()
            };
        } else if (words[0] == "STARTCHAR") {
            BdfGlyph glyph;
            const std::string error = detail::parseBdfGlyph(src, lines, at, glyph);
            if (!error.empty()) {
                return error;
            }
            if (out.find(glyph.codepoint_) >= 0) {
                return detail::codepointName(glyph.codepoint_) + " is defined twice";
            }
            out.glyphs_.push_back(std::move(glyph));
        } else if (words[0] == "ENDFONT") {
            out.endFont_ = lines[at].span_.offset_;
            break;
        }
    }
    if (out.endFont_ == std::string::npos) {
        return "no ENDFONT line";
    }
    if (out.chars_.length_ == 0 || declared != static_cast<int>(out.glyphs_.size())) {
        return "CHARS does not match the number of glyph blocks";
    }
    out.lowercaseHex_ = detail::rowsAreLowercase(src, out.glyphs_);
    return {};
}

// Reads `path` through the engine's loader, which refuses anything the
// engine cannot draw, and indexes its text for saving.
inline std::string loadBdfSource(const std::filesystem::path &path, BdfSource &out) {
    const auto strike = IRRender::loadBdf(path);
    if (!strike) {
        return path.filename().string() + ": " + strike.error();
    }
    std::string text;
    if (!detail::readFile(path, text)) {
        return "cannot read " + path.string();
    }
    out.path_ = path;
    const std::string error = parseBdfSource(std::move(text), out);
    if (!error.empty()) {
        return path.filename().string() + ": " + error;
    }
    for (const BdfGlyph &glyph : out.glyphs_) {
        const IRRender::FontGlyph *loaded = strike->glyph(glyph.codepoint_);
        bool same =
            loaded != nullptr && loaded->width_ == glyph.width_ && loaded->height_ == glyph.height_;
        if (same) {
            const auto coverage = strike->bitmap(*loaded);
            for (std::size_t i = 0; i < glyph.bits_.size() && same; ++i) {
                same = (coverage[i] != 0) == (glyph.bits_[i] != 0);
            }
        }
        if (!same) {
            return path.filename().string() + ": the engine loader reads " +
                   detail::codepointName(glyph.codepoint_) + " differently";
        }
    }
    return {};
}

// The file text with `glyph`'s rows rewritten for `bits`. A hex digit whose
// value is unchanged keeps its character, and a changed one takes the file's
// letter case.
inline std::string withBdfGlyphBits(
    const BdfSource &source, const BdfGlyph &glyph, const std::vector<std::uint8_t> &bits
) {
    std::string text = source.text_;
    for (int row = 0; row < glyph.height_; ++row) {
        const std::size_t at = glyph.rowOffsets_[static_cast<std::size_t>(row)];
        for (int col = 0; col < glyph.width_; ++col) {
            const std::size_t bit = static_cast<std::size_t>(row * glyph.width_ + col);
            if ((bits[bit] != 0) == (glyph.bits_[bit] != 0)) {
                continue;
            }
            char &digit = text[at + static_cast<std::size_t>(col / 4)];
            digit =
                detail::hexDigit(detail::hexValue(digit) ^ (8 >> (col % 4)), source.lowercaseHex_);
        }
    }
    return text;
}

// The file text with a block for `codepoint` drawn as `bits` inserted before
// ENDFONT and CHARS raised by one. The block is a copy of the template
// glyph's, so it shares its metrics, its keyword layout and its line endings.
inline std::string withAppendedBdfGlyph(
    const BdfSource &source, char32_t codepoint, const std::vector<std::uint8_t> &bits
) {
    const BdfGlyph &model = source.glyphs_[static_cast<std::size_t>(source.templateGlyph())];
    std::string block = source.text_.substr(model.block_.offset_, model.block_.length_);
    const auto local = [&](std::size_t offset) { return offset - model.block_.offset_; };
    for (int row = model.height_ - 1; row >= 0; --row) {
        block.replace(
            local(model.rowOffsets_[static_cast<std::size_t>(row)]),
            static_cast<std::size_t>(model.rowDigits()),
            detail::hexRow(
                &bits[static_cast<std::size_t>(row * model.width_)],
                model.width_,
                source.lowercaseHex_
            )
        );
    }
    block.replace(
        local(model.encoding_.offset_),
        model.encoding_.length_,
        "ENCODING " + std::to_string(static_cast<std::uint32_t>(codepoint))
    );
    block.replace(
        local(model.startChar_.offset_),
        model.startChar_.length_,
        "STARTCHAR " + detail::codepointName(codepoint)
    );
    std::string text = source.text_;
    text.insert(source.endFont_, block);
    text.replace(
        source.chars_.offset_,
        source.chars_.length_,
        std::to_string(source.glyphs_.size() + 1)
    );
    return text;
}

// Writes `codepoint`'s `bits` into the strike file in place: the glyph's
// rows when the strike has it, else a new block modelled on the template
// glyph. Reloads `source` from the written text. Refuses, leaving the file
// untouched, when the block is malformed, `bits` is not the bitmap's size,
// or the file changed on disk since it was loaded. Returns an empty string
// on success, else the refusal. `rename` is the file-move primitive the
// replacement runs on.
inline std::string saveBdfGlyph(
    BdfSource &source,
    char32_t codepoint,
    const std::vector<std::uint8_t> &bits,
    detail::RenameFile rename = detail::renameFile
) {
    const int index = source.find(codepoint);
    const int model = index >= 0 ? index : source.templateGlyph();
    if (model < 0) {
        return "no glyph block to model a new glyph on";
    }
    const BdfGlyph &glyph = source.glyphs_[static_cast<std::size_t>(model)];
    if (!glyph.malformed_.empty()) {
        return detail::codepointName(glyph.codepoint_) + " is malformed: " + glyph.malformed_;
    }
    if (bits.size() != glyph.bits_.size()) {
        return "the bitmap is not " + std::to_string(glyph.width_) + "x" +
               std::to_string(glyph.height_);
    }
    std::string onDisk;
    if (!detail::readFile(source.path_, onDisk)) {
        return "cannot read " + source.path_.string();
    }
    if (onDisk != source.text_) {
        return source.path_.filename().string() + " changed on disk since it was loaded; reload it";
    }
    const std::string text = index >= 0 ? withBdfGlyphBits(source, glyph, bits)
                                        : withAppendedBdfGlyph(source, codepoint, bits);
    const std::string refusal = detail::writeReplacing(source.path_, text, rename);
    if (!refusal.empty()) {
        return refusal;
    }
    return parseBdfSource(text, source);
}

} // namespace FontMaker

#endif /* FONT_MAKER_BDF_SOURCE_H */
