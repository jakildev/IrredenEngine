#ifndef FONT_MAKER_SYSTEM_FONT_MAKER_H
#define FONT_MAKER_SYSTEM_FONT_MAKER_H

#include "../font_editor.hpp"
#include "../glyph_raster.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>
#include <irreden/render/utf8.hpp>
#include <irreden/render/widgets.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The font maker's two systems: an UPDATE system that polls the widgets and
// turns clicks on the character table and edit grid into editor actions, and
// a RENDER system that rasterizes the table, the magnified grid and the
// sample strip from the working bitmaps onto the GUI canvas every frame. For
// a BDF strike the sample strip is native screen text drawn with the working
// strike, registered as a font of its own each time it changes.
namespace FontMaker {

using IRMath::Color;
using IRMath::ivec2;

constexpr Color kPanelColor{20, 22, 30, 255};
constexpr Color kCellColor{34, 37, 48, 255};
constexpr Color kCellEmptyColor{38, 44, 84, 255};
constexpr Color kCellMissingColor{116, 30, 34, 255};
constexpr Color kCellMalformedColor{130, 82, 20, 255};
constexpr Color kCellSelectedColor{226, 186, 70, 255};
constexpr Color kFlagColor{240, 84, 70, 255};
constexpr Color kDirtyColor{90, 200, 120, 255};
constexpr Color kGlyphColor{226, 230, 238, 255};
constexpr Color kGridLeftColor{50, 55, 70, 255};
constexpr Color kGridRightColor{36, 40, 52, 255};
constexpr Color kGridHoverColor{96, 104, 128, 255};
constexpr Color kGridGuideColor{64, 60, 96, 255};
constexpr Color kGridNoBitmapColor{26, 28, 36, 255};
constexpr Color kGridOutsideCellColor{58, 34, 40, 255};
constexpr Color kSampleLargeColor{226, 230, 238, 255};
constexpr Color kSampleSmallColor{150, 210, 236, 255};

constexpr int kTableColumns = 16;
constexpr ivec2 kTableOrigin{4, 42};
constexpr ivec2 kTableCell{10, 16};
constexpr int kSampleTop = 240;
constexpr int kSampleHeight = 78;
// Below this canvas width the grid sits under the table; at or above it the
// grid takes the right-hand column.
constexpr int kWideCanvasWidth = 480;
// A strike table's width, and the widest cell its thumbnails draw one texel
// column per pixel for; a wider cell draws one per 2 (3, ...) pixels.
constexpr int kStrikeTableWidth = 164;
constexpr int kStrikeThumbnailMaxWidth = 12;

struct Layout {
    ivec2 canvasSize_{0};
    ivec2 gridRegion_{0};
    ivec2 gridRegionSize_{0};
    ivec2 gridOrigin_{0};
    int gridScale_ = 1;
    ivec2 sampleRegion_{0};
    ivec2 sampleRegionSize_{0};
    ivec2 sampleLargeOrigin_[2]{};
    ivec2 sampleSmallOrigin_[2]{};
    // A strike's table: cell size in texels, columns, whole rows that fit,
    // and cell pixels per thumbnail pixel.
    ivec2 strikeCell_{0};
    int strikeColumns_ = 1;
    int strikeVisibleRows_ = 1;
    int strikeThumbnailStep_ = 1;
    // The selected strike glyph's grid: the cell pixel at the grid's
    // top-left and the extent in pixels (the cell, grown to every bitmap
    // pixel outside it).
    ivec2 strikeGridLow_{0};
    ivec2 strikeGridSize_{0};
};

struct Widgets {
    IREntity::EntityId picker_ = IREntity::kNullEntity;
    IREntity::EntityId save_ = IREntity::kNullEntity;
    IREntity::EntityId revert_ = IREntity::kNullEntity;
    IREntity::EntityId reload_ = IREntity::kNullEntity;
    IREntity::EntityId scale1_ = IREntity::kNullEntity;
    IREntity::EntityId scale2_ = IREntity::kNullEntity;
    IREntity::EntityId composite_ = IREntity::kNullEntity;
    IREntity::EntityId addText_ = IREntity::kNullEntity;
    IREntity::EntityId addGlyph_ = IREntity::kNullEntity;
    IREntity::EntityId sampleText_ = IREntity::kNullEntity;
    IREntity::EntityId info_[4]{};
    IREntity::EntityId status_ = IREntity::kNullEntity;
};

// What the RENDER system drew last frame, for hit testing and assertions.
struct Frame {
    LatticeImage table_;
    LatticeImage grid_;
    LatticeImage sample_;
    std::vector<IRRender::GlyphTexelFinding> findings_;
    std::vector<char> duplicates_;
    std::vector<bool> flaggedTexels_;
    bool strikeBlank_ = false;
    std::vector<char32_t> strikeDuplicates_;
    std::vector<ivec2> strikeOutside_;
    // Native glyph instances the strike preview queued.
    int previewInstances_ = 0;
};

// The strike preview font: which picker slot and strike revision it was
// built from.
struct Preview {
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int slot_ = -1;
    std::uint64_t revision_ = 0;
};

struct App {
    Editor editor_;
    Widgets widgets_;
    Layout layout_;
    Frame frame_;
    Preview preview_;
    ivec2 hoverTexel_{-1};
    IRRender::RectFillScratch scratch_;
    // The picker slot the widgets were last arranged for, and the strike
    // glyph the table last scrolled to.
    int shownSlot_ = -1;
    char32_t shownCodepoint_ = 0;
    // First visible strike table row.
    int tableScroll_ = 0;
    // The composite setting in force before a strike forced the screen one.
    bool pixelatedBeforeStrike_ = false;
};

inline IRComponents::C_TriangleCanvasTextures &guiCanvas() {
    return IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
        IRRender::getCanvas("gui")
    );
}

