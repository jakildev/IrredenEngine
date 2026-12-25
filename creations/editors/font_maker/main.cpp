#include <irreden/ir_engine.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/common/command_suite_capture.hpp>
#include <irreden/render/commands/command_gui_zoom.hpp>

#include "font_editor.hpp"
#include "systems/system_font_maker.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <list>
#include <span>
#include <string>
#include <vector>
namespace {

namespace fs = std::filesystem;
namespace Presentation = IRPrefab::Presentation;
using FontMaker::Editor;
using FontMaker::GlyphState;
using IRVideo::GuiInputEvent;

FontMaker::App g_app;
constexpr Presentation::Options kPresentationOptions{
    .escape_ = Presentation::EscapeKey::CLOSE,
    .widgets_ = Presentation::WidgetOwner::CREATION,
};

// Scripted sessions selected by --font-maker-test. Each drives the editor
// through injected clicks and direct model mutations and asserts what the
// editor drew and reports.
enum class Session { NONE, TABLE, EDIT, SAMPLE, BDF_TABLE, BDF_EDIT };
Session g_session = Session::NONE;
int g_setupShot = -1;
std::uint64_t g_previewBaseline = 0;
IRPrefab::GuiTest::LatchState g_latch;

constexpr const char *kSampleText = "HELLO, WORLD 2468?";
// One Space, so a toggled Space pixel changes exactly one preview pixel.
constexpr const char *kOneSpaceText = "HELLO WORLD";
constexpr int kToggleCol = 2;
constexpr int kToggleRow = 5;
// The strike the BDF sessions edit: 106 glyphs, every one in a full-cell BBX.
constexpr const char *kTestStrikeLabel = "MONO 6X12";
constexpr int kTestStrikeGlyphs = 106;
// LATIN SMALL LETTER E WITH ACUTE, which the strike lacks.
constexpr const char *kAddedText = "\xC3\xA9";
constexpr char32_t kAddedCodepoint = 0xE9;

GuiInputEvent g_selectEvents[] = {
    {1, GuiInputEvent::Type::MOVE, {}, {}, IRInput::kNullButton},
    {2, GuiInputEvent::Type::PRESS, {}, {}, IRInput::kMouseButtonLeft},
    {3, GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kMouseButtonLeft},
};
GuiInputEvent g_toggleEvents[] = {
    {1, GuiInputEvent::Type::MOVE, {}, {}, IRInput::kNullButton},
    {2, GuiInputEvent::Type::PRESS, {}, {}, IRInput::kMouseButtonLeft},
    {3, GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kMouseButtonLeft},
};
GuiInputEvent g_addEvents[] = {
    {1, GuiInputEvent::Type::MOVE, {}, {}, IRInput::kNullButton},
    {2, GuiInputEvent::Type::PRESS, {}, {}, IRInput::kMouseButtonLeft},
    {3, GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kMouseButtonLeft},
};

void aimClick(GuiInputEvent (&events)[3], IRMath::ivec2 texel) {
    const IRMath::ivec2 px =
        IRRender::guiTrixelToScreenPx(IRMath::vec2(texel) + IRMath::vec2(0.5f));
    for (GuiInputEvent &event : events) {
        event.screenPx_ = px;
    }
}

constexpr IRVideo::GuiTestShot shot(const char *label) {
    return {{1.0f, IRMath::vec2(0.0f), 0.0f, label}, nullptr, 0};
}

constexpr IRVideo::GuiTestShot kIdleShots[] = {shot("font_maker_idle")};

constexpr IRVideo::GuiTestShot kTableShots[] = {
    shot("table_large"),
    shot("table_small"),
    shot("table_missing_fixture"),
};

const IRVideo::GuiTestShot kEditShots[] = {
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "edit_select_space"}, g_selectEvents, 3},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "edit_toggle_texel"}, g_toggleEvents, 3},
    shot("edit_grid_parity"),
    shot("edit_wrong_parity"),
    shot("edit_duplicate"),
};

constexpr IRVideo::GuiTestShot kSampleShots[] = {
    shot("sample_screen_scale1"),
    shot("sample_screen_scale2"),
    shot("sample_pixelated_scale1"),
    shot("sample_pixelated_scale2"),
    shot("sample_bdf_scale1"),
};

const IRVideo::GuiTestShot kBdfTableShots[] = {
    shot("bdf_table_6x12"),
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "bdf_table_add_glyph"}, g_addEvents, 3},
};

const IRVideo::GuiTestShot kBdfEditShots[] = {
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "bdf_select_space"}, g_selectEvents, 3},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "bdf_toggle_pixel"}, g_toggleEvents, 3},
    shot("bdf_duplicate"),
    shot("bdf_blank"),
};

std::span<const IRVideo::GuiTestShot> sessionShots() {
    switch (g_session) {
    case Session::TABLE:
        return kTableShots;
    case Session::EDIT:
        return kEditShots;
    case Session::SAMPLE:
        return kSampleShots;
    case Session::BDF_TABLE:
        return kBdfTableShots;
    case Session::BDF_EDIT:
        return kBdfEditShots;
    case Session::NONE:
        break;
    }
    return kIdleShots;
}

// --- Predicates ------------------------------------------------------------

