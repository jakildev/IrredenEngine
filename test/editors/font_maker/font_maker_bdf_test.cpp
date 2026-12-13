#include <gtest/gtest.h>

#include <font_maker/bdf_source.hpp>
#include <font_maker/font_editor.hpp>
#include <irreden/render/font_data.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using FontMaker::BdfGlyph;
using FontMaker::BdfSource;

const fs::path kFontRoot = IR_TEST_FONT_DATA_DIR;

std::string readAll(const fs::path &path) {
    std::string text;
    FontMaker::detail::readFile(path, text);
    return text;
}

void writeAll(const fs::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}

const char *const kStrikes[] = {
    "irreden_mono_6x11.bdf",
    "irreden_mono_6x12.bdf",
    "irreden_mono_8x16.bdf",
    "irreden_mono_10x16b.bdf",
    "irreden_mono_10x20.bdf",
    "irreden_mono_12x24.bdf",
    "irreden_mono_18x36.bdf",
    "irreden_mono_24x48.bdf",
};

class FontMakerBdf : public testing::Test {
  protected:
    void SetUp() override {
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        m_dir = fs::temp_directory_path() / (std::string("font_maker_bdf_") + info->name());
        fs::remove_all(m_dir);
        fs::create_directories(m_dir);
    }

    void TearDown() override {
        std::error_code error;
        fs::remove_all(m_dir, error);
    }

    fs::path copyStrike(const char *file) {
        const fs::path target = m_dir / file;
        fs::copy_file(kFontRoot / file, target);
        return target;
    }

    fs::path m_dir;
};

const BdfGlyph &glyphOf(const BdfSource &source, char32_t codepoint) {
    const int index = source.find(codepoint);
    EXPECT_GE(index, 0);
    return source.glyphs_[static_cast<std::size_t>(index)];
}

// Flips the top-left and bottom-right bitmap pixels.
std::vector<std::uint8_t> edited(const BdfGlyph &glyph) {
    std::vector<std::uint8_t> bits = glyph.bits_;
    bits.front() ^= 1u;
    bits.back() ^= 1u;
    return bits;
}

TEST_F(FontMakerBdf, LoadsEveryCommittedStrike) {
    for (const char *file : kStrikes) {
        BdfSource source;
        ASSERT_EQ(FontMaker::loadBdfSource(copyStrike(file), source), "") << file;
        EXPECT_EQ(source.glyphs_.size(), 106u) << file;
        for (const BdfGlyph &glyph : source.glyphs_) {
            EXPECT_EQ(glyph.malformed_, "") << file;
            EXPECT_EQ(static_cast<int>(glyph.rowOffsets_.size()), glyph.height_) << file;
        }
    }
}

TEST_F(FontMakerBdf, SaveTouchesOnlyThatGlyph) {
    for (const char *file : {"irreden_mono_6x12.bdf", "irreden_mono_24x48.bdf"}) {
        const fs::path path = copyStrike(file);
        const std::string original = readAll(path);
        BdfSource source;
        ASSERT_EQ(FontMaker::loadBdfSource(path, source), "") << file;
        const BdfGlyph glyph = glyphOf(source, U'A');
        ASSERT_EQ(FontMaker::saveBdfGlyph(source, U'A', edited(glyph)), "") << file;

        const std::string saved = readAll(path);
        ASSERT_EQ(saved.size(), original.size()) << file;
        const std::size_t rowsBegin = glyph.rowOffsets_.front();
        const std::size_t rowsEnd = glyph.rowOffsets_.back() + glyph.rowDigits();
        int changed = 0;
        for (std::size_t i = 0; i < saved.size(); ++i) {
            if (saved[i] != original[i]) {
                ++changed;
                EXPECT_TRUE(i >= rowsBegin && i < rowsEnd) << file << " byte " << i;
                EXPECT_GE(FontMaker::detail::hexValue(saved[i]), 0) << file << " byte " << i;
            }
        }
        EXPECT_EQ(changed, 2) << file << ": one hex digit per flipped pixel";
        EXPECT_EQ(source.text_, saved);
    }
}

TEST_F(FontMakerBdf, SavedFileReloads) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    BdfSource source;
    ASSERT_EQ(FontMaker::loadBdfSource(path, source), "");
    const std::vector<std::uint8_t> bits = edited(glyphOf(source, U'A'));
    const std::vector<std::uint8_t> untouched = glyphOf(source, U'B').bits_;
    ASSERT_EQ(FontMaker::saveBdfGlyph(source, U'A', bits), "");

    const auto strike = IRRender::loadBdf(path);
    ASSERT_TRUE(strike.has_value()) << strike.error();
    const auto coverage = [&](char32_t codepoint) {
        std::vector<std::uint8_t> out;
        for (std::uint8_t value : strike->bitmap(*strike->glyph(codepoint))) {
            out.push_back(value != 0 ? 1 : 0);
        }
        return out;
    };
    EXPECT_EQ(coverage(U'A'), bits);
    EXPECT_EQ(coverage(U'B'), untouched);

    BdfSource reopened;
    ASSERT_EQ(FontMaker::loadBdfSource(path, reopened), "");
    EXPECT_EQ(glyphOf(reopened, U'A').bits_, bits);
}