inline ivec2 tableCellOrigin(int index) {
    return kTableOrigin + ivec2(index % kTableColumns, index / kTableColumns) * kTableCell;
}

inline int tableIndexAt(ivec2 texel, int cellCount) {
    const ivec2 local = texel - kTableOrigin;
    if (local.x < 0 || local.y < 0) {
        return -1;
    }
    const ivec2 cell = local / kTableCell;
    if (cell.x >= kTableColumns) {
        return -1;
    }
    const int index = cell.y * kTableColumns + cell.x;
    return index < cellCount ? index : -1;
}

inline int tableIndexOf(const Editor &editor, char c) {
    for (std::size_t i = 0; i < editor.canonical_.size(); ++i) {
        if (editor.canonical_[i] == c) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// The selected glyph's grid extent: its cell grown to every bitmap pixel
// outside it, as (low corner, size) in cell pixels.
inline void strikeGridExtent(const StrikeSet &strike, int index, ivec2 &low, ivec2 &size) {
    ivec2 high(strike.source_.cellWidth(), strike.source_.cellHeight());
    low = ivec2(0);
    if (index >= 0) {
        const StrikeGlyph &glyph = strike.glyphs_[index];
        low = IRMath::min(low, strike.cellPixel(glyph, 0, 0));
        high = IRMath::max(high, strike.cellPixel(glyph, glyph.width_, glyph.height_));
    }
    size = IRMath::max(high - low, ivec2(1));
}

inline void computeStrikeLayout(const StrikeSet &strike, int selected, Layout &layout) {
    const ivec2 cell(
        IRMath::max(strike.source_.cellWidth(), 1),
        IRMath::max(strike.source_.cellHeight(), 1)
    );
    layout.strikeThumbnailStep_ =
        (cell.x + kStrikeThumbnailMaxWidth - 1) / kStrikeThumbnailMaxWidth;
    const int step = layout.strikeThumbnailStep_;
    // A border texel each side, a texel column per thumbnail pixel and two
    // texel rows per thumbnail row, then the finding bar and a gap.
    layout.strikeCell_ =
        ivec2((cell.x + step - 1) / step + 3, 2 * ((cell.y + step - 1) / step) + 4);
    layout.strikeColumns_ = IRMath::max(kStrikeTableWidth / layout.strikeCell_.x, 1);
    const int tableBottom =
        layout.gridRegion_.y > kTableOrigin.y ? layout.gridRegion_.y - 4 : kSampleTop - 4;
    layout.strikeVisibleRows_ =
        IRMath::max((tableBottom - kTableOrigin.y) / layout.strikeCell_.y, 1);

    strikeGridExtent(strike, selected, layout.strikeGridLow_, layout.strikeGridSize_);
    // A square pixel at scale s is s texels wide and 2s tall.
    layout.gridScale_ = IRMath::clamp(
        IRMath::min(
            layout.gridRegionSize_.x / layout.strikeGridSize_.x,
            layout.gridRegionSize_.y / (2 * layout.strikeGridSize_.y)
        ),
        1,
        24
    );
    layout.gridOrigin_ = layout.gridRegion_;
}

inline Layout computeLayout(const Editor &editor, ivec2 canvasSize) {
    Layout layout;
    layout.canvasSize_ = canvasSize;
    const GlyphSet &set = editor.activeSet();
    const int width = set.loaded() ? set.source_.width_ : IRRender::kGlyphWidth;
    const int height = set.loaded() ? set.source_.height_ : IRRender::kGlyphHeight;
    if (canvasSize.x >= kWideCanvasWidth) {
        layout.gridRegion_ = ivec2(330, kTableOrigin.y);
        layout.gridRegionSize_ = ivec2(canvasSize.x - 334, canvasSize.y - kTableOrigin.y - 4);
    } else {
        layout.gridRegion_ = ivec2(4, 112);
        layout.gridRegionSize_ = ivec2(kTableColumns * kTableCell.x, kSampleTop - 4 - 112);
    }
    if (editor.strikeActive()) {
        computeStrikeLayout(editor.activeStrike(), editor.selectedStrikeGlyph(), layout);
    } else {
        // A texel at lattice scale s spans s columns and the 2s - 1 rows
        // centred on row r * s, so the glyph needs width * s by
        // (height + 1) * s texels.
        layout.gridScale_ = IRMath::clamp(
            IRMath::min(
                (layout.gridRegionSize_.x - 1) / width,
                layout.gridRegionSize_.y / (height + 1)
            ),
            1,
            24
        );
        layout.gridOrigin_ = IRRender::parityAlignedPosition(
            layout.gridRegion_ + ivec2(0, layout.gridScale_ - 1),
            canvasSize
        );
    }

    layout.sampleRegion_ = ivec2(4, kSampleTop);
    layout.sampleRegionSize_ = ivec2(IRMath::min(canvasSize.x, 320) - 8, kSampleHeight);
    const int rowTops[4] = {2, 18, 46, 58};
    for (int scale = 1; scale <= 2; ++scale) {
        layout.sampleLargeOrigin_[scale - 1] = IRRender::parityAlignedPosition(
            layout.sampleRegion_ + ivec2(2, rowTops[scale - 1] + scale - 1),
            canvasSize
        );
        layout.sampleSmallOrigin_[scale - 1] = IRRender::parityAlignedPosition(
            layout.sampleRegion_ + ivec2(2, rowTops[scale + 1] + scale - 1),
            canvasSize
        );
    }
    return layout;
}

// The canvas texel at the middle of source texel (col, row)'s footprint on
// the edit grid: on its source row, half a scale in from its left column.
inline ivec2 gridAimTexel(const Layout &layout, int col, int row) {
    return layout.gridOrigin_ + ivec2(col, row) * layout.gridScale_ +
           ivec2(layout.gridScale_ / 2, 0);
}

// The canvas texel at the middle of cell pixel `cell`'s square on a strike's
// edit grid.
inline ivec2 strikeGridAimTexel(const Layout &layout, ivec2 cell) {
    return layout.gridOrigin_ +
           (cell - layout.strikeGridLow_) * ivec2(layout.gridScale_, 2 * layout.gridScale_) +
           ivec2(layout.gridScale_ / 2, layout.gridScale_);
}

inline ivec2 strikeCellOrigin(const Layout &layout, int index, int scroll) {
    return kTableOrigin +
           ivec2(index % layout.strikeColumns_, index / layout.strikeColumns_ - scroll) *
               layout.strikeCell_;
}

// The strike glyph whose table cell holds `texel`, or -1.
inline int strikeIndexAt(const Layout &layout, int scroll, ivec2 texel, int count) {
    const ivec2 local = texel - kTableOrigin;
    if (local.x < 0 || local.y < 0) {
        return -1;
    }
    const ivec2 cell = local / layout.strikeCell_;
    if (cell.x >= layout.strikeColumns_ || cell.y >= layout.strikeVisibleRows_) {
        return -1;
    }
    const int index = (cell.y + scroll) * layout.strikeColumns_ + cell.x;
    return index < count ? index : -1;
}

inline Color cellColor(GlyphState state) {
    switch (state) {
    case GlyphState::EMPTY:
        return kCellEmptyColor;
    case GlyphState::MISSING:
        return kCellMissingColor;
    case GlyphState::MALFORMED:
        return kCellMalformedColor;
    case GlyphState::OK:
        break;
    }
    return kCellColor;
}

inline void rasterStrikeTable(App &app) {
    const StrikeSet &strike = app.editor_.activeStrike();
    const Layout &layout = app.layout_;
    LatticeImage &image = app.frame_.table_;
    image.reset(
        kTableOrigin,
        ivec2(layout.strikeColumns_, layout.strikeVisibleRows_) * layout.strikeCell_,
        kPanelColor
    );
    const int count = static_cast<int>(strike.glyphs_.size());
    const int first = app.tableScroll_ * layout.strikeColumns_;
    const int last = IRMath::min(count, first + layout.strikeVisibleRows_ * layout.strikeColumns_);
    const ivec2 cell = layout.strikeCell_;
    for (int i = first; i < last; ++i) {
        const ivec2 origin = strikeCellOrigin(layout, i, app.tableScroll_);
        const bool selected = strike.glyphs_[i].codepoint_ == app.editor_.selectedCodepoint_;
        const GlyphState state = strike.state(i);
        for (int y = 0; y < cell.y - 1; ++y) {
            for (int x = 0; x < cell.x - 1; ++x) {
                const bool edge = x == 0 || y == 0 || x == cell.x - 2 || y == cell.y - 2;
                image.set(
                    origin + ivec2(x, y),
                    selected && edge ? kCellSelectedColor : cellColor(state),
                    i
                );
            }
        }
        rasterStrikeThumbnail(
            image,
            strike,
            i,
            origin + ivec2(1),
            layout.strikeThumbnailStep_,
            kGlyphColor,
            i
        );
        if (strike.hasFindings(i)) {
            for (int x = 1; x < cell.x - 2; ++x) {
                image.set(origin + ivec2(x, cell.y - 3), kFlagColor, i);
            }
        }
        if (strike.dirty(i)) {
            image.set(origin + ivec2(cell.x - 3, 1), kDirtyColor, i);
            image.set(origin + ivec2(cell.x - 4, 1), kDirtyColor, i);
        }
    }
}

inline void rasterStrikeGrid(App &app) {
    const StrikeSet &strike = app.editor_.activeStrike();
    const Layout &layout = app.layout_;
    LatticeImage &image = app.frame_.grid_;
    const int hovered = image.ownerAt(app.hoverTexel_);
    image.reset(layout.gridRegion_, layout.gridRegionSize_, kPanelColor);
    const int index = app.editor_.selectedStrikeGlyph();
    Frame &frame = app.frame_;
    frame.strikeBlank_ = index >= 0 && strike.blank(index);
    frame.strikeDuplicates_ = index >= 0 ? strike.duplicatesOf(index) : std::vector<char32_t>{};
    frame.strikeOutside_ = index >= 0 ? strike.outsideCell(index) : std::vector<ivec2>{};
    if (index < 0) {
        return;
    }
    const StrikeGlyph &glyph = strike.glyphs_[index];
    const bool editable = strike.state(index) != GlyphState::MALFORMED;
    const ivec2 cellSize(strike.source_.cellWidth(), strike.source_.cellHeight());
    const int guideRows[] = {
        strike.source_.ascent_ - strike.source_.capHeight_,
        strike.source_.ascent_ - strike.source_.xHeight_,
    };
    for (int y = 0; y < layout.strikeGridSize_.y; ++y) {
        for (int x = 0; x < layout.strikeGridSize_.x; ++x) {
            const ivec2 cell = layout.strikeGridLow_ + ivec2(x, y);
            const ivec2 pixel = strike.bitmapPixel(glyph, cell);
            const bool inCell =
                cell.x >= 0 && cell.y >= 0 && cell.x < cellSize.x && cell.y < cellSize.y;
            const bool lit =
                pixel.x >= 0 &&
                glyph.bits_[static_cast<std::size_t>(pixel.y * glyph.width_ + pixel.x)] != 0;
            const int owner = y * layout.strikeGridSize_.x + x;
            Color color = (x + y) % 2 == 0 ? kGridLeftColor : kGridRightColor;
            if (lit) {
                color = inCell ? kGlyphColor : kFlagColor;
            } else if (pixel.x < 0 || !editable) {
                color = kGridNoBitmapColor;
            } else if (!inCell) {
                color = kGridOutsideCellColor;
            } else if (owner == hovered) {
                color = kGridHoverColor;
            } else if (cell.y == guideRows[0] || cell.y == guideRows[1]) {
                color = kGridGuideColor;
            }
            forEachSquareTexel(layout.gridOrigin_, ivec2(x, y), layout.gridScale_, [&](ivec2 t) {
                image.set(t, color, owner);
            });
        }
    }
}

inline void rasterTable(App &app) {
    if (app.editor_.strikeActive()) {
        rasterStrikeTable(app);
        return;
    }
    const Editor &editor = app.editor_;
    const GlyphSet &set = editor.activeSet();
    const std::vector<TableCell> cells = editor.tableCells();
    const int rows = (static_cast<int>(cells.size()) + kTableColumns - 1) / kTableColumns;
    LatticeImage &image = app.frame_.table_;
    image.reset(kTableOrigin, ivec2(kTableColumns, rows) * kTableCell, kPanelColor);

    std::vector<IRRender::GlyphBitmap> bitmaps;
    std::vector<std::size_t> bitmapCell;
    std::vector<bool> flagged(cells.size(), false);
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].state_ != GlyphState::OK) {
            continue;
        }
        const IRRender::GlyphBitmap bitmap = set.bitmap(cells[i].glyph_);
        flagged[i] = !IRRender::glyphTexelFindings(set.source_.ruleSet(), bitmap).empty();
        bitmaps.push_back(bitmap);
        bitmapCell.push_back(i);
    }
    for (const auto &[a, b] : IRRender::duplicateBitmapPairs(bitmaps)) {
        flagged[bitmapCell[a]] = true;
        flagged[bitmapCell[b]] = true;
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const TableCell &cell = cells[i];
        const ivec2 origin = tableCellOrigin(static_cast<int>(i));
        const bool selected = cell.char_ == editor.selected_;
        for (int y = 0; y < kTableCell.y - 1; ++y) {
            for (int x = 0; x < kTableCell.x - 1; ++x) {
                const bool edge =
                    x == 0 || y == 0 || x == kTableCell.x - 2 || y == kTableCell.y - 2;
                image.set(
                    origin + ivec2(x, y),
                    selected && edge ? kCellSelectedColor : cellColor(cell.state_),
                    static_cast<int>(i)
                );
            }
        }
        if (cell.glyph_ >= 0 && cell.state_ != GlyphState::MALFORMED) {
            const ivec2 glyphOrigin = IRRender::parityAlignedPosition(
                origin + ivec2(2, kTableCell.y - 3 - set.source_.height_),
                app.layout_.canvasSize_
            );
            rasterGlyphRows(
                image,
                set.working_[cell.glyph_],
                set.source_.width_,
                glyphOrigin,
                1,
                kGlyphColor
            );
        }
        if (flagged[i]) {
            for (int x = 1; x < kTableCell.x - 2; ++x) {
                image.set(origin + ivec2(x, kTableCell.y - 3), kFlagColor, static_cast<int>(i));
            }
        }
        if (set.dirty(cell.glyph_)) {
            image.set(origin + ivec2(kTableCell.x - 3, 1), kDirtyColor, static_cast<int>(i));
            image.set(origin + ivec2(kTableCell.x - 4, 1), kDirtyColor, static_cast<int>(i));
        }
    }
}

