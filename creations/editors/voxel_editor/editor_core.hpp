#ifndef EDITOR_CORE_H
#define EDITOR_CORE_H

#include "editor_state.hpp"

#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/cursor_pivot.hpp>

#include <array>

namespace IRVoxelEditor {

extern EditorState g_editor;

inline constexpr float kRotationSensitivity = 0.004f;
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
bool documentInteractionBlocked();
bool authoringInteractionBlocked();
bool canStartEditorCameraGesture();
bool pushDocumentUndo(IRPrefab::Undo::Record record);
void syncLodBandSliders();
void setLodTierPin(std::optional<IRRender::LodLevel> tier);
void syncPartModeDropdown();
void setSelectedPartRotationMode(IRComponents::RotationMode mode);
void syncPartSizeReadout();
void reseatEditorMirrorAxes();
void syncAnimationControls();
void refreshLocalPartEdit();
void enterEntitySceneMode();
void commitPartCreation(std::vector<IREntity::EntityId> created);
void stopMotionPreview();

} // namespace IRVoxelEditor

#endif // EDITOR_CORE_H
