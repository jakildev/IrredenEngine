#include <voxel_editor/gesture_help.hpp>

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

namespace {

using IRVoxelEditor::editorGestureRows;
using IRVoxelEditor::NavigationScrollMode;
using Rows = std::vector<IRComponents::HelpOverlayRow>;

// The body of the only row for @p binding, or "" when there is none.
std::string bodyOf(const Rows &rows, std::string_view binding) {
    std::string body;
    for (const auto &row : rows) {
        if (row.binding_ == binding) {
            EXPECT_TRUE(body.empty()) << binding << " is listed twice";
            body = row.body_;
        }
    }
    return body;
}

TEST(VoxelEditorGestureHelp, SpatialViewFollowsTheScrollDevice) {
    const Rows macAuto = editorGestureRows(true, NavigationScrollMode::AUTO, true);
    EXPECT_EQ(bodyOf(macAuto, "RIGHT DRAG"), "ORBIT CAMERA");
    EXPECT_EQ(bodyOf(macAuto, "SCROLL WHEEL"), "ZOOM CAMERA");
    EXPECT_EQ(bodyOf(macAuto, "SWIPE"), "ORBIT CAMERA");
    EXPECT_EQ(bodyOf(macAuto, "SHIFT+SWIPE"), "PAN CAMERA");
    EXPECT_EQ(bodyOf(macAuto, "PINCH"), "ZOOM CAMERA");

    const Rows macWheel = editorGestureRows(true, NavigationScrollMode::WHEEL, true);
    EXPECT_EQ(bodyOf(macWheel, "SCROLL WHEEL"), "ZOOM CAMERA");
    EXPECT_EQ(bodyOf(macWheel, "SWIPE"), "");
    EXPECT_EQ(bodyOf(macWheel, "PINCH"), "ZOOM CAMERA");

    const Rows otherAuto = editorGestureRows(true, NavigationScrollMode::AUTO, false);
    EXPECT_EQ(bodyOf(otherAuto, "SCROLL WHEEL"), "ZOOM CAMERA");
    EXPECT_EQ(bodyOf(otherAuto, "SWIPE"), "");
    EXPECT_EQ(bodyOf(otherAuto, "PINCH"), "");

    const Rows otherTrackpad = editorGestureRows(true, NavigationScrollMode::TRACKPAD, false);
    EXPECT_EQ(bodyOf(otherTrackpad, "SCROLL WHEEL"), "");
    EXPECT_EQ(bodyOf(otherTrackpad, "SWIPE"), "ORBIT CAMERA");
}

TEST(VoxelEditorGestureHelp, LegacyViewTurnsAndZoomsOnly) {
    const Rows rows = editorGestureRows(false, NavigationScrollMode::AUTO, true);
    EXPECT_EQ(bodyOf(rows, "RIGHT DRAG"), "TURN CAMERA");
    EXPECT_EQ(bodyOf(rows, "SCROLL"), "ZOOM CAMERA");
    EXPECT_EQ(bodyOf(rows, "SIDE SCROLL"), "TURN CAMERA");
    EXPECT_EQ(bodyOf(rows, "PINCH"), "");
    EXPECT_EQ(bodyOf(rows, "ALT+SHIFT+DRAG"), "");
}

TEST(VoxelEditorGestureHelp, NoRowRepeatsAnEngineCameraDrag) {
    for (const bool spatial : {true, false}) {
        for (const auto &row : editorGestureRows(spatial, NavigationScrollMode::AUTO, true)) {
            EXPECT_EQ(row.binding_.find("LEFT DRAG"), std::string::npos) << row.binding_;
            EXPECT_EQ(row.binding_.find("MIDDLE DRAG"), std::string::npos) << row.binding_;
        }
    }
}

} // namespace