inline void rasterGrid(App &app) {
    if (app.editor_.strikeActive()) {
        rasterStrikeGrid(app);
        return;
    }
    const Editor &editor = app.editor_;
    const GlyphSet &set = editor.activeSet();
    const Layout &layout = app.layout_;
    LatticeImage &image = app.frame_.grid_;
    // Last frame's owners decide the hovered texel, before the reset clears them.
    const int hovered = image.ownerAt(app.hoverTexel_);
    image.reset(layout.gridRegion_, layout.gridRegionSize_, kPanelColor);
    app.frame_.findings_ = editor.selectedFindings();
    app.frame_.duplicates_ = editor.duplicatesOf(editor.selected_);
    const int glyph = editor.selectedGlyph();
    if (!set.loaded()) {
        return;
    }
    const bool editable = glyph >= 0 && set.source_.glyphs_[glyph].malformed_.empty();
    std::vector<bool> &flaggedTexels = app.frame_.flaggedTexels_;
    flaggedTexels.assign(static_cast<std::size_t>(set.source_.width_ * set.source_.height_), false);
    for (const IRRender::GlyphTexelFinding &finding : app.frame_.findings_) {
        flaggedTexels[static_cast<std::size_t>(finding.row_ * set.source_.width_ + finding.col_)] =
            true;
    }
    for (int row = 0; row < set.source_.height_; ++row) {
        for (int col = 0; col < set.source_.width_; ++col) {
            const int owner = row * set.source_.width_ + col;
            const bool lit =
                editable &&
                IRRender::glyphRowPixel(set.working_[glyph][row], set.source_.width_, col);
            const bool flagged = flaggedTexels[static_cast<std::size_t>(owner)];
            Color color = (col + row) % 2 == 0 ? kGridLeftColor : kGridRightColor;
            if (lit) {
                color = flagged ? kFlagColor : kGlyphColor;
            } else if (flagged) {
                color = kFlagColor;
            } else if (owner == hovered) {
                color = kGridHoverColor;
            }
            forEachLatticeTexel(layout.gridOrigin_, col, row, layout.gridScale_, [&](ivec2 texel) {
                image.set(texel, color, owner);
            });
        }
    }
}

