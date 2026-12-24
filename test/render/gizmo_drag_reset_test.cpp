#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/systems/system_gizmo_drag.hpp>

namespace {

// GIZMO_DRAG caches the dragged handle's id (`dragHandle_`) and its
// anchor's id (`dragAnchor_`) in System<N> members. Neither entity is
// C_Persistent, so IREntity::resetGameplay() mid-drag destroys both; without
// the pre-destroy hook the cached ids would dangle and the next tick's
// `dragHandle_ == id` match (or applyDrag()'s getComponent on dragAnchor_)
// would reach through a dead id instead of the drag aborting cleanly.
class GizmoDragResetTest : public testing::Test {
  protected:
    GizmoDragResetTest()
        : m_entity_manager{}
        , m_system_manager{} {}

    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(GizmoDragResetTest, DragHandleAndAnchorDangleIsClearedAcrossResetGameplay) {
    const auto sysId = IRSystem::createSystem<IRSystem::GIZMO_DRAG>();
    auto *params = m_system_manager.getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(sysId);
    ASSERT_NE(params, nullptr);

    // Stand in for a live drag's press-time capture without needing real
    // mouse input — any non-persistent entities dangle identically.
    params->dragHandle_ = IREntity::createEntity();
    params->dragAnchor_ = IREntity::createEntity();
    ASSERT_NE(params->dragHandle_, IREntity::kNullEntity);
    ASSERT_NE(params->dragAnchor_, IREntity::kNullEntity);

    IREntity::resetGameplay();

    EXPECT_EQ(params->dragHandle_, IREntity::kNullEntity)
        << "pre-destroy hook must null dragHandle_ so the next tick's `dragHandle_ "
           "== id` check stops matching a dead id";
    EXPECT_EQ(params->dragAnchor_, IREntity::kNullEntity)
        << "pre-destroy hook must null dragAnchor_ so applyDrag() cannot reach "
           "getComponent through a dead anchor id";
}

TEST_F(GizmoDragResetTest, UnrelatedEntityDestructionLeavesDragStateIntact) {
    const auto sysId = IRSystem::createSystem<IRSystem::GIZMO_DRAG>();
    auto *params = m_system_manager.getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(sysId);
    ASSERT_NE(params, nullptr);

    const auto handle = IREntity::createEntity();
    const auto anchor = IREntity::createEntity();
    params->dragHandle_ = handle;
    params->dragAnchor_ = anchor;
    const auto other = IREntity::createEntity();

    // Direct EntityManager::destroyEntity, not the deferred IREntity:: free
    // function — the pre-destroy hook fires synchronously inside the
    // immediate destroy path, and this test needs that ordering guarantee.
    m_entity_manager.destroyEntity(other);

    EXPECT_EQ(params->dragHandle_, handle)
        << "the hook must only clear drag state on an exact dragHandle_/dragAnchor_ "
           "match, not on any destruction";
    EXPECT_EQ(params->dragAnchor_, anchor)
        << "the hook must only clear drag state on an exact dragHandle_/dragAnchor_ "
           "match, not on any destruction";
}

TEST_F(GizmoDragResetTest, CameraOwnedPressCannotStartHoveredHandleDrag) {
    const auto anchor = IREntity::createEntity();
    const auto handleEntity = IREntity::createEntity();
    IRComponents::C_GizmoHandle handle;
    handle.hover_ = true;
    handle.anchorEntity_ = anchor;
    IRSystem::System<IRSystem::GIZMO_DRAG> drag;
    drag.mouseLeftPressedThisFrame_ = true;
    drag.mouseLeftDown_ = true;
    drag.claimCameraGesture(true);
    drag.tick(handleEntity, handle);
    EXPECT_EQ(drag.dragHandle_, IREntity::kNullEntity);
}

TEST_F(GizmoDragResetTest, CameraAcquisitionEndsDragWithoutDiscardingHistoryCapture) {
    IRSystem::System<IRSystem::GIZMO_DRAG> drag;
    drag.dragHandle_ = IREntity::createEntity();
    drag.dragAnchor_ = IREntity::createEntity();
    drag.dragStartAnchorPos_ = IRMath::vec3(1.0f, 2.0f, 3.0f);
    const auto anchor = drag.dragAnchor_;
    drag.claimCameraGesture(true);
    EXPECT_EQ(drag.dragHandle_, IREntity::kNullEntity);
    EXPECT_EQ(drag.dragAnchor_, anchor);
    EXPECT_EQ(drag.dragStartAnchorPos_, IRMath::vec3(1.0f, 2.0f, 3.0f));
}

TEST(GizmoDragGestureTest, CustomNavigationClaimIsConsumedButOwnsRemainingLeftGesture) {
    IRSystem::System<IRSystem::GIZMO_DRAG> drag;
    IRPrefab::Camera::GestureInput input;
    input.left_ = {true, true, false};
    drag.queueCameraInput();
    drag.queueCameraInput(false);
    drag.updateCameraGesture(input, {});
    EXPECT_TRUE(drag.cameraGestureOwned_);
    EXPECT_FALSE(drag.extraCameraInput_);
    input.left_ = {false, true, false};
    drag.updateCameraGesture(input, {});
    EXPECT_TRUE(drag.cameraGestureOwned_);
    input.left_ = {false, false, true};
    drag.updateCameraGesture(input, {});
    EXPECT_TRUE(drag.cameraGestureOwned_);
    drag.updateCameraGesture({}, {});
    EXPECT_FALSE(drag.cameraGestureOwned_);
    drag.queueCameraInput();
    drag.updateCameraGesture({}, {});
    EXPECT_TRUE(drag.cameraGestureOwned_);
    drag.updateCameraGesture({}, {});
    EXPECT_FALSE(drag.cameraGestureOwned_);
}

TEST(GizmoDragTransformTest, RotatedRootArrowUsesItsVisibleWorldAxis) {
    IRComponents::C_WorldTransform anchor;
    anchor.rotation_ = IRMath::quatAxisAngle(IRMath::vec3(0.0f, 0.0f, 1.0f), IRMath::kPi * 0.5f);
    const auto axis = IRPrefab::Gizmo::translationAxisWorld(IRMath::vec3(1.0f, 0.0f, 0.0f), anchor);
    const auto delta =
        IRPrefab::Gizmo::translationDeltaInParent(IRMath::vec3(2.0f, 3.0f, 0.0f), axis, {});
    EXPECT_NEAR(axis.x, 0.0f, 0.0001f);
    EXPECT_NEAR(axis.y, 1.0f, 0.0001f);
    EXPECT_NEAR(delta.x, 0.0f, 0.0001f);
    EXPECT_NEAR(delta.y, 3.0f, 0.0001f);
}

TEST(GizmoDragTransformTest, RotatedScaledParentConvertsWorldDragIntoLocalTranslation) {
    IRComponents::C_WorldTransform parent;
    parent.rotation_ = IRMath::quatAxisAngle(IRMath::vec3(0.0f, 0.0f, 1.0f), IRMath::kPi * 0.5f);
    parent.scale_ = IRMath::vec3(2.0f, 3.0f, 4.0f);
    IRComponents::C_WorldTransform anchor = parent;
    const auto axis = IRPrefab::Gizmo::translationAxisWorld(IRMath::vec3(1.0f, 0.0f, 0.0f), anchor);
    const auto delta =
        IRPrefab::Gizmo::translationDeltaInParent(IRMath::vec3(0.0f, 6.0f, 0.0f), axis, parent);
    EXPECT_NEAR(delta.x, 3.0f, 0.0001f);
    EXPECT_NEAR(delta.y, 0.0f, 0.0001f);
    EXPECT_NEAR(delta.z, 0.0f, 0.0001f);
    const auto worldDelta = IRMath::rotateVectorByQuat(parent.scale_ * delta, parent.rotation_);
    EXPECT_NEAR(worldDelta.x, 0.0f, 0.0001f);
    EXPECT_NEAR(worldDelta.y, 6.0f, 0.0001f);
}

TEST(GizmoDragTransformTest, ChildRotationAndReflectedParentKeepTheDrawnArrowDirection) {
    IRComponents::C_WorldTransform parent;
    parent.rotation_ = IRMath::quatAxisAngle(IRMath::vec3(0.0f, 0.0f, 1.0f), IRMath::kPi * 0.5f);
    parent.scale_ = IRMath::vec3(-2.0f, 3.0f, 4.0f);
    IRComponents::C_WorldTransform anchor = parent;
    anchor.rotation_ = IRMath::quatMul(parent.rotation_, parent.rotation_);
    const auto axis = IRPrefab::Gizmo::translationAxisWorld(IRMath::vec3(1.0f, 0.0f, 0.0f), anchor);
    EXPECT_NEAR(axis.x, 1.0f, 0.0001f);
    const auto delta =
        IRPrefab::Gizmo::translationDeltaInParent(IRMath::vec3(6.0f, 0.0f, 0.0f), axis, parent);
    const auto worldDelta = IRMath::rotateVectorByQuat(parent.scale_ * delta, parent.rotation_);
    EXPECT_NEAR(worldDelta.x, 6.0f, 0.0001f);
    EXPECT_NEAR(worldDelta.y, 0.0f, 0.0001f);
    EXPECT_NEAR(delta.y, -2.0f, 0.0001f);
}

TEST(GizmoDragTransformTest, ZeroScaleDoesNotProduceAnInvalidTranslation) {
    IRComponents::C_WorldTransform parent;
    parent.scale_ = IRMath::vec3(1.0f, 0.0f, 1.0f);
    EXPECT_EQ(
        IRPrefab::Gizmo::translationDeltaInParent(
            IRMath::vec3(1.0f),
            IRMath::vec3(1.0f, 0.0f, 0.0f),
            parent
        ),
        IRMath::vec3(0.0f)
    );
    EXPECT_EQ(
        IRPrefab::Gizmo::translationAxisWorld(IRMath::vec3(0.0f, 1.0f, 0.0f), parent),
        IRMath::vec3(0.0f)
    );
}

using GizmoDrag = IRSystem::System<IRSystem::GIZMO_DRAG>;

constexpr IRRender::MouseTrixelPick kStalePick{.stale_ = true};

struct PressQueries {
    int requests_ = 0;
    int cancellations_ = 0;
    bool ready_ = false;
    IREntity::EntityId target_ = IREntity::kNullEntity;

