#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_math.hpp>

// Systems — input
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_apply_slider.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_input_splitter.hpp>
#include <irreden/render/systems/system_widget_input_panel_drag.hpp>

// Systems — render
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_layout_compute.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_splitter.hpp>
#include <irreden/render/systems/system_widget_render_dock_preview.hpp>

// Layout + widgets
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/render/widget_theme.hpp>

// Commands
#include <irreden/common/command_suite_capture.hpp>

#include <array>
#include <list>
#include <string>
#include <utility>

namespace IRDockspaceDemo {

// Zone size constants — no magic numbers in initEntities.
constexpr int kLeftW = 240;
constexpr int kRightW = 240;
constexpr int kBottomH = 160;

namespace {
namespace Presentation = IRPrefab::Presentation;
constexpr Presentation::Options kPresentationOptions{
    .widgets_ = Presentation::WidgetOwner::CREATION
};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, IRMath::vec2(0.0f, 0.0f), 0.0f, "default_view"},
};
int g_autoWarmupFrames = 0;

constexpr int kFirstDragFrame = 2;
constexpr int kFreshDragStep = 8;
constexpr int kSplitterProbeFrames = kFirstDragFrame + kFreshDragStep;

IRSystem::SystemId splitterResetProbe() {
    return IRSystem::createFrameSystem(
        "SplitterResetProbe",
        [step = -kFirstDragFrame, startup = std::string{}]() mutable {
            using namespace IRPrefab::Layout;
            namespace GuiTest = IRPrefab::GuiTest;
            const auto move = [](int offset) {
                IRInput::injectMouseMove(
                    IRRender::guiTrixelToScreenPx(
                        {kLeftW + kSplitterThickness / 2.0f + offset, 100.0f}
                    )
                );
            };
            const auto check = [&](const char *name, bool resized) {
                const bool pass =
                    (serialize() != startup) == resized && isDraggingSplitter() == resized;
                const auto assertion = GuiTest::predicate(
                    [](const void *context, std::string &actual) {
                        actual = serialize();
                        return *static_cast<const bool *>(context);
                    },
                    &pass,
                    name
                );
                GuiTest::evaluate({}, step, "splitter_reset", &assertion, 1);
            };
            switch (++step) {
            case 0:
                startup = serialize();
                move(0);
                IRInput::injectButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
                break;
            case 1:
            case 7:
                move(-24);
                break;
            case 2:
                check("initial_drag", true);
                IRInput::injectButton(IRInput::kKeyButtonR, IRInput::PRESSED);
                IRInput::injectButton(IRInput::kKeyButtonR, IRInput::RELEASED);
                break;
            case 3:
                check("reset_held", false);
                move(40);
                break;
            case 4:
                check("move_held", false);
                move(16);
                break;
            case 5:
                check("continued_move", false);
                IRInput::injectButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
                break;
            case 6:
                check("release", false);
                move(0);
                IRInput::injectButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
                break;
            case kFreshDragStep:
                check("fresh_drag", true);
                IRInput::injectButton(IRInput::kMouseButtonLeft, IRInput::RELEASED);
                IRInput::injectButton(IRInput::kKeyButtonR, IRInput::PRESSED);
                IRInput::injectButton(IRInput::kKeyButtonR, IRInput::RELEASED);
                IRInput::injectMouseMove({-100, -100});
                break;
            }
        }
    );
}
} // namespace

} // namespace IRDockspaceDemo

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: ui_dockspace");
    IREngine::init(argc, argv);
    IRDockspaceDemo::g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(IRDockspaceDemo::kShots[0]);
    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    using IRComponents::C_HitBox2DGui;
    using IRComponents::C_LayoutLeaf;
    using IRComponents::C_Widget;
    using IRComponents::WidgetKind;
    using IRDockspaceDemo::kPresentationOptions;
    namespace Presentation = IRPrefab::Presentation;

    std::list<IRSystem::SystemId> inputPipeline = {
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    inputPipeline.splice(
        inputPipeline.end(),
        IRPrefab::Widget::inputSystems(
            {WidgetKind::SLIDER, WidgetKind::CHECKBOX, WidgetKind::DROPDOWN, WidgetKind::BUTTON}
        )
    );
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_INPUT_SPLITTER>::create(),
         IRSystem::System<IRSystem::WIDGET_INPUT_PANEL_DRAG>::create()}
    );
    inputPipeline.splice(inputPipeline.end(), Presentation::inputSystems(kPresentationOptions));
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>(),
        }
    );
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {WidgetKind::PANEL,
         WidgetKind::LABEL,
         WidgetKind::BUTTON,
         WidgetKind::CHECKBOX,
         WidgetKind::SLIDER,
         WidgetKind::DROPDOWN}
    );
    const auto layoutCompute = IRSystem::createSystem<IRSystem::LAYOUT_COMPUTE>();
    const auto panelHitboxes =
        IRSystem::createSystem<const C_LayoutLeaf, const C_Widget, C_HitBox2DGui>(
            "DockPanelHitboxes",
            [](const C_LayoutLeaf &, const C_Widget &widget, C_HitBox2DGui &hitbox) {
                hitbox.size_ = widget.size_;
            }
        );
    widgetRenderSystems.insert(
        std::next(widgetRenderSystems.begin()),
        {layoutCompute, panelHitboxes}
    );
    widgetRenderSystems.insert(
        widgetRenderSystems.end(),
        {IRSystem::System<IRSystem::WIDGET_RENDER_SPLITTER>::create(),
         IRSystem::System<IRSystem::WIDGET_RENDER_DOCK_PREVIEW>::create()}
    );
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(renderPipeline.end(), Presentation::renderSystems(kPresentationOptions));
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );

    IRVideo::appendAutoScreenshotIfRequested(
        renderPipeline,
        IRDockspaceDemo::g_autoWarmupFrames,
        IRDockspaceDemo::kShots
    );
    // Finish the drag and restore idle input before the presentation probe takes the pointer.
    if (IREngine::args().helpProbeWarmupFrames() >= IRDockspaceDemo::kSplitterProbeFrames) {
        renderPipeline.push_back(IRDockspaceDemo::splitterResetProbe());
    }
    Presentation::appendProbeIfRequested(renderPipeline, kPresentationOptions);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands(IRDockspaceDemo::kPresentationOptions);
}