// Puts the working strike in the one preview font whenever the strike changed
// since it was last written, so the preview never draws stale glyphs and the
// font library stays one family however long the session runs.
inline void refreshPreviewFont(App &app) {
    const StrikeSet &strike = app.editor_.activeStrike();
    Preview &preview = app.preview_;
    if (preview.slot_ == app.editor_.active_ && preview.revision_ == strike.revision_ &&
        preview.font_ != IRRender::kInvalidFontId) {
        return;
    }
    IRRender::FontFamily family;
    family.name_ = strike.label_;
    family.strikes_.push_back(strike.workingStrike());
    if (preview.font_ == IRRender::kInvalidFontId) {
        preview.font_ = IRPrefab::Text::addFont(std::move(family));
    } else {
        IRPrefab::Text::replaceFont(preview.font_, std::move(family));
    }
    preview.slot_ = app.editor_.active_;
    preview.revision_ = strike.revision_;
}

// The sample text in the working strike, through the screen text pass at the
// strike's own pixel size.
inline void queueStrikeSample(App &app, const std::string &text) {
    const StrikeSet &strike = app.editor_.activeStrike();
    if (!strike.loaded()) {
        app.frame_.previewInstances_ = 0;
        return;
    }
    refreshPreviewFont(app);
    const std::size_t before = IRPrefab::Text::screenQueue().instances_.size();
    IRPrefab::Text::queue(
        text,
        app.layout_.sampleRegion_ + ivec2(2),
        {.font_ = app.preview_.font_, .sizePx_ = strike.source_.pixelSize_},
        kSampleLargeColor
    );
    app.frame_.previewInstances_ =
        static_cast<int>(IRPrefab::Text::screenQueue().instances_.size() - before);
}

