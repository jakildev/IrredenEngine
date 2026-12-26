#ifndef IR_VOXEL_EDITOR_CONTROLLER_SYSTEMS_H
#define IR_VOXEL_EDITOR_CONTROLLER_SYSTEMS_H

#include "../editor_core.hpp"

#include <irreden/ir_system.hpp>

#include <memory>

namespace IRVoxelEditor {

struct RenderControllerSystems {
    IRSystem::SystemId dockRender_;
    IRSystem::SystemId helpRender_;
};

struct InputControllerSystems {
    IRSystem::SystemId palette_;
    IRSystem::SystemId bonePaint_;
};

struct ViewportControllerSystems {
    std::shared_ptr<RotateParams> state_;
    IRSystem::SystemId scroll_;
    IRSystem::SystemId rotate_;
};

struct HelpControllerSystems {
    IRSystem::SystemId prepare_;
    IRSystem::SystemId capture_;
};

RenderControllerSystems createRenderControllerSystems(EditorState &editor);
InputControllerSystems createInputControllerSystems(EditorState &editor);
ViewportControllerSystems createViewportControllerSystems(EditorState &editor);
HelpControllerSystems createHelpControllerSystems(EditorState &editor);

} // namespace IRVoxelEditor

#endif // IR_VOXEL_EDITOR_CONTROLLER_SYSTEMS_H
