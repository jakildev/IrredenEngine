#ifndef SYSTEM_CAMERA_MOUSE_PAN_H
#define SYSTEM_CAMERA_MOUSE_PAN_H

#include <irreden/ir_system.hpp>
#include <irreden/render/camera_drag_core.hpp>

namespace IRSystem {

template <> struct System<CAMERA_MOUSE_PAN> : IRPrefab::Camera::PanDragCore<CAMERA_MOUSE_PAN> {};

} // namespace IRSystem

#endif /* SYSTEM_CAMERA_MOUSE_PAN_H */
