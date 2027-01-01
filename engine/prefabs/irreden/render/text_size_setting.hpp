#ifndef IR_PREFAB_TEXT_SIZE_SETTING_H
#define IR_PREFAB_TEXT_SIZE_SETTING_H

#include <irreden/ir_entity.hpp>

#include <irreden/common/settings_registry.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/text_size_steps.hpp>

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::Text {

// The settings-menu label of the text size row.
constexpr const char *kTextSizeSettingName = "TEXT SIZE";

namespace detail {

// The list the text size row shows: the default font's `strikeSizes` at the
// text scale `textScale` returns, read one entry at a time so that a menu
// frame allocates nothing.
struct TextSizeList {
    const IRComponents::C_FontLibrary *fonts_ = nullptr;
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int textScale_ = 1;

    // The entry next above `sizePx`, 0 past the last. `above(0)` is the first.
    int above(int sizePx) const {
        return fonts_ == nullptr ? 0 : strikeSizeAbove(*fonts_, font_, textScale_, sizePx);
    }
};

inline TextSizeList textSizeList() {
    return {IREntity::singletonOrNull<IRComponents::C_FontLibrary>(), defaultFont(), textScale()};
}

} // namespace detail

// Registers the default text size as a settings-menu row, and makes the
// default size keep to the sizes it lists (the widget theme's
// `snapSizeToStrikes_`). The row lists the sizes the default font draws from a
// strike of its own at the text scale, so the list changes with the text
// scale. A choice is the size asked for: at a text scale that does not list
// it, text draws at the nearest size that is listed, the smaller of two
// equally near, and the row shows that one. A default font with no strikes
// (the lattice sets, a family with an outline source) lists nothing. The
// choice lasts for the run, like the text scale. Register during init, after
// the row it should follow.
inline void registerTextSizeSetting() {
    if (IRPrefab::Settings::registry().find(kTextSizeSettingName) != nullptr) {
        return;
    }
    IRPrefab::Widget::defaultTheme().snapSizeToStrikes_ = true;
    IRPrefab::Settings::registerLiveEnum(
        kTextSizeSettingName,
        [](std::vector<std::string> &labels) {
            const detail::TextSizeList sizes = detail::textSizeList();
            bool changed = false;
            std::size_t count = 0;
            for (int size = sizes.above(0); size != 0; size = sizes.above(size), ++count) {
                char digits[12];
                const char *const end = std::to_chars(digits, digits + sizeof(digits), size).ptr;
                const std::string_view label{digits, static_cast<std::size_t>(end - digits)};
                if (count == labels.size()) {
                    labels.emplace_back(label);
                    changed = true;
                } else if (labels[count] != label) {
                    labels[count] = label;
                    changed = true;
                }
            }
            if (labels.size() != count) {
                labels.resize(count);
                changed = true;
            }
            return changed;
        },
        [] {
            const detail::TextSizeList sizes = detail::textSizeList();
            const int drawn = defaultDrawnSizePx();
            int index = 0;
            for (int size = sizes.above(0); size != 0; size = sizes.above(size), ++index) {
                if (size == drawn) {
                    return index;
                }
            }
            return -1;
        },
        [](int index) {
            const detail::TextSizeList sizes = detail::textSizeList();
            int size = sizes.above(0);
            for (; index > 0 && size != 0; --index) {
                size = sizes.above(size);
            }
            if (index == 0 && size != 0) {
                setDefault(defaultFont(), size);
            }
        },
        "Size of interface text, from the sizes the font draws sharp at the text scale."
    );
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_SIZE_SETTING_H */
