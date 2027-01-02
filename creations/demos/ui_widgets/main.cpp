// Trixel-rendered UI widget primitives demo.
//
// Shows the widget set: panel, label, button, slider, number field, checkbox,
// list, dropdown, radio, text input, scroll, and image, plus a missing-file
// image's placeholder. `--auto-screenshot` runs the GUI-test shot table, so one
// capture serves render-verify (the references and the image-widget probe
// metric) and gui-verify (the image and number-field assertions).

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_math.hpp>

// Systems
#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_apply_slider.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_apply_list.hpp>
#include <irreden/render/systems/system_widget_apply_dropdown.hpp>
#include <irreden/render/systems/system_widget_apply_radio.hpp>
#include <irreden/render/systems/system_widget_apply_text_input.hpp>
#include <irreden/render/systems/system_widget_apply_number_field.hpp>
#include <irreden/render/systems/system_widget_apply_scroll.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_hints.hpp>
#include <irreden/render/systems/system_widget_render_image.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_button.hpp>
#include <irreden/render/systems/system_widget_render_slider.hpp>
#include <irreden/render/systems/system_widget_render_checkbox.hpp>
#include <irreden/render/systems/system_widget_render_list.hpp>
#include <irreden/render/systems/system_widget_render_dropdown.hpp>
#include <irreden/render/systems/system_widget_render_radio.hpp>
#include <irreden/render/systems/system_widget_render_text_input.hpp>
#include <irreden/render/systems/system_widget_render_number_field.hpp>
#include <irreden/render/systems/system_widget_render_scroll.hpp>

#include <irreden/render/gui_layout_audit.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/render/widget_theme.hpp>

// Commands
#include <irreden/common/command_suite_capture.hpp>

#include <cstdio>
#include <iterator>
#include <list>
#include <string>

namespace IRWidgetsDemo {

// Widget entity ids — captured at init so the per-frame poll loop can
// read interaction state without a query.
IREntity::EntityId g_panel = IREntity::kNullEntity;
IREntity::EntityId g_titleLabel = IREntity::kNullEntity;
IREntity::EntityId g_statusLabel = IREntity::kNullEntity;
IREntity::EntityId g_buttonEnable = IREntity::kNullEntity;
IREntity::EntityId g_buttonReset = IREntity::kNullEntity;
IREntity::EntityId g_buttonDisabled = IREntity::kNullEntity;
IREntity::EntityId g_sliderVolume = IREntity::kNullEntity;
IREntity::EntityId g_numberFieldVolume = IREntity::kNullEntity;
IREntity::EntityId g_sliderBrightness = IREntity::kNullEntity;
IREntity::EntityId g_checkboxMusic = IREntity::kNullEntity;
IREntity::EntityId g_checkboxWireframe = IREntity::kNullEntity;

IREntity::EntityId g_list = IREntity::kNullEntity;
IREntity::EntityId g_dropdown = IREntity::kNullEntity;
IREntity::EntityId g_radioLow = IREntity::kNullEntity;
IREntity::EntityId g_radioMed = IREntity::kNullEntity;
IREntity::EntityId g_radioHigh = IREntity::kNullEntity;
IREntity::EntityId g_textInput = IREntity::kNullEntity;
IREntity::EntityId g_scroll = IREntity::kNullEntity;

// The table sits in the free space under the right column. Its rows overflow
// the view and its second row wraps, so one capture shows the header band, the
// column alignment, a wrapped cell and the position thumb.
constexpr IRMath::ivec2 kTablePos(316, 338);
constexpr IRMath::ivec2 kTableSize(286, 106);
// A point on a body row, in GUI trixels. The GUI canvas is two screen pixels
// wide per trixel and one tall, which is how the scripted click reaches it.
constexpr IRMath::ivec2 kTableClickGui(kTablePos.x + 60, kTablePos.y + 60);
constexpr IRMath::ivec2 kTableClickScreen(kTableClickGui.x * 2, kTableClickGui.y);
IREntity::EntityId g_table = IREntity::kNullEntity;

// Image widgets. The probe PNG's quadrants are 1-px patterns whose box-filter
// averages differ from any single source pixel, which is what
// scripts/render-image-widget-metric.py samples; its geometry defaults mirror
// kImagePos / kImageSize and the probe's layout. `--image-path` swaps the PNG
// for the metric's negative control.
constexpr const char *kImageProbePath = "data/ui_widgets/image_widget_probe.png";
constexpr const char *kImageMissingPath = "data/ui_widgets/no_such_image.png";
const IRMath::ivec2 kImagePos(32, 350);
const IRMath::ivec2 kImageSize(96, 64);
const IRMath::ivec2 kImageMissingPos(136, 350);
IREntity::EntityId g_image = IREntity::kNullEntity;
IREntity::EntityId g_imageMissing = IREntity::kNullEntity;
std::string g_imagePath = kImageProbePath;

int g_clickCount = 0;
int g_resetCount = 0;
int g_digitCommandCount = 0;
bool g_panelEnabled = true;

namespace {
constexpr IRPrefab::Presentation::Options kPresentationOptions{
    .widgets_ = IRPrefab::Presentation::WidgetOwner::CREATION
};
constexpr IRMath::ivec2 kNumberFieldScreen(424, 176);

constexpr IRVideo::GuiInputEvent kFocusedEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButton9},
    {1, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButton9},
    {2, IRVideo::GuiInputEvent::Type::MOVE, kNumberFieldScreen},
    {3, IRVideo::GuiInputEvent::Type::PRESS, kNumberFieldScreen, {}, IRInput::kMouseButtonLeft},
    {4, IRVideo::GuiInputEvent::Type::RELEASE, kNumberFieldScreen, {}, IRInput::kMouseButtonLeft},
    {5, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonBackspace},
    {6, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonBackspace},
    {7, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonBackspace},
    {8, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonBackspace},
    {9, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButton9},
    {10, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButton9},
    {11, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButton9},
    {12, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButton9},
};

