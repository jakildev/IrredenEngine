#ifndef SYSTEM_CAMERA_MOUSE_ROTATE_H
#define SYSTEM_CAMERA_MOUSE_ROTATE_H

#include <irreden/ir_system.hpp>
#include <irreden/render/camera_drag_core.hpp>

namespace IRSystem {

template <>
struct System<CAMERA_MOUSE_ROTATE> : IRPrefab::Camera::OrbitDragCore<CAMERA_MOUSE_ROTATE> {};

} // namespace IRSystem

#endif /* SYSTEM_CAMERA_MOUSE_ROTATE_H */
