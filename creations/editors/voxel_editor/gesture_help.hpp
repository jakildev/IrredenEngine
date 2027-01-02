#ifndef IR_VOXEL_EDITOR_GESTURE_HELP_H
#define IR_VOXEL_EDITOR_GESTURE_HELP_H

#include "navigation_preferences.hpp"

#include <irreden/render/components/component_help_overlay.hpp>

#include <vector>

namespace IRVoxelEditor {

// The help overlay's rows for the pointer gestures the editor reads itself:
// `createViewportControllerSystems` and `updateViewportScroll` for the view,
// the loft and line tools for Shift, the shortcut hints for Alt. The engine's
// camera drags are not here; the overlay lists those from their bindings.
inline std::vector<IRComponents::HelpOverlayRow>
editorGestureRows(bool spatialView, NavigationScrollMode scrollMode, bool macOS) {
    std::vector<IRComponents::HelpOverlayRow> rows;
    if (spatialView) {
        rows.push_back({"RIGHT DRAG", "ORBIT CAMERA"});
        rows.push_back({"ALT+SHIFT+DRAG", "ROLL CAMERA"});
        if (scrollMode != NavigationScrollMode::TRACKPAD)
            rows.push_back({"SCROLL WHEEL", "ZOOM CAMERA"});
        // Only the macOS backend tells a trackpad from a wheel; elsewhere a
        // swipe orbits once the preference says the device is a trackpad.
        if (scrollMode == NavigationScrollMode::TRACKPAD ||
            (macOS && scrollMode == NavigationScrollMode::AUTO)) {
            rows.push_back({"SWIPE", "ORBIT CAMERA"});
            rows.push_back({"SHIFT+SWIPE", "PAN CAMERA"});
        }
        if (macOS)
            rows.push_back({"PINCH", "ZOOM CAMERA"});
    } else {
        rows.push_back({"RIGHT DRAG", "TURN CAMERA"});
        rows.push_back({"SCROLL", "ZOOM CAMERA"});
        rows.push_back({"SIDE SCROLL", "TURN CAMERA"});
    }
    rows.push_back({"SHIFT+DRAG", "LINE TOOL: DRAW VERTICALLY"});
    rows.push_back({"SHIFT+DRAG", "LOFT MASK: MIRROR THE CELLS"});
    rows.push_back({"HOLD ALT", "SHOW SHORTCUT KEYS"});
    return rows;
}

} // namespace IRVoxelEditor

#endif // IR_VOXEL_EDITOR_GESTURE_HELP_H
