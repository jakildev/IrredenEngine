#include <gtest/gtest.h>

#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/trixel_text.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace {

using IRPrefab::Text::TextSpec;
using IRRender::TextSize;

constexpr TextSize kSizes[] = {TextSize::LARGE, TextSize::SMALL};
constexpr int kFontSizes[] = {1, 2};
constexpr int kWrapWidths[] = {0, 40, 70, 130};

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

TEST(TextMetrics, MeasureEqualsTheLegacyMeasurementForBothGlyphSets) {
    for (const TextSize size : kSizes) {
        for (const int fontSize : kFontSizes) {
            for (const int wrap : kWrapWidths) {
                for (const std::string_view text : kTexts) {
                    const TextSpec spec{size, fontSize, wrap};
                    const IRPrefab::Text::TextExtent extent = IRPrefab::Text::measure(text, spec);
                    // A wrap of W texels at an integer scale f breaks where
                    // the unscaled layout breaks at floor(W / f).
                    const IRMath::ivec2 legacy =
                        IRRender::measureText(std::string(text), wrap / fontSize, size) * fontSize;
                    EXPECT_EQ(extent.size_, legacy)
                        << '"' << text << "\" size " << static_cast<int>(size) << " font "
                        << fontSize << " wrap " << wrap;
                    EXPECT_GT(extent.size_.x, 0);
                    EXPECT_GT(extent.size_.y, 0);
                }
            }
        }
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

TEST(TextMetrics, CaretOffsetEqualsTheLegacyCharacterArithmetic) {
    for (const TextSize size : kSizes) {
        for (const int fontSize : kFontSizes) {
            const TextSpec spec{size, fontSize, 0};
            const int step = IRPrefab::GuiText::glyphStepX(fontSize, size);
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
        for (const int fontSize : kFontSizes) {
            const TextSpec spec{size, fontSize, 0};
            EXPECT_EQ(IRPrefab::Text::advance(spec), IRPrefab::GuiText::glyphStepX(fontSize, size));
            EXPECT_EQ(
                IRPrefab::Text::lineHeight(spec),
                IRPrefab::GuiText::glyphStepY(fontSize, size)
            );
            for (int lines = 1; lines <= 3; ++lines) {
                EXPECT_EQ(
                    IRPrefab::Text::blockHeight(lines, spec),
                    IRRender::textBlockHeight(lines, fontSize, size)
                );
            }
            EXPECT_EQ(
                IRPrefab::Text::measure("", spec).size_,
                IRMath::ivec2(0, IRPrefab::GuiText::glyphHeight(fontSize, size))
            );
            EXPECT_EQ(
                IRPrefab::Text::measure("ABCD", spec).size_.x,
                IRPrefab::GuiText::textRunWidth("ABCD", fontSize, size)
            );
        }
    }
}

} // namespace