constexpr IRVideo::GuiInputEvent kCommittedEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonEnter},
    {1, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonEnter},
    {2, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButton9},
    {3, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButton9},
};

constexpr IRVideo::GuiInputEvent kCancelledEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::MOVE, kNumberFieldScreen},
    {1, IRVideo::GuiInputEvent::Type::PRESS, kNumberFieldScreen, {}, IRInput::kMouseButtonLeft},
    {2, IRVideo::GuiInputEvent::Type::RELEASE, kNumberFieldScreen, {}, IRInput::kMouseButtonLeft},
    {3, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonBackspace},
    {4, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonBackspace},
    {5, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonBackspace},
    {6, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonBackspace},
    {7, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonMinus},
    {8, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonMinus},
    {9, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButton1},
    {10, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButton1},
    {11, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonEscape},
    {12, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonEscape},
};

constexpr IRVideo::GuiInputEvent kTableEvents[] = {
    {0, IRVideo::GuiInputEvent::Type::MOVE, kTableClickScreen},
    {1, IRVideo::GuiInputEvent::Type::SCROLL, kTableClickScreen, IRMath::vec2(0.0f, -1.0f)},
    {2, IRVideo::GuiInputEvent::Type::SCROLL, kTableClickScreen, IRMath::vec2(0.0f, -1.0f)},
    {4, IRVideo::GuiInputEvent::Type::PRESS, kTableClickScreen, {}, IRInput::kMouseButtonLeft},
    {5, IRVideo::GuiInputEvent::Type::RELEASE, kTableClickScreen, {}, IRInput::kMouseButtonLeft},
};
// Each wheel event scrolls one text line.
constexpr int kTableWheelLines = 2;

constexpr IRVideo::GuiTestShot kShots[] = {
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "default_view"}, nullptr, 0},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "widgets_after_settle"}, nullptr, 0},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "widgets_followup"}, nullptr, 0},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "number_field_focused"},
     kFocusedEvents,
     static_cast<int>(std::size(kFocusedEvents))},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "number_field_committed"},
     kCommittedEvents,
     static_cast<int>(std::size(kCommittedEvents))},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "number_field_cancelled"},
     kCancelledEvents,
     static_cast<int>(std::size(kCancelledEvents))},
    {{1.0f, IRMath::vec2(0.0f), 0.0f, "table_row_selected"},
     kTableEvents,
     static_cast<int>(std::size(kTableEvents))},
};