inline void rasterSample(App &app, const std::string &text) {
    const Editor &editor = app.editor_;
    const Layout &layout = app.layout_;
    LatticeImage &image = app.frame_.sample_;
    image.reset(layout.sampleRegion_, layout.sampleRegionSize_, kPanelColor);
    if (editor.strikeActive()) {
        return;
    }
    for (int scale = 1; scale <= 2; ++scale) {
        rasterText(
            image,
            editor.sets_[Editor::kLargeSlot],
            text,
            layout.sampleLargeOrigin_[scale - 1],
            scale,
            kSampleLargeColor
        );
        rasterText(
            image,
            editor.sets_[Editor::kSmallSlot],
            text,
            layout.sampleSmallOrigin_[scale - 1],
            scale,
            kSampleSmallColor
        );
    }
}

// Uploads the part of `image` inside the canvas at the widget border
// distance: one subImage2D per channel.
inline void uploadImage(
    IRComponents::C_TriangleCanvasTextures &canvas,
    const LatticeImage &image,
    IRRender::RectFillScratch &scratch
) {
    ivec2 lo, hi;
    if (!IRRender::clipRectToCanvas(image.origin_, image.size_, canvas.size_, lo, hi)) {
        return;
    }
    const ivec2 size = hi - lo;
    scratch.colors_.resize(static_cast<std::size_t>(size.x * size.y));
    scratch.distances_.assign(scratch.colors_.size(), IRRender::kWidgetBorderDistance);
    for (int y = 0; y < size.y; ++y) {
        const ivec2 local = ivec2(lo.x, lo.y + y) - image.origin_;
        std::copy_n(
            image.colors_.begin() + static_cast<std::ptrdiff_t>(local.y * image.size_.x + local.x),
            size.x,
            scratch.colors_.begin() + static_cast<std::ptrdiff_t>(y * size.x)
        );
    }
    canvas.getTextureColorsForGeometryWrite()->subImage2D(
        lo.x,
        lo.y,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RGBA,
        IRRender::PixelDataType::UNSIGNED_BYTE,
        scratch.colors_.data()
    );
    canvas.writeDistances(lo, size, scratch.distances_.data());
}

// What the sample strip drew: a hash of where the LARGE texels are, and the
// LARGE and SMALL texel counts.
struct SampleStats {
    std::uint64_t largeHash_ = 1469598103934665603ull;
    int largeLit_ = 0;
    int smallLit_ = 0;
};

inline SampleStats sampleStats(const LatticeImage &sample) {
    SampleStats stats;
    for (const Color &color : sample.colors_) {
        const std::uint32_t packed = color.toPackedRGBA();
        const bool large = packed == kSampleLargeColor.toPackedRGBA();
        stats.largeHash_ = (stats.largeHash_ ^ (large ? 1u : 0u)) * 1099511628211ull;
        stats.largeLit_ += large ? 1 : 0;
        stats.smallLit_ += packed == kSampleSmallColor.toPackedRGBA() ? 1 : 0;
    }
    return stats;
}

