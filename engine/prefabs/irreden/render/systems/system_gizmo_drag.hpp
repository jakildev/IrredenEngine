#ifndef SYSTEM_GIZMO_DRAG_H
#define SYSTEM_GIZMO_DRAG_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/components/component_gizmo_handle.hpp>
#include <irreden/render/gizmo_drag_math.hpp>

namespace IRSystem {

// Editor gizmo drag — drives the interaction state machine from the pick read
// at the press, or an event-pixel query when that pick is stale. One drag is active at a
// time; the dragged handle's anchor entity (typically the gizmo group)
// gets its C_LocalTransform / accumulated rotation / accumulated scale
// updated until the mouse button releases.
//
// `enabled_` (default true) gates the whole state machine: disabled, no drag
// starts, and an active one ends where it is, exactly as a mouse-up would
// (the anchor keeps its last applied transform; endTick logs the release).
//
// Pipeline: INPUT, after GIZMO_HOVER. Mutates anchor
// `C_LocalTransform::translation_` (translate) and
// `C_LocalTransform::rotation_` (rotate; FK pose editing reads
// this through PROPAGATE_TRANSFORM + the skeletal skinning substrate);
// scale still only accumulates on the system params — render-side
// application has no canonical component yet, so scale remains a readout.
//
// Drag math (translate):
//   - At press, capture (a) the anchor's local position, (b) the
//     cursor's world point projected onto a fixed iso-depth plane
//     through the anchor.
//   - Each frame, recompute the cursor world point at THAT SAME plane
//     and project the world delta onto the handle's unit axis.
//   - Convert that axis displacement into the parent frame before adding
//     it to the anchor's captured local translation.
//   Fixing the plane prevents the gizmo from running away from the
//   cursor as its iso depth changes.
//
// Drag math (rotate):
//   - Use the screen-space cursor angle around the anchor's iso pixel for all
//     three rings.
//   - Shift held → angle snaps to `kRotateSnapStep` (π/12 = 15°).
//   - anchor.rotation_ = pressRotation ∘ quatAxisAngle(ringAxis, delta):
//     post-multiplying rotates about the anchor's LOCAL axis — the rings
//     are children of the anchor, so the grabbed ring's color always
//     names the local axis the user sees. Composed fresh from the
//     press-time rotation each frame (not incrementally), so a long
//     drag accumulates no quat drift.
//
// Drag math (scale):
//   - SCALE_CENTER: cursor screen-distance from press point → uniform
//     scale delta.
//   - SCALE_STICK: world axis projection (same as translate) → single-
//     axis scale delta.
template <> struct System<GIZMO_DRAG> {
    // Active drag — kNullEntity when no handle is being dragged.
    IREntity::EntityId dragHandle_ = IREntity::kNullEntity;
    IREntity::EntityId dragAnchor_ = IREntity::kNullEntity;
    IRComponents::GizmoKind dragKind_ = IRComponents::GizmoKind::TRANSLATE_ARROW;
    IRComponents::GizmoAxis dragAxis_ = IRComponents::GizmoAxis::NONE;

    // Press-time captures.
    IRMath::vec3 dragStartAnchorPos_ = IRMath::vec3(0.0f);
    IRMath::vec4 dragStartAnchorRot_ = IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    IRMath::vec3 dragStartCursorWorld_ = IRMath::vec3(0.0f);
    float dragPlaneIsoDepth_ = 0.0f;
    IRMath::vec3 dragAxisWorld_ = IRMath::vec3(0.0f);
    IRComponents::C_WorldTransform dragStartParentWorld_;
    IRMath::vec2 dragStartCursorScreen_ = IRMath::vec2(0.0f);
    IRMath::vec2 dragAnchorScreenIso_ = IRMath::vec2(0.0f);
    float dragStartRotateAngle_ = 0.0f;

    // Per-drag readouts for the rotate / scale gestures. applyDrag()
    // OVERWRITES each frame with a fresh delta from THAT drag's press
    // point — successive drags do NOT numerically stack here. Storage
    // is keyed by anchor so beginDrag() can reset to identity when the
    // gizmo target changes, keeping stale values from a previous
    // gizmo's drag from appearing as the new gizmo's current state.
    // endTick() reads these on the press→release transition to log the
    // final per-drag value. Rotation is carried by C_LocalTransform; scale
    // remains a diagnostic readout.
    IREntity::EntityId accumOwner_ = IREntity::kNullEntity;
    float accumRotateAngle_ = 0.0f;
    float accumScaleUniform_ = 1.0f;
    IRMath::vec3 accumScalePerAxis_ = IRMath::vec3(1.0f);

    bool enabled_ = true;
    IRPrefab::Camera::GestureOwnership cameraGestureOwnership_;
    bool cameraGestureOwned_ = false;
    bool extraCameraInput_ = false;

    // Submit custom navigation before this system's INPUT beginTick. Claims
    // accumulate for one tick; the gesture owner retains any left-button tail.
    void queueCameraInput(bool active = true) {
        extraCameraInput_ = extraCameraInput_ || active;
    }

    void updateCameraGesture(
        const IRPrefab::Camera::GestureInput &input,
        const IRPrefab::Camera::GestureControls &controls
    ) {
        claimCameraGesture(cameraGestureOwnership_.update(input, controls, extraCameraInput_));
        extraCameraInput_ = false;
    }

    void claimCameraGesture(bool claimed) {
        cameraGestureOwned_ = claimed;
        if (claimed)
            dragHandle_ = IREntity::kNullEntity;
    }

    // Per-frame input state.
    bool mouseLeftPressedThisFrame_ = false;
    bool mouseLeftReleasedThisFrame_ = false;
    bool mouseLeftDown_ = false;
    bool shiftHeld_ = false;
    IRMath::vec2 mouseScreen_ = IRMath::vec2(0.0f);
    IRMath::vec2 mouseCanvasIso_ = IRMath::vec2(0.0f);

    // 15 degrees in radians for shift-snap rotate.
    static constexpr float kRotateSnapStep = IRMath::kPi / 12.0f;
    // Pixel reference scale for SCALE_CENTER uniform sensitivity.
    static constexpr float kScaleCenterRefPixels = 200.0f;
    // World-unit reference scale for SCALE_STICK per-axis sensitivity.
    static constexpr float kScaleStickRefWorld = 8.0f;

    // Track previous drag handle across frames so the release transition
    // (any → kNullEntity) fires a one-shot final-state log; useful for
    // verifying ROTATE_RING / SCALE_* whose state lives on the system
    // params and isn't yet wired to a render-visible rotation / scale
    // component on the anchor.
    IREntity::EntityId prevDragHandle_ = IREntity::kNullEntity;

    struct Press {
        std::uint64_t frameId_ = 0;
        IRMath::ivec2 pixel_{};
        IRMath::vec2 window_{};
        IRMath::vec2 screen_{};
        IRMath::vec2 canvasIso_{};
        // Entity named by a current press-time pick. A stale pick leaves it
        // null and the event-pixel query names the entity.
        IREntity::EntityId entity_ = IREntity::kNullEntity;
    };
    struct PressStats {
        std::uint64_t requests_ = 0;
        std::uint64_t resolvedHandles_ = 0;
        std::uint64_t translated_ = 0;
        IRMath::ivec2 pixel_{};
        IREntity::EntityId handle_ = IREntity::kNullEntity;
        IRMath::vec3 delta_{};
    };
    PressStats pressStats_;
    Press press_;
    IREntity::EntityId resolvedHandle_ = IREntity::kNullEntity;
    // The press-time pick was current, so the drag starts at the live cursor
    // instead of a retained press_. resolvedHandle_ selects the handle.
    bool useHover_ = false;

    // A result belongs to one button-down interval. Only expose it to this
    // tick's live handle iteration, even when it names a non-handle.
    template <class Queries>
    void updatePress(Queries &queries, bool blocked, bool stale, const Press &event) {
        constexpr auto consumer = IRRender::PickConsumer::GIZMO;
        resolvedHandle_ = IREntity::kNullEntity;
        useHover_ = false;
        const bool accepting = enabled_ && !cameraGestureOwned_ && mouseLeftDown_ && !blocked;
        if (press_.frameId_ && (!accepting || mouseLeftPressedThisFrame_)) {
            queries.cancelMouseTrixelPickQuery(press_.frameId_, press_.pixel_, consumer);
            press_ = {};
        }
        if (!accepting)
            return;
        if (mouseLeftPressedThisFrame_) {
            if (!stale) {
                // C_GizmoHandle::hover_ comes from an earlier pick call, which
                // can have served an older frame than this one.
                resolvedHandle_ = event.entity_;
                useHover_ = true;
                return;
            }
            if (queries.requestMouseTrixelPickQuery(event.frameId_, event.pixel_, consumer)) {
                ++pressStats_.requests_;
                press_ = event;
            }
            return;
        }
        if (!press_.frameId_)
            return;
        IRRender::MouseTrixelPick result;
        double delayMs = 0.0;
        if (queries.takeMouseTrixelPickQuery(
                press_.frameId_,
                press_.pixel_,
                result,
                delayMs,
                consumer
            )) {
            resolvedHandle_ = result.entity_;
            press_.frameId_ = 0;
        }
    }

    void resolvePress() {
        if (!mouseLeftPressedThisFrame_ && !press_.frameId_) {
            useHover_ = false;
            resolvedHandle_ = IREntity::kNullEntity;
            return;
        }
        bool blocked = false;
        const bool starting = mouseLeftPressedThisFrame_ && enabled_ && !cameraGestureOwned_;
        if (starting || press_.frameId_) {
            IREntity::forEachComponent<IRComponents::C_HitBox2DGui>(
                [&blocked](IREntity::EntityId &, IRComponents::C_HitBox2DGui &hitbox) {
                    blocked = blocked || hitbox.hovered_;
                }
            );
            blocked = blocked ||
                      IRInput::checkKeyMouseButton(IRInput::kKeyButtonEscape, IRInput::PRESSED);
        }
        IRRender::MouseTrixelPick pick;
        if (starting && !blocked)
            pick = IRRender::getMouseTrixelPick();
        Press event;
        if (pick.stale_) {
            event = {
                IRRender::device()->presentingFrameId(),
                IRRender::mouseMainFramebufferPixel(),
                IRInput::getMousePosition(),
                mouseScreen_,
                mouseCanvasIso_
            };
        } else {
            event.entity_ = pick.entity_;
        }
        updatePress(IRRender::getRenderManager(), blocked, pick.stale_, event);
    }

    void beginTick() {
        updateCameraGesture(
            IRPrefab::Camera::gestureInput(),
            IRPrefab::Camera::registeredGestureControls()
        );
        mouseLeftPressedThisFrame_ = IRInput::checkKeyMouseButton(
            IRInput::KeyMouseButtons::kMouseButtonLeft,
            IRInput::ButtonStatuses::PRESSED
        );
        mouseLeftReleasedThisFrame_ = IRInput::checkKeyMouseButton(
            IRInput::KeyMouseButtons::kMouseButtonLeft,
            IRInput::ButtonStatuses::RELEASED
        );
        const bool held = IRInput::checkKeyMouseButton(
            IRInput::KeyMouseButtons::kMouseButtonLeft,
            IRInput::ButtonStatuses::HELD
        );
        mouseLeftDown_ = held || mouseLeftPressedThisFrame_;
        shiftHeld_ = IRInput::checkKeyMouseButton(
                         IRInput::KeyMouseButtons::kKeyButtonLeftShift,
                         IRInput::ButtonStatuses::HELD
                     ) ||
                     IRInput::checkKeyMouseButton(
                         IRInput::KeyMouseButtons::kKeyButtonRightShift,
                         IRInput::ButtonStatuses::HELD
                     );
        mouseScreen_ = IRInput::getMousePositionScreen();
        mouseCanvasIso_ = IRRender::mousePosition2DIsoWorldRender();
        resolvePress();

        if (dragHandle_ != IREntity::kNullEntity && (!mouseLeftDown_ || !enabled_)) {
            // Release on previous frame's HELD slipping to RELEASED+up, or
            // on the gate closing mid-drag.
            dragHandle_ = IREntity::kNullEntity;
        }
    }

    void tick(IREntity::EntityId id, IRComponents::C_GizmoHandle &handle) {
        if (!enabled_ || cameraGestureOwned_)
            return;
        if (startsDrag(id, handle))
            beginDrag(id, handle);

        // 2) Drag-update: this handle is the active one, mouse still down.
        if (dragHandle_ == id && mouseLeftDown_) {
            applyDrag();
            if (id == resolvedHandle_ && !useHover_) {
                ++pressStats_.resolvedHandles_;
                pressStats_.pixel_ = press_.pixel_;
                pressStats_.handle_ = id;
                pressStats_.delta_ =
                    IREntity::getComponent<IRComponents::C_LocalTransform>(dragAnchor_)
                        .translation_ -
                    dragStartAnchorPos_;
                if (dragKind_ == IRComponents::GizmoKind::TRANSLATE_ARROW &&
                    pressStats_.delta_ != IRMath::vec3(0.0f))
                    ++pressStats_.translated_;
            }
        }
    }

    void endTick() {
        if (prevDragHandle_ != IREntity::kNullEntity && dragHandle_ == IREntity::kNullEntity) {
            // Drag released this frame. Log final state per kind so the
            // ROTATE_RING / SCALE_* gestures are reviewable in headless
            // smoke runs (no render-visible rotation/scale yet).
            switch (dragKind_) {
            case IRComponents::GizmoKind::ROTATE_RING:
                IRE_LOG_INFO(
                    "GIZMO_DRAG ROTATE_RING axis={} release: angle={:.4f} rad ({})",
                    static_cast<int>(dragAxis_),
                    accumRotateAngle_,
                    shiftHeld_ ? "shift-snapped" : "free"
                );
                break;
            case IRComponents::GizmoKind::SCALE_CENTER:
                IRE_LOG_INFO("GIZMO_DRAG SCALE_CENTER release: uniform={:.4f}", accumScaleUniform_);
                break;
            case IRComponents::GizmoKind::SCALE_STICK:
                IRE_LOG_INFO(
                    "GIZMO_DRAG SCALE_STICK axis={} release: perAxis=({:.4f},{:.4f},{:.4f})",
                    static_cast<int>(dragAxis_),
                    accumScalePerAxis_.x,
                    accumScalePerAxis_.y,
                    accumScalePerAxis_.z
                );
                break;
            default:
                break;
            }
        }
        prevDragHandle_ = dragHandle_;
    }

    // True when this tick's press resolved to @p handle, its anchor is live and
    // no other drag is active.
    bool startsDrag(IREntity::EntityId id, const IRComponents::C_GizmoHandle &handle) const {
        return dragHandle_ == IREntity::kNullEntity && id == resolvedHandle_ &&
               handle.anchorEntity_ != IREntity::kNullEntity &&
               IREntity::entityExists(handle.anchorEntity_);
    }

    void beginDrag(IREntity::EntityId id, const IRComponents::C_GizmoHandle &handle) {
        dragHandle_ = id;
        dragAnchor_ = handle.anchorEntity_;
        dragKind_ = handle.kind_;
        dragAxis_ = handle.axis_;

        auto &anchorLocal = IREntity::getComponent<IRComponents::C_LocalTransform>(dragAnchor_);
        auto &anchorWorldTransform =
            IREntity::getComponent<IRComponents::C_WorldTransform>(dragAnchor_);
        const IRMath::vec3 anchorWorld = anchorWorldTransform.translation_;
        dragAxisWorld_ =
            IRPrefab::Gizmo::translationAxisWorld(axisToUnit(dragAxis_), anchorWorldTransform);
        const IREntity::EntityId parent = IREntity::getEntityManager().getParent(dragAnchor_);
        dragStartParentWorld_ =
            parent == IREntity::kNullEntity
                ? IRComponents::C_WorldTransform{}
                : IREntity::getComponent<IRComponents::C_WorldTransform>(parent);

        dragStartAnchorPos_ = anchorLocal.translation_;
        dragStartAnchorRot_ = anchorLocal.rotation_;
        dragPlaneIsoDepth_ = IRRender::canvasIsoDepthOfWorldPos(anchorWorld);
        dragStartCursorWorld_ =
            useHover_
                ? IRRender::mouseWorldPos3DAtIsoDepth(dragPlaneIsoDepth_)
                : IRRender::windowPointWorldPos3DAtIsoDepth(press_.window_, dragPlaneIsoDepth_);
        dragStartCursorScreen_ = useHover_ ? mouseScreen_ : press_.screen_;
        dragAnchorScreenIso_ = anchorIsoPosition(anchorWorld);

        // Reset per-anchor accumulators when the anchor changes so the
        // rotate / scale displays don't carry over between different
        // gizmos.
        if (accumOwner_ != dragAnchor_) {
            accumOwner_ = dragAnchor_;
            accumRotateAngle_ = 0.0f;
            accumScaleUniform_ = 1.0f;
            accumScalePerAxis_ = IRMath::vec3(1.0f);
        }

        dragStartRotateAngle_ = cursorCanvasAngle(useHover_ ? mouseCanvasIso_ : press_.canvasIso_);
    }

    void applyDrag() {
        IRComponents::C_LocalTransform anchorLocal =
            IREntity::getComponent<IRComponents::C_LocalTransform>(dragAnchor_);
        bool writesAnchor = false;

        switch (dragKind_) {
        case IRComponents::GizmoKind::TRANSLATE_ARROW: {
            const IRMath::vec3 cursorWorld =
                IRRender::mouseWorldPos3DAtIsoDepth(dragPlaneIsoDepth_);
            const IRMath::vec3 worldDelta = cursorWorld - dragStartCursorWorld_;
            anchorLocal.translation_ =
                dragStartAnchorPos_ + IRPrefab::Gizmo::translationDeltaInParent(
                                          worldDelta,
                                          dragAxisWorld_,
                                          dragStartParentWorld_
                                      );
            writesAnchor = true;
            break;
        }
        case IRComponents::GizmoKind::ROTATE_RING: {
            const float currentAngle = cursorCanvasAngle(mouseCanvasIso_);
            float delta = IRMath::wrapAnglePi(currentAngle - dragStartRotateAngle_);
            if (shiftHeld_) {
                delta = IRMath::round(delta / kRotateSnapStep) * kRotateSnapStep;
            }
            accumRotateAngle_ = delta;
            // Post-multiply = rotation about the anchor's LOCAL ring axis;
            // composed fresh from the press-time rotation so the drag
            // accumulates no quat drift (see the header drag-math note).
            anchorLocal.rotation_ = IRMath::quatMul(
                dragStartAnchorRot_,
                IRMath::quatAxisAngle(axisToUnit(dragAxis_), delta)
            );
            writesAnchor = true;
            break;
        }
        case IRComponents::GizmoKind::SCALE_STICK: {
            const IRMath::vec3 axisUnit = axisToUnit(dragAxis_);
            const IRMath::vec3 cursorWorld =
                IRRender::mouseWorldPos3DAtIsoDepth(dragPlaneIsoDepth_);
            const IRMath::vec3 worldDelta = cursorWorld - dragStartCursorWorld_;
            const float along = IRMath::dot(worldDelta, axisUnit);
            const float factor = 1.0f + along / kScaleStickRefWorld;
            IRMath::vec3 perAxis = IRMath::vec3(1.0f);
            switch (dragAxis_) {
            case IRComponents::GizmoAxis::X:
                perAxis.x = factor;
                break;
            case IRComponents::GizmoAxis::Y:
                perAxis.y = factor;
                break;
            case IRComponents::GizmoAxis::Z:
                perAxis.z = factor;
                break;
            default:
                break;
            }
            accumScalePerAxis_ = perAxis;
            break;
        }
        case IRComponents::GizmoKind::SCALE_CENTER: {
            const IRMath::vec2 screenDelta = mouseScreen_ - dragStartCursorScreen_;
            const float signedMag = screenDelta.x + screenDelta.y; // diagonal-positive convention
            accumScaleUniform_ = 1.0f + signedMag / kScaleCenterRefPixels;
            break;
        }
        default:
            break;
        }
        if (writesAnchor) {
            // A typed overwrite clears collision sleep (and static settling)
            // before publishing the edited pose; do not retain a row
            // reference across that structural boundary.
            IREntity::setComponent(dragAnchor_, anchorLocal);
        }
    }

    static SystemId create() {
        SystemId id = registerSystem<GIZMO_DRAG, IRComponents::C_GizmoHandle>("GizmoDrag");
        // dragHandle_ / dragAnchor_ are not C_Persistent, so IREntity::resetGameplay()
        // destroys them mid-drag (destroyAllExceptPreserved destroys per-entity via
        // destroyEntity, which fires this hook). Abort the whole drag on either id's
        // destruction so the next tick's `dragHandle_ == id` check simply stops
        // matching instead of applyDrag() reaching through a dead dragAnchor_.
        auto *params = getSystemParams<System<GIZMO_DRAG>>(id);
        IREntity::getEntityManager().registerPreDestroyHook([params](IREntity::EntityId destroyed) {
            if (params->dragHandle_ == destroyed || params->dragAnchor_ == destroyed) {
                params->dragHandle_ = IREntity::kNullEntity;
                params->dragAnchor_ = IREntity::kNullEntity;
            }
        });
        return id;
    }

  private:
    static IRMath::vec3 axisToUnit(IRComponents::GizmoAxis axis) {
        switch (axis) {
        case IRComponents::GizmoAxis::X:
            return IRMath::vec3(1.0f, 0.0f, 0.0f);
        case IRComponents::GizmoAxis::Y:
            return IRMath::vec3(0.0f, 1.0f, 0.0f);
        case IRComponents::GizmoAxis::Z:
            return IRMath::vec3(0.0f, 0.0f, 1.0f);
        case IRComponents::GizmoAxis::NONE:
        default:
            return IRMath::vec3(0.0f);
        }
    }

    static IRMath::vec2 anchorIsoPosition(IRMath::vec3 worldPos) {
        const IRMath::CardinalIndex idx =
            IRMath::rasterYawCardinalIndex(IRPrefab::Camera::getRasterYaw());
        const IRMath::vec3 rotated = IRMath::rotateCardinalZ(worldPos, idx);
        return IRMath::pos3DtoPos2DIso(rotated);
    }

    // Canvas-iso-space angle of the cursor measured from the anchor's
    // iso position, in radians. Both terms live in the rasterYaw-
    // rotated canvas iso frame (mousePosition2DIsoWorldRender ↔
    // pos3DtoPos2DIso(rotateCardinalZ(worldPos))) so the relative
    // vector is camera-pan invariant. IRMath::wrapAnglePi normalizes
    // deltas across the ±π discontinuity.
    float cursorCanvasAngle(IRMath::vec2 cursorCanvas) const {
        const IRMath::vec2 delta = cursorCanvas - dragAnchorScreenIso_;
        return IRMath::atan2(delta.y, delta.x);
    }
};

} // namespace IRSystem

#endif /* SYSTEM_GIZMO_DRAG_H */
