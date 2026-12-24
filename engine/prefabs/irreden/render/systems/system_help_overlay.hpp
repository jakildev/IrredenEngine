#ifndef SYSTEM_HELP_OVERLAY_H
#define SYSTEM_HELP_OVERLAY_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/common/identity.hpp>
#include <irreden/render/components/component_help_overlay.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/help_overlay_layout.hpp>
#include <irreden/render/help_overlay_state.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/widget_theme.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace IRSystem {

// Outer padding from the canvas top-left corner. The perf-stats overlay owns
// the top-right and the perf HUD defaults to the bottom-right, so the three
// engine overlays never share a corner.
inline constexpr IRMath::ivec2 kHelpOverlayPadding{12, 12};

// Inner padding between the text block and the background panel edge.
inline constexpr IRMath::ivec2 kHelpOverlayBgPadding{8, 6};

// Column at which the description starts, in characters from the line's left
// edge. Wide enough for "SHIFT+BACKSPACE" (15) plus a separating space, so
// every description lands on the same x — a ragged second column is much
// harder to scan than a slightly wide gutter.
inline constexpr int kHelpOverlayBindingColumnChars = 16;

// Font scale for overlay text. The trixel font is uppercase-only and 6x11 at
// scale 1; the GUI canvas is `mainCanvasSize / guiScale`, so scale 1 keeps a
// ~40-command list inside a 480-trixel canvas.
inline constexpr int kHelpOverlayFontSize = 1;
inline constexpr IRPrefab::Text::TextSpec kHelpOverlayTextSpec{
    IRRender::TextSize::LARGE, kHelpOverlayFontSize, 0
};