TEST_F(FontMakerBdf, AddGlyphAppendsBlock) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    const std::string original = readAll(path);
    BdfSource source;
    ASSERT_EQ(FontMaker::loadBdfSource(path, source), "");
    const std::size_t charsBefore = source.glyphs_.size();
    const std::size_t endFont = source.endFont_;
    std::vector<std::uint8_t> bits(glyphOf(source, U'A').bits_.size(), 0);
    bits[13] = 1;
    ASSERT_EQ(FontMaker::saveBdfGlyph(source, 0xE9, bits), "");

    const std::string saved = readAll(path);
    EXPECT_NE(saved.find("CHARS " + std::to_string(charsBefore + 1) + "\n"), std::string::npos);
    EXPECT_EQ(saved.find("CHARS " + std::to_string(charsBefore) + "\n"), std::string::npos);
    EXPECT_EQ(source.glyphs_.size(), charsBefore + 1);
    EXPECT_TRUE(saved.ends_with("ENDCHAR\nENDFONT\n"));
    EXPECT_EQ(saved.substr(saved.size() - (original.size() - endFont)), original.substr(endFont))
        << "the block goes before ENDFONT and nothing after it moves";

    const auto strike = IRRender::loadBdf(path);
    ASSERT_TRUE(strike.has_value()) << strike.error();
    EXPECT_EQ(strike->glyphs_.size(), charsBefore + 1);
    const IRRender::FontGlyph *added = strike->glyph(0xE9);
    ASSERT_NE(added, nullptr);
    const IRRender::FontGlyph *model = strike->glyph(U' ');
    EXPECT_EQ(added->advance_, model->advance_);
    EXPECT_EQ(added->bearingY_, model->bearingY_);
    EXPECT_NE(strike->bitmap(*added)[13], 0);
    EXPECT_EQ(glyphOf(source, 0xE9).bits_, bits);
}

TEST_F(FontMakerBdf, RefusesAFileChangedOnDisk) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    BdfSource source;
    ASSERT_EQ(FontMaker::loadBdfSource(path, source), "");
    std::string changed = readAll(path);
    changed.insert(changed.find("STARTPROPERTIES"), "COMMENT edited elsewhere\n");
    writeAll(path, changed);

    EXPECT_NE(FontMaker::saveBdfGlyph(source, U'A', edited(glyphOf(source, U'A'))), "");
    EXPECT_NE(FontMaker::saveBdfGlyph(source, 0xE9, glyphOf(source, U'A').bits_), "");
    EXPECT_EQ(readAll(path), changed);
    EXPECT_FALSE(fs::exists(fs::path(path.string() + FontMaker::kSaveSuffix)));
}

TEST_F(FontMakerBdf, RefusesAMalformedBlock) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    std::string text = readAll(path);
    const std::size_t bitmapB = text.find("BITMAP\n", text.find("STARTCHAR U+0042"));
    ASSERT_NE(bitmapB, std::string::npos);
    text.erase(bitmapB + 7, 3);
    writeAll(path, text);

    BdfSource refused;
    EXPECT_NE(FontMaker::loadBdfSource(path, refused), "") << "the engine loader refuses it";

    BdfSource source;
    source.path_ = path;
    ASSERT_EQ(FontMaker::parseBdfSource(text, source), "");
    const BdfGlyph &b = glyphOf(source, U'B');
    EXPECT_NE(b.malformed_, "");
    EXPECT_NE(FontMaker::saveBdfGlyph(source, U'B', b.bits_), "");
    const std::vector<std::uint8_t> wrongSize(5, 1);
    EXPECT_NE(FontMaker::saveBdfGlyph(source, U'A', wrongSize), "");
    EXPECT_EQ(readAll(path), text);
}

