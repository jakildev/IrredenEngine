#include <irreden/render/presented_main_color.hpp>

#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/render_manager.hpp>

namespace IRRender {

namespace {

PresentedMainColorSlot *g_headlessPresentedMainColorSlot = nullptr;

PresentedMainColorSlot *presentedMainColorSlotOrNull() {
    return g_renderManager != nullptr ? &g_renderManager->presentedMainColorSlot()
                                      : g_headlessPresentedMainColorSlot;
}

} // namespace

void setHeadlessPresentedMainColorSlot(PresentedMainColorSlot *slot) {
    g_headlessPresentedMainColorSlot = slot;
}

void publishPresentedMainColor(const Texture2D *color) {
    if (PresentedMainColorSlot *slot = presentedMainColorSlotOrNull()) {
        slot->publish(color, IRSystem::getEventTickCount(IRTime::Events::RENDER));
    }
}

const Texture2D *presentedMainColorOrNull() {
    const PresentedMainColorSlot *slot = presentedMainColorSlotOrNull();
    return slot != nullptr ? slot->colorOrNull(IRSystem::getEventTickCount(IRTime::Events::RENDER))
                           : nullptr;
}

} // namespace IRRender
