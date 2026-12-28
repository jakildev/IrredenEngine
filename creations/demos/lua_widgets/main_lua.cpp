#include "gui_test.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/common/undo.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/input/systems/system_hitbox_mouse_test_gui.hpp>
#include <irreden/update/systems/system_lifetime.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/systems/system_sync_viewport_subjects.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_viewport_to_framebuffer.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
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
    IRPrefab::Text::registerTextScaleSetting();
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
    using enum IRComponents::WidgetKind;
    namespace Presentation = IRPrefab::Presentation;
    constexpr Presentation::Options presentation{.widgets_ = Presentation::WidgetOwner::CREATION};
    std::list<IRSystem::SystemId> inputPipeline = {
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
        IRSystem::createSystem<IRSystem::ENTITY_HOVER_DETECT>(),
    };
    inputPipeline.splice(
        inputPipeline.end(),
        IRPrefab::Widget::inputSystems(
            {LIST, SLIDER, CHECKBOX, DROPDOWN, RADIO, NUMBER_FIELD, BUTTON}
        )
    );
    inputPipeline.splice(inputPipeline.end(), Presentation::inputSystems(presentation));
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_SYNC_ACTION_HINTS>::create(),
         IRLuaWidgets::g_dispatchId,
         IRSystem::System<IRSystem::CAMERA_SCROLL_ZOOM>::create()}
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.omit_ = {
             IRSystem::LOD_UPDATE,
             IRSystem::REBUILD_GRID_VOXELS,
             IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
         }}
    );
    updatePipeline.push_back(IRSystem::createSystem<IRSystem::LIFETIME>());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::SYNC_VIEWPORT_SUBJECTS>(),
        }
    );
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Pipeline::unlitWorld());
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {PANEL, LABEL, BUTTON, SLIDER, CHECKBOX, RADIO, NUMBER_FIELD, LIST, DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::prev(widgetRenderSystems.end()),
        IRSystem::System<IRSystem::WIDGET_RENDER_HINTS>::create()
    );
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(renderPipeline.end(), Presentation::renderSystems(presentation));
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.omit_ = {IRSystem::FRAMEBUFFER_TO_SCREEN, IRSystem::GUI_CANVAS_TO_SCREEN}}
        )
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::VIEWPORT_TO_FRAMEBUFFER>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present(
            {.with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
             .omit_ = {IRSystem::TRIXEL_TO_FRAMEBUFFER}}
        )
    );
    IRLuaWidgets::appendGuiTestSystem(
        renderPipeline,
        IREngine::args().autoScreenshotWarmupFrames()
    );
    Presentation::appendProbeIfRequested(renderPipeline, presentation);
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}
