#ifndef IR_PREFAB_CAMERA_DRAG_CORE_H
#define IR_PREFAB_CAMERA_DRAG_CORE_H

#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/components/component_position_2d_iso.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/cursor_pivot.hpp>

#include <utility>

namespace IRPrefab::Camera {

inline const ButtonActivity &buttonActivity(const GestureInput &input, DragButton button) {
    return button == DragButton::LEFT ? input.left_ : input.middle_;
}

inline bool modifierActive(const GestureInput &input, DragModifier modifier) {
    switch (modifier) {
    case DragModifier::NONE:
        return true;
    case DragModifier::ALT:
        return input.alt_;
    case DragModifier::CONTROL:
        return input.control_;
    case DragModifier::SPACE:
        return input.space_;
    }
    return false;
}

inline bool bindingActive(const GestureInput &input, const DragBinding &binding) {
    return modifierActive(input, binding.requiredModifier_) &&
           (binding.excludedModifier_ == DragModifier::NONE ||
            !modifierActive(input, binding.excludedModifier_));
}

template <IRSystem::SystemName Name> struct OrbitDragCore : CursorPivot::OrbitAnchor {
    static_assert(dragBinding<Name>().kind_ == DragKind::ORBIT);
    static constexpr float kPixelsPerRevolution = 1280.0f;

    bool dragging_ = false;
    bool (*canStartGesture_)() = nullptr;
    bool latchByDefault_ = true;
    CursorPivot::FocusOptions pivotOptions_;
    IRMath::vec2 dragStartMouse_ = IRMath::vec2(0.0f);
    float dragStartYaw_ = 0.0f;
    float dragStartPitch_ = 0.0f;

    void tick(IRComponents::C_Camera &) {}

    void endTick() {
        const auto input = gestureInput();
        const auto &binding = dragBinding<Name>();
        const auto &button = buttonActivity(input, binding.button_);
        const bool shift = IRInput::checkKeyMouseModifiers(IRInput::kModifierShift);
        if (button.pressed_ && bindingActive(input, binding) && !dragging_ &&
            (!canStartGesture_ || canStartGesture_())) {
            dragging_ = true;
            dragStartMouse_ = IRInput::getMousePositionScreen();
            dragStartYaw_ = getYaw();
            dragStartPitch_ = getPitch();
            begin(shift != latchByDefault_, pivotOptions_);
        }
        if (dragging_ && button.held_) {
            const IRMath::vec2 delta = IRInput::getMousePositionScreen() - dragStartMouse_;
            setYawPitch(
                dragStartYaw_ + delta.x / kPixelsPerRevolution * IRMath::kTwoPi,
                dragStartPitch_ - delta.y / kPixelsPerRevolution * IRMath::kTwoPi
            );
            updateIndicator();
        }
        if (dragging_ && (button.released_ || (!button.pressed_ && !button.held_))) {
            end();
            dragging_ = false;
        }
    }

    static IRSystem::SystemId create() {
        const auto &binding = dragBinding<Name>();
        const IRSystem::SystemId id =
            IRSystem::registerSystem<Name, IRComponents::C_Camera, IRSystem::MainThread>(
                binding.registeredName_
            );
        auto *params = IRSystem::getSystemParams<IRSystem::System<Name>>(id);
        CursorPivot::installOrbitAnchorPreDestroyHook(
            params,
            [](auto *owner) -> CursorPivot::OrbitAnchor & { return *owner; },
            [](auto *owner) { owner->dragging_ = false; }
        );
        return id;
    }
};

template <IRSystem::SystemName Name> struct PanDragCore {
    static_assert(dragBinding<Name>().kind_ == DragKind::PAN);

    bool dragging_ = false;
    bool (*canStartGesture_)() = nullptr;
    IRMath::vec2 dragStartMouse_ = IRMath::vec2(0.0f);
    IRMath::vec2 dragStartCameraPos_ = IRMath::vec2(0.0f);
    IRMath::vec2 previousMouse_ = IRMath::vec2(0.0f);

    // Each displacement belongs to the view in which it was made. Replaying
    // the whole drag at a new yaw or zoom moves a stationary pointer's anchor.
    IRMath::vec2 samplePan(const GestureInput &input, IRMath::vec2 mouse) {
        const auto &binding = dragBinding<Name>();
        const auto &button = buttonActivity(input, binding.button_);
        if (button.pressed_ && bindingActive(input, binding) && !dragging_ &&
            (!canStartGesture_ || canStartGesture_())) {
            dragging_ = true;
            dragStartMouse_ = mouse;
            previousMouse_ = mouse;
        }
        if (!dragging_ || !button.held_) {
            dragging_ = false;
            return IRMath::vec2(0.0f);
        }
        return mouse - std::exchange(previousMouse_, mouse);
    }

    void tick(IRComponents::C_Camera &, IRComponents::C_Position2DIso &) {}

    void endTick() {
        const bool wasDragging = dragging_;
        const auto delta = samplePan(gestureInput(), IRInput::getMousePositionScreen());
        if (!wasDragging && dragging_)
            dragStartCameraPos_ = IRRender::getCameraPosition2DIso();
        if (delta == IRMath::vec2(0.0f))
            return;
        IRRender::panCamera(
            IRMath::screenDeltaToIsoDelta(
                IRRender::windowPointsToFramebufferPx(delta),
                IRRender::getTriangleStepSizeScreen()
            )
        );
    }

    static IRSystem::SystemId create() {
        const auto &binding = dragBinding<Name>();
        return IRSystem::registerSystem<
            Name,
            IRComponents::C_Camera,
            IRComponents::C_Position2DIso,
            IRSystem::MainThread>(binding.registeredName_);
    }
};

} // namespace IRPrefab::Camera

#endif /* IR_PREFAB_CAMERA_DRAG_CORE_H */