bool uniqueGlyphCells(const void *, std::string &actual) {
    const std::vector<FontMaker::TableCell> cells = g_app.editor_.tableCells();
    std::vector<char> seen;
    for (const FontMaker::TableCell &cell : cells) {
        if (std::find(seen.begin(), seen.end(), cell.char_) == seen.end()) {
            seen.push_back(cell.char_);
        }
    }
    const int lowercase = static_cast<int>(std::count_if(seen.begin(), seen.end(), [](char c) {
        return c >= 'a' && c <= 'z';
    }));
    actual = "unique_glyph_cells=" + std::to_string(seen.size()) +
             " cells=" + std::to_string(cells.size()) + " lowercase=" + std::to_string(lowercase);
    return seen.size() == 63 && cells.size() == 63 && lowercase == 0;
}

struct CellExpect {
    char char_;
    GlyphState state_;
};

bool cellState(const void *context, std::string &actual) {
    const auto &expect = *static_cast<const CellExpect *>(context);
    const std::vector<FontMaker::TableCell> cells = g_app.editor_.tableCells();
    const int index = FontMaker::tableIndexOf(g_app.editor_, expect.char_);
    const GlyphState state = index >= 0 ? cells[index].state_ : GlyphState::MISSING;
    actual = "cell=" + std::to_string(index) + " char=" + FontMaker::characterName(expect.char_) +
             " state=" + FontMaker::glyphStateName(state);
    return index >= 0 && state == expect.state_;
}

bool missingCellCount(const void *context, std::string &actual) {
    const int expected = *static_cast<const int *>(context);
    int missing = 0;
    std::string which;
    for (const FontMaker::TableCell &cell : g_app.editor_.tableCells()) {
        if (cell.state_ == GlyphState::MISSING) {
            ++missing;
            which += FontMaker::characterName(cell.char_);
        }
    }
    actual = "missing_cells=" + std::to_string(missing) + " chars=" + (which.empty() ? "-" : which);
    return missing == expected;
}

bool selectedIsSpace(const void *, std::string &actual) {
    actual = "selected=" + FontMaker::characterName(g_app.editor_.selected_);
    return g_app.editor_.selected_ == ' ';
}

// Every bit that differs between the working and loaded bitmaps across the
// active set, as "<literal>@col,row".
std::vector<std::string> changedBits() {
    const FontMaker::GlyphSet &set = g_app.editor_.activeSet();
    std::vector<std::string> changed;
    for (std::size_t glyph = 0; glyph < set.working_.size(); ++glyph) {
        for (int row = 0; row < set.source_.height_; ++row) {
            const std::uint8_t diff =
                set.working_[glyph][row] ^ set.source_.glyphs_[glyph].rows_[row];
            for (int col = 0; col < set.source_.width_; ++col) {
                if (IRRender::glyphRowPixel(diff, set.source_.width_, col)) {
                    changed.push_back(
                        set.source_.glyphs_[glyph].name_ + "@" + std::to_string(col) + "," +
                        std::to_string(row)
                    );
                }
            }
        }
    }
    return changed;
}

bool oneSourceBitChanged(const void *, std::string &actual) {
    const std::vector<std::string> changed = changedBits();
    actual = "changed_bits=" + std::to_string(changed.size());
    for (const std::string &bit : changed) {
        actual += " " + bit;
    }
    const std::string expected =
        "Space@" + std::to_string(kToggleCol) + "," + std::to_string(kToggleRow);
    return changed.size() == 1 && changed[0] == expected;
}

bool previewChanged(const void *, std::string &actual) {
    const std::uint64_t now = FontMaker::sampleStats(g_app.frame_.sample_).largeHash_;
    actual = "baseline=" + std::to_string(g_previewBaseline) + " now=" + std::to_string(now);
    return g_previewBaseline != 0 && now != g_previewBaseline;
}

struct FindingExpect {
    IRRender::GlyphRule rule_;
    int col_;
    int row_;
    bool exclusive_;
};

bool gridFinding(const void *context, std::string &actual) {
    const auto &expect = *static_cast<const FindingExpect *>(context);
    const std::vector<IRRender::GlyphTexelFinding> &findings = g_app.frame_.findings_;
    bool found = false;
    actual = "findings=" + std::to_string(findings.size());
    for (const IRRender::GlyphTexelFinding &finding : findings) {
        actual += std::string(" ") + IRRender::glyphRuleName(finding.rule_) + "@" +
                  std::to_string(finding.col_) + "," + std::to_string(finding.row_);
        found = found || (finding.rule_ == expect.rule_ && finding.col_ == expect.col_ &&
                          finding.row_ == expect.row_);
    }
    const IRMath::ivec2 aim = FontMaker::gridAimTexel(g_app.layout_, expect.col_, expect.row_);
    const IRMath::Color drawn =
        g_app.frame_.grid_.colors_.empty()
            ? IRMath::Color{0, 0, 0, 0}
            : g_app.frame_.grid_.colors_[static_cast<std::size_t>(
                  (aim.y - g_app.frame_.grid_.origin_.y) * g_app.frame_.grid_.size_.x + aim.x -
                  g_app.frame_.grid_.origin_.x
              )];
    const bool flaggedOnGrid = drawn.toPackedRGBA() == FontMaker::kFlagColor.toPackedRGBA();
    actual += flaggedOnGrid ? " grid=flagged" : " grid=unflagged";
    return found && flaggedOnGrid && (!expect.exclusive_ || findings.size() == 1);
}

