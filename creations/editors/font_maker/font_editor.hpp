#ifndef FONT_MAKER_FONT_EDITOR_H
#define FONT_MAKER_FONT_EDITOR_H

#include "bdf_source.hpp"
#include "font_source.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/asset/json_reader.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/trixel_font_validation.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The editing model behind IRFontMaker: two loaded lattice glyph sets (the
// LARGE slot and the SMALL slot), each a parsed header plus a mutable working
// copy of every literal's rows, the BDF strikes after them, and the selected
// character. Nothing here touches the ECS or the GPU.
namespace FontMaker {

enum class GlyphState : int { OK = 0, EMPTY = 1, MISSING = 2, MALFORMED = 3 };

constexpr const char *glyphStateName(GlyphState state) {
    switch (state) {
    case GlyphState::OK:
        return "ok";
    case GlyphState::EMPTY:
        return "empty";
    case GlyphState::MISSING:
        return "missing";
    case GlyphState::MALFORMED:
        return "malformed";
    }
    return "unknown";
}

// Every character the engine's text path draws with its own glyph, in table
// order: A-Z, 0-9, then the rest by ASCII. Lowercase letters fold onto the
// uppercase glyphs and an unknown byte draws '?', so neither gets a cell.
inline std::vector<char> canonicalCharacters() {
    std::vector<char> chars;
    const auto drawable = [](char c) {
        return c == '?' || IRRender::getGlyph(c) != &IRRender::kGlyph_Question;
    };
    for (char c = 'A'; c <= 'Z'; ++c) {
        chars.push_back(c);
    }
    for (char c = '0'; c <= '9'; ++c) {
        chars.push_back(c);
    }
    for (int ascii = 32; ascii < 127; ++ascii) {
        const char c = static_cast<char>(ascii);
        const bool letterOrDigit =
            (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!letterOrDigit && drawable(c)) {
            chars.push_back(c);
        }
    }
    return chars;
}

inline std::string characterName(char c) {
    if (c == ' ') {
        return "SPACE";
    }
    return std::string(1, c);
}

struct GlyphSet {
    FontSource source_;
    std::string loadError_;
    std::vector<std::vector<std::uint8_t>> working_;

    bool loaded() const {
        return loadError_.empty();
    }

    void resetWorking() {
        working_.clear();
        for (const GlyphLiteral &glyph : source_.glyphs_) {
            working_.push_back(glyph.rows_);
        }
    }

    // The literal a character draws with: its own case, else the switch's
    // default, else -1.
    int drawGlyph(char c) const {
        const int glyph = source_.glyphFor(c);
        return glyph >= 0 ? glyph : source_.fallbackGlyph_;
    }

    IRRender::GlyphBitmap bitmap(int glyph) const {
        return {source_.width_, source_.height_, working_[glyph]};
    }

    GlyphState state(char c) const {
        const int glyph = source_.glyphFor(c);
        if (!loaded() || glyph < 0) {
            return GlyphState::MISSING;
        }
        if (!source_.glyphs_[glyph].malformed_.empty()) {
            return GlyphState::MALFORMED;
        }
        return bitmap(glyph).empty() ? GlyphState::EMPTY : GlyphState::OK;
    }

    bool dirty(int glyph) const {
        return glyph >= 0 && working_[glyph] != source_.glyphs_[glyph].rows_;
    }
};

inline void loadGlyphSet(GlyphSet &set, const std::filesystem::path &path) {
    set.source_ = FontSource{};
    set.loadError_ = loadFontSource(path, set.source_);
    if (!set.loadError_.empty()) {
        set.source_.glyphs_.clear();
        set.source_.charGlyph_.fill(-1);
        set.source_.fallbackGlyph_ = -1;
    }
    set.resetWorking();
}

// One table cell: a character, the literal it maps to, and its state.
struct TableCell {
    char char_;
    int glyph_;
    GlyphState state_;
};

inline bool isSpaceCodepoint(char32_t codepoint) {
    return codepoint == U' ' || codepoint == 0xA0 || (codepoint >= 0x2000 && codepoint <= 0x200B) ||
           codepoint == 0x3000;
}

// A strike glyph as edited: the source block's metrics and a working bitmap.
struct StrikeGlyph {
    char32_t codepoint_ = 0;
    int width_ = 0;
    int height_ = 0;
    int offsetX_ = 0;
    int offsetY_ = 0;
    int advance_ = 0;
    std::vector<std::uint8_t> bits_;
    // Not in the file yet: SAVE appends its block.
    bool added_ = false;

