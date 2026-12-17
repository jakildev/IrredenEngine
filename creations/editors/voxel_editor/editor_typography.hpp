#ifndef EDITOR_TYPOGRAPHY_H
#define EDITOR_TYPOGRAPHY_H

#include <irreden/render/widgets.hpp>

namespace IRVoxelEditor {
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
} // namespace IRVoxelEditor

#endif