// Reads the drawn edit grid back: every source texel's footprint must widen
// from a one-texel apex column on the left when (col + row) is even and on
// the right when odd, the lattice orientation the GUI canvas displays.
bool gridParity(const void *, std::string &actual) {
    const FontMaker::LatticeImage &grid = g_app.frame_.grid_;
    const FontMaker::GlyphSet &set = g_app.editor_.activeSet();
    const int width = set.source_.width_;
    int checked = 0;
    int wrong = 0;
    for (int owner = 0; owner < width * set.source_.height_; ++owner) {
        int minX = grid.size_.x;
        int maxX = -1;
        std::vector<int> columnCount(static_cast<std::size_t>(grid.size_.x), 0);
        for (int y = 0; y < grid.size_.y; ++y) {
            for (int x = 0; x < grid.size_.x; ++x) {
                if (grid.owners_[static_cast<std::size_t>(y * grid.size_.x + x)] == owner) {
                    ++columnCount[static_cast<std::size_t>(x)];
                    minX = IRMath::min(minX, x);
                    maxX = IRMath::max(maxX, x);
                }
            }
        }
        if (maxX < 0) {
            continue;
        }
        ++checked;
        const bool apexLeft = columnCount[static_cast<std::size_t>(minX)] == 1 &&
                              columnCount[static_cast<std::size_t>(maxX)] > 1;
        const bool apexRight = columnCount[static_cast<std::size_t>(maxX)] == 1 &&
                               columnCount[static_cast<std::size_t>(minX)] > 1;
        const bool expectLeft = (owner % width + owner / width) % 2 == 0;
        wrong += (expectLeft ? apexLeft : apexRight) ? 0 : 1;
    }
    actual = "texels=" + std::to_string(checked) + " wrong_orientation=" + std::to_string(wrong) +
             " scale=" + std::to_string(g_app.layout_.gridScale_);
    return checked == width * set.source_.height_ && wrong == 0 && g_app.layout_.gridScale_ > 1;
}

bool duplicateFinding(const void *, std::string &actual) {
    const std::vector<char> &duplicates = g_app.frame_.duplicates_;
    actual = "selected=" + FontMaker::characterName(g_app.editor_.selected_) + " duplicate_of=";
    for (char c : duplicates) {
        actual += FontMaker::characterName(c);
    }
    const int cell = FontMaker::tableIndexOf(g_app.editor_, 'A');
    const IRMath::ivec2 marker =
        FontMaker::tableCellOrigin(cell) + IRMath::ivec2(1, FontMaker::kTableCell.y - 3);
    const FontMaker::LatticeImage &table = g_app.frame_.table_;
    const IRMath::ivec2 local = marker - table.origin_;
    const bool cellFlagged =
        table.colors_[static_cast<std::size_t>(local.y * table.size_.x + local.x)].toPackedRGBA() ==
        FontMaker::kFlagColor.toPackedRGBA();
    actual += cellFlagged ? " cell=flagged" : " cell=unflagged";
    return g_app.editor_.selected_ == 'A' && duplicates.size() == 1 && duplicates[0] == 'B' &&
           cellFlagged;
}

struct DisplayExpect {
    int guiScale_;
    bool pixelated_;
};

bool samplePreview(const void *context, std::string &actual) {
    const auto &expect = *static_cast<const DisplayExpect *>(context);
    const FontMaker::SampleStats stats = FontMaker::sampleStats(g_app.frame_.sample_);
    const int scale = IRRender::getGuiScale();
    const bool pixelated = IRPrefab::GuiCanvas::isPixelated();
    actual = "large_lit=" + std::to_string(stats.largeLit_) +
             " small_lit=" + std::to_string(stats.smallLit_) +
             " gui_scale=" + std::to_string(scale) + " pixelated=" + std::to_string(pixelated) +
             " control=" + std::to_string(g_previewBaseline) +
             " edited=" + std::to_string(stats.largeHash_);
    return stats.largeLit_ > 0 && stats.smallLit_ > 0 && scale == expect.guiScale_ &&
           pixelated == expect.pixelated_ && g_previewBaseline != 0 &&
           stats.largeHash_ != g_previewBaseline;
}

// --- BDF strike predicates ----------------------------------------------------