inline std::string findingsText(const Frame &frame) {
    if (frame.findings_.empty() && frame.duplicates_.empty()) {
        return "RULES OK";
    }
    std::string text;
    for (const IRRender::GlyphTexelFinding &finding : frame.findings_) {
        if (text.size() > 40) {
            text += " ...";
            break;
        }
        std::string name = IRRender::glyphRuleName(finding.rule_);
        for (char &c : name) {
            c = static_cast<char>(c == '_' ? ' ' : c);
        }
        text +=
            name + " " + std::to_string(finding.col_) + "," + std::to_string(finding.row_) + " ";
    }
    for (char other : frame.duplicates_) {
        text += "SAME AS " + characterName(other) + " ";
    }
    return text;
}

inline std::string aliasText(const Editor &editor) {
    const GlyphSet &set = editor.activeSet();
    const int glyph = editor.selectedGlyph();
    std::string aliases;
    for (int ascii = 0; ascii < 128; ++ascii) {
        const char c = static_cast<char>(ascii);
        if (c != editor.selected_ && glyph >= 0 && set.source_.glyphFor(c) == glyph) {
            aliases += c;
        }
    }
    return aliases;
}

inline std::string upperStateName(GlyphState state) {
    std::string name = glyphStateName(state);
    for (char &c : name) {
        c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    return name;
}

inline std::string strikeFindingsText(const Frame &frame) {
    std::string text;
    if (frame.strikeBlank_) {
        text += "BLANK ";
    }
    for (char32_t other : frame.strikeDuplicates_) {
        text += "SAME AS " + codepointText(other) + " ";
    }
    if (!frame.strikeOutside_.empty()) {
        text += "OUTSIDE CELL " + std::to_string(frame.strikeOutside_.front().x) + "," +
                std::to_string(frame.strikeOutside_.front().y);
        if (frame.strikeOutside_.size() > 1) {
            text += " +" + std::to_string(frame.strikeOutside_.size() - 1);
        }
    }
    return text.empty() ? "RULES OK" : text;
}

inline void refreshStrikeLabels(App &app) {
    const Editor &editor = app.editor_;
    const StrikeSet &strike = editor.activeStrike();
    const int index = editor.selectedStrikeGlyph();
    IRPrefab::Widget::setLabelText(
        app.widgets_.info_[0],
        strike.loaded() ? strike.path_.filename().string() : "CANNOT OPEN: " + strike.loadError_
    );
    IRPrefab::Widget::setLabelText(
        app.widgets_.info_[1],
        "CHAR " + codepointText(editor.selectedCodepoint_)
    );
    std::string state = upperStateName(strike.state(index));
    if (index >= 0 && strike.glyphs_[index].added_) {
        state += " ADDED";
    }
    if (strike.dirty(index)) {
        state += " UNSAVED";
    }
    if (const BdfGlyph *block = strike.sourceGlyph(index); block && !block->malformed_.empty()) {
        state += ": " + block->malformed_;
    }
    IRPrefab::Widget::setLabelText(app.widgets_.info_[2], state);
    IRPrefab::Widget::setLabelText(app.widgets_.info_[3], strikeFindingsText(app.frame_));
    IRPrefab::Widget::setLabelText(app.widgets_.status_, editor.status_);
}

inline void refreshLabels(App &app) {
    if (app.editor_.strikeActive()) {
        refreshStrikeLabels(app);
        return;
    }
    const Editor &editor = app.editor_;
    const GlyphSet &set = editor.activeSet();
    const int glyph = editor.selectedGlyph();
    const std::string setName = editor.active_ == Editor::kSmallSlot ? "SMALL" : "LARGE";
    std::string header = set.loaded() ? set.source_.path_.filename().string() : "NO HEADER";
    if (editor.custom_[editor.active_]) {
        header = "CUSTOM " + header;
    }
    IRPrefab::Widget::setLabelText(app.widgets_.info_[0], setName + " " + header);
    std::string charLine = "CHAR " + characterName(editor.selected_);
    if (glyph >= 0) {
        charLine += " = " + set.source_.prefix_ + set.source_.glyphs_[glyph].name_;
    }
    const std::string aliases = aliasText(editor);
    if (!aliases.empty()) {
        charLine += " ALSO " + aliases;
    }
    IRPrefab::Widget::setLabelText(app.widgets_.info_[1], charLine);
    std::string state = upperStateName(set.state(editor.selected_));
    if (set.dirty(glyph)) {
        state += " UNSAVED";
    }
    if (glyph >= 0 && !set.source_.glyphs_[glyph].malformed_.empty()) {
        state += ": " + set.source_.glyphs_[glyph].malformed_;
    }
    IRPrefab::Widget::setLabelText(app.widgets_.info_[2], state);
    IRPrefab::Widget::setLabelText(app.widgets_.info_[3], findingsText(app.frame_));
    IRPrefab::Widget::setLabelText(app.widgets_.status_, editor.status_);
    IRPrefab::Widget::setButtonLabel(
        app.widgets_.composite_,
        IRPrefab::GuiCanvas::isPixelated() ? "PIXEL" : "SCREEN"
    );
}

// Keeps the picker showing the active set and the controls matching it. A
// strike draws its preview through the screen text pass, so it forces the
// screen composite and hides the composite toggle; the lattice sets get the
// setting back.
inline void syncPicker(App &app) {
    namespace Widget = IRPrefab::Widget;
    Editor &editor = app.editor_;
    const int picked = Widget::dropdownSelectedIndex(app.widgets_.picker_);
    if (picked >= 0 && picked != app.shownSlot_ && picked != editor.active_) {
        editor.select(picked);
    } else if (picked != editor.active_) {
        Widget::setDropdownSelectedIndex(app.widgets_.picker_, editor.active_);
    }
    if (editor.active_ == app.shownSlot_) {
        return;
    }
    const bool wasStrike = app.shownSlot_ >= Editor::kFirstStrikeSlot;
    const bool strike = editor.strikeActive();
    if (strike && !wasStrike) {
        app.pixelatedBeforeStrike_ = IRPrefab::GuiCanvas::isPixelated();
        IRPrefab::GuiCanvas::setPixelated(false);
    } else if (!strike && wasStrike) {
        IRPrefab::GuiCanvas::setPixelated(app.pixelatedBeforeStrike_);
    }
    Widget::setVisible(app.widgets_.composite_, !strike);
    Widget::setVisible(app.widgets_.addText_, strike);
    Widget::setVisible(app.widgets_.addGlyph_, strike);
    app.shownSlot_ = editor.active_;
    app.tableScroll_ = 0;
    app.shownCodepoint_ = 0;
}

inline void addStrikeGlyph(App &app) {
    Editor &editor = app.editor_;
    const std::string &text = IRPrefab::Widget::textInputValue(app.widgets_.addText_);
    std::size_t at = 0;
    if (text.empty()) {
        editor.status_ = "TYPE ONE CHARACTER TO ADD";
        return;
    }
    const char32_t codepoint = IRRender::decodeUtf8(text, at);
    StrikeSet &strike = editor.activeStrike();
    if (strike.find(codepoint) >= 0) {
        editor.status_ = codepointText(codepoint) + " IS ALREADY IN THE STRIKE";
    } else if (!strike.addGlyph(codepoint)) {
        editor.status_ = "CANNOT ADD " + codepointText(codepoint);
    } else {
        editor.status_ = "ADDED " + codepointText(codepoint) + "; SAVE WRITES IT";
    }
    editor.selectedCodepoint_ = codepoint;
}

inline void pollWidgets(App &app) {
    namespace Widget = IRPrefab::Widget;
    Editor &editor = app.editor_;
    syncPicker(app);
    if (Widget::wasClicked(app.widgets_.save_)) {
        editor.saveSelected();
    }
    if (Widget::wasClicked(app.widgets_.revert_)) {
        editor.status_ =
            "REVERTED " + (editor.strikeActive() ? codepointText(editor.selectedCodepoint_)
                                                 : characterName(editor.selected_));
        editor.revertSelected();
    }
    if (Widget::wasClicked(app.widgets_.reload_)) {
        if (editor.strikeActive()) {
            StrikeSet &strike = editor.activeStrike();
            loadStrikeSet(strike, strike.path_);
            editor.select(editor.active_);
            editor.status_ = strike.loaded() ? "RELOADED " + strike.path_.filename().string()
                                             : "CANNOT OPEN: " + strike.loadError_;
        } else if (
            const std::filesystem::path path = editor.activeSet().source_.path_; !path.empty()
        ) {
            editor.openHeader(path, editor.custom_[editor.active_]);
        }
    }
    if (Widget::wasClicked(app.widgets_.addGlyph_) && editor.strikeActive()) {
        addStrikeGlyph(app);
    }
    if (Widget::wasClicked(app.widgets_.scale1_)) {
        IRRender::setGuiScale(1);
    }
    if (Widget::wasClicked(app.widgets_.scale2_)) {
        IRRender::setGuiScale(2);
    }
    if (Widget::wasClicked(app.widgets_.composite_)) {
        IRPrefab::GuiCanvas::setPixelated(!IRPrefab::GuiCanvas::isPixelated());
    }
}

// Scrolls the strike table with the wheel over it, and to the selected glyph
// when the selection changes.
inline void scrollStrikeTable(App &app) {
    const Editor &editor = app.editor_;
    const Layout &layout = app.layout_;
    const int count = static_cast<int>(editor.activeStrike().glyphs_.size());
    const int rows = (count + layout.strikeColumns_ - 1) / layout.strikeColumns_;
    const ivec2 local = app.hoverTexel_ - kTableOrigin;
    const ivec2 extent =
        ivec2(layout.strikeColumns_, layout.strikeVisibleRows_) * layout.strikeCell_;
    if (local.x >= 0 && local.y >= 0 && local.x < extent.x && local.y < extent.y) {
        app.tableScroll_ -= IRInput::scrollDelta();
    }
    const int selected = editor.selectedStrikeGlyph();
    if (selected >= 0 && editor.selectedCodepoint_ != app.shownCodepoint_) {
        const int row = selected / layout.strikeColumns_;
        app.tableScroll_ =
            IRMath::clamp(app.tableScroll_, row - layout.strikeVisibleRows_ + 1, row);
        app.shownCodepoint_ = editor.selectedCodepoint_;
    }
    app.tableScroll_ =
        IRMath::clamp(app.tableScroll_, 0, IRMath::max(rows - layout.strikeVisibleRows_, 0));
}

// Left press on a strike table cell selects its glyph; on the grid it flips
// the bitmap pixel whose square was hit.
inline void handleStrikePress(App &app) {
    Editor &editor = app.editor_;
    StrikeSet &strike = editor.activeStrike();
    const int index = strikeIndexAt(
        app.layout_,
        app.tableScroll_,
        app.hoverTexel_,
        static_cast<int>(strike.glyphs_.size())
    );
    if (index >= 0) {
        editor.selectedCodepoint_ = strike.glyphs_[index].codepoint_;
        app.shownCodepoint_ = editor.selectedCodepoint_;
        return;
    }
    const int owner = app.frame_.grid_.ownerAt(app.hoverTexel_);
    const int width = app.layout_.strikeGridSize_.x;
    if (owner < 0 || width <= 0) {
        return;
    }
    const ivec2 cell = app.layout_.strikeGridLow_ + ivec2(owner % width, owner / width);
    if (strike.toggle(editor.selectedStrikeGlyph(), cell)) {
        editor.status_ = "TOGGLED " + codepointText(editor.selectedCodepoint_) + " " +
                         std::to_string(cell.x) + "," + std::to_string(cell.y);
    }
}

// Left press on a table cell selects its character; on the grid it flips the
// source texel whose triangle was hit.
inline void handlePointer(App &app) {
    const IRMath::vec2 mouse = IRPrefab::Layout::mousePositionInGuiTrixels();
    app.hoverTexel_ =
        ivec2(static_cast<int>(IRMath::floor(mouse.x)), static_cast<int>(IRMath::floor(mouse.y)));
    if (app.editor_.strikeActive()) {
        // The RENDER system's layout is a frame old: on the frame a strike is
        // picked it is still the lattice set's.
        app.layout_ = computeLayout(app.editor_, app.layout_.canvasSize_);
        scrollStrikeTable(app);
    }
    if (!IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED)) {
        return;
    }
    if (app.editor_.strikeActive()) {
        handleStrikePress(app);
        return;
    }
    Editor &editor = app.editor_;
    const int cell = tableIndexAt(app.hoverTexel_, static_cast<int>(editor.canonical_.size()));
    if (cell >= 0) {
        editor.selected_ = editor.canonical_[cell];
        return;
    }
    const int owner = app.frame_.grid_.ownerAt(app.hoverTexel_);
    const int width = editor.activeSet().source_.width_;
    if (owner >= 0 && width > 0 && editor.toggle(owner % width, owner / width)) {
        editor.status_ = "TOGGLED " + characterName(editor.selected_) + " " +
                         std::to_string(owner % width) + "," + std::to_string(owner / width);
    }
}

