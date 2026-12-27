#ifndef EDITOR_CORE_H
#define EDITOR_CORE_H

#include "editor_state.hpp"

#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/cursor_pivot.hpp>

#include <array>

namespace IRVoxelEditor {

inline constexpr float kRotationSensitivity = 0.004f;
// Reserve capacity for the per-stroke edits vector at stroke-begin so
// the per-voxel write hot path doesn't allocate. The brush is
// single-voxel; the reserve is a high-water-mark sized for a drag-paint
// stroke.
inline constexpr std::size_t kUndoStrokeReserve = 1024;

struct RotateParams {
    IRPrefab::CursorPivot::OrbitAnchor anchor_;
    IRPrefab::CursorPivot::FocusOptions focusOptions_;
    bool dragging_ = false;
    IRPrefab::Camera::GestureOwnership buttonNavigation_;
    bool scrollOrbit_ = false;
    IRTime::TimePoint lastScroll_{};
    float startMouseX_ = 0.0f;
    float startYaw_ = 0.0f;
    IRMath::vec2 startMouse_{0};
    IRMath::OrbitAngles startOrbit_{};
    IRInput::KeyMouseButtons dragButton_ = IRInput::kMouseButtonRight;
    std::array<bool, 2> pointerStream_{};
    std::array<bool, 2> pointerOwned_{};
};

IRRender::LodLevel lodLevelFromSlider(IREntity::EntityId slider);
bool documentInteractionBlocked(const EditorState &editor);
bool authoringInteractionBlocked(const EditorState &editor);
bool canStartEditorCameraGesture(const EditorState &editor);
bool pushDocumentUndo(EditorState &editor, IRPrefab::Undo::Record record);
void syncLodBandSliders(const EditorState &editor);
void setLodTierPin(EditorState &editor, std::optional<IRRender::LodLevel> tier);
void syncPartModeDropdown(const EditorState &editor);
void setSelectedPartRotationMode(EditorState &editor, IRComponents::RotationMode mode);
void syncPartSizeReadout(const EditorState &editor);
void reseatEditorMirrorAxes(EditorState &editor);
void syncAnimationControls(const EditorState &editor);
void refreshLocalPartEdit(EditorState &editor);
void enterEntitySceneMode(EditorState &editor);
void commitPartCreation(EditorState &editor, std::vector<IREntity::EntityId> created);

} // namespace IRVoxelEditor

#endif // EDITOR_CORE_H
