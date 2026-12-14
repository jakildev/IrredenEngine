#ifndef SYSTEM_WIDGET_INPUT_PANEL_DRAG_H
#define SYSTEM_WIDGET_INPUT_PANEL_DRAG_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_layout_leaf.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_text_layout.hpp>

namespace IRSystem {

// Detects title-bar press on layout-leaf panel entities and drives the
// panel drag-to-dock flow in IRPrefab::Layout. Panels that are NOT
// layout leaves are ignored (not part of the managed dockspace).
//
// Panel title-bar height is WidgetText::panelTitleBarHeight, the bar
// WIDGET_RENDER_PANEL draws.
//
// Pipeline order requirement (INPUT pipeline):
//   HITBOX_MOUSE_TEST_GUI → WIDGET_INPUT → WIDGET_INPUT_SPLITTER
//   → WIDGET_INPUT_PANEL_DRAG
template <> struct System<WIDGET_INPUT_PANEL_DRAG> {
    IRMath::vec2 mouseGuiTrixel_ = IRMath::vec2(0.0f);
    bool mouseLeftPressedThisFrame_ = false;
    bool mouseLeftDown_ = false;
    IRPrefab::Widget::WidgetTheme theme_;
    IRPrefab::Text::TextSpec themeText_;

    void beginTick() {
        const auto &frame = IREntity::singleton<IRComponents::C_WidgetInputFrame>();
        mouseGuiTrixel_ = frame.mouseGuiTrixel_;
        mouseLeftPressedThisFrame_ = frame.mouseLeftPressed_;
        mouseLeftDown_ = frame.mouseLeftDown_;
        theme_ = IRPrefab::Widget::defaultTheme();
        themeText_ = IRPrefab::Widget::detail::resolveThemeText(theme_);
    }

    void tick(
        const IREntity::Archetype &type,
        std::vector<IREntity::EntityId> &entities,
        std::vector<IRComponents::C_Widget> &widgets,
        std::vector<IRComponents::C_GuiPosition> &guiPositions,
        std::vector<IRComponents::C_LayoutLeaf> &leaves
    ) {
        const IRMath::ivec2 mouseI =
            IRMath::ivec2(static_cast<int>(mouseGuiTrixel_.x), static_cast<int>(mouseGuiTrixel_.y));
        const IREntity::ComponentId panelComponent =
            IREntity::getComponentType<IRComponents::C_WidgetPanel>();
        const std::vector<IRComponents::C_WidgetPanel> *panels = nullptr;
        if (type.contains(panelComponent)) {
            IREntity::ArchetypeNode *node = IREntity::getEntityManager().findArchetypeNode(type);
            panels = &IREntity::getComponentData<IRComponents::C_WidgetPanel>(node);
        }
        const IRComponents::WidgetFont themeFont{};

        for (std::size_t i = 0; i < entities.size(); ++i) {
            const auto &widget = widgets[i];
            const auto &guiPos = guiPositions[i];
            const auto &leaf = leaves[i];
            const int titleBarH = IRPrefab::WidgetText::panelTitleBarHeight(
                panels == nullptr ? themeFont : (*panels)[i].font_,
                theme_,
                themeText_
            );

            const bool isDraggingThis = IRPrefab::Layout::isDraggingPanel() &&
                                        IRPrefab::Layout::getDraggedPanelNodeIdx() == leaf.nodeIdx_;

            if (!widget.visible_) {
                if (isDraggingThis) {
                    IRPrefab::Layout::cancelPanelDrag();
                }
                continue;
            }

            if (isDraggingThis) {
                if (!mouseLeftDown_) {
                    IRPrefab::Layout::endPanelDrag(mouseI);
                } else {
                    IRPrefab::Layout::updatePanelDrag(mouseI);
                }
                continue;
            }

            if (IRPrefab::Layout::isDraggingPanel()) {
                continue;
            }

            if (mouseLeftPressedThisFrame_) {
                const bool inTitleBar =
                    mouseI.x >= guiPos.pos_.x && mouseI.x < guiPos.pos_.x + widget.size_.x &&
                    mouseI.y >= guiPos.pos_.y && mouseI.y < guiPos.pos_.y + titleBarH;

                if (inTitleBar) {
                    IRPrefab::Layout::beginPanelDrag(
                        leaf.nodeIdx_,
                        entities[i],
                        mouseI,
                        guiPos.pos_
                    );
                }
            }
        }
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_INPUT_PANEL_DRAG,
            IRComponents::C_Widget,
            IRComponents::C_GuiPosition,
            IRComponents::C_LayoutLeaf,
            AlsoReads<IRComponents::C_WidgetPanel>>("WidgetInputPanelDrag");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_INPUT_PANEL_DRAG_H */
