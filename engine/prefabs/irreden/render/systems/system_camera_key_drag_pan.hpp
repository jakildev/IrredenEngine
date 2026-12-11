#ifndef SYSTEM_CAMERA_KEY_DRAG_PAN_H
#define SYSTEM_CAMERA_KEY_DRAG_PAN_H

#include <irreden/ir_system.hpp>
#include <irreden/render/camera_drag_core.hpp>

namespace IRSystem {

template <>
struct System<CAMERA_KEY_DRAG_PAN> : IRPrefab::Camera::PanDragCore<CAMERA_KEY_DRAG_PAN> {};

} // namespace IRSystem

#endif /* SYSTEM_CAMERA_KEY_DRAG_PAN_H */
