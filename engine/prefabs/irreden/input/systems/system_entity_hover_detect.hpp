#ifndef SYSTEM_ENTITY_HOVER_DETECT_H
#define SYSTEM_ENTITY_HOVER_DETECT_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/input/components/component_entity_event_handlers.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/input/pick_priority.hpp>

#include <cstdint>

namespace IRSystem {

// Spelling insurance: out-of-tree consumers may name this type directly
// rather than going through the accessor.
using EntityEventHandlers = IRComponents::C_EntityEventHandlers;

// The world's Lua handler registry. Lazy-creates the singleton row on first
// call, which `World`'s ctor already did — see the seed in `world.cpp` for
// why that pre-warm matters (a first registration from inside a system tick
// would otherwise be an eager structural change mid-iteration).
inline IRComponents::C_EntityEventHandlers &getEntityEventHandlers() {
    return IREntity::singleton<IRComponents::C_EntityEventHandlers>();
}

struct C_EntityHoverDetectTag {};

template <> struct System<ENTITY_HOVER_DETECT> {
    IREntity::EntityId previousHoveredEntity_ = IREntity::kNullEntity;
    int logThrottleCounter_ = 0;
    int queryLogThrottleCounter_ = 0;
    static constexpr int kPendingPickFrameLimit = 4;
    struct PendingPickDispatch {
        std::uint64_t frameId_ = 0;
        IRMath::ivec2 cursorPixel_{};
        IRPrefab::PickPriority::Candidate hitboxPick_{};
        IRPrefab::PickPriority::Candidate fallbackPick_{};
        IREntity::EntityId guiHovered_ = IREntity::kNullEntity;
        bool leftPressed_ = false;
        bool rightPressed_ = false;
        bool active_ = false;

        bool waitExpired(std::uint64_t presentingFrameId) const {
            return presentingFrameId >= frameId_ &&
                   presentingFrameId - frameId_ >= kPendingPickFrameLimit;
        }
    };
    PendingPickDispatch pendingPick_;
    bool deferredLeftPressed_ = false;
    bool deferredRightPressed_ = false;

    void tick(C_EntityHoverDetectTag &) {}

    void beginTick() {
        const bool rightPressedThisTick = IRInput::checkKeyMouseButton(
            KeyMouseButtons::kMouseButtonRight,
            ButtonStatuses::PRESSED
        );
        const bool leftPressedRead = pendingPick_.active_;
        const bool leftPressedThisTick = leftPressedRead && IRInput::checkKeyMouseButton(
                                                                KeyMouseButtons::kMouseButtonLeft,
                                                                ButtonStatuses::PRESSED
                                                            );
        if (pendingPick_.active_) {
            IRRender::MouseTrixelPick queried;
            double delayMs = 0.0;
            if (!IRRender::getRenderManager().takeMouseTrixelPickQuery(
                    pendingPick_.frameId_,
                    pendingPick_.cursorPixel_,
                    queried,
                    delayMs
                )) {
                if (!pendingPick_.waitExpired(IRRender::device()->presentingFrameId())) {
                    deferredLeftPressed_ = deferredLeftPressed_ || leftPressedThisTick;
                    deferredRightPressed_ = deferredRightPressed_ || rightPressedThisTick;
                    return;
                }
                IRRender::getRenderManager().cancelMouseTrixelPickQuery(
                    pendingPick_.frameId_,
                    pendingPick_.cursorPixel_
                );
                const IREntity::EntityId currentHovered =
                    pendingPick_.guiHovered_ != IREntity::kNullEntity
                        ? pendingPick_.guiHovered_
                        : pendingPick_.fallbackPick_.entity_;
                applyHoverTransition(currentHovered);
                dispatchClicks(
                    currentHovered,
                    pendingPick_.leftPressed_,
                    pendingPick_.rightPressed_
                );
                pendingPick_ = {};
                deferredLeftPressed_ = deferredLeftPressed_ || leftPressedThisTick;
                deferredRightPressed_ = deferredRightPressed_ || rightPressedThisTick;
            } else {
                if (++queryLogThrottleCounter_ % 600 == 1) {
                    IRE_LOG_INFO(
                        "EVENT-CURSOR-PICK frame={} pixel={},{} delay_ms={:.3f}",
                        queried.frameId_,
                        queried.renderedCursorPixel_.x,
                        queried.renderedCursorPixel_.y,
                        delayMs
                    );
                }
                if (queried.entity_ != IREntity::kNullEntity) {
                    IRPrefab::PickPriority::select(
                        pendingPick_.hitboxPick_,
                        {queried.entity_, queried.priority_, queried.isoDepth_}
                    );
                }
                const IREntity::EntityId currentHovered =
                    pendingPick_.guiHovered_ != IREntity::kNullEntity
                        ? pendingPick_.guiHovered_
                        : pendingPick_.hitboxPick_.entity_;
                applyHoverTransition(currentHovered);
                dispatchClicks(
                    currentHovered,
                    pendingPick_.leftPressed_,
                    pendingPick_.rightPressed_
                );
                pendingPick_ = {};
            }
        }

        // GUI hitboxes always own the cursor. World hitboxes and the trixel
        // readback then share one priority/depth comparison: higher authored
        // priority wins, followed by nearest iso depth. Equal candidates keep
        // archetype iteration order. Pipeline order
        // HITBOX_MOUSE_TEST{,_GUI} → ENTITY_HOVER_DETECT populates the
        // flags before this read; if a creation omits either hitbox
        // system, its scan finds zero hovered entities and the priority
        // chain falls through.
        IREntity::EntityId guiHovered = IREntity::kNullEntity;
        IREntity::forEachComponent<C_HitBox2DGui>(
            [&guiHovered](IREntity::EntityId &id, C_HitBox2DGui &hitbox) {
                if (guiHovered == IREntity::kNullEntity && hitbox.hovered_) {
                    guiHovered = id;
                }
            }
        );

        IRPrefab::PickPriority::Candidate bestPick;
        IREntity::forEachComponent<C_HitBox2D>(
            [&bestPick](IREntity::EntityId &id, C_HitBox2D &hitbox) {
                if (hitbox.hovered_) {
                    IRPrefab::PickPriority::select(
                        bestPick,
                        {id, hitbox.pickPriority_, hitbox.isoDepth_}
                    );
                }
            }
        );

        const IRRender::MouseTrixelPick trixelPick = IRRender::getMouseTrixelPick();
        const bool hasLeftClickTarget = trixelPick.stale_ || guiHovered != IREntity::kNullEntity ||
                                        bestPick.entity_ != IREntity::kNullEntity ||
                                        trixelPick.entity_ != IREntity::kNullEntity;
        const bool leftPressedNow =
            leftPressedThisTick || (!leftPressedRead && hasLeftClickTarget &&
                                    IRInput::checkKeyMouseButton(
                                        KeyMouseButtons::kMouseButtonLeft,
                                        ButtonStatuses::PRESSED
                                    ));
        const bool rightPressed = rightPressedThisTick || deferredRightPressed_;
        const bool leftPressed = leftPressedNow || deferredLeftPressed_;
        deferredRightPressed_ = false;
        deferredLeftPressed_ = false;
        if (trixelPick.stale_ && guiHovered == IREntity::kNullEntity) {
            const IRMath::ivec2 cursorPixel = IRRender::mouseMainFramebufferPixel();
            const std::uint64_t queryFrameId = IRRender::device()->presentingFrameId();
            if (IRRender::getRenderManager()
                    .requestMouseTrixelPickQuery(queryFrameId, cursorPixel)) {
                pendingPick_.frameId_ = queryFrameId;
                pendingPick_.cursorPixel_ = cursorPixel;
                pendingPick_.hitboxPick_ = bestPick;
                pendingPick_.fallbackPick_ = bestPick;
                if (trixelPick.entity_ != IREntity::kNullEntity) {
                    IRPrefab::PickPriority::select(
                        pendingPick_.fallbackPick_,
                        {trixelPick.entity_, trixelPick.priority_, trixelPick.isoDepth_}
                    );
                }
                pendingPick_.guiHovered_ = guiHovered;
                pendingPick_.leftPressed_ = leftPressed;
                pendingPick_.rightPressed_ = rightPressed;
                pendingPick_.active_ = true;
                return;
            }
        }
        if (trixelPick.entity_ != IREntity::kNullEntity) {
            IRPrefab::PickPriority::select(
                bestPick,
                {trixelPick.entity_, trixelPick.priority_, trixelPick.isoDepth_}
            );
        }

        const IREntity::EntityId currentHovered =
            guiHovered != IREntity::kNullEntity ? guiHovered : bestPick.entity_;

        if (++logThrottleCounter_ % 600 == 0 && currentHovered != IREntity::kNullEntity) {
            IRE_LOG_DEBUG("[HoverDetect] eid={}", currentHovered);
        }

        applyHoverTransition(currentHovered);
        dispatchClicks(currentHovered, leftPressed, rightPressed);
    }

    // Hover enter/leave dispatch. Callable without a GL context: beginTick's
    // three resolution sources go through the IRRender/IRInput manager
    // globals; this half does not.
    void applyHoverTransition(IREntity::EntityId currentHovered) {
        if (currentHovered == previousHoveredEntity_) {
            return;
        }
        IRE_LOG_DEBUG(
            "[HoverDetect] state change: {} -> {}",
            previousHoveredEntity_,
            currentHovered
        );
        // singletonOrNull, never the lazy-creating singleton<>: a mid-tick
        // eager createEntity is a structural change during iteration. No
        // registry yet means no handlers to dispatch — a no-op.
        auto *handlers = IREntity::singletonOrNull<IRComponents::C_EntityEventHandlers>();
        if (handlers != nullptr) {
            if (previousHoveredEntity_ != IREntity::kNullEntity) {
                handlers->fireUnhovered(previousHoveredEntity_);
            }
            if (currentHovered != IREntity::kNullEntity) {
                handlers->fireHovered(currentHovered);
            }
        }
        previousHoveredEntity_ = currentHovered;
    }

    IREntity::EntityId hoveredEntity() const {
        return previousHoveredEntity_;
    }

    void forgetDestroyedEntity(IREntity::EntityId destroyed) {
        if (previousHoveredEntity_ == destroyed) {
            previousHoveredEntity_ = IREntity::kNullEntity;
        }
        if (pendingPick_.hitboxPick_.entity_ == destroyed) {
            pendingPick_.hitboxPick_ = {};
        }
        if (pendingPick_.fallbackPick_.entity_ == destroyed) {
            pendingPick_.fallbackPick_ = {};
        }
        if (pendingPick_.guiHovered_ == destroyed) {
            pendingPick_.guiHovered_ = IREntity::kNullEntity;
        }
    }

    static SystemId create() {
        SystemId id =
            registerSystem<ENTITY_HOVER_DETECT, C_EntityHoverDetectTag>("EntityHoverDetect");
        // previousHoveredEntity_ is an event *payload*, not a cached handle
        // with a lazy-respawn guard, and System<N> members survive
        // resetGameplay (systems are never destroyed). Without this hook the
        // transition after a resetGameplay that destroyed the hovered entity
        // would hand the dead id to every Lua onEntityUnhovered handler.
        // Nulling it here deliberately SUPPRESSES that unhover rather than
        // delivering it against a corpse — the documented behaviour, see
        // input/CLAUDE.md.
        auto *params = getSystemParams<System<ENTITY_HOVER_DETECT>>(id);
        IREntity::getEntityManager().registerPreDestroyHook([params](IREntity::EntityId destroyed) {
            params->forgetDestroyedEntity(destroyed);
        });
        return id;
    }

  private:
    void dispatchClicks(IREntity::EntityId currentHovered, bool leftPressed, bool rightPressed) {
        leftPressed = leftPressed && currentHovered != IREntity::kNullEntity;
        if (!rightPressed && !leftPressed) {
            return;
        }
        auto *handlers = IREntity::singletonOrNull<IRComponents::C_EntityEventHandlers>();
        if (handlers == nullptr) {
            return;
        }
        if (rightPressed) {
            handlers->fireRightClick();
            if (currentHovered != IREntity::kNullEntity) {
                IRE_LOG_DEBUG("[Click] Entity {} clicked (right button)", currentHovered);
                handlers->fireClicked(currentHovered, IRComponents::EntityClickButton::RIGHT);
            }
        }
        if (leftPressed) {
            IRE_LOG_DEBUG("[Click] Entity {} clicked (left button)", currentHovered);
            handlers->fireClicked(currentHovered, IRComponents::EntityClickButton::LEFT);
        }
    }
};

} // namespace IRSystem

#endif /* SYSTEM_ENTITY_HOVER_DETECT_H */
