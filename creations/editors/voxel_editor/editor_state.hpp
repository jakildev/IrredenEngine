#ifndef EDITOR_STATE_H
#define EDITOR_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/depth_tested_primitives.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include "animation.hpp"
#include "array_preview.hpp"
#include "authored_voxel_fingerprint.hpp"
#include "click_orbit.hpp"
#include "construction_grid.hpp"
#include "document_lifecycle.hpp"
#include "document_panel.hpp"
#include "editor_actions_guard.hpp"
#include "editor_docks.hpp"
#include "editor_help_guard.hpp"
#include "editor_layer_manager.hpp"
#include "editor_lua_host.hpp"
#include "editor_shortcut_hints.hpp"
#include "entity_scene.hpp"
#include "fill_ghost.hpp"
#include "hierarchy_panel.hpp"
#include "integer_stepper.hpp"
#include "local_part_edit.hpp"
#include "lod_comparison_panel.hpp"
#include "lod_preview.hpp"
#include "lod_workflow.hpp"
#include "motion_preview.hpp"
#include "motion_preview_panel.hpp"
#include "navigation_preferences.hpp"
#include "palette.hpp"
#include "palette_panel.hpp"
#include "part_edit_history.hpp"
#include "part_size_panel.hpp"
#include "screen_alignment.hpp"
#include "sculpt_panel.hpp"
#include "session_checks/session_check_binding.hpp"
#include "sessions.hpp"
#include "shape_placement.hpp"
#include "shapes_panel.hpp"
#include "symmetry.hpp"
#include "workarea_framing.hpp"
#include "widget_hide_reasons.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace IRVoxelEditor {

constexpr IRMath::ivec3 kDefaultEditableSceneSize{16, 16, 16};
constexpr int kProbeMapCount = 8;
constexpr int kGuiTestShotCount = 21;

struct UndoEdit {
    IREntity::EntityId voxelSet_;
    IRMath::ivec3 localIdx_;
    IRComponents::C_Voxel before_;
    IRComponents::C_Voxel after_;
};

enum class Workspace { SCULPT, ASSEMBLE, GENERATE, ANIMATE, ALL };

struct WorkspaceMember {
    unsigned mask_ = 0;
};

struct BonePaintState {
    bool active_ = false;
    int activeBoneIdx_ = 0;
    std::vector<IREntity::EntityId> boneSwatches_;
    IREntity::EntityId bonePanel_ = IREntity::kNullEntity;
};

struct DockedModulePanel {
    IREntity::EntityId panel_ = IREntity::kNullEntity;
    IRMath::ivec2 pos_ = IRMath::ivec2(0);
};

struct ComponentFieldRow {
    IREntity::EntityId label_ = IREntity::kNullEntity;
    IREntity::EntityId input_ = IREntity::kNullEntity;
    bool checkbox_ = false;
    int field_ = -1;
    bool wasFocused_ = false;
};

struct FillToolState {
    bool dragging_ = false;
    IRMath::ivec3 dragStartWorld_ = {};
    IREntity::EntityId dragStartEntity_ = IREntity::kNullEntity;
    bool ghostVisible_ = false;
    FillGhostBox ghostBox_{};
    IRMath::ivec3 lastEndWorld_ = {};
    bool dragInverted_ = false;
    bool floorPlane_ = false;
    bool verticalLine_ = false;
    IRMath::vec2 startPointer_{0};
    int planeAxis_ = 2;
    int planeSlice_ = 0;
    float planeOffset_ = 0.0f;
};

struct SculptState {
    SculptTool tool_ = SculptTool::BOX;
    bool referenceScene_ = false;
    IRPrefab::Camera::GestureOwnership cameraGesture_;
    bool cameraInputBlocked_ = false;
    bool viewportScrolled_ = false;
    bool showGrid_ = false;
    bool dragging_ = false;
    bool erase_ = false;
    bool paint_ = false;
    int planeAxis_ = 2;
    int planeSlice_ = 0;
    float planeOffset_ = 0.0f;
    IRMath::ivec3 lastCell_{};
    IREntity::EntityId target_ = IREntity::kNullEntity;
    IRMath::Color color_{};
    std::uint8_t bone_ = 0;
    std::vector<bool> visited_;
    std::vector<IREntity::EntityId> buttons_;
    std::string feedback_;
    int highlightedButton_ = -1;
};

struct LoftToolState {
    bool active_ = false;
    std::vector<bool> maskXZ_;
    std::vector<bool> maskYZ_;
};

struct HelpEntry {
    IREntity::EntityId widget_ = IREntity::kNullEntity;
    const char *text_ = nullptr;
};

