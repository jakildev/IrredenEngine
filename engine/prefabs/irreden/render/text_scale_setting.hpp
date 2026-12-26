#ifndef IR_PREFAB_TEXT_SCALE_SETTING_H
#define IR_PREFAB_TEXT_SCALE_SETTING_H

#include <irreden/common/settings_registry.hpp>
#include <irreden/render/text.hpp>

namespace IRPrefab::Text {

// The settings-menu label of the text scale row.
constexpr const char *kTextScaleSettingName = "TEXT SCALE";

// Registers the text scale as a settings-menu row: AUTO follows the display,
// and 1 to 4 pin it. Its value is the `gui_text_scale` setting itself, so a
// config value above 4 reads as the menu's placeholder. A change takes effect
// at the next frame boundary. Register during init, with the other settings.
inline void registerTextScaleSetting() {
    if (IRPrefab::Settings::registry().find(kTextScaleSettingName) != nullptr) {
        return;
    }
    IRPrefab::Settings::registerEnum(
        kTextScaleSettingName,
        {"AUTO", "1", "2", "3", "4"},
        [] { return textScaleSetting(); },
        [](int scale) { setTextScale(scale); },
        "Size of interface text. Auto follows the display."
    );
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_SCALE_SETTING_H */