void initEntities() {
    using namespace IRPrefab::Layout;
    using IRMath::ivec2;

    // Canvas bounds — the dockspace fills the entire GUI canvas.
    IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
    const auto &canvasTex =
        IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);
    const ivec2 canvasSize = canvasTex.size_;

    using namespace IRDockspaceDemo;

    // Build layout tree.
    //
    //  ROW (root)
    //    LEAF "left"     — fixed kLeftW
    //    COLUMN
    //      ROW
    //        LEAF "center"  — fraction 1.0
    //        LEAF "right"   — fixed kRightW
    //      LEAF "bottom"    — fixed kBottomH

    int rootRow = makeRow(-1, {SizeMode::FRACTION, 1.0f}, "root");

    // Left panel
    IREntity::EntityId leftPanel =
        IRPrefab::Widget::makePanel(ivec2(0, 0), ivec2(kLeftW, canvasSize.y), "SCENE");
    const int leftLeaf = makeLeaf(
        rootRow,
        {SizeMode::FIXED_PX, static_cast<float>(kLeftW), 80, 480},
        leftPanel,
        "left"
    );

    // Center + right column
    int centerRightCol = makeColumn(rootRow, {SizeMode::FRACTION, 1.0f, 246}, "center_right_col");

    // Center + right row (top part of the column)
    int topRow = makeRow(
        centerRightCol,
        {SizeMode::FRACTION, 1.0f, kBottomH + kSplitterThickness, 32767},
        "top_row"
    );

    IREntity::EntityId centerPanel = IRPrefab::Widget::makePanel(
        ivec2(0, 0),
        ivec2(canvasSize.x - kLeftW - kRightW, canvasSize.y - kBottomH),
        "VIEWPORT"
    );
    const int centerLeaf =
        makeLeaf(topRow, {SizeMode::FRACTION, 1.0f, 160, 32767}, centerPanel, "center");

    IREntity::EntityId rightPanel = IRPrefab::Widget::makePanel(
        ivec2(0, 0),
        ivec2(kRightW, canvasSize.y - kBottomH),
        "PROPERTIES"
    );
    const int rightLeaf = makeLeaf(
        topRow,
        {SizeMode::FIXED_PX, static_cast<float>(kRightW), 80, 480},
        rightPanel,
        "right"
    );

    // Bottom panel
    IREntity::EntityId bottomPanel =
        IRPrefab::Widget::makePanel(ivec2(0, 0), ivec2(canvasSize.x - kLeftW, kBottomH), "CONSOLE");
    const int bottomLeaf = makeLeaf(
        centerRightCol,
        {SizeMode::FIXED_PX, static_cast<float>(kBottomH), 80, 400},
        bottomPanel,
        "bottom"
    );

    buildSplitters();
    for (const auto &node : getLayout().nodes_) {
        for (const auto splitter : node.splitterEntities_) {
            IRPrefab::HoverHelp::set(
                splitter,
                "Splitter. Drag it to resize the panels on each side."
            );
        }
    }
    const std::array panelBindings{
        std::pair{leftLeaf, leftPanel},
        std::pair{centerLeaf, centerPanel},
        std::pair{rightLeaf, rightPanel},
        std::pair{bottomLeaf, bottomPanel},
    };
    for (const auto &binding : panelBindings) {
        IREntity::setComponent(binding.second, IRComponents::C_HitBox2DGui{});
        IRPrefab::HoverHelp::set(
            binding.second,
            "Dock panel. Drag its title bar to the center of another panel to swap them."
        );
    }
    IRPrefab::HoverHelp::setProbeTarget(centerPanel);
    if (g_autoWarmupFrames > 0 || IREngine::args().helpProbeWarmupFrames() > 0) {
        if (!IRInput::isSyntheticInputActive()) {
            IRInput::beginSyntheticInput();
        }
        // Start beyond the framebuffer's extra pixel border to exercise idle help.
        IRInput::injectMouseMove({-100, -100});
    }

    setCanvasRoot(rootRow);
    compute();
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonR,
        [savedLayout = serialize(), panelBindings]() {
            if (!deserialize(savedLayout)) {
                IR_LOG_WARN("Could not restore the dockspace startup layout");
                return;
            }
            cancelPanelDrag();
            auto &layout = getLayout();
            if (isDraggingSplitter()) {
                // WidgetInput drops capture when the pressed state clears.
                const auto &parent = layout.nodes_[layout.dragSplitterParent_];
                const auto splitter = parent.splitterEntities_[layout.dragSplitterChildIdx_];
                IREntity::getComponent<IRComponents::C_WidgetState>(splitter).pressed_ = false;
                endSplitterDrag();
            }
            // The serialized layout holds split sizes; panel swaps change leaf bindings.
            for (const auto &[leaf, panel] : panelBindings) {
                layout.nodes_[leaf].widgetEntity_ = panel;
                IREntity::setComponent(panel, IRComponents::C_LayoutLeaf{leaf});
            }
            ++layout.revision_;
            compute();
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "RESET LAYOUT",
        "Restore the panel layout saved at startup"
    );
}