struct ExpectedState {
    bool editing_;
    float value_;
    bool captured_;
    int commandCount_;
    bool checkSlider_;
};

constexpr ExpectedState kFocusedExpected{true, 12.0f, true, 1, false};
constexpr ExpectedState kCommittedExpected{false, 64.0f, false, 2, true};
constexpr ExpectedState kCancelledExpected{false, 64.0f, false, 2, true};

bool numberFieldState(const void *context, std::string &actual) {
    const auto &expected = *static_cast<const ExpectedState *>(context);
    const auto &field =
        IREntity::getComponent<IRComponents::C_WidgetNumberField>(g_numberFieldVolume);
    const bool captured = IRCommand::getCommandManager().isKeyboardCaptured();
    const float slider = IRPrefab::Widget::sliderValue(g_sliderVolume);
    actual = "editing=" + std::to_string(field.editing_) +
             " value=" + std::to_string(field.value_) + " captured=" + std::to_string(captured) +
             " commands=" + std::to_string(g_digitCommandCount) +
             " slider=" + std::to_string(slider);
    return field.editing_ == expected.editing_ && field.value_ == expected.value_ &&
           captured == expected.captured_ && g_digitCommandCount == expected.commandCount_ &&
           (!expected.checkSlider_ || slider == expected.value_);
}

const IRPrefab::GuiTest::Assertion kFocusedAssertions[] = {
    IRPrefab::GuiTest::predicate(&numberFieldState, &kFocusedExpected, "number_field_focused"),
};
const IRPrefab::GuiTest::Assertion kCommittedAssertions[] = {
    IRPrefab::GuiTest::predicate(&numberFieldState, &kCommittedExpected, "number_field_committed"),
};
const IRPrefab::GuiTest::Assertion kCancelledAssertions[] = {
    IRPrefab::GuiTest::predicate(&numberFieldState, &kCancelledExpected, "number_field_cancelled"),
};

bool imageLoaded(const void *, std::string &actual) {
    const std::string &error = IRPrefab::Widget::imageError(g_image);
    actual = error.empty() ? "loaded" : error;
    return IRPrefab::Widget::imageLoaded(g_image) && error.empty();
}

bool missingImageErrorNamesPath(const void *, std::string &actual) {
    const std::string &error = IRPrefab::Widget::imageError(g_imageMissing);
    actual = error.empty() ? "no-error" : error;
    return !IRPrefab::Widget::imageLoaded(g_imageMissing) &&
           error.find(kImageMissingPath) != std::string::npos;
}

// The placeholder is what WIDGET_RENDER_IMAGE writes: every texel of the
// missing image's array matches the hatch in the theme's disabled colours.
bool missingImageDrawsPlaceholder(const void *, std::string &actual) {
    const auto &image = IREntity::getComponent<IRComponents::C_WidgetImage>(g_imageMissing);
    const IRPrefab::Widget::WidgetTheme &theme = IRPrefab::Widget::defaultTheme();
    if (image.texelSize_ != kImageSize ||
        image.texels_.size() != static_cast<std::size_t>(kImageSize.x) * kImageSize.y) {
        actual = "texel-array-size-mismatch";
        return false;
    }
    int mismatches = 0;
    for (int y = 0; y < kImageSize.y; ++y) {
        for (int x = 0; x < kImageSize.x; ++x) {
            const bool line = (x + y) % IRPrefab::Widget::detail::kImageHatchPeriod <
                              IRPrefab::Widget::detail::kImageHatchWidth;
            const IRMath::Color expected = line ? theme.textDisabled_ : theme.backgroundDisabled_;
            const IRMath::Color got = image.texels_[static_cast<std::size_t>(y) * kImageSize.x + x];
            if (got.toPackedRGBA() != expected.toPackedRGBA()) {
                ++mismatches;
            }
        }
    }
    actual = "mismatched-texels=" + std::to_string(mismatches);
    return mismatches == 0;
}