// Registry-driven command help overlay.
//
// Iterates the `C_HelpOverlayState` singleton, so visibility arrives through
// dense-column iteration rather than a per-frame singleton lookup, and the
// system's whole cost when hidden is that one-row tick plus two early
// returns — no string build, no fillRect, no glyph batching.
//
// Content comes from `CommandManager`'s registration list, which every
// `createCommand<NAME>(...)` populates automatically. The camera-control
// bundle therefore appears, described, in any creation that calls
// `registerStandardKeyboardCommands()` with zero per-demo wiring.
//
// Pipeline placement is a hard invariant: register AFTER `TEXT_TO_TRIXEL`
// (it clears the GUI canvas and owns TextToTrixelProgram /
// GlyphDrawCommandBuffer, which `dispatchGuiText` reuses) and BEFORE
// `TRIXEL_TO_FRAMEBUFFER`. `IRPrefab::HelpOverlay::systems()` splices the
// pair in the right order for creations that don't already have text.
template <> struct System<HELP_OVERLAY> {
    // Re-resolved in beginTick so live theme changes are reflected without a
    // singleton wrapper lookup inside endTick; null until the overlay opens.
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    IRPrefab::Widget::WidgetTheme theme_;
    IRPrefab::Text::TextSpec textSpec_ = kHelpOverlayTextSpec;
    IRPrefab::Text::TextSpec titleSpec_ = kHelpOverlayTextSpec;
    IRComponents::C_ScreenTextQueue *screenQueue_ = nullptr;

    // Text is rebuilt only when one of its two inputs changed: the command
    // registry grew — without that signal, a command registered after the
    // first visible frame would never appear — or the GUI canvas changed
    // dimensions, which determine wrapping and column count. `kUnbuiltGeneration`
    // forces the first build even against a world with zero registered
    // commands.
    static constexpr std::uint32_t kUnbuiltGeneration = ~std::uint32_t{0};
    std::uint32_t cachedGeneration_ = kUnbuiltGeneration;
    IRMath::ivec2 cachedCanvasSize_{};
    IRPrefab::HelpOverlay::WrappedText layout_;
    IRPrefab::HelpOverlay::WrappedText bodyLayout_;
    IRPrefab::HelpOverlay::WrappedText secondColumn_;
    int secondColumnOffset_ = 0;
    std::array<
        IRPrefab::HelpOverlay::LineRange,
        static_cast<std::size_t>(IRPrefab::HelpOverlay::Section::COUNT)>
        sectionRanges_{};
    std::string aboutText_;
    std::string titleText_;
    int titleLine_ = -1;
    int firstCommandLine_ = -1;

    // Background panel as last painted, in GUI-canvas trixels. Zero-sized
    // until the overlay is first drawn.
    IRMath::ivec2 panelPos_ = IRMath::ivec2(0);
    IRMath::ivec2 panelSize_ = IRMath::ivec2(0);

    bool visible_ = false;

    // Glyph commands batched on the most recent frame — 0 whenever the overlay
    // is hidden. `dispatchGuiText` clears the command vector as it uploads, so
    // this is the only after-the-fact evidence that the overlay actually
    // emitted geometry rather than merely believing itself visible. Read by the
    // headless GUI test (`IRPrefab::HelpOverlay::lastGlyphCommandCount()`);
    // one integer store per visible frame.
    int lastGlyphCommandCount_ = 0;
    int lastNativeInstanceCount_ = 0;

    IRRender::RectFillScratch bgScratch_;
    std::vector<IRRender::GlyphDrawCommand> textCmds_;

    void beginTick() {
        visible_ = false;
        theme_ = IRPrefab::Widget::defaultTheme();
        textSpec_ = IRPrefab::Widget::detail::resolveThemeText(theme_);
        titleSpec_ = textSpec_;
        if (IRPrefab::Text::isNative(textSpec_)) {
            IRPrefab::Text::prepareFace(textSpec_.font_, 16);
            if (const auto *prepared =
                    IRPrefab::Text::preparedSpec(textSpec_, textSpec_.font_, 16)) {
                titleSpec_ = *prepared;
            }
        }
        screenQueue_ = &IRPrefab::Text::screenQueue();
    }

    void tick(const IRComponents::C_HelpOverlayState &state) {
        visible_ = state.visible_;
    }

    void endTick() {
        lastGlyphCommandCount_ = 0;
        lastNativeInstanceCount_ = 0;
        if (!visible_) {
            return;
        }

        const IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
        if (guiCanvas == IREntity::kNullEntity) {
            return;
        }
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);

        const std::uint32_t generation = IRCommand::getCommandManager().getRegistrationGeneration();
        const int textAdvance = IRPrefab::Text::advance(textSpec_);
        const int textLineHeight = IRPrefab::Text::lineHeight(textSpec_);
        const int titleAdvance = IRPrefab::Text::advance(titleSpec_);
        const int titleLineHeight = IRPrefab::Text::lineHeight(titleSpec_);
        if (generation != cachedGeneration_ || canvas_->size_ != cachedCanvasSize_ ||
            textAdvance != cachedTextAdvance_ || textLineHeight != cachedTextLineHeight_ ||
            titleAdvance != cachedTitleAdvance_ || titleLineHeight != cachedTitleLineHeight_) {
            buildText();
            cachedGeneration_ = generation;
            cachedCanvasSize_ = canvas_->size_;
            cachedTextAdvance_ = textAdvance;
            cachedTextLineHeight_ = textLineHeight;
            cachedTitleAdvance_ = titleAdvance;
            cachedTitleLineHeight_ = titleLineHeight;
        }
        if (layout_.text_.empty()) {
            return;
        }

        paintBackground();

        // `layout_` is already wrapped to the canvas, so the batch's own
        // wrapWidth stays at its default 0: wrapping twice would re-break
        // lines that sit exactly at the budget.
        const std::size_t firstNativeInstance = screenQueue_->instances_.size();
        IRPrefab::WidgetText::queue(
            textCmds_,
            {.text_ = bodyLayout_.text_, .pos_ = kHelpOverlayPadding, .spec_ = &textSpec_},
            canvas_->size_,
            theme_.textIdle_
        );
        if (!secondColumn_.text_.empty())
            IRPrefab::WidgetText::queue(
                textCmds_,
                {.text_ = secondColumn_.text_,
                 .pos_ = kHelpOverlayPadding + IRMath::ivec2(secondColumnOffset_, 0),
                 .spec_ = &textSpec_},
                canvas_->size_,
                theme_.textIdle_
            );
        if (titleLine_ >= 0 && !titleText_.empty()) {
            IRPrefab::WidgetText::queue(
                textCmds_,
                {.text_ = titleText_,
                 .pos_ = kHelpOverlayPadding +
                         IRMath::ivec2(0, titleLine_ * IRPrefab::Text::lineHeight(textSpec_)),
                 .spec_ = &titleSpec_},
                canvas_->size_,
                theme_.textIdle_
            );
        }
        lastNativeInstanceCount_ =
            static_cast<int>(screenQueue_->instances_.size() - firstNativeInstance);
        lastGlyphCommandCount_ = static_cast<int>(textCmds_.size()) + lastNativeInstanceCount_;
        IRPrefab::GuiText::dispatchGuiText(textCmds_);
    }

    static SystemId create() {
        // Registration-time singleton touches, for the same main-thread
        // reason `widget_theme.hpp` documents: `singleton<T>()`'s first call
        // is a `createEntity`, which must not first run inside a beginTick.
        // Touching the state singleton here is also what puts the row in the
        // archetype this system iterates, so the tick fires from frame 1.
        IRPrefab::HelpOverlay::ensureStateSingleton();
        IRPrefab::Widget::ensureThemeSingleton();
        IRPrefab::Text::screenQueue();
        return registerSystem<
            HELP_OVERLAY,
            IRComponents::C_HelpOverlayState,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("HelpOverlay");
    }

  private:
    int cachedTextAdvance_ = 0;
    int cachedTextLineHeight_ = 0;
    int cachedTitleAdvance_ = 0;
    int cachedTitleLineHeight_ = 0;

    void buildText() {
        const std::span commands{IRCommand::getCommandManager().getCommandRegistrations()};
        const int charWidth = IRPrefab::Text::advance(textSpec_);
        const int fullWidth =
            IRMath::max(1, (canvas_->size_.x - 2 * kHelpOverlayPadding.x) / charWidth);
        buildColumns(commands, fullWidth, commands.size());

        const int singleHeight = IRPrefab::Text::blockHeight(layout_.lineCount_, textSpec_);
        constexpr int gapChars = 3;
        const int columnWidth = (fullWidth - gapChars) / 2;
        if (singleHeight > canvas_->size_.y - 2 * kHelpOverlayPadding.y && commands.size() >= 2 &&
            columnWidth >=
                kHelpOverlayBindingColumnChars + IRPrefab::HelpOverlay::kMinHangingLineChars) {
            const auto split = commands.size() / 2;
            buildColumns(commands, columnWidth, split);
            const int splitHeight = IRPrefab::Text::blockHeight(
                IRMath::max(layout_.lineCount_, secondColumn_.lineCount_),
                textSpec_
            );
            if (splitHeight < singleHeight) {
                secondColumnOffset_ = (columnWidth + gapChars) * charWidth;
            } else {
                buildColumns(commands, fullWidth, commands.size());
            }
        }
        bodyLayout_ = layout_;
        blankLine(bodyLayout_, titleLine_);
    }

    static std::size_t sectionIndex(IRPrefab::HelpOverlay::Section section) {
        return static_cast<std::size_t>(section);
    }

    void resetLayout() {
        layout_.clear();
        bodyLayout_.clear();
        secondColumn_.clear();
        secondColumnOffset_ = 0;
        sectionRanges_.fill(IRPrefab::HelpOverlay::kEmptyLineRange);
        aboutText_.clear();
        titleText_.clear();
        titleLine_ = -1;
        firstCommandLine_ = -1;
    }

    static void blankLine(IRPrefab::HelpOverlay::WrappedText &text, int line) {
        if (line < 0) {
            return;
        }
        std::size_t start = 0;
        for (int index = 0; index < line; ++index) {
            start = text.text_.find('\n', start);
            if (start == std::string::npos) {
                return;
            }
            ++start;
        }
        const std::size_t end = text.text_.find('\n', start);
        if (end != std::string::npos) {
            text.text_.replace(start, end - start, end - start, ' ');
        }
    }

    static std::string mouseBinding(const IRPrefab::Camera::DragBinding &binding) {
        std::string result;
        switch (binding.requiredModifier_) {
        case IRPrefab::Camera::DragModifier::ALT:
            result = "ALT+";
            break;
        case IRPrefab::Camera::DragModifier::CONTROL:
            result = "CTRL+";
            break;
        case IRPrefab::Camera::DragModifier::SPACE:
            result = "SPACE+";
            break;
        case IRPrefab::Camera::DragModifier::NONE:
            break;
        }
        result +=
            binding.button_ == IRPrefab::Camera::DragButton::LEFT ? "LEFT DRAG" : "MIDDLE DRAG";
        return result;
    }

    static void appendCommandRows(
        IRPrefab::HelpOverlay::WrappedText &output,
        std::span<const IRCommand::CommandRegistration> rows,
        int width
    ) {
        std::string body;
        for (const auto &row : rows) {
            body = row.name;
            if (!row.description.empty()) {
                body += " - " + row.description;
            }
            output.appendRow(
                IRCommand::modifierString(row.requiredModifiers) +
                    IRCommand::keyButtonToString(row.button),
                body,
                kHelpOverlayBindingColumnChars,
                width
            );
        }
    }

    static void appendSeparator(IRPrefab::HelpOverlay::WrappedText &output) {
        if (!output.text_.empty()) {
            output.appendLine("");
        }
    }

    void
    appendMouseSection(IRPrefab::HelpOverlay::WrappedText &output, int width, int globalOffset) {
        std::vector<std::pair<std::string, std::string>> rows;
        for (const auto &binding : IRPrefab::Camera::kDragBindings) {
            if (IRSystem::findSystem(binding.system_) == IRSystem::kNullSystemId) {
                continue;
            }
            rows.emplace_back(
                mouseBinding(binding),
                binding.kind_ == IRPrefab::Camera::DragKind::PAN ? "PAN CAMERA" : "ORBIT CAMERA"
            );
        }
        if (IRSystem::findSystem(IRSystem::CAMERA_SCROLL_ZOOM) != IRSystem::kNullSystemId) {
            rows.emplace_back("SCROLL", "ZOOM CAMERA");
        }
        if (rows.empty()) {
            return;
        }
        appendSeparator(output);
        const int first = globalOffset + output.lineCount_;
        IRPrefab::HelpOverlay::appendSectionHeading(output, "MOUSE");
        for (const auto &[binding, body] : rows) {
            output.appendRow(binding, body, kHelpOverlayBindingColumnChars, width);
        }
        sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::MOUSE)] = {
            first,
            globalOffset + output.lineCount_
        };
    }

    void
    appendCodeSection(IRPrefab::HelpOverlay::WrappedText &output, int width, int globalOffset) {
        const auto sources = IRPrefab::Identity::sources();
        if (!IRPrefab::Identity::loaded() || sources.empty()) {
            return;
        }
        appendSeparator(output);
        const int first = globalOffset + output.lineCount_;
        IRPrefab::HelpOverlay::appendSectionHeading(output, "CODE");
        std::size_t pathWidth = 0;
        for (const auto &source : sources) {
            pathWidth = IRMath::max(pathWidth, source.path_.size());
        }
        const int noteColumn = static_cast<int>(pathWidth) + 2;
        for (const auto &source : sources) {
            output.appendRow(source.path_, source.note_, noteColumn, width);
        }
        sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::CODE)] = {
            first,
            globalOffset + output.lineCount_
        };
    }

    void buildColumns(
        std::span<const IRCommand::CommandRegistration> commands,
        int width,
        std::size_t leftCommandCount
    ) {
        resetLayout();
        if (IRPrefab::Identity::loaded()) {
            titleText_ = std::string{IRPrefab::Identity::title()};
            aboutText_ = titleText_ + "\n" + std::string{IRPrefab::Identity::description()};
            const int titleSpan = IRPrefab::Text::isNative(titleSpec_) ? 2 : 1;
            sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::ABOUT)] =
                IRPrefab::HelpOverlay::appendAboutSection(
                    layout_,
                    IRPrefab::Identity::title(),
                    IRPrefab::Identity::description(),
                    width,
                    titleSpan
                );
            titleLine_ =
                sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::ABOUT)].first + 2;
        }

        leftCommandCount = IRMath::min(leftCommandCount, commands.size());
        if (!commands.empty()) {
            appendSeparator(layout_);
            const int first = layout_.lineCount_;
            firstCommandLine_ = IRPrefab::HelpOverlay::appendSectionHeading(layout_, "COMMANDS");
            appendCommandRows(layout_, commands.first(leftCommandCount), width);
            sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::COMMANDS)] = {
                first,
                layout_.lineCount_
            };
        }

        if (leftCommandCount < commands.size()) {
            appendCommandRows(secondColumn_, commands.subspan(leftCommandCount), width);
            sectionRanges_[sectionIndex(IRPrefab::HelpOverlay::Section::COMMANDS)].second =
                layout_.lineCount_ + secondColumn_.lineCount_;
            appendMouseSection(secondColumn_, width, layout_.lineCount_);
            appendCodeSection(secondColumn_, width, layout_.lineCount_);
        } else {
            appendMouseSection(layout_, width, 0);
            appendCodeSection(layout_, width, 0);
        }
    }

    // Panel behind the text, sized from the character counts collected during
    // the build rather than a second measuring pass over the wrapped text.
    void paintBackground() {
        const int charWidth = IRPrefab::Text::advance(textSpec_);
        const int textW = IRMath::max(
            IRMath::max(
                layout_.maxLineChars_ * charWidth,
                IRPrefab::Text::measure(titleText_, titleSpec_).size_.x
            ),
            secondColumnOffset_ + secondColumn_.maxLineChars_ * charWidth
        );
        const int textH = IRPrefab::Text::blockHeight(
            IRMath::max(layout_.lineCount_, secondColumn_.lineCount_),
            textSpec_
        );

        panelPos_ = IRMath::ivec2{
            kHelpOverlayPadding.x - kHelpOverlayBgPadding.x,
            kHelpOverlayPadding.y - kHelpOverlayBgPadding.y
        };
        panelSize_ =
            IRMath::ivec2{textW + 2 * kHelpOverlayBgPadding.x, textH + 2 * kHelpOverlayBgPadding.y};

        IRRender::fillRect(
            *canvas_,
            panelPos_,
            panelSize_,
            theme_.panelBackground_,
            IRRender::kWidgetBackgroundDistance,
            bgScratch_
        );
        IRRender::drawBorder(
            *canvas_,
            panelPos_,
            panelSize_,
            theme_.borderIdle_,
            IRRender::kWidgetBorderDistance,
            theme_.borderThickness_,
            bgScratch_
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_HELP_OVERLAY_H */