struct JointToolState {
    bool active_ = false;
    IREntity::EntityId rigRoot_ = IREntity::kNullEntity;
    int activeJointIdx_ = -1;
    std::vector<int> parentIdx_;
    bool bindPoseRecaptured_ = false;
    IREntity::EntityId lastDragHandle_ = IREntity::kNullEntity;
};

struct RecipeHandleState {
    IREntity::EntityId part_ = IREntity::kNullEntity;
    std::size_t recipe_ = 0;
    std::vector<IREntity::EntityId> entities_;
    std::vector<IRMath::vec3> points_;
    int dragHandle_ = -1;
    std::string dragPartId_;
    std::vector<float> pressValues_;
    float dragPlaneDepth_ = 0.0f;
    IRMath::vec3 dragRawPoint_ = IRMath::vec3(0.0f);
};

struct EditorState {
    IRComponents::WidgetFont panelTitleFont_;
    IRComponents::WidgetFont toolbarFont_;
    // The toolbar face's advance and line height the toolbar was last fitted to.
    IRMath::ivec2 toolbarCell_{0};
    IRMath::ivec3 editableSceneSize_ = kDefaultEditableSceneSize;
    IRMath::vec3 editableSceneOrigin_ = deriveSceneOrigin(kDefaultEditableSceneSize);
    NavigationPreferences navigation_;
    float homeZoom_ = 4.0f;
    float scrollZoomRate_ = 0.125f;
    int profileFrames_ = 0;
    int profileFramesSeen_ = 0;
    float profileYawDegrees_ = 30.0f;
    float profileZoom_ = 4.0f;
    bool profileFailed_ = false;
    bool shadowRotationSeeded_ = false;
    AuthoredVoxelFingerprint shadowRotationFingerprint_;
    ScreenAlignmentProbe alignmentProbe_;
    ClickOrbitProbe clickOrbit_;
    int cameraGestureShot_ = -1;
    AuthoredVoxelFingerprint cameraGestureBaseline_;
    AuthoredVoxelFingerprint cameraGestureHeld_;
    AuthoredVoxelFingerprint cameraGestureExpected_;
    int spatialShot_ = -1;
    AuthoredVoxelFingerprint spatialFingerprint_;
    IRMath::vec3 spatialAnchor_{0};
    IRMath::vec2 spatialAnchorWindow_{0};
    IRMath::vec2 spatialAnchorRasterCorrection_{0};
    int spatialPrepareFrames_ = 0;
    IRMath::vec2 spatialCamera_{0};
    bool cameraGestureHistory_ = false;
    IREntity::EntityId regionForeign_ = IREntity::kNullEntity;
    AuthoredVoxelFingerprint regionForeignFingerprint_;
    int alignmentShot_ = -1;
    unsigned alignmentSamplesSeen_ = 0;
    bool alignmentSamplesMatch_ = true;
    std::vector<std::uint8_t> alignmentPixels_;
    IRPrefab::DepthTestedPrimitives authoringPrimitives_;
    std::vector<IRPrefab::WorldPrimitiveVertex> authoringLines_;
    std::vector<IRPrefab::WorldPrimitiveVertex> authoringTriangles_;
    DocumentLifecycle document_;
    DocumentPanel documentPanel_;
    EditorShortcutHints shortcutHints_;
    WidgetHideReasons widgetHideReasons_;
    EditorHelpGuard helpGuard_;
    EditorActionsGuard actionsGuard_;
    bool documentsEnabled_ = false;
    bool documentCloseApproved_ = false;
    bool documentEscapeHandled_ = false;
    std::optional<DocumentLocation> overwriteTarget_;
    MotionPreview motionPreview_;
    MotionPreviewPanel motionPanel_;
    EditorStageView motionView_;
    IREntity::EntityId motionButton_ = IREntity::kNullEntity;
    bool motionPlaying_ = false;
    int motionFocusDelay_ = 0;
    float motionElapsed_ = 0.0f;
    LocalPartEditSession localEdit_;
    EditorStageView localEditView_;
    Workspace workspaceBeforeLocalEdit_ = Workspace::ASSEMBLE;
    IREntity::EntityId localEditButton_ = IREntity::kNullEntity;
    IREntity::EntityId focusButton_ = IREntity::kNullEntity;
    IREntity::EntityId resetViewButton_ = IREntity::kNullEntity;
    IREntity::EntityId resetLayoutButton_ = IREntity::kNullEntity;
    int initialFocusDelay_ = 0;
    std::string documentStatus_;
    IREntity::EntityId helpPanel_ = IREntity::kNullEntity;
    IREntity::EntityId documentStatusLabel_ = IREntity::kNullEntity;
    Workspace workspace_ = Workspace::ALL;
    std::vector<IREntity::EntityId> workspaceButtons_;
    std::unordered_map<IREntity::EntityId, WorkspaceMember> workspaceMembers_;
    HierarchyPanel hierarchy_;
    PartTransformGesture transformGesture_;
    PartLodBandGesture lodGesture_;
    bool suppressPartGesture_ = false;
    std::vector<IREntity::EntityId> paletteSwatches_;
    IREntity::EntityId palettePanel_ = IREntity::kNullEntity;
    int activeSwatchIdx_ = 0;
    EditorPalette palette_;
    PalettePanel paletteUi_;
    EditorDocks docks_;
    ShapesPanel shapesPanel_;
    ShapePlacement shapePlacement_;
    Session::ShapeEraseWorkflowState shapeEraseWorkflow_;
    IREntity::EntityId shapeEraseTarget_ = IREntity::kNullEntity;
    float shapeEraseFootprintPlaneOffset_ = 0.0f;
    LodWorkflowProbe lodWorkflow_;
    bool lodWorkflowPrepared_ = false;
    LodPreviewSession lodPreview_;
    LodCapturePlan lodCapture_;
    LodComparisonPanel lodPreviewPanel_;
    EditorStageView lodView_;
    EditorStageView lodStageView_;
    IREntity::EntityId lodCompareButton_ = IREntity::kNullEntity;
    int lodCaptureSettle_ = 0;
    IRMath::vec3 lodStageCenter_{};
    ArrayPreview arrayPreview_;
    IREntity::EntityId arrayPreviewToggle_ = IREntity::kNullEntity;
    IREntity::EntityId arrayPreviewStatus_ = IREntity::kNullEntity;
    IREntity::EntityId arrayPreviewSource_ = IREntity::kNullEntity;
    Session::ArrayWorkflowProbe arrayWorkflow_;
    int arrayWorkflowShot_ = -1;
    bool arrayPreviewEnabled_ = false;
    bool arrayPreviewRefresh_ = false;
    IREntity::EntityId editableVoxelSet_ = IREntity::kNullEntity;
    std::vector<UndoEdit> pendingStroke_;
    std::vector<IRPrefab::Undo::ContextId> frameUndoContexts_;
    IREntity::EntityId animationPanel_ = IREntity::kNullEntity;
    IREntity::EntityId addFrameButton_ = IREntity::kNullEntity;
    IREntity::EntityId duplicateFrameButton_ = IREntity::kNullEntity;
    BonePaintState bonePaint_;
    AnimationState anim_;
    Session::Id sessionId_ = Session::Id::NONE;
    Session::Recipe session_;
    ModuleHost moduleHost_;
    IRSystem::SystemId widgetLuaDispatchId_ = IRSystem::kNullSystemId;
    std::vector<DockedModulePanel> dockedModulePanels_;
    IREntity::EntityId recipesPanel_ = IREntity::kNullEntity;
    IREntity::EntityId recipeList_ = IREntity::kNullEntity;
    IREntity::EntityId recipeApplyBtn_ = IREntity::kNullEntity;
    std::array<IREntity::EntityId, kRecipeParamRowsPerPage> recipeSliders_{};
    IREntity::EntityId recipePagePrevBtn_ = IREntity::kNullEntity;
    IREntity::EntityId recipePageNextBtn_ = IREntity::kNullEntity;
    IREntity::EntityId recipePageLabel_ = IREntity::kNullEntity;
    int slidersRecipe_ = -1;
    int recipeParamPage_ = 0;
    std::vector<float> recipeParamValues_;
    IREntity::EntityId componentsPanel_ = IREntity::kNullEntity;
    IREntity::EntityId componentList_ = IREntity::kNullEntity;
    IREntity::EntityId componentRootToggle_ = IREntity::kNullEntity;
    IREntity::EntityId componentAttachBtn_ = IREntity::kNullEntity;
    IREntity::EntityId componentDetachBtn_ = IREntity::kNullEntity;
    IREntity::EntityId componentStatusLabel_ = IREntity::kNullEntity;
    std::vector<std::string> componentNames_;
    std::vector<ComponentFieldRow> componentFieldRows_;
    std::string componentFieldRowsKey_;
    int componentFieldPage_ = 0;
    IREntity::EntityId componentPagePrevBtn_ = IREntity::kNullEntity;
    IREntity::EntityId componentPageNextBtn_ = IREntity::kNullEntity;
    IREntity::EntityId componentPageLabel_ = IREntity::kNullEntity;
    SymmetryState symmetry_;
    bool eraseMode_ = false;
    bool transformMode_ = false;
    bool classPaintMode_ = false;
    IRSystem::SystemId gizmoHoverSystem_ = IRSystem::kNullSystemId;
    IRSystem::SystemId gizmoDragSystem_ = IRSystem::kNullSystemId;
    FillToolState fillTool_;
    SculptState sculpt_;
    LoftToolState loftTool_;
    std::array<IRVideo::GuiInputEvent, kProbeMapCount> probeMapMoves_ = {{
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
    }};
    IRPrefab::GuiTest::LatchState guiAssertLatch_;
    int sessionAssertShotIndex_ = -1;
    int sessionAssertFrame_ = 0;
    std::array<IRVideo::GuiTestShot, kGuiTestShotCount> standingShots_{};
    std::array<std::vector<IRPrefab::GuiTest::Assertion>, kGuiTestShotCount> shotAssertions_;
    // Predicate contexts point into this, so it must not relocate its elements.
    std::deque<SessionCheckBinding> checkBindings_;
    float probePanPeakSpeed_ = 0.0f;
    EditorLayerManager layerManager_;
    IREntity::EntityId sceneVoxelSetEntity_ = IREntity::kNullEntity;
    IREntity::EntityId scrubberSlider_ = IREntity::kNullEntity;
    IREntity::EntityId fpsSlider_ = IREntity::kNullEntity;
    IREntity::EntityId layerPanel_ = IREntity::kNullEntity;
    IREntity::EntityId layerList_ = IREntity::kNullEntity;
    IREntity::EntityId layerVisCheckbox_ = IREntity::kNullEntity;
    IREntity::EntityId layerAddBtn_ = IREntity::kNullEntity;
    IREntity::EntityId layerDelBtn_ = IREntity::kNullEntity;
    EntityScene entityScene_;
    bool entitySceneMode_ = false;
    IREntity::EntityId partsPanel_ = IREntity::kNullEntity;
    IREntity::EntityId partsList_ = IREntity::kNullEntity;
    IREntity::EntityId partRemoveButton_ = IREntity::kNullEntity;
    std::vector<const EditorPart *> rotationGroupScratch_;
    std::vector<IRComponents::C_VoxelSetNew *> rotationSetScratch_;
    IREntity::EntityId arrayPanel_ = IREntity::kNullEntity;
    IREntity::EntityId arrayTypeList_ = IREntity::kNullEntity;
    IREntity::EntityId arrayCountSlider_ = IREntity::kNullEntity;
    IREntity::EntityId arrayDistanceSlider_ = IREntity::kNullEntity;
    IREntity::EntityId arrayStepYSlider_ = IREntity::kNullEntity;
    IREntity::EntityId arrayStepZSlider_ = IREntity::kNullEntity;
    IREntity::EntityId arrayYawSlider_ = IREntity::kNullEntity;
    IREntity::EntityId arrayApplyButton_ = IREntity::kNullEntity;
    IREntity::EntityId lodPanel_ = IREntity::kNullEntity;
    IREntity::EntityId lodFineSlider_ = IREntity::kNullEntity;
    IREntity::EntityId lodCoarseSlider_ = IREntity::kNullEntity;
    IREntity::EntityId lodTierSlider_ = IREntity::kNullEntity;
    IREntity::EntityId lodFollowCheckbox_ = IREntity::kNullEntity;
    IREntity::EntityId partModeDropdown_ = IREntity::kNullEntity;
    int modePreviewBaseCanvasCount_ = 0;
    IREntity::EntityId partSizePanel_ = IREntity::kNullEntity;
    std::array<IntegerStepper, kPartSizeAxisCount> partDimensions_;
    IREntity::EntityId createSizedPart_ = IREntity::kNullEntity;
    IREntity::EntityId partSizeReadout_ = IREntity::kNullEntity;
    IREntity::EntityId fillModeLabel_ = IREntity::kNullEntity;
    IREntity::EntityId bakePanel_ = IREntity::kNullEntity;
    IREntity::EntityId bakeShapeList_ = IREntity::kNullEntity;
    IREntity::EntityId bakeParam1Slider_ = IREntity::kNullEntity;
    IREntity::EntityId bakeParam2Slider_ = IREntity::kNullEntity;
    IREntity::EntityId bakeButton_ = IREntity::kNullEntity;
    IREntity::EntityId skeletonPanel_ = IREntity::kNullEntity;
    IREntity::EntityId skeletonList_ = IREntity::kNullEntity;
    IREntity::EntityId jointRenameInput_ = IREntity::kNullEntity;
    IREntity::EntityId jointRenameBtn_ = IREntity::kNullEntity;
    IREntity::EntityId jointReparentInput_ = IREntity::kNullEntity;
    IREntity::EntityId jointReparentBtn_ = IREntity::kNullEntity;
    std::vector<HelpEntry> helpEntries_;
    std::vector<IRMath::ivec3> mirrorScratch_;
    JointToolState jointTool_;
    RecipeHandleState recipeHandles_;
    std::unordered_map<std::string, int> editorActionRuns_;
};

} // namespace IRVoxelEditor

#endif // EDITOR_STATE_H