// The wheel moved the rows under the header by whole lines, and the click
// selected the row drawn under the cursor after that scroll.
bool tableScrolledAndSelected(const void *, std::string &actual) {
    const auto &table = IREntity::getComponent<IRComponents::C_WidgetTable>(g_table);
    const int rowUnderClick =
        table.rowAtOffsetY(kTableSize.y, static_cast<float>(kTableClickGui.y - kTablePos.y));
    const int selected = IRPrefab::Widget::tableSelectedRow(g_table);
    actual = "header_lines=" + std::to_string(table.built_.headerLines_) +
             " body_lines=" + std::to_string(table.bodyLines()) +
             " visible_lines=" + std::to_string(table.visibleBodyLines(kTableSize.y)) +
             " scroll=" + std::to_string(table.scrollOffset_) +
             " selected=" + std::to_string(selected) +
             " row_under_click=" + std::to_string(rowUnderClick);
    return table.built_.headerLines_ == 1 &&
           table.bodyLines() > table.visibleBodyLines(kTableSize.y) &&
           table.scrollOffset_ == kTableWheelLines && rowUnderClick >= kTableWheelLines &&
           selected == rowUnderClick;
}

const IRPrefab::GuiTest::Assertion kTableAssertions[] = {
    IRPrefab::GuiTest::predicate(&tableScrolledAndSelected, nullptr, "table_row_selected"),
};

const IRPrefab::GuiTest::Assertion kIdleAssertions[] = {
    IRPrefab::GuiTest::predicate(&imageLoaded, nullptr, "image_loaded"),
    IRPrefab::GuiTest::predicate(&missingImageErrorNamesPath, nullptr, "missing_error_names_path"),
    IRPrefab::GuiTest::predicate(&missingImageDrawsPlaceholder, nullptr, "missing_placeholder"),
};

IRPrefab::GuiTest::LatchState g_guiLatch;

void onGuiAssertFrame(int shotIndex, bool isCaptureFrame) {
    const IRPrefab::GuiTest::Assertion *assertions = nullptr;
    int count = 0;
    if (shotIndex == 0) {
        assertions = kIdleAssertions;
        count = static_cast<int>(std::size(kIdleAssertions));
    } else if (shotIndex == 3) {
        assertions = kFocusedAssertions;
        count = static_cast<int>(std::size(kFocusedAssertions));
    } else if (shotIndex == 4) {
        assertions = kCommittedAssertions;
        count = static_cast<int>(std::size(kCommittedAssertions));
    } else if (shotIndex == 5) {
        assertions = kCancelledAssertions;
        count = static_cast<int>(std::size(kCancelledAssertions));
    } else if (shotIndex == 6) {
        assertions = kTableAssertions;
        count = static_cast<int>(std::size(kTableAssertions));
    }
    IRPrefab::GuiTest::onFrame(
        g_guiLatch,
        shotIndex,
        isCaptureFrame,
        kShots[shotIndex].render_.label_,
        assertions,
        count
    );
}

int g_autoWarmupFrames = 0;
} // namespace

} // namespace IRWidgetsDemo

void initSystems();
void initCommands();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: ui_widgets");
    IREngine::args().string(
        "--image-path",
        "PNG the image widget shows (run-dir relative)",
        IRWidgetsDemo::kImageProbePath
    );
    IREngine::args().flag(
        IRPrefab::GuiAudit::kLayoutCheckFlag,
        IRPrefab::GuiAudit::kLayoutCheckFlagHelp
    );
    IREngine::init(argc, argv);
    IRWidgetsDemo::g_guiLatch.layoutCheck_ =
        IREngine::args().getFlag(IRPrefab::GuiAudit::kLayoutCheckFlag);
    IRWidgetsDemo::g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();
    IRWidgetsDemo::g_imagePath = IREngine::args().getString("--image-path");
    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(IRWidgetsDemo::kShots[0].render_);
    IREngine::gameLoop();
    return 0;
}