int strikeSlot(const char *label) {
    const std::vector<std::string> labels = g_app.editor_.pickerLabels();
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (labels[i] == label) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string activeStrikeLabel() {
    return g_app.editor_.strikeActive() ? g_app.editor_.activeStrike().label_ : "-";
}

IRMath::Color drawnColor(const FontMaker::LatticeImage &image, IRMath::ivec2 texel) {
    if (!image.contains(texel)) {
        return IRMath::Color{0, 0, 0, 0};
    }
    const IRMath::ivec2 local = texel - image.origin_;
    return image.colors_[static_cast<std::size_t>(local.y * image.size_.x + local.x)];
}

bool sameColor(IRMath::Color a, IRMath::Color b) {
    return a.toPackedRGBA() == b.toPackedRGBA();
}

bool strikeCells(const void *context, std::string &actual) {
    const int expected = *static_cast<const int *>(context);
    const Editor &editor = g_app.editor_;
    const int count =
        editor.strikeActive() ? static_cast<int>(editor.activeStrike().glyphs_.size()) : -1;
    const int shown = IRPrefab::Widget::dropdownSelectedIndex(g_app.widgets_.picker_);
    actual = "strike=" + activeStrikeLabel() + " cells=" + std::to_string(count) +
             " picker=" + std::to_string(shown) + " active=" + std::to_string(editor.active_);
    return count == expected && shown == editor.active_;
}

bool latticeControlsHidden(const void *, std::string &actual) {
    const bool composite = IRPrefab::Widget::isVisible(g_app.widgets_.composite_);
    const bool add = IRPrefab::Widget::isVisible(g_app.widgets_.addGlyph_);
    const bool pixelated = IRPrefab::GuiCanvas::isPixelated();
    actual = "composite_visible=" + std::to_string(composite) +
             " add_visible=" + std::to_string(add) + " pixelated=" + std::to_string(pixelated);
    return !composite && add && !pixelated;
}

struct StrikeCellExpect {
    char32_t codepoint_;
    GlyphState state_;
    bool added_;
};

// The glyph's state and its table cell drawn where a click selects it.
bool strikeCellState(const void *context, std::string &actual) {
    const auto &expect = *static_cast<const StrikeCellExpect *>(context);
    const Editor &editor = g_app.editor_;
    if (!editor.strikeActive()) {
        actual = "no strike active";
        return false;
    }
    const FontMaker::StrikeSet &strike = editor.activeStrike();
    const int index = strike.find(expect.codepoint_);
    const GlyphState state = strike.state(index);
    const bool added = index >= 0 && strike.glyphs_[index].added_;
    const IRMath::ivec2 cell =
        FontMaker::strikeCellOrigin(g_app.layout_, index, g_app.tableScroll_) + IRMath::ivec2(1);
    const int drawn = g_app.frame_.table_.ownerAt(cell);
    actual = "char=" + FontMaker::codepointText(expect.codepoint_) +
             " index=" + std::to_string(index) + " state=" + FontMaker::glyphStateName(state) +
             " added=" + std::to_string(added) + " cell_owner=" + std::to_string(drawn);
    return index >= 0 && state == expect.state_ && added == expect.added_ && drawn == index;
}

bool selectedCodepoint(const void *context, std::string &actual) {
    const char32_t expected = *static_cast<const char32_t *>(context);
    actual = "selected=" + FontMaker::codepointText(g_app.editor_.selectedCodepoint_);
    return g_app.editor_.strikeActive() && g_app.editor_.selectedCodepoint_ == expected;
}

// Every working bit that differs from the strike file, as "U+XXXX@x,y" in
// cell pixels.
std::vector<std::string> changedStrikeBits() {
    const FontMaker::StrikeSet &strike = g_app.editor_.activeStrike();
    std::vector<std::string> changed;
    for (int i = 0; i < static_cast<int>(strike.glyphs_.size()); ++i) {
        const FontMaker::BdfGlyph *block = strike.sourceGlyph(i);
        const FontMaker::StrikeGlyph &glyph = strike.glyphs_[i];
        for (int row = 0; block != nullptr && row < glyph.height_; ++row) {
            for (int col = 0; col < glyph.width_; ++col) {
                const std::size_t bit = static_cast<std::size_t>(row * glyph.width_ + col);
                if (glyph.bits_[bit] != block->bits_[bit]) {
                    const IRMath::ivec2 cell = strike.cellPixel(glyph, col, row);
                    changed.push_back(
                        FontMaker::detail::codepointName(glyph.codepoint_) + "@" +
                        std::to_string(cell.x) + "," + std::to_string(cell.y)
                    );
                }
            }
        }
    }
    return changed;
}

bool oneStrikeBitChanged(const void *, std::string &actual) {
    if (!g_app.editor_.strikeActive()) {
        actual = "no strike active";
        return false;
    }
    const std::vector<std::string> changed = changedStrikeBits();
    actual = "changed_bits=" + std::to_string(changed.size());
    for (const std::string &bit : changed) {
        actual += " " + bit;
    }
    const IRMath::ivec2 aim =
        FontMaker::strikeGridAimTexel(g_app.layout_, IRMath::ivec2(kToggleCol, kToggleRow));
    const bool lit = sameColor(drawnColor(g_app.frame_.grid_, aim), FontMaker::kGlyphColor);
    actual += lit ? " grid=lit" : " grid=unlit";
    const std::string expected =
        "U+0020@" + std::to_string(kToggleCol) + "," + std::to_string(kToggleRow);
    return changed.size() == 1 && changed[0] == expected && lit;
}

// Pixels where the sample text drawn with the registered preview font
// differs from the same text drawn with the strike file as the engine loads
// it; -1 when either cannot be drawn.
int previewDiffPixels(std::string &detail) {
    const FontMaker::StrikeSet &strike = g_app.editor_.activeStrike();
    const IRRender::FontStrike *shown = IRPrefab::Text::strike(
        g_app.preview_.font_,
        strike.source_.pixelSize_,
        IRRender::FontWeight::REGULAR
    );
    const auto saved = IRRender::loadBdf(strike.path_);
    if (shown == nullptr || !saved) {
        detail = shown == nullptr ? "no preview font" : saved.error();
        return -1;
    }
    const std::string &text = IRPrefab::Widget::textInputValue(g_app.widgets_.sampleText_);
    const FontMaker::CoverageImage now = FontMaker::rasterStrikeRun(*shown, text);
    const FontMaker::CoverageImage before = FontMaker::rasterStrikeRun(*saved, text);
    if (now.size_ != before.size_) {
        detail = "run sizes differ";
        return -1;
    }
    int differing = 0;
    for (std::size_t i = 0; i < now.coverage_.size(); ++i) {
        differing += now.coverage_[i] != before.coverage_[i] ? 1 : 0;
    }
    return differing;
}

// The preview is current, drew native glyphs, and differs from the saved
// strike in exactly `expected` pixels (any positive number for -1).
bool strikePreview(const void *context, std::string &actual) {
    const int expected = *static_cast<const int *>(context);
    if (!g_app.editor_.strikeActive()) {
        actual = "no strike active";
        return false;
    }
    const FontMaker::StrikeSet &strike = g_app.editor_.activeStrike();
    const bool current = g_app.preview_.slot_ == g_app.editor_.active_ &&
                         g_app.preview_.revision_ == strike.revision_;
    std::string detail;
    const int differing = previewDiffPixels(detail);
    actual = "instances=" + std::to_string(g_app.frame_.previewInstances_) +
             " current=" + std::to_string(current) + " diff_pixels=" + std::to_string(differing) +
             " gui_scale=" + std::to_string(IRRender::getGuiScale()) +
             " pixelated=" + std::to_string(IRPrefab::GuiCanvas::isPixelated()) +
             (detail.empty() ? "" : " " + detail);
    const bool diffOk = expected < 0 ? differing > 0 : differing == expected;
    return g_app.frame_.previewInstances_ > 0 && current && diffOk &&
           !IRPrefab::GuiCanvas::isPixelated();
}

struct StrikeFindingExpect {
    char32_t selected_;
    char32_t duplicateOf_;
};

// The selected glyph's finding (a duplicate of `duplicateOf_`, or blank when
// that is 0) on the info line and as its table cell's finding bar.
bool strikeFinding(const void *context, std::string &actual) {
    const auto &expect = *static_cast<const StrikeFindingExpect *>(context);
    const FontMaker::Frame &frame = g_app.frame_;
    actual = "selected=" + FontMaker::codepointText(g_app.editor_.selectedCodepoint_) +
             " blank=" + std::to_string(frame.strikeBlank_) + " duplicate_of=";
    for (char32_t c : frame.strikeDuplicates_) {
        actual += FontMaker::codepointText(c) + ";";
    }
    if (!g_app.editor_.strikeActive()) {
        return false;
    }
    const int index = g_app.editor_.activeStrike().find(expect.selected_);
    const IRMath::ivec2 bar =
        FontMaker::strikeCellOrigin(g_app.layout_, index, g_app.tableScroll_) +
        IRMath::ivec2(1, g_app.layout_.strikeCell_.y - 3);
    const bool flagged = sameColor(drawnColor(frame.table_, bar), FontMaker::kFlagColor);
    actual += flagged ? " cell=flagged" : " cell=unflagged";
    const bool finding = expect.duplicateOf_ == 0
                             ? frame.strikeBlank_ && frame.strikeDuplicates_.empty()
                             : frame.strikeDuplicates_.size() == 1 &&
                                   frame.strikeDuplicates_[0] == expect.duplicateOf_ &&
                                   !frame.strikeBlank_;
    return g_app.editor_.selectedCodepoint_ == expect.selected_ && finding && flagged;
}

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::predicate;

constexpr CellExpect kSpaceEmpty{' ', GlyphState::EMPTY};
constexpr CellExpect kKMissing{'K', GlyphState::MISSING};
constexpr int kNoMissing = 0;
constexpr int kOneMissing = 1;
constexpr FindingExpect kLoneAtToggle{
    IRRender::GlyphRule::LONE_TRIANGLE, kToggleCol, kToggleRow, false
};
constexpr FindingExpect kStemNotch{IRRender::GlyphRule::WRONG_PARITY, 0, 1, true};
constexpr DisplayExpect kDisplay[] = {{1, false}, {2, false}, {1, true}, {2, true}};

const Assertion kTableShipped[] = {
    predicate(&uniqueGlyphCells, nullptr, "unique_glyph_cells"),
    predicate(&cellState, &kSpaceEmpty, "space_state"),
    predicate(&missingCellCount, &kNoMissing, "missing_cells"),
};
const Assertion kTableFixture[] = {
    predicate(&uniqueGlyphCells, nullptr, "unique_glyph_cells"),
    predicate(&cellState, &kKMissing, "removed_mapping_state"),
    predicate(&missingCellCount, &kOneMissing, "missing_cells"),
};
const Assertion kEditSelect[] = {predicate(&selectedIsSpace, nullptr, "selected_space")};
const Assertion kEditToggle[] = {
    predicate(&oneSourceBitChanged, nullptr, "one_source_bit"),
    predicate(&previewChanged, nullptr, "preview_changed"),
    predicate(&gridFinding, &kLoneAtToggle, "lone_triangle"),
};
const Assertion kEditParity[] = {predicate(&gridParity, nullptr, "grid_parity")};
const Assertion kEditWrongParity[] = {predicate(&gridFinding, &kStemNotch, "wrong_parity")};
const Assertion kEditDuplicate[] = {predicate(&duplicateFinding, nullptr, "duplicate_bitmap")};
const Assertion kSample[][1] = {
    {predicate(&samplePreview, &kDisplay[0], "sample_preview")},
    {predicate(&samplePreview, &kDisplay[1], "sample_preview")},
    {predicate(&samplePreview, &kDisplay[2], "sample_preview")},
    {predicate(&samplePreview, &kDisplay[3], "sample_preview")},
};

constexpr int kTestStrikeCells = kTestStrikeGlyphs;
constexpr int kAddedStrikeCells = kTestStrikeGlyphs + 1;
constexpr int kOnePreviewPixel = 1;
constexpr int kAnyPreviewPixels = -1;
constexpr StrikeCellExpect kStrikeSpaceEmpty{U' ', GlyphState::EMPTY, false};
constexpr StrikeCellExpect kStrikeAddedEmpty{kAddedCodepoint, GlyphState::EMPTY, true};
constexpr char32_t kSpaceCodepoint = U' ';
constexpr StrikeFindingExpect kStrikeDuplicate{U'A', U'B'};
constexpr StrikeFindingExpect kStrikeBlank{U'C', 0};

const Assertion kSampleBdf[] = {
    predicate(&strikePreview, &kAnyPreviewPixels, "bdf_sample_preview"),
};
const Assertion kBdfTable[] = {
    predicate(&strikeCells, &kTestStrikeCells, "strike_cells"),
    predicate(&strikeCellState, &kStrikeSpaceEmpty, "space_state"),
    predicate(&latticeControlsHidden, nullptr, "lattice_controls_hidden"),
};
const Assertion kBdfAdd[] = {
    predicate(&strikeCells, &kAddedStrikeCells, "strike_cells"),
    predicate(&strikeCellState, &kStrikeAddedEmpty, "added_state"),
    predicate(&selectedCodepoint, &kAddedCodepoint, "added_selected"),
};
const Assertion kBdfSelect[] = {
    predicate(&selectedCodepoint, &kSpaceCodepoint, "selected_space"),
};
const Assertion kBdfToggle[] = {
    predicate(&oneStrikeBitChanged, nullptr, "one_working_bit"),
    predicate(&strikePreview, &kOnePreviewPixel, "one_preview_pixel"),
};
const Assertion kBdfDuplicate[] = {
    predicate(&strikeFinding, &kStrikeDuplicate, "duplicate_bitmap"),
};
const Assertion kBdfBlank[] = {
    predicate(&strikeFinding, &kStrikeBlank, "blank_glyph"),
};

// --- Per-shot setup --------------------------------------------------------

fs::path shippedHeader(const char *file) {
    return fs::path(FONT_MAKER_SHIPPED_FONT_DIR) / file;
}

// A copy of the shipped LARGE header with the 'K' case removed, so 'K' has
// no mapping while its literal survives.
fs::path writeMissingMappingFixture() {
    std::string text;
    FontMaker::detail::readFile(shippedHeader("trixel_font.hpp"), text);
    const std::string line = "    case 'K': case 'k': return &kGlyph_K;\n";
    const std::size_t at = text.find(line);
    if (at != std::string::npos) {
        text.erase(at, line.size());
    }
    const fs::path dir = fs::temp_directory_path() / "font_maker_fixture";
    fs::create_directories(dir);
    const fs::path path = dir / "trixel_font_missing_k.hpp";
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    return path;
}

void setGlyphRows(char c, std::initializer_list<const char *> rows) {
    FontMaker::GlyphSet &set = g_app.editor_.activeSet();
    const int glyph = set.source_.glyphFor(c);
    std::size_t row = 0;
    for (const char *pattern : rows) {
        set.working_[glyph][row++] = IRRender::detail::packGlyphRow(pattern, set.source_.width_);
    }
}

void selectTestStrike() {
    g_app.editor_.select(strikeSlot(kTestStrikeLabel));
}

// Lights cell pixel (x, y) of the active strike's glyph for `codepoint`.
void setStrikeGlyph(char32_t codepoint, int x, int y) {
    FontMaker::StrikeSet &strike = g_app.editor_.activeStrike();
    const int index = strike.find(codepoint);
    g_app.editor_.selectedCodepoint_ = codepoint;
    const FontMaker::StrikeGlyph &glyph = strike.glyphs_[index];
    const IRMath::ivec2 pixel = strike.bitmapPixel(glyph, IRMath::ivec2(x, y));
    if (glyph.bits_[static_cast<std::size_t>(pixel.y * glyph.width_ + pixel.x)] == 0) {
        strike.toggle(index, IRMath::ivec2(x, y));
    }
}

void setupShot(int shotIndex) {
    Editor &editor = g_app.editor_;
    if (g_session == Session::TABLE) {
        if (shotIndex == 1) {
            editor.active_ = Editor::kSmallSlot;
        } else if (shotIndex == 2) {
            editor.openHeader(writeMissingMappingFixture(), true);
        }
    } else if (g_session == Session::EDIT) {
        if (shotIndex == 0) {
            editor.selected_ = 'A';
        } else if (shotIndex == 1) {
            g_previewBaseline = FontMaker::sampleStats(g_app.frame_.sample_).largeHash_;
        } else if (shotIndex == 3) {
            setGlyphRows(
                ' ',
                {"......",
                 "XX....",
                 "XX....",
                 "XX....",
                 "XX....",
                 "XX....",
                 "XX....",
                 "......",
                 "......",
                 "......",
                 "......"}
            );
        } else if (shotIndex == 4) {
            editor.selected_ = 'A';
            const int a = editor.activeSet().source_.glyphFor('A');
            const int b = editor.activeSet().source_.glyphFor('B');
            editor.activeSet().working_[a] = editor.activeSet().working_[b];
        }
    } else if (g_session == Session::SAMPLE) {
        if (shotIndex == 0) {
            IRPrefab::Widget::setTextInputValue(g_app.widgets_.sampleText_, kSampleText);
            g_previewBaseline = FontMaker::sampleStats(g_app.frame_.sample_).largeHash_;
            editor.selected_ = 'E';
            setGlyphRows(
                'E',
                {"XXXXXX",
                 "XXXXXX",
                 "XX....",
                 "XX....",
                 "XXX...",
                 "XXX...",
                 "XX....",
                 "XX....",
                 "XX....",
                 "XXXXXX",
                 "XXXXXX"}
            );
        }
        if (shotIndex < static_cast<int>(std::size(kDisplay))) {
            IRRender::setGuiScale(kDisplay[shotIndex].guiScale_);
            IRPrefab::GuiCanvas::setPixelated(kDisplay[shotIndex].pixelated_);
        } else {
            IRRender::setGuiScale(1);
            IRPrefab::GuiCanvas::setPixelated(false);
            selectTestStrike();
            setStrikeGlyph(U'E', 2, 6);
        }
    } else if (g_session == Session::BDF_TABLE) {
        if (shotIndex == 0) {
            selectTestStrike();
        } else if (shotIndex == 1) {
            IRPrefab::Widget::setTextInputValue(g_app.widgets_.addText_, kAddedText);
        }
    } else if (g_session == Session::BDF_EDIT) {
        if (shotIndex == 0) {
            selectTestStrike();
            editor.selectedCodepoint_ = U'A';
            IRPrefab::Widget::setTextInputValue(g_app.widgets_.sampleText_, kOneSpaceText);
        } else if (shotIndex == 2) {
            FontMaker::StrikeSet &strike = editor.activeStrike();
            editor.selectedCodepoint_ = U'A';
            strike.glyphs_[strike.find(U'A')].bits_ = strike.glyphs_[strike.find(U'B')].bits_;
            ++strike.revision_;
        } else if (shotIndex == 3) {
            FontMaker::StrikeSet &strike = editor.activeStrike();
            editor.selectedCodepoint_ = U'C';
            std::vector<std::uint8_t> &bits = strike.glyphs_[strike.find(U'C')].bits_;
            std::fill(bits.begin(), bits.end(), 0);
            ++strike.revision_;
        }
    }
}

void onAssertFrame(int shotIndex, bool isCaptureFrame) {
    if (shotIndex != g_setupShot) {
        g_setupShot = shotIndex;
        setupShot(shotIndex);
    }
    if (g_session == Session::EDIT) {
        aimClick(
            g_selectEvents,
            FontMaker::tableCellOrigin(FontMaker::tableIndexOf(g_app.editor_, ' ')) +
                FontMaker::kTableCell / 2
        );
        aimClick(g_toggleEvents, FontMaker::gridAimTexel(g_app.layout_, kToggleCol, kToggleRow));
    } else if (g_session == Session::BDF_EDIT && g_app.editor_.strikeActive()) {
        const int space = g_app.editor_.activeStrike().find(U' ');
        aimClick(
            g_selectEvents,
            FontMaker::strikeCellOrigin(g_app.layout_, space, g_app.tableScroll_) +
                g_app.layout_.strikeCell_ / 2
        );
        aimClick(
            g_toggleEvents,
            FontMaker::strikeGridAimTexel(g_app.layout_, IRMath::ivec2(kToggleCol, kToggleRow))
        );
    } else if (g_session == Session::BDF_TABLE) {
        aimClick(
            g_addEvents,
            IREntity::getComponent<IRComponents::C_GuiPosition>(g_app.widgets_.addGlyph_).pos_ +
                IREntity::getComponent<IRComponents::C_Widget>(g_app.widgets_.addGlyph_).size_ / 2
        );
    }

    const Assertion *assertions = nullptr;
    int count = 0;
    const auto use = [&](const auto &table) {
        assertions = table;
        count = static_cast<int>(std::size(table));
    };
    if (g_session == Session::TABLE) {
        if (shotIndex < 2) {
            use(kTableShipped);
        } else {
            use(kTableFixture);
        }
    } else if (g_session == Session::EDIT) {
        switch (shotIndex) {
        case 0:
            use(kEditSelect);
            break;
        case 1:
            use(kEditToggle);
            break;
        case 2:
            use(kEditParity);
            break;
        case 3:
            use(kEditWrongParity);
            break;
        default:
            use(kEditDuplicate);
            break;
        }
    } else if (g_session == Session::SAMPLE) {
        if (shotIndex < static_cast<int>(std::size(kSample))) {
            use(kSample[shotIndex]);
        } else {
            use(kSampleBdf);
        }
    } else if (g_session == Session::BDF_TABLE) {
        if (shotIndex == 0) {
            use(kBdfTable);
        } else {
            use(kBdfAdd);
        }
    } else if (g_session == Session::BDF_EDIT) {
        switch (shotIndex) {
        case 0:
            use(kBdfSelect);
            break;
        case 1:
            use(kBdfToggle);
            break;
        case 2:
            use(kBdfDuplicate);
            break;
        default:
            use(kBdfBlank);
            break;
        }
    }
    IRPrefab::GuiTest::onFrame(
        g_latch,
        shotIndex,
        isCaptureFrame,
        sessionShots()[static_cast<std::size_t>(shotIndex)].render_.label_,
        assertions,
        count
    );
}

Session sessionFromName(const std::string &name) {
    if (name == "table") {
        return Session::TABLE;
    }
    if (name == "edit") {
        return Session::EDIT;
    }
    if (name == "sample") {
        return Session::SAMPLE;
    }
    if (name == "bdf-table") {
        return Session::BDF_TABLE;
    }
    if (name == "bdf-edit") {
        return Session::BDF_EDIT;
    }
    return Session::NONE;
}

} // namespace