inline IRSystem::SystemId createInputSystem(App &app) {
    return IRSystem::createSystem<IRComponents::C_GuiElement>(
        "FontMakerInput",
        [](const IRComponents::C_GuiElement &) {},
        [&app]() {
            pollWidgets(app);
            handlePointer(app);
            refreshLabels(app);
        }
    );
}

inline IRSystem::SystemId createRenderSystem(App &app) {
    return IRSystem::createSystem<IRComponents::C_GuiElement>(
        "FontMakerRender",
        [](const IRComponents::C_GuiElement &) {},
        nullptr,
        [&app]() {
            IRComponents::C_TriangleCanvasTextures &canvas = guiCanvas();
            app.layout_ = computeLayout(app.editor_, canvas.size_);
            rasterTable(app);
            rasterGrid(app);
            const std::string &text = IRPrefab::Widget::textInputValue(app.widgets_.sampleText_);
            rasterSample(app, text);
            for (const LatticeImage *image :
                 {&app.frame_.table_, &app.frame_.grid_, &app.frame_.sample_}) {
                uploadImage(canvas, *image, app.scratch_);
            }
            if (app.editor_.strikeActive()) {
                queueStrikeSample(app, text);
            }
        }
    );
}

inline void createWidgets(App &app) {
    namespace Widget = IRPrefab::Widget;
    constexpr auto kSmall = IRRender::TextSize::SMALL;
    Widgets &w = app.widgets_;
    w.picker_ = Widget::makeDropdown(
        ivec2(4, 4),
        ivec2(84, 14),
        app.editor_.pickerLabels(),
        app.editor_.active_,
        14,
        kSmall
    );
    w.save_ = Widget::makeButton(ivec2(96, 4), ivec2(36, 14), "SAVE", kSmall);
    w.revert_ = Widget::makeButton(ivec2(136, 4), ivec2(48, 14), "REVERT", kSmall);
    w.reload_ = Widget::makeButton(ivec2(188, 4), ivec2(48, 14), "RELOAD", kSmall);
    w.scale1_ = Widget::makeButton(ivec2(4, 22), ivec2(52, 14), "SCALE 1", kSmall);
    w.scale2_ = Widget::makeButton(ivec2(60, 22), ivec2(52, 14), "SCALE 2", kSmall);
    w.composite_ = Widget::makeButton(ivec2(116, 22), ivec2(52, 14), "SCREEN", kSmall);
    w.addText_ = Widget::makeTextInput(ivec2(116, 22), ivec2(20, 14), "", 4);
    w.addGlyph_ = Widget::makeButton(ivec2(140, 22), ivec2(64, 14), "ADD GLYPH", kSmall);
    Widget::setVisible(w.addText_, false);
    Widget::setVisible(w.addGlyph_, false);
    for (int i = 0; i < 4; ++i) {
        w.info_[i] = Widget::makeLabel(ivec2(172, 44 + 12 * i), "", Color{0, 0, 0, 0}, kSmall);
    }
    w.sampleText_ = Widget::makeTextInput(ivec2(4, 320), ivec2(200, 16), "HELLO, WORLD 2468?", 40);
    w.status_ = Widget::makeLabel(ivec2(4, 342), "", Color{0, 0, 0, 0}, kSmall);
}

} // namespace FontMaker

#endif /* FONT_MAKER_SYSTEM_FONT_MAKER_H */