TEST_F(FontMakerBdf, KeepsLowercaseHexAndCrlf) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    std::string text;
    for (char c : readAll(path)) {
        if (c == '\n') {
            text += "\r\n";
        } else {
            text += c;
        }
    }
    BdfSource probe;
    ASSERT_EQ(FontMaker::parseBdfSource(text, probe), "");
    for (const BdfGlyph &glyph : probe.glyphs_) {
        for (std::size_t row : glyph.rowOffsets_) {
            for (int digit = 0; digit < glyph.rowDigits(); ++digit) {
                char &c = text[row + static_cast<std::size_t>(digit)];
                c = static_cast<char>(c >= 'A' && c <= 'F' ? c - 'A' + 'a' : c);
            }
        }
    }
    writeAll(path, text);

    BdfSource source;
    ASSERT_EQ(FontMaker::loadBdfSource(path, source), "");
    EXPECT_EQ(source.newline_, "\r\n");
    std::vector<std::uint8_t> bits = glyphOf(source, U'0').bits_;
    std::fill(bits.begin(), bits.end(), 1);
    ASSERT_EQ(FontMaker::saveBdfGlyph(source, U'0', bits), "");
    ASSERT_EQ(FontMaker::saveBdfGlyph(source, 0xE9, bits), "");

    const std::string saved = readAll(path);
    EXPECT_NE(saved.find("\r\nfc\r\n"), std::string::npos) << "edited rows stay lowercase";
    EXPECT_EQ(saved.find("\r\nFC\r\n"), std::string::npos);
    for (std::size_t at = saved.find('\n'); at != std::string::npos;
         at = saved.find('\n', at + 1)) {
        ASSERT_EQ(saved[at - 1], '\r') << "a bare LF at byte " << at;
    }
    EXPECT_TRUE(IRRender::loadBdf(path).has_value());
}

TEST_F(FontMakerBdf, FindingsFlagBlankDuplicateAndOutsideCell) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    std::string text = readAll(path);
    const std::size_t blockA = text.find("STARTCHAR U+0041");
    const std::size_t bbx = text.find("BBX 6 12 0 -3", blockA);
    text.replace(bbx, 13, "BBX 8 12 0 -3");
    const std::size_t firstRow = text.find("BITMAP\n", blockA) + 7;
    text.replace(firstRow, 2, "01");
    writeAll(path, text);

    FontMaker::StrikeSet strike;
    FontMaker::loadStrikeSet(strike, path);
    ASSERT_TRUE(strike.loaded()) << strike.loadError_;
    const int a = strike.find(U'A');
    const int b = strike.find(U'B');
    const int c = strike.find(U'C');
    const int space = strike.find(U' ');

    const std::vector<IRMath::ivec2> outside = strike.outsideCell(a);
    ASSERT_EQ(outside.size(), 1u);
    EXPECT_EQ(outside[0], IRMath::ivec2(7, 0));
    EXPECT_TRUE(strike.outsideCell(b).empty());

    EXPECT_FALSE(strike.blank(space)) << "Space is empty by design";
    std::fill(strike.glyphs_[c].bits_.begin(), strike.glyphs_[c].bits_.end(), 0);
    EXPECT_TRUE(strike.blank(c));
    EXPECT_EQ(strike.state(c), FontMaker::GlyphState::EMPTY);

    EXPECT_TRUE(strike.duplicatesOf(b).empty());
    const int d = strike.find(U'D');
    strike.glyphs_[d].bits_ = strike.glyphs_[b].bits_;
    EXPECT_EQ(strike.duplicatesOf(b), std::vector<char32_t>{U'D'});
    EXPECT_TRUE(strike.hasFindings(d));
}

TEST_F(FontMakerBdf, WorkingStrikeMatchesTheEngineLoader) {
    const fs::path path = copyStrike("irreden_mono_6x12.bdf");
    FontMaker::StrikeSet strike;
    FontMaker::loadStrikeSet(strike, path);
    ASSERT_TRUE(strike.loaded()) << strike.loadError_;
    const auto loaded = IRRender::loadBdf(path);
    ASSERT_TRUE(loaded.has_value());
    const IRRender::FontStrike working = strike.workingStrike();
    EXPECT_EQ(working.ascent_, loaded->ascent_);
    EXPECT_EQ(working.descent_, loaded->descent_);
    ASSERT_EQ(working.glyphs_.size(), loaded->glyphs_.size());
    for (const IRRender::FontGlyph &expected : loaded->glyphs_) {
        const IRRender::FontGlyph *glyph = working.glyph(expected.codepoint_);
        ASSERT_NE(glyph, nullptr);
        EXPECT_EQ(glyph->bearingX_, expected.bearingX_);
        EXPECT_EQ(glyph->bearingY_, expected.bearingY_);
        EXPECT_EQ(glyph->advance_, expected.advance_);
        const auto a = working.bitmap(*glyph);
        const auto b = loaded->bitmap(expected);
        EXPECT_TRUE(std::equal(a.begin(), a.end(), b.begin(), b.end()));
    }

    const int index = strike.find(U'A');
    const std::uint64_t revision = strike.revision_;
    ASSERT_TRUE(strike.toggle(index, IRMath::ivec2(0, 0)));
    EXPECT_GT(strike.revision_, revision);
    EXPECT_TRUE(strike.dirty(index));
    EXPECT_FALSE(strike.toggle(index, IRMath::ivec2(6, 0))) << "outside the bitmap";
    strike.revert(index);
    EXPECT_FALSE(strike.dirty(index));
}

} // namespace