void initSystems(int warmupFrames);
void initCommands();
void setHoverHelp() {
    const FontMaker::Widgets &widgets = g_app.widgets_;
    IRPrefab::HoverHelp::set(widgets.picker_, "Choose the glyph set or BDF strike to edit.");
    IRPrefab::HoverHelp::set(widgets.save_, "Save the selected glyph to its source file.");
    IRPrefab::HoverHelp::set(widgets.revert_, "Discard unsaved changes to the selected glyph.");
    IRPrefab::HoverHelp::set(widgets.reload_, "Reload the source.");
    IRPrefab::HoverHelp::set(widgets.scale1_, "Set the GUI scale to 1.");
    IRPrefab::HoverHelp::set(widgets.scale2_, "Set the GUI scale to 2.");
    IRPrefab::HoverHelp::set(widgets.composite_, "Toggle the screen and pixelated GUI composites.");
    IRPrefab::HoverHelp::set(widgets.addText_, "Enter one character to add to the active strike.");
    IRPrefab::HoverHelp::set(widgets.addGlyph_, "Add the entered character to the active strike.");
    IRPrefab::HoverHelp::set(widgets.sampleText_, "Change the sample text preview.");
    IRPrefab::HoverHelp::set(
        IRPrefab::Widget::makeHitRegion({4, 42}, {160, 64}, -1),
        "Click a character cell to select it; blue is empty, red is missing, orange is malformed, "
        "red bars mark findings, and green marks are unsaved edits."
    );
    const IREntity::EntityId gridHelp = IRPrefab::Widget::makeHitRegion({4, 112}, {160, 124}, -1);
    IRPrefab::HoverHelp::set(
        gridHelp,
        "Click a texel to toggle it; parity shading shows orientation and red marks findings."
    );
    IRPrefab::HoverHelp::setProbeTarget(gridHelp);
}

