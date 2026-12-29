#include "scenes.hpp"

#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>

#include <irreden/common/settings_registry.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/camera_gesture.hpp>
#include <irreden/render/cursor_pivot.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/settings_menu_state.hpp>

#include <string>

using namespace IRComponents;
using IRMath::vec2;
using IRMath::vec3;
using IRMath::vec4;

namespace FogDemo {
namespace {

// A sub-voxel step, so the vision circle's edge slides instead of snapping.
constexpr float kObserverStepPerFrame = 0.22f;
// Keeps the observer's feet on the floor when the click lands beyond it.
constexpr float kObserverRange = kFloorSize * 0.5f - 2.0f;

} // namespace

void spawnObserver(State &demo, vec2 position) {
    ObserverState &observer = demo.observer_;
    observer.position_ = position;
    observer.target_ = position;
    observer.marker_ = IREntity::createEntity(
        C_LocalTransform{vec3(position, kObserverMarkerZ)},
        C_ShapeDescriptor{
            IRRender::ShapeType::CYLINDER,
            vec4(1.5f, 1.5f, 5.0f, 0.0f),
            IRMath::Color{240, 80, 80, 255}
        }
    );
    IRPrefab::HoverHelp::set(
        observer.marker_,
        "The observer: ground inside its vision circle is visible, ground it leaves stays explored."
    );
}

void stepObserver(State &demo) {
    ObserverState &observer = demo.observer_;
    const vec2 toTarget = observer.target_ - observer.position_;
    const float distance = IRMath::length(toTarget);
    observer.position_ = distance <= kObserverStepPerFrame
                             ? observer.target_
                             : observer.position_ + toTarget * (kObserverStepPerFrame / distance);
    IREntity::getComponent<C_LocalTransform>(observer.marker_).translation_ =
        vec3(observer.position_, kObserverMarkerZ);
    IRPrefab::Fog::setVisionCircle(
        observer.position_.x,
        observer.position_.y,
        observer.visionRadius_
    );
}

void driveObserver(State &demo) {
    ObserverState &observer = demo.observer_;
    if (observer.marker_ == IREntity::kNullEntity) {
        return;
    }
    stepObserver(demo);
    // The circle never writes the grid, so the ground to remember is marked here.
    // One cell inside the rim: an explored cell crossing it would cut a dark
    // line through the circle's soft edge.
    IRPrefab::Fog::exploreRadius(
        IRMath::roundHalfUp(observer.position_.x),
        IRMath::roundHalfUp(observer.position_.y),
        static_cast<int>(observer.visionRadius_) - 1
    );
}

void sendObserver(State &demo) {
    // Not a hovered-widget test: the menu's panel has no hitbox.
    if (IRPrefab::SettingsMenu::isOpen()) {
        return;
    }
    const auto gesture = IRPrefab::Camera::gestureInput();
    if (gesture.space_ || gesture.alt_) {
        return;
    }
    if (demo.observer_.marker_ == IREntity::kNullEntity) {
        IRPrefab::Fog::clear();
        IRPrefab::Fog::exploreRadius(0, 0, kRevealRadius + kBandWidth);
        spawnObserver(demo, vec2(0.0f));
    }
    const vec2 ground = vec2(IRPrefab::CursorPivot::resolveFloorWorld(kFloorTopZ));
    demo.observer_.target_ = IRMath::clamp(ground, vec2(-kObserverRange), vec2(kObserverRange));
}

void registerObserverControls(State &demo) {
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kMouseButtonLeft,
        [&demo]() { sendObserver(demo); },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        "SEND OBSERVER",
        "Walk the observer to the ground point under the pointer"
    );
    IRPrefab::Settings::registerFloat(
        "Vision radius",
        4.0f,
        24.0f,
        [&demo]() { return demo.observer_.visionRadius_; },
        [&demo](float radius) { demo.observer_.visionRadius_ = radius; },
        "How far the observer sees, in cells. It shows once you have sent the observer."
    );
}

} // namespace FogDemo
