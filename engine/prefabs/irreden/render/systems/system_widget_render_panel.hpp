#ifndef SYSTEM_WIDGET_RENDER_PANEL_H
#define SYSTEM_WIDGET_RENDER_PANEL_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_rect.hpp>

#include <algorithm>
#include <vector>

namespace IRSystem {

// Renders panel widgets onto the GUI canvas: a single background rect,
// optional title-bar rect, optional border. Runs after TEXT_TO_TRIXEL
// (so the canvas clear has already happened and any external GUI text
// — perf overlay, etc. — has been drawn). Widgets overpaint where they
// overlap; creations are expected to lay them out away from existing
// overlay text. Lifting that limitation requires extracting the GUI
// canvas clear into its own system; tracked as a follow-up.
template <> struct System<WIDGET_RENDER_PANEL> {
    // Docking changes a panel's archetype. A parent can then be visited
    // after its children, even if it was created first. Borrow components
    // only until endTick, before any deferred entity changes.
    struct Panel {
        const IRComponents::C_Widget *widget_;
        const IRComponents::C_WidgetPanel *panel_;
        const IRComponents::C_WidgetState *state_;
        const IRComponents::C_GuiPosition *position_;
    };
    std::vector<Panel> panels_;
    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        panels_.clear();
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetPanel &panel,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (widget.visible_) {
            panels_.push_back(Panel{&widget, &panel, &state, &guiPos});
        }
    }

    void paint(const Panel &item) {
        const auto &widget = *item.widget_;
        const auto &panel = *item.panel_;
        const auto &state = *item.state_;
        const auto &guiPos = *item.position_;
        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();

        painter_.fillOpaque(
            guiPos.pos_,
            widget.size_,
            theme.panelBackground_,
            IRRender::kWidgetBackgroundDistance
        );

        if (!panel.title_.empty()) {
            const int titleBarH =
                IRPrefab::WidgetText::panelTitleBarHeight(panel, theme, themeText);
            painter_.fillOpaque(
                guiPos.pos_,
                IRMath::ivec2(widget.size_.x, titleBarH),
                theme.panelTitleBackground_,
                IRRender::kWidgetBorderDistance
            );
            painter_.queue(
                IRPrefab::WidgetText::panelTitle(widget, panel, guiPos.pos_, theme, themeText),
                IRPrefab::Widget::detail::stateText(theme, widget)
            );
        }

        if (panel.drawBorder_) {
            painter_.border(
                guiPos.pos_,
                widget.size_,
                IRPrefab::Widget::detail::stateBorder(theme, widget, state),
                IRRender::kWidgetBorderDistance,
                theme.borderThickness_
            );
        }
    }

    void endTick() {
        const auto behind = [](const Panel &a, const Panel &b) {
            return a.widget_->zOrder_ < b.widget_->zOrder_;
        };
        if (!std::is_sorted(panels_.begin(), panels_.end(), behind)) {
            std::stable_sort(panels_.begin(), panels_.end(), behind);
        }
        for (const Panel &item : panels_) {
            paint(item);
        }
        panels_.clear();
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_PANEL,
            IRComponents::C_Widget,
            IRComponents::C_WidgetPanel,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderPanel");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_PANEL_H */