int main(int argc, char **argv) {
    IREngine::args().string(
        "--font-header",
        "open this trixel-font header (the shipped schema: k<Prefix>Glyph* constants, "
        "make<Prefix>Glyph literals, a get<Prefix>Glyph switch) in the slot its prefix selects",
        ""
    );
    IREngine::args().string(
        "--font",
        "open this BDF strike, or every strike of this .irfont family, after the Irreden Mono "
        "strikes, and start on it",
        ""
    );
    IREngine::args().enumValue(
        "--font-maker-test",
        "scripted GUI-test session: none | table | edit | sample | bdf-table | bdf-edit (needs "
        "--auto-screenshot)",
        {"none", "table", "edit", "sample", "bdf-table", "bdf-edit"},
        "none"
    );
    IREngine::init(argc, argv);
    const IRRender::FontId builtin = IRPrefab::Text::builtinFont();
    IR_ASSERT(builtin != IRRender::kInvalidFontId, "IRFontMaker needs the bundled font");
    IRPrefab::Text::setDefault(builtin, 12);
    g_session = sessionFromName(IREngine::args().getEnum("--font-maker-test"));

    Editor &editor = g_app.editor_;
    editor.openHeader(shippedHeader("trixel_font_small.hpp"), false);
    editor.openHeader(shippedHeader("trixel_font.hpp"), false);
    const std::string custom = IREngine::args().getString("--font-header");
    if (!custom.empty()) {
        editor.openHeader(fs::absolute(custom), true);
    }
    editor.openStrikes(FONT_MAKER_SHIPPED_FAMILY, "MONO");
    const std::string font = IREngine::args().getString("--font");
    if (!font.empty()) {
        const int slot = editor.openStrikes(fs::absolute(font), "FONT");
        if (slot >= 0) {
            editor.select(slot);
        }
    }

    FontMaker::createWidgets(g_app);
    setHoverHelp();
    initSystems(IREngine::args().autoScreenshotWarmupFrames());
    initCommands();
    IREngine::gameLoop();
    return 0;
}

