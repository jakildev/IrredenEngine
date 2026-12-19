#ifndef SYSTEM_RENDER_VELOCITY_2D_ISO_H
#define SYSTEM_RENDER_VELOCITY_2D_ISO_H

#include <irreden/ir_time.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_camera.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/components/component_position_2d_iso.hpp>
#include <irreden/render/components/component_velocity_2d_iso.hpp>

using namespace IRComponents;

namespace IRSystem {

template <> struct System<RENDERING_VELOCITY_2D_ISO> {
    static constexpr Concurrency kConcurrency = Concurrency::PARALLEL_FOR;

    // The position is borrowed only during this system's row walk.
    const C_Position2DIso *cameraPosition_ = nullptr;
    IRMath::vec2 cameraDelta_{0.0f};
    float panYaw_ = 0.0f;

    void beginTick() {
        cameraPosition_ = IRPrefab::Camera::detail::cameraComponent<C_Position2DIso>();
        cameraDelta_ = IRMath::vec2(0.0f);
        panYaw_ = IRRender::getCameraPanYaw();
    }

    void tick(C_Position2DIso &position, const C_Velocity2DIso &velocity) {
        // Only the named camera writes this delta. Its pivot moves once,
        // on the main thread after all row workers have joined.
        if (&position == cameraPosition_) {
            cameraDelta_ = velocity.velocity_ * static_cast<float>(IRTime::renderMotionDelta());
            return;
        }
        position.pos_ += IRMath::cameraMoveRelativeToYaw(velocity.velocity_, panYaw_) *
                         static_cast<float>(IRTime::deltaTime(IRTime::RENDER));
    }

    void endTick() {
        cameraPosition_ = nullptr;
        if (cameraDelta_ != IRMath::vec2(0.0f))
            IRRender::panCamera(cameraDelta_);
    }

    static SystemId create() {
        return registerSystem<
            RENDERING_VELOCITY_2D_ISO,
            C_Position2DIso,
            const C_Velocity2DIso,
            ParallelSafe>("Camera");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_RENDER_VELOCITY_2D_ISO_H */
