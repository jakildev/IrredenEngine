#ifndef IR_VOXEL_EDITOR_SCULPT_PANEL_H
#define IR_VOXEL_EDITOR_SCULPT_PANEL_H

#include <irreden/ir_math.hpp>

#include <array>
#include <optional>

namespace IRVoxelEditor {

enum class SculptTool { BRUSH, PAINT, BOX, LINE, BUCKET, PICKER };

struct SculptToolbarButton {
    const char *label_;
    int left_;
    int width_;
    std::optional<SculptTool> tool_;
    int shortcutNumber_ = 0;
};

// Array indices are stable gesture IDs used by editor sessions.
inline constexpr std::array<SculptToolbarButton, 12> kSculptButtons{{
    {"Brush", 4, 72, SculptTool::BRUSH, 1},
    {"Erase", 80, 72, SculptTool::BRUSH, 2},
    {"Recolor", 156, 88, SculptTool::PAINT, 3},
    {"FILL BOX IN CURRENT PART", 662, 200, SculptTool::BOX},
    {"Line", 540, 64, SculptTool::LINE, 7},
    {"New part", 1184, 84, std::nullopt},
    {"Undo", 1272, 60, std::nullopt},
    {"Redo", 1336, 60, std::nullopt},
    {"Grid", 1400, 60, std::nullopt},
    {"Bucket", 248, 80, SculptTool::BUCKET, 4},
    {"Color picker", 332, 120, SculptTool::PICKER, 5},
    {"Shapes", 456, 80, std::nullopt, 6},
}};
constexpr IRMath::ivec2 kSculptToolbarPos{4, 58};
constexpr IRMath::ivec2 kSculptToolbarSize{1456, 24};
constexpr IRMath::ivec2 kBoxFillButtonPos{662, 456};
constexpr IRMath::ivec2 sculptButtonPos(int index) {
    return index == 3 ? kBoxFillButtonPos
                      : IRMath::ivec2(kSculptButtons[index].left_, kSculptToolbarPos.y);
}
constexpr IRMath::ivec2 sculptButtonSize(int index) {
    return {kSculptButtons[index].width_, index == 3 ? 18 : kSculptToolbarSize.y};
}
constexpr IRMath::vec2 sculptButtonCenter(int index) {
    return IRMath::vec2(sculptButtonPos(index)) + IRMath::vec2(sculptButtonSize(index)) * 0.5f;
}

} // namespace IRVoxelEditor

#endif /* IR_VOXEL_EDITOR_SCULPT_PANEL_H */