    bool
    requestMouseTrixelPickQuery(std::uint64_t, IRMath::ivec2, IRRender::PickConsumer consumer) {
        EXPECT_EQ(consumer, IRRender::PickConsumer::GIZMO);
        ++requests_;
        return true;
    }

    void cancelMouseTrixelPickQuery(std::uint64_t, IRMath::ivec2, IRRender::PickConsumer) {
        ++cancellations_;
    }

    bool takeMouseTrixelPickQuery(
        std::uint64_t frame,
        IRMath::ivec2 pixel,
        IRRender::MouseTrixelPick &result,
        double &,
        IRRender::PickConsumer
    ) {
        EXPECT_EQ(frame, 33u);
        EXPECT_EQ(pixel, IRMath::ivec2(796, 416));
        result.entity_ = target_;
        return ready_;
    }
};

TEST_F(GizmoDragResetTest, DelayedPickRetainsPressWhileCursorMovesAndExpiresAfterOneTick) {
    GizmoDrag drag;
    PressQueries queries;
    queries.target_ = IREntity::createEntity();
    const GizmoDrag::Press press{33, {796, 416}, {794, 485}, {794, 485}, {1, 2}};
    drag.updatePress(queries, false, kStalePick, press);
    EXPECT_EQ(queries.requests_, 0);
    EXPECT_EQ(drag.pressStats_.requests_, 0u);
    drag.mouseLeftPressedThisFrame_ = drag.mouseLeftDown_ = true;
    drag.updatePress(queries, false, kStalePick, press);
    EXPECT_FALSE(drag.pressIsCurrent_);
    drag.mouseLeftPressedThisFrame_ = false;
    drag.mouseScreen_ = IRMath::vec2(762, 501);
    drag.updatePress(queries, false, kStalePick, {});
    EXPECT_EQ(drag.resolvedHandle_, IREntity::kNullEntity);
    queries.ready_ = true;
    drag.updatePress(queries, false, {}, {});
    EXPECT_EQ(queries.requests_, 1);
    EXPECT_EQ(drag.pressStats_.requests_, 1u);
    EXPECT_EQ(drag.resolvedHandle_, queries.target_);
    EXPECT_EQ(drag.press_.window_, press.window_);
    EXPECT_EQ(drag.press_.screen_ - drag.mouseScreen_, IRMath::vec2(32, -16));
    EXPECT_EQ(drag.press_.canvasIso_, press.canvasIso_);

    // A non-handle result cannot select a different, hovered handle.
    IRComponents::C_GizmoHandle other;
    other.hover_ = true;
    other.anchorEntity_ = IREntity::createEntity();
    drag.tick(IREntity::createEntity(), other);
    EXPECT_EQ(drag.dragHandle_, IREntity::kNullEntity);
    EXPECT_EQ(drag.pressStats_.resolvedHandles_, 0u);
    m_entity_manager.destroyEntity(other.anchorEntity_);
    drag.tick(queries.target_, other);
    EXPECT_EQ(drag.dragHandle_, IREntity::kNullEntity);
    drag.updatePress(queries, false, {}, {});
    EXPECT_EQ(drag.resolvedHandle_, IREntity::kNullEntity);
}

TEST(GizmoDragGestureTest, PendingPressCannotSurviveReleaseDisableCameraOrGui) {
    for (int reason = 0; reason < 4; ++reason) {
        SCOPED_TRACE(reason);
        GizmoDrag drag;
        PressQueries queries;
        drag.mouseLeftPressedThisFrame_ = drag.mouseLeftDown_ = true;
        drag.updatePress(queries, false, kStalePick, {33, {796, 416}});
        drag.mouseLeftPressedThisFrame_ = false;
        drag.mouseLeftDown_ = reason != 0;
        drag.enabled_ = reason != 1;
        drag.claimCameraGesture(reason == 2);
        queries.ready_ = true;
        drag.updatePress(queries, reason == 3, {}, {});
        EXPECT_EQ(queries.cancellations_, 1);
        EXPECT_EQ(drag.press_.frameId_, 0u);
        EXPECT_EQ(drag.resolvedHandle_, IREntity::kNullEntity);
        EXPECT_FALSE(drag.pressIsCurrent_);
    }
}

// Two live handles and a left press. A current pick must decide the drag by
// itself: GIZMO_HOVER stamps hover_ from an earlier pick call, which can have
// served an older frame. The cases stop at claimDrag because capturing the
// drag start needs a live RenderManager.
class GizmoCurrentPressTest : public GizmoDragResetTest {
  protected:
    GizmoCurrentPressTest() {
        m_picked.anchorEntity_ = IREntity::createEntity();
        m_other.anchorEntity_ = IREntity::createEntity();
        m_drag.mouseLeftPressedThisFrame_ = m_drag.mouseLeftDown_ = true;
    }

