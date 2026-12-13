#include <gtest/gtest.h>

#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/trixel_text.hpp>

#include <algorithm>
#include <string_view>
#include <vector>

namespace {

using IRPrefab::Text::TextSpec;
using IRRender::TextSize;

constexpr TextSize kSizes[] = {TextSize::LARGE, TextSize::SMALL};
constexpr int kFontSizes[] = {1, 2};
// A wrap of -1 draws to the canvas's right edge and measures unwrapped. At
// kParityNeutralCanvas every text below fits on one canvas line, so -1 lays
// out and measures exactly like 0.
constexpr int kWrapWidths[] = {0, -1, 40, 70, 130};

constexpr std::string_view kTexts[] = {
    "HELLO WORLD",
    "AB\nCDEF\n\nG",
    "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "WRAP AT SPACES\nAND AT NEWLINES TOO",
    "  LEADING AND TRAILING  ",
};

// The canvas extent at which a (0, 0) origin needs no parity shift.
constexpr IRMath::ivec2 kParityNeutralCanvas{1024, 1024};

std::vector<IRRender::GlyphDrawCommand> layOut(std::string_view text, const TextSpec &spec) {
    std::vector<IRRender::GlyphDrawCommand> commands;
    IRPrefab::GuiText::expandTextToCommands(
        commands,
        text,
        IRMath::ivec2(0),
        kParityNeutralCanvas,
        IRMath::Color{255, 255, 255, 255},
        spec.wrapWidth_,
        IRComponents::TextAlignH::LEFT,
        IRComponents::TextAlignV::TOP,
        0,
        0,
        spec.fontSize_,
        spec.size_
    );
    return commands;
}

struct MeasurePin {
    std::string_view text_;
    TextSize size_;
    int fontSize_;
    int wrapWidth_;
    IRMath::ivec2 extent_;
    int lineCount_;
};

// Where the lattice layout breaks lines, as literals: measure and draw share
// one break step, so agreement between them cannot catch a moved break.
constexpr MeasurePin kMeasurePins[] = {
    {"HELLO WORLD", TextSize::LARGE, 1, 0, {86, 11}, 1},
    {"HELLO WORLD", TextSize::LARGE, 1, 40, {38, 25}, 2},
    {"THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG", TextSize::SMALL, 1, 70, {58, 47}, 5},
    {"ABCDEFGHIJKLMNOPQRSTUVWXYZ", TextSize::SMALL, 2, 130, {128, 54}, 3},
    {"WRAP AT SPACES\nAND AT NEWLINES TOO", TextSize::LARGE, 2, 130, {124, 134}, 5},
    {"  LEADING AND TRAILING  ", TextSize::SMALL, 2, 40, {32, 174}, 9},
    {"AB\nCDEF\n\nG", TextSize::LARGE, 2, 0, {60, 106}, 4},
    // A glyph wider than the wrap breaks even at a line's start, opening an empty line.
    {"AB", TextSize::LARGE, 1, 3, {6, 39}, 3},
};

TEST(TextMetrics, MeasureMatchesThePinnedLineBreaks) {
    for (const MeasurePin &pin : kMeasurePins) {
        const IRPrefab::Text::TextExtent extent =
            IRPrefab::Text::measure(pin.text_, {pin.size_, pin.fontSize_, pin.wrapWidth_});
        EXPECT_EQ(extent.size_, pin.extent_)
            << '"' << pin.text_ << "\" size " << static_cast<int>(pin.size_) << " font "
            << pin.fontSize_ << " wrap " << pin.wrapWidth_;
        EXPECT_EQ(extent.lineCount_, pin.lineCount_) << '"' << pin.text_ << '"';
    }
}

TEST(TextMetrics, MeasureEqualsTheGlyphCommandsTheBatchLaysOut) {
    int wrappedRuns = 0;
    for (const TextSize size : kSizes) {
        for (const int fontSize : kFontSizes) {
            for (const int wrap : kWrapWidths) {
                for (const std::string_view text : kTexts) {
                    // A wrap at a trailing space opens a last line no glyph draws on.
                    if (text.back() == ' ') {
                        continue;
                    }
                    const TextSpec spec{size, fontSize, wrap};
                    const IRRender::GlyphMetrics cell = IRRender::glyphMetrics(size);
                    IRMath::ivec2 farCorner(0);
                    for (const IRRender::GlyphDrawCommand &cmd : layOut(text, spec)) {
                        farCorner = IRMath::max(
                            farCorner,
                            IRRender::unpackGlyphPosition(cmd.positionPacked) +
                                IRMath::ivec2(cell.width_, cell.height_) * fontSize
                        );
                    }
                    const IRPrefab::Text::TextExtent extent = IRPrefab::Text::measure(text, spec);
                    EXPECT_EQ(extent.size_, farCorner)
                        << '"' << text << "\" size " << static_cast<int>(size) << " font "
                        << fontSize << " wrap " << wrap;
                    EXPECT_EQ(
                        extent.lineCount_,
                        (farCorner.y + cell.spacingY_ * fontSize) / IRPrefab::Text::lineHeight(spec)
                    );
                    const int newlineLines =
                        1 + static_cast<int>(std::count(text.begin(), text.end(), '\n'));
                    wrappedRuns += extent.lineCount_ > newlineLines ? 1 : 0;
                }
            }
        }
    }
    EXPECT_GT(wrappedRuns, 0) << "no case exercised word wrap";
}

std::vector<IRMath::ivec2>
drawnPositions(std::string_view text, IRMath::ivec2 origin, IRMath::ivec2 canvas, int wrapWidth) {
    std::vector<IRRender::GlyphDrawCommand> commands;
    IRPrefab::GuiText::expandTextToCommands(
        commands,
        text,
        origin,
        canvas,
        IRMath::Color{255, 255, 255, 255},
        wrapWidth,
        IRComponents::TextAlignH::LEFT,
        IRComponents::TextAlignV::TOP,
        0,
        0,
        1,
        TextSize::LARGE
    );
    std::vector<IRMath::ivec2> positions;
    for (const IRRender::GlyphDrawCommand &cmd : commands) {
        positions.push_back(IRRender::unpackGlyphPosition(cmd.positionPacked));
    }
    return positions;
}

// A negative wrap draws as a wrap at the canvas's right edge, measured from
// the run's origin; measuring has no canvas, so it reports the run unwrapped.
TEST(TextMetrics, NegativeWrapDrawsToTheCanvasEdgeAndMeasuresUnwrapped) {
    constexpr IRMath::ivec2 kNarrowCanvas{100, 1024};
    constexpr IRMath::ivec2 kOrigin{10, 0};
    ASSERT_EQ(IRRender::parityAlignedPosition(kOrigin, kNarrowCanvas), kOrigin);
    for (const std::string_view text : kTexts) {
        const std::vector<IRMath::ivec2> edge = drawnPositions(text, kOrigin, kNarrowCanvas, -1);
        EXPECT_EQ(edge, drawnPositions(text, kOrigin, kNarrowCanvas, kNarrowCanvas.x - kOrigin.x))
            << '"' << text << '"';
        for (const TextSize size : kSizes) {
            for (const int fontSize : kFontSizes) {
                EXPECT_EQ(
                    IRPrefab::Text::measure(text, {size, fontSize, -1}).size_,
                    IRPrefab::Text::measure(text, {size, fontSize, 0}).size_
                ) << '"'
                  << text << '"';
            }
        }
    }
    const std::vector<IRMath::ivec2> wrapped =
        drawnPositions("ABCDEFGHIJKLMNOPQRSTUVWXYZ", kOrigin, kNarrowCanvas, -1);
    EXPECT_TRUE(std::any_of(wrapped.begin(), wrapped.end(), [&](IRMath::ivec2 p) {
        return p.y > kOrigin.y && p.x == kOrigin.x;
    })) << "the run never wrapped at the canvas edge";
    for (const IRMath::ivec2 p : wrapped) {
        EXPECT_LE(p.x + IRRender::kGlyphWidth, kNarrowCanvas.x);
    }
}

// A wrap is measured from the run's origin, so a run starting left of the
// canvas breaks where it would at the canvas's left edge.
TEST(TextMetrics, ARunStartingLeftOfTheCanvasWrapsWhereItMeasures) {
    constexpr int kWrap = 40;
    constexpr IRMath::ivec2 kOffCanvas{-2 * kWrap, 0};
    ASSERT_EQ(IRRender::parityAlignedPosition(kOffCanvas, kParityNeutralCanvas), kOffCanvas);
    for (const std::string_view text : kTexts) {
        // A command packs each coordinate into 16 bits, so compare packed positions.
        std::vector<IRMath::ivec2> shifted =
            drawnPositions(text, IRMath::ivec2(0), kParityNeutralCanvas, kWrap);
        for (IRMath::ivec2 &p : shifted) {
            p = IRRender::unpackGlyphPosition(IRRender::packGlyphPosition(p + kOffCanvas));
        }
        EXPECT_EQ(drawnPositions(text, kOffCanvas, kParityNeutralCanvas, kWrap), shifted)
            << '"' << text << '"';
    }
    const std::string_view kWrapped = "HELLO WORLD";
    const std::vector<IRMath::ivec2> drawn =
        drawnPositions(kWrapped, kOffCanvas, kParityNeutralCanvas, kWrap);
    ASSERT_FALSE(drawn.empty());
    const int stepY = IRPrefab::Text::lineHeight({TextSize::LARGE, 1, kWrap});
    EXPECT_EQ(
        (drawn.back().y - kOffCanvas.y) / stepY + 1,
        IRPrefab::Text::measure(kWrapped, {TextSize::LARGE, 1, kWrap}).lineCount_
    );
    EXPECT_GT(drawn.back().y, kOffCanvas.y) << "the run never wrapped";
}

TEST(TextMetrics, CaretOffsetEqualsTheLegacyCharacterArithmetic) {
    for (const TextSize size : kSizes) {
        for (const int fontSize : kFontSizes) {
            const TextSpec spec{size, fontSize, 0};
            const int step = IRRender::glyphMetrics(size).stepX_ * fontSize;
            constexpr std::string_view kLine = "NUMBER 0.50";
            for (std::size_t i = 0; i <= kLine.size(); ++i) {
                EXPECT_EQ(IRPrefab::Text::caretOffset(kLine, i, spec), static_cast<int>(i) * step);
            }
            constexpr std::string_view kLines = "AB\nCDE";
            EXPECT_EQ(IRPrefab::Text::caretOffset(kLines, 2, spec), 2 * step);
            EXPECT_EQ(IRPrefab::Text::caretOffset(kLines, 3, spec), 0);
            EXPECT_EQ(IRPrefab::Text::caretOffset(kLines, 6, spec), 3 * step);
            EXPECT_EQ(IRPrefab::Text::caretOffset(kLines, 99, spec), 3 * step);
        }
    }
}

// Every byte but a newline draws one command when no space ends a line, so the
// n-th drawn byte's caret is the n-th command's column.
TEST(TextMetrics, CaretOffsetEqualsTheDrawnGlyphColumnAcrossNewlinesAndWraps) {
    constexpr std::string_view kUnspaced[] = {
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
        "AB\nCDEFGHIJKLMNOP\n\nQ",
    };
    int wrappedColumns = 0;
    for (const TextSize size : kSizes) {
        for (const int fontSize : kFontSizes) {
            for (const int wrap : kWrapWidths) {
                for (const std::string_view text : kUnspaced) {
                    const TextSpec spec{size, fontSize, wrap};
                    const std::vector<IRRender::GlyphDrawCommand> commands = layOut(text, spec);
                    std::size_t command = 0;
                    for (std::size_t i = 0; i < text.size(); ++i) {
                        if (text[i] == '\n') {
                            continue;
                        }
                        ASSERT_LT(command, commands.size());
                        const IRMath::ivec2 drawn =
                            IRRender::unpackGlyphPosition(commands[command++].positionPacked);
                        EXPECT_EQ(IRPrefab::Text::caretOffset(text, i, spec), drawn.x)
                            << '"' << text << "\" byte " << i << " size " << static_cast<int>(size)
                            << " font " << fontSize << " wrap " << wrap;
                        wrappedColumns +=
                            (wrap > 0 && drawn.x == 0 && i > 0 && text[i - 1] != '\n') ? 1 : 0;
                    }
                    EXPECT_EQ(command, commands.size());
                }
            }
        }
    }
    EXPECT_GT(wrappedColumns, 0) << "no case wrapped mid-word";
}

TEST(TextMetrics, CaretAfterAWrappingSpaceStartsTheNextLine) {
    const TextSpec spec{TextSize::LARGE, 1, 70};
    constexpr std::string_view kText = "WRAP AT SPACES";
    const std::size_t space = kText.find(' ', 5);
    ASSERT_EQ(IRPrefab::Text::measure(kText, spec).lineCount_, 2);
    EXPECT_EQ(IRPrefab::Text::caretOffset(kText, space, spec), 7 * IRPrefab::Text::advance(spec));
    EXPECT_EQ(IRPrefab::Text::caretOffset(kText, space + 1, spec), 0);
}

TEST(TextMetrics, LineHeightAdvanceAndBlockHeightEqualTheGlyphSteps) {
    for (const TextSize size : kSizes) {
        const IRRender::GlyphMetrics cell = IRRender::glyphMetrics(size);
        for (const int fontSize : kFontSizes) {
            const TextSpec spec{size, fontSize, 0};
            EXPECT_EQ(IRPrefab::Text::advance(spec), cell.stepX_ * fontSize);
            EXPECT_EQ(IRPrefab::Text::lineHeight(spec), cell.stepY_ * fontSize);
            for (int lines = 1; lines <= 3; ++lines) {
                // Inter-line steps plus one glyph row: no trailing line gap.
                EXPECT_EQ(
                    IRPrefab::Text::blockHeight(lines, spec),
                    ((lines - 1) * cell.stepY_ + cell.height_) * fontSize
                );
            }
            EXPECT_EQ(
                IRPrefab::Text::measure("", spec).size_,
                IRMath::ivec2(0, cell.height_ * fontSize)
            );
            EXPECT_EQ(
                IRPrefab::Text::measure("ABCD", spec).size_.x,
                (4 * cell.stepX_ - cell.spacingX_) * fontSize
            );
        }
    }
}

} // namespace
