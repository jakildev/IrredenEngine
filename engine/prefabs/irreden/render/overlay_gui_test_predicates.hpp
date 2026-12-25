#ifndef OVERLAY_GUI_TEST_PREDICATES_H
#define OVERLAY_GUI_TEST_PREDICATES_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/help_overlay.hpp>

#include <string>

namespace IRPrefab::GuiTest {

struct PanelProbe {
    IRPrefab::GuiRect (*rect)();
};

inline bool panelInsideCanvasPredicate(const void *context, std::string &actual) {
    const IRPrefab::GuiRect panel = static_cast<const PanelProbe *>(context)->rect();
    const IRMath::ivec2 canvas =
        IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(IRRender::getCanvas("gui"))
            .size_;
    actual = "panel=" + std::to_string(panel.pos_.x) + "," + std::to_string(panel.pos_.y) + "+" +
             std::to_string(panel.size_.x) + "x" + std::to_string(panel.size_.y) +
             " canvas=" + std::to_string(canvas.x) + "x" + std::to_string(canvas.y);
    return panel.size_.x > 0 && panel.size_.y > 0 && panel.pos_.x >= 0 && panel.pos_.y >= 0 &&
           panel.pos_.x + panel.size_.x <= canvas.x && panel.pos_.y + panel.size_.y <= canvas.y;
}

inline bool helpOverlayTitleRowSpacingPredicate(const void *, std::string &actual) {
    const int about =
        IRPrefab::HelpOverlay::sectionLineRange(IRPrefab::HelpOverlay::Section::ABOUT).first;
    const int command = IRPrefab::HelpOverlay::firstCommandLine();
    const IRPrefab::GuiRect aboutHeading = IRPrefab::HelpOverlay::textLineRect(about);
    const IRPrefab::GuiRect title = IRPrefab::HelpOverlay::textLineRect(about + 2);
    const IRPrefab::GuiRect commandHeading = IRPrefab::HelpOverlay::textLineRect(command);
    const IRPrefab::GuiRect firstCommand = IRPrefab::HelpOverlay::textLineRect(command + 1);
    const int titleOffset = title.pos_.y - aboutHeading.pos_.y;
    const int bodyRowHeight = firstCommand.pos_.y - commandHeading.pos_.y;
    actual = "title-offset=" + std::to_string(titleOffset) +
             " body-row-height=" + std::to_string(bodyRowHeight);
    return aboutHeading.size_.x > 0 && title.size_.x > 0 && commandHeading.size_.x > 0 &&
           firstCommand.size_.x > 0 && titleOffset == 2 * bodyRowHeight;
}

} // namespace IRPrefab::GuiTest

#endif // OVERLAY_GUI_TEST_PREDICATES_H