void initSystems() {
    namespace Presentation = IRPrefab::Presentation;
    using IRWidgetsDemo::kPresentationOptions;

    // INPUT pipeline — hover test then widget state machine then
    // per-kind apply followers, before any system that consumes the
    // result on the same frame.
    std::list<IRSystem::SystemId> inputPipeline = {
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    inputPipeline.splice(
        inputPipeline.end(),
        IRPrefab::Widget::inputSystems(
            {IRComponents::WidgetKind::BUTTON,
             IRComponents::WidgetKind::SLIDER,
             IRComponents::WidgetKind::CHECKBOX,
             IRComponents::WidgetKind::LIST,
             IRComponents::WidgetKind::DROPDOWN,
             IRComponents::WidgetKind::RADIO,
             IRComponents::WidgetKind::TEXT_INPUT,
             IRComponents::WidgetKind::NUMBER_FIELD,
             IRComponents::WidgetKind::SCROLL,
             IRComponents::WidgetKind::TABLE}
        )
    );
    inputPipeline.splice(inputPipeline.end(), Presentation::inputSystems(kPresentationOptions));
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    // UPDATE pipeline — per-frame creation logic that polls widget
    // state and pushes status text into the status label.
    auto pollId = IRSystem::createFrameSystem("WidgetsDemo_Poll", []() {
        if (IRPrefab::Widget::wasClicked(IRWidgetsDemo::g_buttonReset)) {
            ++IRWidgetsDemo::g_resetCount;
            IRPrefab::Widget::setSliderValue(IRWidgetsDemo::g_sliderVolume, 12.0f);
            IRPrefab::Widget::setSliderValue(IRWidgetsDemo::g_sliderBrightness, 0.75f);
            IRPrefab::Widget::setCheckboxState(IRWidgetsDemo::g_checkboxMusic, true);
            IRPrefab::Widget::setCheckboxState(IRWidgetsDemo::g_checkboxWireframe, false);
            IRPrefab::Widget::setListSelectedIndex(IRWidgetsDemo::g_list, 0);
            IRPrefab::Widget::setDropdownSelectedIndex(IRWidgetsDemo::g_dropdown, 0);
            IRPrefab::Widget::setTextInputValue(IRWidgetsDemo::g_textInput, "HELLO");
            IRPrefab::Widget::setScrollPosition(IRWidgetsDemo::g_scroll, 0);
        }
        if (IRPrefab::Widget::wasClicked(IRWidgetsDemo::g_buttonEnable)) {
            IRWidgetsDemo::g_panelEnabled = !IRWidgetsDemo::g_panelEnabled;
            IRPrefab::Widget::setDisabled(
                IRWidgetsDemo::g_buttonReset,
                !IRWidgetsDemo::g_panelEnabled
            );
            IRPrefab::Widget::setDisabled(
                IRWidgetsDemo::g_sliderVolume,
                !IRWidgetsDemo::g_panelEnabled
            );
            IRPrefab::Widget::setDisabled(
                IRWidgetsDemo::g_checkboxMusic,
                !IRWidgetsDemo::g_panelEnabled
            );
            IRPrefab::Widget::setButtonLabel(
                IRWidgetsDemo::g_buttonEnable,
                IRWidgetsDemo::g_panelEnabled ? "DISABLE" : "ENABLE"
            );
        }
        if (IRPrefab::Widget::wasClicked(IRWidgetsDemo::g_buttonDisabled)) {
            ++IRWidgetsDemo::g_clickCount; // never fires; button stays disabled
        }
        if (IRPrefab::Widget::isPressed(IRWidgetsDemo::g_sliderVolume)) {
            IRPrefab::Widget::setNumberFieldValue(
                IRWidgetsDemo::g_numberFieldVolume,
                IRPrefab::Widget::sliderValue(IRWidgetsDemo::g_sliderVolume)
            );
        } else {
            IRPrefab::Widget::setSliderValue(
                IRWidgetsDemo::g_sliderVolume,
                IRPrefab::Widget::numberFieldValue(IRWidgetsDemo::g_numberFieldVolume)
            );
        }

        char buf[160];
        const int quality = IRPrefab::Widget::radioSelected(IRWidgetsDemo::g_radioHigh)  ? 2
                            : IRPrefab::Widget::radioSelected(IRWidgetsDemo::g_radioMed) ? 1
                                                                                         : 0;
        std::snprintf(
            buf,
            sizeof(buf),
            "Resets %d   List row %d   Difficulty %d   Quality %d   Text %s",
            IRWidgetsDemo::g_resetCount,
            IRPrefab::Widget::listSelectedIndex(IRWidgetsDemo::g_list),
            IRPrefab::Widget::dropdownSelectedIndex(IRWidgetsDemo::g_dropdown),
            quality,
            IRPrefab::Widget::textInputValue(IRWidgetsDemo::g_textInput).c_str()
        );
        IRPrefab::Widget::setLabelText(IRWidgetsDemo::g_statusLabel, buf);
    });
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.omit_ = {
             IRSystem::LOD_UPDATE,
             IRSystem::UPDATE_VOXEL_SET_CHILDREN,
             IRSystem::REBUILD_GRID_VOXELS,
             IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
         }}
    );
    updatePipeline.push_front(pollId);
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>(),
        }
    );
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {IRComponents::WidgetKind::PANEL,
         IRComponents::WidgetKind::IMAGE,
         IRComponents::WidgetKind::LABEL,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::RADIO,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::SCROLL,
         IRComponents::WidgetKind::TABLE,
         IRComponents::WidgetKind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::prev(widgetRenderSystems.end()),
        IRSystem::System<IRSystem::WIDGET_RENDER_HINTS>::create()
    );
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(renderPipeline.end(), Presentation::renderSystems(kPresentationOptions));
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()}})
    );

    if (IRWidgetsDemo::g_autoWarmupFrames > 0) {
        IRVideo::GuiTestConfig config{};
        config.warmupFrames_ = IRWidgetsDemo::g_autoWarmupFrames;
        config.settleFrames_ = 3;
        config.shots_ = IRWidgetsDemo::kShots;
        config.numShots_ = static_cast<int>(std::size(IRWidgetsDemo::kShots));
        config.onAssertFrame_ = &IRWidgetsDemo::onGuiAssertFrame;
        renderPipeline.push_back(IRVideo::createGuiTestSystem(config));
    }

    Presentation::appendProbeIfRequested(renderPipeline, kPresentationOptions);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands(IRWidgetsDemo::kPresentationOptions);
    if (IRWidgetsDemo::g_autoWarmupFrames > 0) {
        IRCommand::createCommand(
            IRInput::KEY_MOUSE,
            IRInput::PRESSED,
            IRInput::kKeyButton9,
            []() { ++IRWidgetsDemo::g_digitCommandCount; },
            IRInput::kModifierNone,
            IRInput::kModifierNone,
            "COUNT DIGIT",
            "Count a press of 9 that reaches the command layer"
        );
    }
}