void initSystems(int warmupFrames) {
    using enum IRComponents::WidgetKind;
    std::list inputPipeline{IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>()};
    inputPipeline.splice(
        inputPipeline.end(),
        IRPrefab::Widget::inputSystems({BUTTON, DROPDOWN, TEXT_INPUT, HIT_REGION})
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);
    const IRSystem::SystemId inputSystem = FontMaker::createInputSystem(g_app);
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.omit_ = {
             IRSystem::LOD_UPDATE,
             IRSystem::UPDATE_VOXEL_SET_CHILDREN,
             IRSystem::REBUILD_GRID_VOXELS,
             IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
         }}
    );
    updatePipeline.push_front(inputSystem);
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Pipeline::unlitWorld();
    auto widgetRenderSystems =
        IRPrefab::Widget::renderSystems({PANEL, LABEL, BUTTON, TEXT_INPUT, DROPDOWN});
    widgetRenderSystems.insert(
        std::prev(widgetRenderSystems.end()),
        FontMaker::createRenderSystem(g_app)
    );
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(renderPipeline.end(), Presentation::renderSystems(kPresentationOptions));
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );
    if (warmupFrames > 0) {
        const std::span<const IRVideo::GuiTestShot> shots = sessionShots();
        IRVideo::GuiTestConfig config{};
        config.warmupFrames_ = warmupFrames;
        config.settleFrames_ = 4;
        config.shots_ = shots.data();
        config.numShots_ = static_cast<int>(shots.size());
        config.onAssertFrame_ = &onAssertFrame;
        renderPipeline.push_back(IRVideo::createGuiTestSystem(config));
    }
    Presentation::appendProbeIfRequested(renderPipeline, kPresentationOptions);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRCommand::registerCaptureCommands();
    Presentation::registerCommands(kPresentationOptions);
    IRCommand::createCommand<IRCommand::GUI_ZOOM_IN>(
        InputTypes::KEY_MOUSE,
        ButtonStatuses::PRESSED,
        KeyMouseButtons::kKeyButtonEqual,
        IRInput::kModifierControl
    );
    IRCommand::createCommand<IRCommand::GUI_ZOOM_OUT>(
        InputTypes::KEY_MOUSE,
        ButtonStatuses::PRESSED,
        KeyMouseButtons::kKeyButtonMinus,
        IRInput::kModifierControl
    );
}