    bool lit() const {
        return std::find(bits_.begin(), bits_.end(), 1) != bits_.end();
    }
};

// One BDF strike open for editing, its glyphs in codepoint order.
struct StrikeSet {
    std::string label_;
    std::filesystem::path path_;
    BdfSource source_;
    std::string loadError_;
    std::vector<StrikeGlyph> glyphs_;
    // Advances on every change to a working bitmap or the glyph list, so a
    // preview built from them knows when it is stale.
    std::uint64_t revision_ = 0;

    bool loaded() const {
        return loadError_.empty();
    }

    int find(char32_t codepoint) const {
        for (std::size_t i = 0; i < glyphs_.size(); ++i) {
            if (glyphs_[i].codepoint_ == codepoint) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    const BdfGlyph *sourceGlyph(int index) const {
        if (index < 0 || glyphs_[index].added_) {
            return nullptr;
        }
        const int block = source_.find(glyphs_[index].codepoint_);
        return block >= 0 ? &source_.glyphs_[static_cast<std::size_t>(block)] : nullptr;
    }

    bool dirty(int index) const {
        if (index < 0) {
            return false;
        }
        const BdfGlyph *block = sourceGlyph(index);
        return glyphs_[index].added_ || (block != nullptr && block->bits_ != glyphs_[index].bits_);
    }

    GlyphState state(int index) const {
        if (index < 0) {
            return GlyphState::MISSING;
        }
        const BdfGlyph *block = sourceGlyph(index);
        if (block != nullptr && !block->malformed_.empty()) {
            return GlyphState::MALFORMED;
        }
        return glyphs_[index].lit() ? GlyphState::OK : GlyphState::EMPTY;
    }

    // Where bitmap pixel (col, row) of `glyph` lands in the cell: x from the
    // origin, y down from the cell's top (the ascent line).
    IRMath::ivec2 cellPixel(const StrikeGlyph &glyph, int col, int row) const {
        return IRMath::ivec2(
            glyph.offsetX_ + col,
            source_.ascent_ - (glyph.offsetY_ + glyph.height_) + row
        );
    }

    // The bitmap pixel at cell pixel `cell`, or (-1, -1) outside the bitmap.
    IRMath::ivec2 bitmapPixel(const StrikeGlyph &glyph, IRMath::ivec2 cell) const {
        const IRMath::ivec2 pixel = cell - cellPixel(glyph, 0, 0);
        const bool inside =
            pixel.x >= 0 && pixel.y >= 0 && pixel.x < glyph.width_ && pixel.y < glyph.height_;
        return inside ? pixel : IRMath::ivec2(-1);
    }

    // Lit pixels of glyph `index` outside the advance-by-line-height cell, as
    // cell pixels.
    std::vector<IRMath::ivec2> outsideCell(int index) const {
        std::vector<IRMath::ivec2> outside;
        const StrikeGlyph &glyph = glyphs_[index];
        for (int row = 0; row < glyph.height_; ++row) {
            for (int col = 0; col < glyph.width_; ++col) {
                const IRMath::ivec2 cell = cellPixel(glyph, col, row);
                const bool inCell = cell.x >= 0 && cell.y >= 0 && cell.x < source_.cellWidth() &&
                                    cell.y < source_.cellHeight();
                if (glyph.bits_[static_cast<std::size_t>(row * glyph.width_ + col)] != 0 &&
                    !inCell) {
                    outside.push_back(cell);
                }
            }
        }
        return outside;
    }

    bool blank(int index) const {
        return !isSpaceCodepoint(glyphs_[index].codepoint_) && !glyphs_[index].lit();
    }

    // Other glyphs drawn with the same non-empty bitmap as glyph `index`.
    std::vector<char32_t> duplicatesOf(int index) const {
        std::vector<char32_t> others;
        const StrikeGlyph &glyph = glyphs_[index];
        if (!glyph.lit()) {
            return others;
        }
        for (const StrikeGlyph &other : glyphs_) {
            if (other.codepoint_ != glyph.codepoint_ && other.width_ == glyph.width_ &&
                other.height_ == glyph.height_ && other.offsetX_ == glyph.offsetX_ &&
                other.offsetY_ == glyph.offsetY_ && other.bits_ == glyph.bits_) {
                others.push_back(other.codepoint_);
            }
        }
        return others;
    }

    bool hasFindings(int index) const {
        return blank(index) || !duplicatesOf(index).empty() || !outsideCell(index).empty();
    }

    // Flips the bitmap pixel under cell pixel `cell`; false when the glyph is
    // malformed or the cell pixel is outside its bitmap.
    bool toggle(int index, IRMath::ivec2 cell) {
        if (index < 0 || state(index) == GlyphState::MALFORMED) {
            return false;
        }
        StrikeGlyph &glyph = glyphs_[index];
        const IRMath::ivec2 pixel = bitmapPixel(glyph, cell);
        if (pixel.x < 0) {
            return false;
        }
        glyph.bits_[static_cast<std::size_t>(pixel.y * glyph.width_ + pixel.x)] ^= 1u;
        ++revision_;
        return true;
    }

    // Adds an empty glyph for `codepoint` modelled on the template block;
    // false when the strike has it already or has no block to model it on.
    bool addGlyph(char32_t codepoint) {
        const int model = source_.templateGlyph();
        if (find(codepoint) >= 0 || model < 0) {
            return false;
        }
        const BdfGlyph &block = source_.glyphs_[static_cast<std::size_t>(model)];
        StrikeGlyph glyph{
            codepoint,
            block.width_,
            block.height_,
            block.offsetX_,
            block.offsetY_,
            block.advance_,
            std::vector<std::uint8_t>(block.bits_.size(), 0),
            true
        };
        const auto at = std::lower_bound(
            glyphs_.begin(),
            glyphs_.end(),
            codepoint,
            [](const StrikeGlyph &g, char32_t c) { return g.codepoint_ < c; }
        );
        glyphs_.insert(at, std::move(glyph));
        ++revision_;
        return true;
    }

    // Rebuilds the glyph list from the source, keeping the working bitmap of
    // every glyph `keep` has a dirty or added entry for.
    void resetWorking(const std::vector<StrikeGlyph> &keep = {}) {
        glyphs_.clear();
        for (const BdfGlyph &block : source_.glyphs_) {
            glyphs_.push_back(
                {block.codepoint_,
                 block.width_,
                 block.height_,
                 block.offsetX_,
                 block.offsetY_,
                 block.advance_,
                 block.bits_,
                 false}
            );
        }
        std::sort(glyphs_.begin(), glyphs_.end(), [](const StrikeGlyph &a, const StrikeGlyph &b) {
            return a.codepoint_ < b.codepoint_;
        });
        for (const StrikeGlyph &kept : keep) {
            const int index = find(kept.codepoint_);
            if (index < 0 && kept.added_) {
                glyphs_.push_back(kept);
            } else if (index >= 0 && glyphs_[index].bits_.size() == kept.bits_.size()) {
                glyphs_[index].bits_ = kept.bits_;
            }
        }
        std::sort(glyphs_.begin(), glyphs_.end(), [](const StrikeGlyph &a, const StrikeGlyph &b) {
            return a.codepoint_ < b.codepoint_;
        });
        ++revision_;
    }

    // Writes glyph `index` into the strike file; empty on success, else the
    // refusal. Other glyphs keep their unsaved edits.
    std::string save(int index) {
        if (!loaded()) {
            return loadError_;
        }
        if (index < 0) {
            return "no glyph selected";
        }
        std::vector<StrikeGlyph> keep;
        for (int i = 0; i < static_cast<int>(glyphs_.size()); ++i) {
            if (i != index && dirty(i)) {
                keep.push_back(glyphs_[i]);
            }
        }
        const std::string error =
            saveBdfGlyph(source_, glyphs_[index].codepoint_, glyphs_[index].bits_);
        if (error.empty()) {
            resetWorking(keep);
        }
        return error;
    }

    void revert(int index) {
        if (index < 0) {
            return;
        }
        if (glyphs_[index].added_) {
            glyphs_.erase(glyphs_.begin() + index);
        } else if (const BdfGlyph *block = sourceGlyph(index)) {
            glyphs_[index].bits_ = block->bits_;
        }
        ++revision_;
    }

    // The working glyphs as an engine strike, every pixel at full coverage.
    // Its weight is REGULAR whatever the file's, so the screen text pass picks
    // it by pixel size alone.
    IRRender::FontStrike workingStrike() const {
        IRRender::FontStrike strike;
        strike.pixelSize_ = source_.pixelSize_;
        strike.ascent_ = source_.ascent_;
        strike.descent_ = source_.descent_;
        strike.capHeight_ = source_.capHeight_;
        strike.xHeight_ = source_.xHeight_;
        for (const StrikeGlyph &glyph : glyphs_) {
            strike.glyphMap_.emplace(glyph.codepoint_, strike.glyphs_.size());
            strike.glyphs_.push_back(
                {glyph.codepoint_,
                 glyph.width_,
                 glyph.height_,
                 glyph.offsetX_,
                 glyph.offsetY_ + glyph.height_,
                 glyph.advance_,
                 static_cast<std::uint32_t>(strike.coverage_.size())}
            );
            for (std::uint8_t bit : glyph.bits_) {
                strike.coverage_.push_back(bit != 0 ? 255 : 0);
            }
        }
        return strike;
    }
};

inline void loadStrikeSet(StrikeSet &set, const std::filesystem::path &path) {
    set.path_ = path;
    set.source_ = BdfSource{};
    set.loadError_ = loadBdfSource(path, set.source_);
    if (!set.loadError_.empty()) {
        set.source_.glyphs_.clear();
    }
    set.resetWorking();
}

// The strike files an `.irfont` family lists, resolved beside it, or why the
// manifest cannot be read.
inline std::string
familyStrikePaths(const std::filesystem::path &manifest, std::vector<std::filesystem::path> &out) {
    std::string text;
    if (!detail::readFile(manifest, text)) {
        return "cannot read " + manifest.string();
    }
    const auto json = IRAsset::parseJson(text);
    const IRAsset::JsonValue *strikes = json ? json->find("strikes") : nullptr;
    if (strikes == nullptr || strikes->asArray() == nullptr) {
        return manifest.filename().string() + ": no strikes array";
    }
    for (const IRAsset::JsonValue &entry : *strikes->asArray()) {
        const IRAsset::JsonValue *file = entry.find("file");
        if (file == nullptr || file->asString() == nullptr) {
            return manifest.filename().string() + ": a strike has no file";
        }
        out.push_back(manifest.parent_path() / *file->asString());
    }
    return {};
}

// "<PREFIX> <last _-separated word of the stem>", uppercased for the lattice font.
inline std::string strikeLabel(const std::string &prefix, const std::filesystem::path &path) {
    const std::string stem = path.stem().string();
    const std::size_t underscore = stem.rfind('_');
    std::string label =
        prefix + " " + (underscore == std::string::npos ? stem : stem.substr(underscore + 1));
    for (char &c : label) {
        c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    return label;
}

inline std::string codepointText(char32_t codepoint) {
    std::string text = detail::codepointName(codepoint);
    if (codepoint > U' ' && codepoint < 127) {
        text += " " + std::string(1, static_cast<char>(codepoint));
    }
    return text;
}

struct Editor {
    static constexpr int kLargeSlot = 0;
    static constexpr int kSmallSlot = 1;
    // The picker lists LARGE, SMALL, then strikes_ in order from this index.
    static constexpr int kFirstStrikeSlot = 2;

    std::array<GlyphSet, 2> sets_;
    std::array<bool, 2> custom_{false, false};
    std::vector<StrikeSet> strikes_;
    int active_ = kLargeSlot;
    char selected_ = 'A';
    char32_t selectedCodepoint_ = U'A';
    std::vector<char> canonical_ = canonicalCharacters();
    std::string status_;

    bool strikeActive() const {
        return active_ >= kFirstStrikeSlot;
    }

    // The active lattice set; LARGE while a strike is active.
    GlyphSet &activeSet() {
        return sets_[strikeActive() ? kLargeSlot : active_];
    }
    const GlyphSet &activeSet() const {
        return sets_[strikeActive() ? kLargeSlot : active_];
    }

    StrikeSet &activeStrike() {
        return strikes_[static_cast<std::size_t>(active_ - kFirstStrikeSlot)];
    }
    const StrikeSet &activeStrike() const {
        return strikes_[static_cast<std::size_t>(active_ - kFirstStrikeSlot)];
    }

    int selectedStrikeGlyph() const {
        return strikeActive() ? activeStrike().find(selectedCodepoint_) : -1;
    }

    std::vector<std::string> pickerLabels() const {
        std::vector<std::string> labels{"LARGE", "SMALL"};
        for (const StrikeSet &strike : strikes_) {
            labels.push_back(strike.label_);
        }
        return labels;
    }

    // Opens a `.bdf` strike, or every strike of an `.irfont` family, after
    // the strikes already open; returns the picker slot of the first one, or
    // -1 with the refusal in status_.
    int openStrikes(const std::filesystem::path &path, const std::string &labelPrefix) {
        std::vector<std::filesystem::path> files;
        if (path.extension() == ".irfont") {
            const std::string error = familyStrikePaths(path, files);
            if (!error.empty()) {
                status_ = "CANNOT OPEN: " + error;
                return -1;
            }
        } else {
            files.push_back(path);
        }
        const int first = kFirstStrikeSlot + static_cast<int>(strikes_.size());
        for (const std::filesystem::path &file : files) {
            StrikeSet strike;
            strike.label_ = strikeLabel(labelPrefix, file);
            loadStrikeSet(strike, file);
            strikes_.push_back(std::move(strike));
        }
        return first;
    }

    // Selects picker slot `slot`, keeping the selected character where the
    // new set has it.
    void select(int slot) {
        active_ = IRMath::clamp(slot, 0, kFirstStrikeSlot + static_cast<int>(strikes_.size()) - 1);
        if (strikeActive() && activeStrike().find(selectedCodepoint_) < 0 &&
            !activeStrike().glyphs_.empty()) {
            selectedCodepoint_ = activeStrike().glyphs_.front().codepoint_;
        }
    }

    int selectedGlyph() const {
        return activeSet().source_.glyphFor(selected_);
    }

    std::vector<TableCell> tableCells() const {
        std::vector<TableCell> cells;
        const GlyphSet &set = activeSet();
        for (char c : canonical_) {
            cells.push_back({c, set.source_.glyphFor(c), set.state(c)});
        }
        return cells;
    }

    // Opens `path` into the slot its glyph-set prefix selects and makes it
    // active. A header that fails to parse still occupies the active slot so
    // its error is shown.
    void openHeader(const std::filesystem::path &path, bool custom) {
        GlyphSet set;
        loadGlyphSet(set, path);
        const int slot = set.loaded() && set.source_.ruleSet() == IRRender::TextSize::SMALL
                             ? kSmallSlot
                             : (set.loaded() ? kLargeSlot : active_);
        sets_[slot] = std::move(set);
        custom_[slot] = custom;
        active_ = slot;
        status_ = sets_[slot].loaded() ? "OPENED " + path.filename().string()
                                       : "CANNOT OPEN: " + sets_[slot].loadError_;
    }

    // Flips one source bit of the selected glyph; false when it has no
    // editable literal or (col, row) is outside the cell.
    bool toggle(int col, int row) {
        GlyphSet &set = activeSet();
        const int glyph = selectedGlyph();
        if (glyph < 0 || !set.source_.glyphs_[glyph].malformed_.empty() || col < 0 || row < 0 ||
            col >= set.source_.width_ || row >= set.source_.height_) {
            return false;
        }
        set.working_[glyph][row] ^= static_cast<std::uint8_t>(1u << (set.source_.width_ - 1 - col));
        return true;
    }

    std::vector<IRRender::GlyphTexelFinding> selectedFindings() const {
        const GlyphSet &set = activeSet();
        const int glyph = selectedGlyph();
        if (glyph < 0 || !set.source_.glyphs_[glyph].malformed_.empty()) {
            return {};
        }
        return IRRender::glyphTexelFindings(set.source_.ruleSet(), set.bitmap(glyph));
    }

    // Other table characters whose literal holds the same non-empty bitmap
    // as `c`'s.
    std::vector<char> duplicatesOf(char c) const {
        const GlyphSet &set = activeSet();
        const int glyph = set.source_.glyphFor(c);
        std::vector<char> others;
        if (glyph < 0 || set.state(c) != GlyphState::OK) {
            return others;
        }
        for (char other : canonical_) {
            const int otherGlyph = set.source_.glyphFor(other);
            if (other == c || otherGlyph < 0 || set.state(other) != GlyphState::OK) {
                continue;
            }
            const IRRender::GlyphBitmap pair[] = {set.bitmap(glyph), set.bitmap(otherGlyph)};
            if (!IRRender::duplicateBitmapPairs(pair).empty()) {
                others.push_back(other);
            }
        }
        return others;
    }

    bool selectedHasFindings() const {
        return !selectedFindings().empty() || !duplicatesOf(selected_).empty();
    }

    // Saves the selected glyph into its header; false with the refusal in
    // status_ otherwise.
    bool saveSelected() {
        if (strikeActive()) {
            StrikeSet &strike = activeStrike();
            const std::string error = strike.save(selectedStrikeGlyph());
            status_ = error.empty() ? "SAVED " + codepointText(selectedCodepoint_) + " TO " +
                                          strike.path_.filename().string()
                                    : "SAVE REFUSED: " + error;
            return error.empty();
        }
        GlyphSet &set = activeSet();
        const int glyph = selectedGlyph();
        if (!set.loaded()) {
            status_ = "SAVE REFUSED: " + set.loadError_;
            return false;
        }
        const std::vector<std::uint8_t> rows =
            glyph >= 0 ? set.working_[glyph] : std::vector<std::uint8_t>{};
        const std::string error = saveGlyph(set.source_, glyph, rows);
        if (!error.empty()) {
            status_ = "SAVE REFUSED: " + error;
            return false;
        }
        status_ =
            "SAVED " + characterName(selected_) + " TO " + set.source_.path_.filename().string();
        return true;
    }

    void revertSelected() {
        if (strikeActive()) {
            activeStrike().revert(selectedStrikeGlyph());
            select(active_);
            return;
        }
        GlyphSet &set = activeSet();
        const int glyph = selectedGlyph();
        if (glyph >= 0) {
            set.working_[glyph] = set.source_.glyphs_[glyph].rows_;
        }
    }
};

} // namespace FontMaker

#endif /* FONT_MAKER_FONT_EDITOR_H */
