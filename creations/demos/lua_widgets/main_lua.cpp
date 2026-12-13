#include "gui_test.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/common/undo.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/input/systems/system_input_key_mouse.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/systems/system_sync_viewport_subjects.hpp>
#include <irreden/render/systems/system_viewport_to_framebuffer.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_camera_scroll_zoom.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_apply_number_field.hpp>
#include <irreden/render/systems/system_widget_apply_slider.hpp>
#include <irreden/render/systems/system_widget_apply_dropdown.hpp>
#include <irreden/render/systems/system_widget_apply_list.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_apply_radio.hpp>
#include <irreden/render/systems/system_widget_lua_dispatch.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_button.hpp>
#include <irreden/render/systems/system_widget_render_number_field.hpp>
#include <irreden/render/systems/system_widget_render_slider.hpp>
#include <irreden/render/systems/system_widget_render_checkbox.hpp>
#include <irreden/render/systems/system_widget_render_list.hpp>
#include <irreden/render/systems/system_widget_render_dropdown.hpp>
#include <irreden/render/systems/system_widget_render_radio.hpp>
#include <irreden/render/systems/system_widget_render_hints.hpp>
#include <irreden/render/actions_window.hpp>

#include <iterator>
#include <list>

namespace IRLuaWidgets {
IRSystem::SystemId g_dispatchId = IRSystem::kNullSystemId;
}

void registerLuaBindings();
void initSystems();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: lua_widgets");
    IREngine::args().enumValue(
        "--hand-off-fixture",
        "Add the IREngine.handOff fixture: off | button | auto",
        {"off", "button", "auto"},
        "off"
    );
    IREngine::args().enumValue(
        "--file-dialog-fixture",
        "Add the IRDialog.open fixture: off | button | auto",
        {"off", "button", "auto"},
        "off"
    );
    registerLuaBindings();
    IREngine::init(argc, argv, "config.lua");
    if (IREngine::args().getEnum("--hand-off-fixture") != "off") {
        IREngine::setToolRoot(IR_LUA_WIDGETS_TOOL_ROOT);
    }
    IRPrefab::Undo::registerUndoCommands();
    initSystems();
    IREngine::runScript("main.lua");
    IRPrefab::ActionsWindow::attachUserKeymap("lua_widgets");
    IREngine::gameLoop();
    return 0;
}

void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.bindLuaCommands();
        script.bindLuaViewport();
        script.bindLuaUndo();
        IRLuaWidgets::g_dispatchId = script.registerPrefabSystem<IRSystem::WIDGET_LUA_DISPATCH>();
        IRLuaWidgets::registerGuiTestBindings(script);
    });
}

void initSystems() {
    IRPrefab::Widget::makeGuiHoverState();
    std::list<IRSystem::SystemId> inputPipeline = {
        IRSystem::createSystem<IRSystem::INPUT_KEY_MOUSE>(),
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
        IRSystem::createSystem<IRSystem::ENTITY_HOVER_DETECT>(),
    };
    inputPipeline.splice(
        inputPipeline.end(),
        IRPrefab::Widget::inputSystems(
            {IRComponents::WidgetKind::LIST,
             IRComponents::WidgetKind::SLIDER,
             IRComponents::WidgetKind::CHECKBOX,
             IRComponents::WidgetKind::DROPDOWN,
             IRComponents::WidgetKind::RADIO,
             IRComponents::WidgetKind::NUMBER_FIELD,
             IRComponents::WidgetKind::BUTTON}
        )
    );
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_SYNC_ACTION_HINTS>::create(),
         IRLuaWidgets::g_dispatchId,
         IRSystem::System<IRSystem::CAMERA_SCROLL_ZOOM>::create()}
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);
    IRSystem::registerPipeline(
        IRTime::Events::UPDATE,
        {
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
            IRSystem::createSystem<IRSystem::UPDATE_VOXEL_SET_CHILDREN>(),
            IRSystem::createSystem<IRSystem::LIFETIME>(),
        }
    );
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::SYNC_VIEWPORT_SUBJECTS>(),
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
        }
    );
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {IRComponents::WidgetKind::PANEL,
         IRComponents::WidgetKind::LABEL,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::RADIO,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::prev(widgetRenderSystems.end()),
        IRSystem::System<IRSystem::WIDGET_RENDER_HINTS>::create()
    );
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.omit_ = {IRSystem::FRAMEBUFFER_TO_SCREEN, IRSystem::GUI_CANVAS_TO_SCREEN}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::VIEWPORT_TO_FRAMEBUFFER>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({.omit_ = {IRSystem::TRIXEL_TO_FRAMEBUFFER}})
    );
    IRLuaWidgets::appendGuiTestSystem(
        renderPipeline,
        IREngine::args().autoScreenshotWarmupFrames()
    );
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}