    void press(IREntity::EntityId entity) {
        m_drag.updatePress(m_queries, false, {.entity_ = entity}, {});
    }

    IREntity::EntityId m_pickedId = IREntity::createEntity();
    IREntity::EntityId m_otherId = IREntity::createEntity();
    IRComponents::C_GizmoHandle m_picked;
    IRComponents::C_GizmoHandle m_other;
    GizmoDrag m_drag;
    PressQueries m_queries;
};

TEST_F(GizmoCurrentPressTest, StartsOnThePickedHandleWhenNoHandleIsHovered) {
    press(m_pickedId);
    EXPECT_FALSE(m_drag.claimDrag(m_otherId, m_other));
    EXPECT_TRUE(m_drag.claimDrag(m_pickedId, m_picked));
    EXPECT_EQ(m_drag.dragHandle_, m_pickedId);
    EXPECT_EQ(m_drag.dragAnchor_, m_picked.anchorEntity_);
    EXPECT_TRUE(m_drag.pressIsCurrent_);
    EXPECT_EQ(m_queries.requests_, 0);
    EXPECT_EQ(m_drag.pressStats_.requests_, 0u);
}

TEST_F(GizmoCurrentPressTest, IgnoresAStaleHoverOnAnotherHandle) {
    m_other.hover_ = true;
    press(m_pickedId);
    EXPECT_FALSE(m_drag.claimDrag(m_otherId, m_other));
    EXPECT_EQ(m_drag.dragHandle_, IREntity::kNullEntity);
    EXPECT_TRUE(m_drag.claimDrag(m_pickedId, m_picked));
    EXPECT_EQ(m_drag.dragHandle_, m_pickedId);
}

TEST_F(GizmoCurrentPressTest, EmptyPickStartsNothingAndTheResultLastsOneTick) {
    m_picked.hover_ = true;
    press(IREntity::kNullEntity);
    EXPECT_FALSE(m_drag.claimDrag(m_pickedId, m_picked));

    press(m_pickedId);
    m_drag.mouseLeftPressedThisFrame_ = false;
    m_drag.updatePress(m_queries, false, {}, {});
    EXPECT_FALSE(m_drag.claimDrag(m_pickedId, m_picked));
}

} // namespace
