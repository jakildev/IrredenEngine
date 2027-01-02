#include "construction.hpp"

#include "../document/document.hpp"
#include "../panels/panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

void initEntities(EditorState &editor) {

    // Pre-size the in-flight stroke buffer so a click's append doesn't
    // pay a first-time allocation cost.
    editor.pendingStroke_.reserve(IRVoxelEditor::kUndoStrokeReserve);
    IRVoxelEditor::clearUndoHistory(editor);

    // An entity-authoring session builds on a bare stage — nothing but the
    // editable set — so its captures show the entity alone and no gizmo handle
    // is drawn over a cell the recipe clicks. The edit pick passes through the
    // reference furniture below (floor slab, axis bars, centre cube, perimeter
    // gizmos, starter rig, satellite sets) either way; a session that proves
    // exactly that asks for it with referenceFurniture_.
    const bool ordinaryWorkspace =
        (editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         !editor.sculpt_.referenceScene_) ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::SCULPT_WORKFLOW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::CAMERA_GESTURES ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::HELP_TEXT ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::LOD_WORKFLOW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::SPATIAL_NAVIGATION ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_WORKFLOW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::ACTIONS_RESTART;
    editor.sculpt_.tool_ =
        ordinaryWorkspace ? IRVoxelEditor::SculptTool::BRUSH : IRVoxelEditor::SculptTool::BOX;
    editor.sculpt_.showGrid_ = ordinaryWorkspace;
    editor.workspace_ =
        ordinaryWorkspace ? IRVoxelEditor::Workspace::SCULPT : IRVoxelEditor::Workspace::ALL;
    const bool sessionScene =
        ordinaryWorkspace || (editor.sessionId_ != IRVoxelEditor::Session::Id::NONE &&
                              !editor.session_.referenceFurniture_);
    const bool legacyView = IREngine::args().getFlag("--legacy-view") ||
                            editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL;
    IRPrefab::Camera::setSpatialViewEnabled(!legacyView);
    IRPrefab::Camera::setZoomContinuous(true);
    if (ordinaryWorkspace)
        IRRender::setCameraZoom(4.0f);

    constexpr float kFloorZ = 2.0f;

    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(40.0f, 40.0f, 1.0f, 0.0f),
                Color{55, 60, 75, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(16.0f, 0.5f, 0.5f, 0.0f),
                Color{180, 60, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(0.5f, 16.0f, 0.5f, 0.0f),
                Color{60, 180, 60, 255}
            }
        );

        IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 0.0f)},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(1.5f, 1.5f, 1.5f, 0.0f),
                Color{220, 220, 240, 255}
            }
        );
    }

    // Gizmo primitives around the perimeter: visual references for the
    // gizmo render pass.
    if (!sessionScene) {
        IREntity::EntityId translateGizmo = IRPrefab::Gizmo::createTranslateGizmo();
        IREntity::getComponent<C_LocalTransform>(translateGizmo).translation_ =
            vec3(-12.0f, 12.0f, -3.0f);

        IREntity::EntityId rotateGizmo = IRPrefab::Gizmo::createRotateGizmo();
        IREntity::getComponent<C_LocalTransform>(rotateGizmo).translation_ =
            vec3(12.0f, 12.0f, -3.0f);

        IREntity::EntityId scaleGizmo = IRPrefab::Gizmo::createScaleGizmo();
        IREntity::getComponent<C_LocalTransform>(scaleGizmo).translation_ =
            vec3(-12.0f, -12.0f, -3.0f);

        IREntity::EntityId jointMarker = IRPrefab::Gizmo::createJointMarker();
        IREntity::getComponent<C_LocalTransform>(jointMarker).translation_ =
            vec3(8.0f, -12.0f, -3.0f);

        IREntity::EntityId bindPointMarker = IRPrefab::Gizmo::createBindPointMarker();
        IREntity::getComponent<C_LocalTransform>(bindPointMarker).translation_ =
            vec3(12.0f, -12.0f, -3.0f);

        IREntity::EntityId ikMarker = IRPrefab::Gizmo::createIKMarker();
        IREntity::getComponent<C_LocalTransform>(ikMarker).translation_ =
            vec3(16.0f, -12.0f, -3.0f);
    }

    // Joint-authoring starter rig — a short bone chain so the
    // feature is visible on launch and in auto-screenshots (same spirit as the
    // perimeter gizmo references above). Author more with J (toggle mode) + B
    // (add joint); R starts a new chain off the rig root.
    if (!sessionScene)
        IRVoxelEditor::seedDemoSkeleton(editor);

    // Editable voxel set — the place/erase target. Allocated empty
    // (default color, alpha=255 so cells are active at start) then
    // every voxel is deactivated so the user starts from an empty
    // scene. A single floor row stays activated as a "ground" for the
    // first click to land on. The size is a named constant on the
    // editor side, not hardcoded inline.
    editor.editableVoxelSet_ = IREntity::createEntity(
        C_LocalTransform{editor.editableSceneOrigin_},
        C_VoxelSetNew{editor.editableSceneSize_, Color{200, 200, 210, 255}}
    );
    editor.sceneVoxelSetEntity_ = editor.editableVoxelSet_;
    {
        auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
        const int sx = set.size_.x;
        const int sy = set.size_.y;
        const int sz = set.size_.z;
        editor.loftTool_.maskXZ_.assign(static_cast<std::size_t>(sx * sz), false);
        editor.loftTool_.maskYZ_.assign(static_cast<std::size_t>(sy * sz), false);
        set.deactivateAll();
        // Ground plane at z == size_.z - 1: flat gray, gives the user
        // something to click before placing any voxels themselves.
        if (!ordinaryWorkspace)
            set.fillPlane(2, set.size_.z - 1, Color{120, 120, 130, 255});
        if (editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS)
            IRVoxelEditor::Session::seedMaterialTools(set);
    }

    // Smaller satellite voxel sets — reference furniture a click passes
    // through, with fixed colors so they read as distinct from the editable
    // set.
    if (!sessionScene) {
        IREntity::createEntity(
            C_LocalTransform{vec3(-16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{120, 180, 240, 255}},
            C_EditorReference{}
        );
        IREntity::createEntity(
            C_LocalTransform{vec3(16.0f, 0.0f, -6.0f)},
            C_VoxelSetNew{ivec3(4, 4, 4), Color{240, 180, 120, 255}},
            C_EditorReference{}
        );
    }

    // Render the GUI at native framebuffer resolution so panels/text are
    // small and crisp instead of the coarse iso-canvas default. The editor
    // lays its widgets out relative to the resulting GUI canvas size below.
    IRRender::setGuiCanvasFullResolution();
    auto &theme = IRPrefab::Widget::defaultTheme();
    theme.borderThickness_ = 1;
    theme.backgroundIdle_ = Color{36, 52, 69, 255};
    theme.backgroundHover_ = Color{41, 85, 98, 255};
    theme.backgroundPressed_ = Color{25, 101, 104, 255};
    theme.panelBackground_ = Color{18, 25, 35, 248};
    theme.panelTitleBackground_ = Color{32, 47, 62, 255};
    theme.borderIdle_ = Color{69, 87, 105, 255};
    theme.borderHover_ = Color{108, 218, 207, 255};
    theme.borderFocused_ = theme.borderHover_;
    theme.focusRing_ = theme.borderFocused_;
    theme.textIdle_ = Color{231, 239, 247, 255};
    theme.textDisabled_ = Color{148, 166, 185, 255};
    theme.listRowSelected_ = Color{28, 94, 101, 255};
    theme.listRowHover_ = theme.backgroundHover_;
    const IRComponents::WidgetFont toolbarFont{theme.font_, 16};
    editor.toolbarFont_ = toolbarFont;
    const IRRender::FontId panelTitleFont =
        IRPrefab::Text::loadFont("data/fonts/irreden_mono/irreden_mono_10x16b.bdf");
    IR_ASSERT(
        panelTitleFont != IRRender::kInvalidFontId,
        "Voxel editor panel titles require Irreden Mono Bold"
    );
    editor.panelTitleFont_ = {panelTitleFont, IRVoxelEditor::kPanelTitleSizePx};

    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));

    editor.paletteUi_.create(
        IRVoxelEditor::kPalettePanelPos,
        IRVoxelEditor::kPalettePanelSize,
        editor.panelTitleFont_
    );
    editor.palettePanel_ = editor.paletteUi_.panel();
    // Equal z orders break ties by archetype traversal, which attaching hover help can change.
    IREntity::getComponent<C_Widget>(editor.palettePanel_).zOrder_ = -1;
    editor.paletteSwatches_.assign(
        editor.paletteUi_.swatches().begin(),
        editor.paletteUi_.swatches().end()
    );

    editor.docks_.add(
        "palette",
        editor.palettePanel_,
        IRVoxelEditor::DockSide::LEFT,
        editor.paletteUi_.widgets()
    );
    auto dockBefore = editor.docks_.before();

    // panel. Frame scrubber: drag to navigate frames smoothly. FPS slider:
    // drag to adjust playback speed (1–30 FPS). Both update in real time;
    // keyboard nav (Left/Right) and playback keep the scrubber thumb in sync.
    editor.animationPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kAnimPanelPos,
        IRVoxelEditor::kAnimPanelSize,
        "ANIM",
        editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(editor.animationPanel_, C_HitBox2DGui{kAnimPanelSize});
    editor.scrubberSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kScrubberSliderGeometry.pos_,
        IRVoxelEditor::kScrubberSliderGeometry.size_,
        "FRAME",
        IRVoxelEditor::kScrubberSliderMinValue,
        static_cast<float>(editor.anim_.frameCount() - 1),
        0.0f
    );
    editor.fpsSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kFpsSliderGeometry.pos_,
        IRVoxelEditor::kFpsSliderGeometry.size_,
        "FPS",
        IRVoxelEditor::kFpsSliderMinValue,
        IRVoxelEditor::kFpsSliderMaxValue,
        editor.anim_.fps_
    );

    editor.addFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kAddFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "ADD"
    );
    editor.duplicateFrameButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kDuplicateFrameButtonPos,
        IRVoxelEditor::kFrameButtonSize,
        "DUP"
    );
    IRVoxelEditor::syncAnimationControls(editor);

    editor.docks_
        .collect("animation", editor.animationPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    // Layer panel — second column alongside the PALETTE panel.
    // The list shows all layers with a "[H]" suffix on hidden ones. The
    // visibility checkbox and add/delete buttons are below the list. Keyboard
    // shortcuts K/[/]/H still work; the panel just makes the state visible.
    constexpr ivec2 kLayerPanelPos{4, 558};
    constexpr ivec2 kLayerPanelSize{120, 96};
    editor.layerPanel_ = IRVoxelEditor::makeEditorPanel(
        kLayerPanelPos,
        kLayerPanelSize,
        "LAYERS",
        editor.panelTitleFont_
    );
    IREntity::setComponent(editor.layerPanel_, IRComponents::C_HitBox2DGui{kLayerPanelSize});
    IREntity::getComponent<IRComponents::C_Widget>(editor.layerPanel_).zOrder_ = -1;

    editor.layerList_ = IRPrefab::Widget::makeList(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 18),
        ivec2(112, 52),
        {"default"},
        0,
        13
    );
    // The checkbox is wide enough for its box, the gap and "visible"; the two
    // narrow buttons take the rest of the row.
    editor.layerVisCheckbox_ = IRPrefab::Widget::makeCheckbox(
        ivec2(kLayerPanelPos.x + 4, kLayerPanelPos.y + 74),
        ivec2(80, 14),
        "visible",
        true
    );
    editor.layerAddBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 86, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "+"
    );
    editor.layerDelBtn_ = IRPrefab::Widget::makeButton(
        ivec2(kLayerPanelPos.x + 102, kLayerPanelPos.y + 74),
        ivec2(14, 14),
        "-"
    );

    editor.docks_.collect("layers", editor.layerPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    editor.partsPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartsPanelPos,
        IRVoxelEditor::kPartsPanelSize,
        "PARTS",
        editor.panelTitleFont_
    );
    IREntity::setComponent(
        editor.partsPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartsPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(editor.partsPanel_).zOrder_ = -1;
    editor.partsList_ = IRPrefab::Widget::makeList(
        IRVoxelEditor::kPartsListPos,
        IRVoxelEditor::kPartsListSize,
        {},
        -1,
        IRVoxelEditor::kPartsListItemHeight
    );
    editor.partModeDropdown_ = IRPrefab::Widget::makeDropdown(
        IRVoxelEditor::kPartModeDropdownPos,
        IRVoxelEditor::kPartModeDropdownSize,
        IRVoxelEditor::partModeItems(),
        0,
        IRVoxelEditor::kPartModeDropdownItemHeight,
        IRRender::TextSize::SMALL
    );
    editor.partRemoveButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartRemoveButtonPos,
        IRVoxelEditor::kPartRemoveButtonSize,
        "REMOVE"
    );
    IRPrefab::Widget::setDisabled(editor.partRemoveButton_, true);

    editor.docks_.collect("parts", editor.partsPanel_, IRVoxelEditor::DockSide::RIGHT, dockBefore);
    dockBefore = editor.docks_.before();
    editor.lodPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kLodPanelPos,
        IRVoxelEditor::kLodPanelSize,
        "LOD",
        editor.panelTitleFont_
    );
    IREntity::setComponent(
        editor.lodPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kLodPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(editor.lodPanel_).zOrder_ = -1;
    const auto makeLodSlider = [](const IRVoxelEditor::SliderGeometry &geom,
                                  std::string label,
                                  IRRender::LodLevel initial) {
        return IRPrefab::Widget::makeSlider(
            geom.pos_,
            geom.size_,
            std::move(label),
            IRVoxelEditor::kLodTierSliderMin,
            IRVoxelEditor::kLodTierSliderMax,
            static_cast<float>(initial)
        );
    };
    editor.lodFineSlider_ =
        makeLodSlider(IRVoxelEditor::kLodFineSliderGeometry, "FINE", IRRender::LodLevel::LOD_0);
    editor.lodCoarseSlider_ =
        makeLodSlider(IRVoxelEditor::kLodCoarseSliderGeometry, "COARSE", IRRender::LodLevel::LOD_4);
    editor.lodTierSlider_ =
        makeLodSlider(IRVoxelEditor::kLodTierSliderGeometry, "TIER", IRRender::LodLevel::LOD_4);
    editor.lodFollowCheckbox_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kLodFollowCheckboxPos,
        IRVoxelEditor::kLodFollowCheckboxSize,
        "FOLLOW ZOOM",
        true
    );
    IRVoxelEditor::syncLodBandSliders(editor);
    editor.lodCompareButton_ = IRPrefab::Widget::makeButton(
        {872, 322},
        {170, 20},
        "COMPARE LODS",
        IRRender::TextSize::SMALL
    );
    editor.workspaceMembers_.emplace(
        editor.lodCompareButton_,
        IRVoxelEditor::WorkspaceMember{
            IRVoxelEditor::workspaceMask(IRVoxelEditor::Workspace::ASSEMBLE)
        }
    );
    if (!editor.docks_.path().empty()) {
        const ivec2 panelSize = IRVoxelEditor::kLodPanelSize + ivec2(0, 28);
        IREntity::getComponent<C_Widget>(editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_HitBox2DGui>(editor.lodPanel_).size_ = panelSize;
        IREntity::getComponent<C_GuiPosition>(editor.lodCompareButton_).pos_ =
            IRVoxelEditor::kLodPanelPos + ivec2(4, 100);
        IREntity::getComponent<C_Widget>(editor.lodCompareButton_).size_ = {112, 20};
        IREntity::getComponent<C_HitBox2DGui>(editor.lodCompareButton_).size_ = {112, 20};
    }
    editor.docks_.collect("lod", editor.lodPanel_, IRVoxelEditor::DockSide::RIGHT, dockBefore);
    editor.lodPreviewPanel_.create({220, 180}, {128, 96}, editor.panelTitleFont_);

    dockBefore = editor.docks_.before();
    editor.arrayPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kArrayPanelPos,
        IRVoxelEditor::kArrayPanelSize,
        "ARRAY",
        editor.panelTitleFont_
    );
    IREntity::setComponent(
        editor.arrayPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kArrayPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(editor.arrayPanel_).zOrder_ = -1;
    editor.arrayTypeList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 18),
        ivec2(122, 28),
        {"RADIAL", "LINEAR"},
        0,
        13
    );
    editor.arrayCountSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayCountSliderGeometry.pos_,
        IRVoxelEditor::kArrayCountSliderGeometry.size_,
        "COUNT",
        2.0f,
        static_cast<float>(IRVoxelEditor::kArrayMaxCount),
        6.0f
    );
    editor.arrayDistanceSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayRadiusSliderGeometry.pos_,
        IRVoxelEditor::kArrayRadiusSliderGeometry.size_,
        "RADIUS/X",
        IRVoxelEditor::kArrayRadiusSliderMin,
        IRVoxelEditor::kArrayRadiusSliderMax,
        static_cast<float>(IRVoxelEditor::kArrayDefaultRadius)
    );
    editor.arrayStepYSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 86),
        ivec2(121, 14),
        "STEP Y",
        -12.0f,
        12.0f,
        0.0f
    );
    editor.arrayStepZSlider_ = IRPrefab::Widget::makeSlider(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 104),
        ivec2(121, 14),
        "STEP Z",
        -12.0f,
        12.0f,
        0.0f
    );
    editor.arrayYawSlider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kArrayYawSliderGeometry.pos_,
        IRVoxelEditor::kArrayYawSliderGeometry.size_,
        "TURN DEG",
        IRVoxelEditor::kArrayYawSliderMin,
        IRVoxelEditor::kArrayYawSliderMax,
        0.0f
    );
    editor.arrayPreviewToggle_ = IRPrefab::Widget::makeCheckbox(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 142),
        ivec2(122, 16),
        "PREVIEW",
        false,
        IRRender::TextSize::SMALL
    );
    editor.arrayPreviewStatus_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 188),
        "SELECT A PART",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 206),
        "SOURCE IS KEPT",
        {},
        IRRender::TextSize::SMALL
    );
    IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kArrayPanelPos + ivec2(4, 222),
        "ONE APPLY = ONE UNDO",
        {},
        IRRender::TextSize::SMALL
    );
    editor.arrayApplyButton_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kArrayPanelPos.x + 4, IRVoxelEditor::kArrayPanelPos.y + 164),
        ivec2(122, 14),
        "APPLY COPIES",
        IRRender::TextSize::SMALL
    );

    editor.docks_.collect("array", editor.arrayPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    editor.partSizePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kPartSizePanelPos,
        IRVoxelEditor::kPartSizePanelSize,
        "NEW GRID SIZE",
        editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(
        editor.partSizePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kPartSizePanelSize}
    );
    constexpr const char *axisLabels[] = {"Length (X)", "Width (Y)", "Height (Z)"};
    for (int axis = 0; axis < IRVoxelEditor::kPartSizeAxisCount; ++axis) {
        const auto row = IRVoxelEditor::partSizeRowPos(axis);
        IRPrefab::Widget::makeLabel(
            {IRVoxelEditor::kPartSizePanelPos.x + 8, row.y + 1},
            axisLabels[axis],
            Color{173, 203, 230, 255},
            IRRender::TextSize::SMALL,
            toolbarFont
        );
        editor.partDimensions_[axis].create(
            row,
            editor.editableSceneSize_[axis],
            1,
            IRVoxelEditor::partSizeMax(editor.editableSceneSize_[axis])
        );
    }
    editor.createSizedPart_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kPartSizeCreatePos,
        IRVoxelEditor::kPartSizeCreateSize,
        "Create part",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    editor.partSizeReadout_ = IRPrefab::Widget::makeLabel(
        IRVoxelEditor::kPartSizeReadoutPos,
        "",
        {},
        IRRender::TextSize::SMALL
    );
    IRVoxelEditor::syncPartSizeReadout(editor);

    editor.docks_.collect("grid", editor.partSizePanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    // Shape list selects the SDF primitive; size sliders set the primary and
    // secondary params; BAKE writes DENSE voxels into the active entity.
    // List itemHeight is one glyph row + 2-trixel gap so the 6 shape rows
    // don't touch (itemHeight == glyph height made adjacent rows overlap). The
    // sub-controls sit below the now-taller 6-row list (18 + 6*13 = 96).
    using IRVoxelEditor::kBakePanelPos;
    using IRVoxelEditor::kBakePanelSize;
    editor.bakePanel_ = IRVoxelEditor::makeEditorPanel(
        kBakePanelPos,
        kBakePanelSize,
        "BAKE",
        editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(editor.bakePanel_, IRComponents::C_HitBox2DGui{kBakePanelSize});
    editor.bakeShapeList_ = IRPrefab::Widget::makeList(
        ivec2(kBakePanelPos.x + 4, kBakePanelPos.y + 18),
        ivec2(112, 78),
        {"BOX", "SPHERE", "CYLINDER", "TORUS", "CONE", "ELLIPSOID"},
        IRVoxelEditor::kBakeDefaultShapeRow,
        13
    );
    editor.bakeParam1Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam1SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam1SliderGeometry.size_,
        "Size",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam1Default
    );
    editor.bakeParam2Slider_ = IRPrefab::Widget::makeSlider(
        IRVoxelEditor::kBakeParam2SliderGeometry.pos_,
        IRVoxelEditor::kBakeParam2SliderGeometry.size_,
        "Size 2",
        IRVoxelEditor::kBakeParamSliderMin,
        IRVoxelEditor::kBakeParamSliderMax,
        IRVoxelEditor::kBakeParam2Default
    );
    editor.bakeButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kBakeButtonPos,
        IRVoxelEditor::kBakeButtonSize,
        "BAKE"
    );

    // Bone selector panel. kBoneSwatchCount swatches in a 2×4
    // grid; index 0 = identity (gray), indices 1..7 cycle through distinct hues.
    editor.docks_.collect("bake", editor.bakePanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    // Clicking a swatch sets editor.bonePaint_.activeBoneIdx_; N enables bone-paint mode.
    // BONE occupies the x=378 column above SKELETON.
    constexpr int kBoneSwatchSize = 20;
    constexpr int kBoneSwatchGap = 4;
    constexpr int kBoneSwatchOriginX = IRVoxelEditor::kBonePanelPos.x + 8;
    constexpr int kBoneSwatchOriginY = IRVoxelEditor::kBonePanelPos.y + 36;
    constexpr int kBoneGridCols = 4;

    editor.bonePaint_.bonePanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kBonePanelPos,
        IRVoxelEditor::kBonePanelSize,
        "BONE",
        editor.panelTitleFont_,
        true,
        -1
    );
    IREntity::setComponent(
        editor.bonePaint_.bonePanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kBonePanelSize}
    );
    IRPrefab::Widget::makeLabel(
        ivec2(IRVoxelEditor::kBonePanelPos.x + 8, IRVoxelEditor::kBonePanelPos.y + 22),
        "N:ON/OFF"
    );

    editor.bonePaint_.boneSwatches_.reserve(IRVoxelEditor::kBoneSwatchCount);
    for (int i = 0; i < IRVoxelEditor::kBoneSwatchCount; ++i) {
        const int row = i / kBoneGridCols;
        const int col = i % kBoneGridCols;
        const ivec2 pos(
            kBoneSwatchOriginX + col * (kBoneSwatchSize + kBoneSwatchGap),
            kBoneSwatchOriginY + row * (kBoneSwatchSize + kBoneSwatchGap)
        );
        editor.bonePaint_.boneSwatches_.push_back(
            IRPrefab::Widget::makeColorSwatch(
                pos,
                ivec2(kBoneSwatchSize, kBoneSwatchSize),
                IRVoxelEditor::kBoneColors[i],
                i == 0
            )
        );
    }

    // Shows the live joint list from C_Skeleton.joints_; clicking a row
    // selects that joint as the active bone (for B-chaining). The rename
    // row writes C_JointName; the reparent row rewrites the CHILD_OF
    // relation and updates parentIdx_ + bindPose_.
    editor.docks_
        .collect("bones", editor.bonePaint_.bonePanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    editor.skeletonPanel_ = IRVoxelEditor::makeEditorPanel(
        IRVoxelEditor::kSkeletonPanelPos,
        IRVoxelEditor::kSkeletonPanelSize,
        "SKELETON",
        editor.panelTitleFont_
    );
    IREntity::setComponent(
        editor.skeletonPanel_,
        IRComponents::C_HitBox2DGui{IRVoxelEditor::kSkeletonPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(editor.skeletonPanel_).zOrder_ = -1;

    editor.skeletonList_ = IRPrefab::Widget::makeList(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 18),
        ivec2(112, 52),
        {},
        -1,
        13
    );
    editor.jointRenameInput_ = IRPrefab::Widget::makeTextInput(
        IRVoxelEditor::Session::kJointRenameInputPos,
        IRVoxelEditor::Session::kJointRenameInputSize,
        "",
        24
    );
    editor.jointRenameBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 74),
        ivec2(26, 14),
        "REN"
    );
    editor.jointReparentInput_ = IRPrefab::Widget::makeTextInput(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 4, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(82, 14),
        "-1",
        4
    );
    editor.jointReparentBtn_ = IRPrefab::Widget::makeButton(
        ivec2(IRVoxelEditor::kSkeletonPanelPos.x + 90, IRVoxelEditor::kSkeletonPanelPos.y + 92),
        ivec2(26, 14),
        "PAR"
    );

    editor.docks_
        .collect("skeleton", editor.skeletonPanel_, IRVoxelEditor::DockSide::LEFT, dockBefore);
    dockBefore = editor.docks_.before();
    using IRPrefab::HoverHelp::set;
    set(editor.palettePanel_, "Palette: colors for new voxels; existing voxels keep theirs.");
    editor.paletteUi_.describeControls();
    set(editor.animationPanel_, "ANIM: single voxel assets only; entity parts are static.");
    set(editor.addFrameButton_, "Add a blank frame to a single voxel asset.");
    set(editor.duplicateFrameButton_, "Duplicate the current frame of a single voxel asset.");
    set(editor.scrubberSlider_, "Scrub through the frames of a single voxel asset.");
    set(editor.fpsSlider_, "FPS: animation playback speed (1-30).");
    set(editor.layerPanel_, "Select, add, remove or hide edit layers.");
    set(editor.layerList_, "LAYERS: click a layer row to make it active.");
    set(editor.layerVisCheckbox_, "Show or hide the active layer.");
    set(editor.layerAddBtn_, "ADD: create a new edit layer.");
    set(editor.layerDelBtn_, "DEL: remove the active edit layer.");
    set(editor.partsPanel_, "Add a voxel part or a shape, or select a part to edit.");
    set(editor.partsList_, "PARTS: select the voxel set or shape edited in place.");
    set(editor.lodPanel_, "LOD: the selected part's tier band and the tier preview.");
    set(editor.lodFineSlider_, "FINE: finest tier (0..4) the selected part exists at.");
    set(editor.lodCoarseSlider_, "COARSE: coarsest tier the selected part exists at.");
    set(editor.lodTierSlider_, "Preview the parts at the chosen tier.");
    set(editor.lodFollowCheckbox_, "FOLLOW ZOOM: preview the camera zoom's own tier.");
    set(editor.arrayPanel_, "Array: copies of the selected part, without its children.");
    set(editor.arrayPreviewToggle_, "Preview: show the new copies before they are made.");
    set(editor.arrayApplyButton_, "Apply: add the copies in one undo step and keep the source.");
    set(editor.partModeDropdown_,
        "Preview the part in Grid, Detached or Detached Revoxelize mode.");
    set(editor.partSizePanel_, "Set whole-cell dimensions for File > New or Create Part.");
    set(editor.createSizedPart_, "Create an empty voxel part at these grid dimensions.");
    set(editor.bakePanel_,
        "Choose a shape and adjust its dimensions before baking it into the active entity.");
    set(editor.bakeShapeList_, "SHAPE: choose the SDF primitive to voxelize.");
    set(editor.bakeParam1Slider_, "Set the main size or radius of the shape.");
    set(editor.bakeParam2Slider_, "Set the second dimension for shapes that use it.");
    set(editor.bakeButton_, "BAKE: voxelize the selected shape into the active entity.");
    set(editor.bonePaint_.bonePanel_, "Click a swatch to choose the bone to paint.");
    set(editor.skeletonPanel_, "SKELETON: click a joint to select it; REN/PAR edit it.");
    set(editor.skeletonList_, "JOINTS: click a row to select that joint as active bone.");
    set(editor.jointRenameBtn_, "REN: rename the selected joint to the text at left.");
    set(editor.jointReparentBtn_, "PAR: reparent selected joint to the index at left.");
    IRPrefab::HoverHelp::setProbeTarget(editor.layerAddBtn_);

    // Fill-mode status label. Updated each frame
    // by placeEraseSystem to show the active mode (BOX / LINE / FACE) and which
    // symmetry axes are active so the user can see modifier state at a glance.
    editor.fillModeLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(650, 34),
        "Box",
        theme.borderFocused_,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &tool = IRVoxelEditor::kSculptButtons[i];
        const auto button = IRPrefab::Widget::makeButton(
            IRVoxelEditor::sculptButtonPos(static_cast<int>(i)),
            IRVoxelEditor::sculptButtonSize(static_cast<int>(i)),
            tool.label_,
            IRRender::TextSize::SMALL,
            i == 3 ? IRComponents::WidgetFont{} : toolbarFont
        );
        editor.sculpt_.buttons_.push_back(button);
    }

    editor.helpGuard_.create();
    editor.shapesPanel_.create(editor.sculpt_.buttons_[3], editor.panelTitleFont_);
    editor.docks_.add(
        "shapes",
        editor.shapesPanel_.widgets().front(),
        IRVoxelEditor::DockSide::RIGHT,
        editor.shapesPanel_.widgets()
    );
    for (int i = 0; i < static_cast<int>(IRVoxelEditor::kWorkspaceLabels.size()); ++i) {
        editor.workspaceButtons_.push_back(
            IRPrefab::Widget::makeButton(
                ivec2(0),
                ivec2(0),
                IRVoxelEditor::kWorkspaceLabels[i],
                IRRender::TextSize::SMALL,
                toolbarFont
            )
        );
    }
    editor.localEditButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kLocalEditButtonPos,
        IRVoxelEditor::kLocalEditButtonSize,
        "Local edit",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    editor.motionButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kMotionPreviewButtonPos,
        IRVoxelEditor::kMotionPreviewButtonSize,
        "Preview",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    editor.motionPanel_.create(editor.panelTitleFont_);
    editor.focusButton_ = IRPrefab::Widget::makeButton(
        IRVoxelEditor::kFocusButtonPos,
        IRVoxelEditor::kFocusButtonSize,
        "Focus",
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    editor.resetViewButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetViewLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    editor.resetLayoutButton_ = IRPrefab::Widget::makeButton(
        ivec2(0),
        ivec2(0),
        IRVoxelEditor::kResetLayoutLabel,
        IRRender::TextSize::SMALL,
        toolbarFont
    );
    IRVoxelEditor::fitToolbar(editor, IRPrefab::WidgetText::latticeThemeText());
    set(editor.resetLayoutButton_, "Restore the default panel slots and save the layout.");
    IRVoxelEditor::bindEditorActionWidgets(editor);
    editor.documentStatusLabel_ = IRPrefab::Widget::makeLabel(
        ivec2(4, 88),
        "",
        theme.borderFocused_,
        IRRender::TextSize::SMALL
    );
    if (editor.documentsEnabled_) {
        const bool fixture = editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW;
        const IRVoxelEditor::DocumentLocation location =
            fixture ? IRVoxelEditor::DocumentLocation{"data/gui_document_workflow", "draft"}
                    : IRVoxelEditor::legacyDocumentLocation();
        editor.documentPanel_.create(location, editor.panelTitleFont_);
        if (fixture) {
            IRVoxelEditor::AnimationState animation;
            const auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
            const std::vector<std::vector<C_Voxel>> empty{
                std::vector<C_Voxel>(set.recordCount(), C_Voxel{Color{0, 0, 0, 0}})
            };
            const auto saved = IRVoxelEditor::saveEditorScene(
                location.directory_,
                location.baseName_,
                empty,
                set.size_,
                IRVoxelEditor::EditorLayerManager{},
                animation,
                IRVoxelEditor::SymmetryState{}
            );
            IR_ASSERT(saved.ok_, "Could not prepare named-document GUI fixture");
        }
    }
    for (std::size_t i = 0; i < IRVoxelEditor::kSculptButtons.size(); ++i) {
        const auto &button = IRVoxelEditor::kSculptButtons[i];
        if (button.shortcutNumber_ || i == 6 || i == 7)
            editor.shortcutHints_.add(editor.sculpt_.buttons_[i], button.label_);
    }
    editor.shortcutHints_.add(editor.sculpt_.buttons_[5], "ADD PART");
    editor.shortcutHints_.add(editor.createSizedPart_, "ADD PART");
    editor.shortcutHints_.add(editor.resetViewButton_, "RESET CAMERA");
    editor.shortcutHints_.add(editor.addFrameButton_, "ADD FRAME");
    editor.shortcutHints_.add(editor.duplicateFrameButton_, "DUPLICATE FRAME");
    editor.shortcutHints_.add(editor.layerAddBtn_, "ADD LAYER");
    editor.shortcutHints_.add(editor.layerVisCheckbox_, "TOGGLE LAYER VIS");
    editor.shortcutHints_.add(editor.partRemoveButton_, "REMOVE PART");
    editor.shortcutHints_.add(editor.partModeDropdown_, "CYCLE PART MODE");
    if (editor.documentsEnabled_) {
        const auto &fileButtons = editor.documentPanel_.commandButtons();
        constexpr std::array<const char *, 4> actions =
            IRPlatform::kIsMacOS ? std::array{"SAVE", "SAVE AS", "OPEN", "NEW"}
                                 : std::array{
                                       "SAVE SCENE",
                                       "SAVE AS / LEGACY RIG SAVE",
                                       "LOAD SCENE",
                                       "CLEAR ENTITY SCENE"
                                   };
        for (std::size_t i = 0; i < fileButtons.size(); ++i)
            editor.shortcutHints_.add(fileButtons[i], actions[i]);
    }
    dockBefore = editor.docks_.before();
    editor.hierarchy_.create(editor.panelTitleFont_);
    editor.docks_.collect(
        "hierarchy",
        editor.hierarchy_.panel(),
        IRVoxelEditor::DockSide::RIGHT,
        dockBefore
    );
    IREntity::getComponent<C_Widget>(editor.hierarchy_.panel()).zOrder_ = -1;
    IREntity::setComponent(editor.hierarchy_.panel(), C_HitBox2DGui{kHierarchyPanelSize});
    set(editor.hierarchy_.panel(),
        "PARENT: attach parts while preserving world pose; ROOT detaches.");

    const bool modePreviewSession =
        editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::MODE_PREVIEW_SHOTS;
    if (modePreviewSession) {
        IREntity::destroyEntity(editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode(editor);
        editor.entityScene_.begin();
        constexpr ivec3 kPreviewSize{6, 6, 6};
        const IREntity::EntityId part = editor.entityScene_.addVoxelPart(
            kPreviewSize,
            vec3(0.0f),
            EntityAnchor::CENTER,
            Color{150, 205, 235, 255}
        );
        auto &set = IREntity::getComponent<C_VoxelSetNew>(part);
        set.carve([](vec3 local) {
            return local.x >= 1.5f && local.y <= -0.5f && local.z <= 0.5f;
        });
        IREntity::getComponent<C_LocalTransform>(part).rotation_ =
            IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 6.0f);
        IRVoxelEditor::selectEditorPart(editor, 0, false);
        editor.editableVoxelSet_ = part;
        editor.sceneVoxelSetEntity_ = part;
        editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }
    // No GUI gesture makes a corner-anchored part, so this session's is built
    // here.
    if (editor.sessionId_ == IRVoxelEditor::Session::Id::CORNER_PART_REVOX_REFUSED) {
        IREntity::destroyEntity(editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode(editor);
        editor.entityScene_.begin();
        constexpr ivec3 kCornerPartSize{6, 6, 6};
        editor.entityScene_.addVoxelPart(
            kCornerPartSize,
            IRVoxelEditor::deriveSceneOrigin(kCornerPartSize),
            EntityAnchor::CORNER
        );
        IRVoxelEditor::selectEditorPart(editor, 0, false);
        editor.modePreviewBaseCanvasCount_ = IRPrefab::EntityCanvas::count();
    }

    // Composite-only recipes declare an empty document fixture. Conversion
    // recipes keep the single-set fixture and exercise the production adoption path.
    if (editor.session_.startWithEmptyComposite_) {
        if (editor.editableVoxelSet_ != IREntity::kNullEntity)
            IREntity::destroyEntity(editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode(editor);
        editor.entityScene_.begin();
        editor.editableVoxelSet_ = IREntity::kNullEntity;
        editor.sceneVoxelSetEntity_ = IREntity::kNullEntity;
    }

    if (editor.sessionId_ == IRVoxelEditor::Session::Id::LOCAL_CANVAS ||
        editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
        IREntity::destroyEntity(editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode(editor);
        auto &scene = editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::getComponent<C_VoxelSetNew>(child).deactivateAll();
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        IRVoxelEditor::selectEditorPart(editor, 1, false);
        IRVoxelEditor::setSelectedPartRotationMode(editor, RotationMode::DETACHED_REVOXELIZE);
        if (editor.sessionId_ == IRVoxelEditor::Session::Id::WORKAREA_FOCUS) {
            auto &set = IREntity::getComponent<C_VoxelSetNew>(child);
            const auto center =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(ivec3(2), set.size_));
            set.mutableAuthoredRecords()[center].color_ = Color{48, 184, 212, 255};
            set.resyncAfterAuthoredEdits();
        }
    }

    if (editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW) {
        IREntity::destroyEntity(editor.editableVoxelSet_);
        IRVoxelEditor::enterEntitySceneMode(editor);
        auto &scene = editor.entityScene_;
        scene.begin();
        scene.addShapePart({}, IRVoxelEditor::Session::localCanvasParentTransform());
        const auto child = scene.addVoxelPart(ivec3(5), vec3(3, 1, 0), EntityAnchor::CENTER);
        IREntity::setComponent(child, IRVoxelEditor::Session::localCanvasChildTransform());
        scene.reparentPart("part_1", "part_0", false);
        for (auto &part : scene.parts()) {
            auto spin =
                IRVoxelEditor::makeComponentRecord(editor.moduleHost_.script(), "C_AutoSpin");
            spin.overrides_ = "{ axis = { 0, 0, 1 }, radiansPerFrame = 0.02 }";
            const auto error = IRVoxelEditor::applyComponentRecord(
                editor.moduleHost_.script(),
                part.entity_,
                spin
            );
            IR_ASSERT(!error, "Could not prepare motion-preview component fixture");
            part.components_.push_back(std::move(spin));
        }
        IRVoxelEditor::selectEditorPart(editor, 1, false);
        IRVoxelEditor::setSelectedPartRotationMode(editor, RotationMode::DETACHED_REVOXELIZE);
        editor.documentPanel_.setTarget({"data/editor_motion_workflow", "motion"});
        IRVoxelEditor::markDocumentEdited(editor);
    }

    // HOVERS reads the topmost hovered widget from this singleton, one per world.
    IRPrefab::Widget::makeGuiHoverState();
    // A session replays its own per-segment assertion tables instead.
    if (!sessionScene)
        IRVoxelEditor::buildStandingAssertions(editor);
}

} // namespace IRVoxelEditor
