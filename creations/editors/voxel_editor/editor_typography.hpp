#ifndef EDITOR_TYPOGRAPHY_H
#define EDITOR_TYPOGRAPHY_H

#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widgets.hpp>

#include <string>

namespace IRVoxelEditor {
// Panel titles draw the bold strike at this size.
inline constexpr int kPanelTitleSizePx = 16;

inline IREntity::EntityId makeEditorPanel(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string title = "",
    IRComponents::WidgetFont font = {},
    bool drawBorder = true,
    int zOrder = 0
) {
    return IRPrefab::Widget::makePanel(pos, size, std::move(title), drawBorder, zOrder, font);
}

// The spec a widget of `size` with no font of its own draws in on the current
// text route: the theme face when it draws natively, else the lattice set.
inline IRPrefab::Text::TextSpec widgetTextNow(IRRender::TextSize size) {
    const auto themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    return IRPrefab::Widget::detail::widgetTextSpec(themeText, size);
}

// `text`, or its longest prefix plus "..." that measures within `width` texels.
inline std::string clipToWidth(std::string text, int width, const IRPrefab::Text::TextSpec &spec) {
    if (IRPrefab::Text::measure(text, spec).size_.x <= width)
        return text;
    while (!text.empty() && IRPrefab::Text::measure(text + "...", spec).size_.x > width)
        text.pop_back();
    return text + "...";
}
} // namespace IRVoxelEditor

#endif
