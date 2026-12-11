#ifndef SYSTEM_CAMERA_KEY_DRAG_ROTATE_H
#define SYSTEM_CAMERA_KEY_DRAG_ROTATE_H

#include <irreden/ir_system.hpp>
#include <irreden/render/camera_drag_core.hpp>

namespace IRSystem {

template <>
struct System<CAMERA_KEY_DRAG_ROTATE> : IRPrefab::Camera::OrbitDragCore<CAMERA_KEY_DRAG_ROTATE> {};

} // namespace IRSystem

#endif /* SYSTEM_CAMERA_KEY_DRAG_ROTATE_H */