void initEntities() {
    using IRMath::ivec2;
    namespace HoverHelp = IRPrefab::HoverHelp;

    // The GUI canvas with the default game resolution (1280x720) at
    // gui_scale=1 measures 640x720 trixels, so the panel must fit inside it.
    const ivec2 panelPos(20, 30);
    const ivec2 panelSize(600, 660);
    IRWidgetsDemo::g_panel = IRPrefab::Widget::makePanel(panelPos, panelSize, "TRIXEL UI WIDGETS");

    IRWidgetsDemo::g_titleLabel =
        IRPrefab::Widget::makeLabel(ivec2(panelPos.x + 12, panelPos.y + 36), "One of every widget");
    IRWidgetsDemo::g_statusLabel = IRPrefab::Widget::makeLabel(
        ivec2(panelPos.x + 12, panelPos.y + 56),
        "Resets 0   List row 0   Difficulty 1   Quality 1   Text HELLO"
    );

    const int leftX = panelPos.x + 12;

    const int btnRowY = panelPos.y + 88;
    const int btnW = 86;
    const int btnH = 26;
    const int btnGap = 6;
    IRWidgetsDemo::g_buttonEnable =
        IRPrefab::Widget::makeButton(ivec2(leftX, btnRowY), ivec2(btnW, btnH), "DISABLE");
    IRWidgetsDemo::g_buttonReset = IRPrefab::Widget::makeButton(
        ivec2(leftX + btnW + btnGap, btnRowY),
        ivec2(btnW, btnH),
        "RESET"
    );
    const ivec2 disabledPos(leftX + 2 * (btnW + btnGap), btnRowY);
    const ivec2 buttonSize(btnW, btnH);
    IRWidgetsDemo::g_buttonDisabled =
        IRPrefab::Widget::makeButton(disabledPos, buttonSize, "DISABLED");
    IRPrefab::Widget::setDisabled(IRWidgetsDemo::g_buttonDisabled, true);
    // Hit regions provide hover help without adding invisible Tab stops.
    const auto makeHelpRegion = [](ivec2 pos, ivec2 size) {
        const auto region = IRPrefab::Widget::makeHitRegion(pos, size);
        IRPrefab::Widget::setCoversBelow(region, true);
        return region;
    };
    const auto disabledHelp = makeHelpRegion(disabledPos, buttonSize);
    HoverHelp::set(disabledHelp, "This button stays disabled and ignores clicks.");

    const int slW = 268;
    const int slH = 30;
    IRWidgetsDemo::g_sliderVolume = IRPrefab::Widget::makeSlider(
        ivec2(leftX, panelPos.y + 130),
        ivec2(170, slH),
        "VOLUME",
        1.0f,
        64.0f,
        12.0f
    );
    IRWidgetsDemo::g_numberFieldVolume = IRPrefab::Widget::makeNumberField(
        ivec2(leftX + 178, panelPos.y + 130),
        ivec2(90, slH),
        12.0f,
        1.0f,
        64.0f,
        1.0f
    );
    IRWidgetsDemo::g_sliderBrightness = IRPrefab::Widget::makeSlider(
        ivec2(leftX, panelPos.y + 170),
        ivec2(slW, slH),
        "BRIGHTNESS",
        0.0f,
        1.0f,
        0.75f
    );

    const int cbW = 128;
    const int cbH = 22;
    IRWidgetsDemo::g_checkboxMusic = IRPrefab::Widget::makeCheckbox(
        ivec2(leftX, panelPos.y + 216),
        ivec2(cbW, cbH),
        "MUSIC",
        true
    );
    IRWidgetsDemo::g_checkboxWireframe = IRPrefab::Widget::makeCheckbox(
        ivec2(leftX + cbW + btnGap, panelPos.y + 216),
        ivec2(cbW, cbH),
        "WIREFRAME",
        false
    );

    const int rightX = panelPos.x + 296;
    const int rightW = 290;

    // List of selectable items.
    IRWidgetsDemo::g_list = IRPrefab::Widget::makeList(
        ivec2(rightX, panelPos.y + 88),
        ivec2(140, 110),
        std::vector<std::string>{"RED", "GREEN", "BLUE", "CYAN", "MAGENTA", "YELLOW"},
        0,
        18
    );

    // Dropdown — sits to the right of the list.
    IRWidgetsDemo::g_dropdown = IRPrefab::Widget::makeDropdown(
        ivec2(rightX + 148, panelPos.y + 88),
        ivec2(140, 26),
        std::vector<std::string>{"EASY", "NORMAL", "HARD", "EXTREME"},
        1,
        18
    );

    // Radio group (quality: low / med / high), stacked below the dropdown.
    const std::uint32_t qualityGroup = 0x71u;
    IRWidgetsDemo::g_radioLow = IRPrefab::Widget::makeRadio(
        ivec2(rightX + 148, panelPos.y + 124),
        ivec2(140, 22),
        "LOW",
        qualityGroup,
        0,
        /*initialSelected*/ false
    );
    IRWidgetsDemo::g_radioMed = IRPrefab::Widget::makeRadio(
        ivec2(rightX + 148, panelPos.y + 150),
        ivec2(140, 22),
        "MED",
        qualityGroup,
        1,
        /*initialSelected*/ true
    );
    IRWidgetsDemo::g_radioHigh = IRPrefab::Widget::makeRadio(
        ivec2(rightX + 148, panelPos.y + 176),
        ivec2(140, 22),
        "HIGH",
        qualityGroup,
        2,
        /*initialSelected*/ false
    );

    // Text input — spans the right column.
    IRWidgetsDemo::g_textInput = IRPrefab::Widget::makeTextInput(
        ivec2(rightX, panelPos.y + 216),
        ivec2(rightW - 4, 28),
        "HELLO",
        24
    );

    // Horizontal scroll bar — visual + draggable thumb. Demonstrates the
    // axis switch and a non-zero initial scroll position.
    IRWidgetsDemo::g_scroll = IRPrefab::Widget::makeScroll(
        ivec2(rightX, panelPos.y + 256),
        ivec2(rightW - 4, 24),
        /*contentSize*/ 800,
        IRComponents::C_WidgetScroll::Axis::HORIZONTAL,
        /*initialScroll*/ 200
    );

    IRPrefab::Widget::makeLabel(IRWidgetsDemo::kTablePos - ivec2(0, 20), "TABLE");
    IRComponents::C_WidgetTable table;
    table.header_ = {"KIND", "INPUT", "NOTES"};
    table.rows_ = {
        {"BUTTON", "click", "Fires once on release."},
        {"SLIDER",
         "drag, wheel",
         "Shift drags at a tenth of the speed. Ctrl snaps to whole steps."},
        {"CHECKBOX", "click, Space", "Toggles."},
        {"LIST", "click, wheel", "Scrolls by whole rows."},
        {"DROPDOWN", "click, type", "Typing filters the items."},
        {"RADIO", "click, Space", "One of a group."},
        {"TEXT INPUT", "type", "Edits while focused."},
        {"NUMBER FIELD", "type, Enter", "Escape cancels the edit."},
        {"TABLE", "click, wheel", "Scrolls by text lines under its header."},
    };
    table.selectable_ = true;
    IRWidgetsDemo::g_table = IRPrefab::Widget::makeTable(
        IRWidgetsDemo::kTablePos,
        IRWidgetsDemo::kTableSize,
        std::move(table)
    );

    IRPrefab::Widget::makeLabel(IRWidgetsDemo::kImagePos - ivec2(0, 20), "IMAGE");
    IRPrefab::Widget::makeLabel(IRWidgetsDemo::kImageMissingPos - ivec2(0, 20), "MISSING");
    IRWidgetsDemo::g_image = IRPrefab::Widget::makeImage(
        IRWidgetsDemo::kImagePos,
        IRWidgetsDemo::kImageSize,
        IRWidgetsDemo::g_imagePath
    );
    IRWidgetsDemo::g_imageMissing = IRPrefab::Widget::makeImage(
        IRWidgetsDemo::kImageMissingPos,
        IRWidgetsDemo::kImageSize,
        IRWidgetsDemo::kImageMissingPath
    );

    HoverHelp::set(IRWidgetsDemo::g_buttonEnable, "Enable or disable Reset, Volume and Music.");
    HoverHelp::set(
        IRWidgetsDemo::g_buttonReset,
        "Restore the example controls to their reset values."
    );
    HoverHelp::set(
        IRWidgetsDemo::g_sliderVolume,
        "Drag to change the volume shown in the number field."
    );
    HoverHelp::set(
        IRWidgetsDemo::g_numberFieldVolume,
        "Enter a volume from 1 to 64 to update the slider."
    );
    HoverHelp::set(
        IRWidgetsDemo::g_sliderBrightness,
        "Drag to change the brightness slider value."
    );
    HoverHelp::set(IRWidgetsDemo::g_checkboxMusic, "Toggle the example music setting.");
    HoverHelp::set(IRWidgetsDemo::g_checkboxWireframe, "Toggle the example wireframe setting.");
    HoverHelp::set(IRWidgetsDemo::g_list, "Choose a color row to change the list selection.");
    HoverHelp::set(IRWidgetsDemo::g_dropdown, "Open the dropdown to choose a difficulty.");
    HoverHelp::set(IRWidgetsDemo::g_table, "Click a row to select it. Wheel: scroll the rows.");
    HoverHelp::set(IRWidgetsDemo::g_radioLow, "Select low quality.");
    HoverHelp::set(IRWidgetsDemo::g_radioMed, "Select medium quality.");
    HoverHelp::set(IRWidgetsDemo::g_radioHigh, "Select high quality.");
    HoverHelp::set(IRWidgetsDemo::g_textInput, "Edit the text echoed in the status row.");
    HoverHelp::set(
        IRWidgetsDemo::g_scroll,
        "Drag the thumb to change the horizontal scroll position."
    );
    HoverHelp::set(
        makeHelpRegion(IRWidgetsDemo::kImagePos, IRWidgetsDemo::kImageSize),
        "This image shows the filtered color pattern from a loaded PNG."
    );
    HoverHelp::set(
        makeHelpRegion(IRWidgetsDemo::kImageMissingPos, IRWidgetsDemo::kImageSize),
        "This hatch shows what appears when an image cannot load."
    );
    HoverHelp::setProbeTarget(IRWidgetsDemo::g_sliderVolume);
}
