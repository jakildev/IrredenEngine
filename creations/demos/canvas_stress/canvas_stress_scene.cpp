#include "canvas_stress_probes.hpp"
#include "canvas_stress_scene.hpp"
#include "canvas_stress_spawners.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;

namespace CanvasStress {

namespace {

// Slower than the DETACHED spin, so GRID re-rasterization aliasing reads as a
// smooth swap-and-settle rather than a strobe.
constexpr float kGridSpinRadPerFrame = IRMath::kPi / 720.0f;

constexpr vec3 kReVoxAsymWorld{-24.0f, -24.0f, kReVoxProbeHeight};
constexpr vec3 kReVoxCubeWorld{20.0f, -24.0f, kReVoxProbeHeight};
constexpr vec3 kReVoxGroundedWorld{20.0f, 18.0f, kReVoxProbeHeight};

Color gridColor(int x, int y, int gridSize) {
    const float denom = static_cast<float>(IRMath::max(gridSize - 1, 1));
    return Color{
        static_cast<std::uint8_t>(70 + 150.0f * (static_cast<float>(x) / denom)),
        static_cast<std::uint8_t>(110 + 110.0f * (static_cast<float>(y) / denom)),
        static_cast<std::uint8_t>(170),
        255
    };
}

} // namespace

void initEntities(CanvasStressState &state) {
    EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IREntity::setComponent(mainCanvas, C_TrixelCanvasRenderBehavior{});
    const float fogRevealRadius = IREngine::args().getFloat("--fog-reveal");
    if (fogRevealRadius > 0.0f) {
        IRPrefab::Fog::attachToCanvas(mainCanvas);
        IRPrefab::Fog::setVisionCircle(0.0f, 0.0f, fogRevealRadius);
    }

    spawnModeScenes(state, mainCanvas);

    // nConfigured keeps dependent placement (the GRID spin row's y) stable when
    // --only filters this group out.
    const int nConfigured = IRMath::max(0, state.settings_.mainGridSize_);
    const int n =
        (state.settings_.soloRevox_ || !groupEnabled(state, kGroupMainGrid)) ? 0 : nConfigured;
    constexpr float kGridSpacing = 7.0f;
    const float gridCenter = (static_cast<float>(IRMath::max(n, 1)) - 1.0f) * 0.5f;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const vec3 pos{
                (static_cast<float>(x) - gridCenter) * kGridSpacing,
                (static_cast<float>(y) - gridCenter) * kGridSpacing,
                0.0f
            };
            IREntity::createEntity(
                C_LocalTransform{pos},
                C_VoxelSetNew{ivec3(3, 3, 3), gridColor(x, y, n), true}
            );
        }
    }

    // Sits above the main grid so the re-rasterized cells read against it.
    constexpr int kGridSpinCount = 4;
    constexpr ivec3 kGridSpinCubeSize{12, 12, 12};
    constexpr float kGridSpinSpacing = 16.0f;
    constexpr vec3 kGridSpinAxes[kGridSpinCount]{
        {0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
    };
    constexpr Color kGridSpinColors[kGridSpinCount]{
        {255, 120, 120, 255},
        {120, 255, 120, 255},
        {120, 160, 255, 255},
        {255, 220, 120, 255},
    };
    const float gridSpinCenter = (static_cast<float>(kGridSpinCount) - 1.0f) * 0.5f;
    const float gridSpinY = (static_cast<float>(nConfigured) * 0.5f + 1.5f) * kGridSpacing;
    const int gridSpinCount =
        (state.settings_.soloRevox_ || !groupEnabled(state, kGroupGridSpin)) ? 0 : kGridSpinCount;
    for (int i = 0; i < gridSpinCount; ++i) {
        const vec3 pos{
            (static_cast<float>(i) - gridSpinCenter) * kGridSpinSpacing,
            gridSpinY,
            -static_cast<float>(kGridSpinCubeSize.z) * 0.5f
        };
        // --frozen-pose: hold a fixed off-cardinal pose (frozenPoseRad_ about the
        // cube's own axis) with zero self-spin, so a camera sweep isolates
        // direction. Absent the flag this is the identity quat + normal spin rate,
        // byte-identical to the default path.
        const vec4 gridSpinRot = state.settings_.frozenPose_
                                     ? IRMath::quatAxisAngle(
                                           IRMath::normalize(kGridSpinAxes[i]),
                                           state.settings_.frozenPoseRad_
                                       )
                                     : vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const float gridSpinRate =
            (state.settings_.noSpin_ || state.settings_.frozenPose_) ? 0.0f : kGridSpinRadPerFrame;
        IREntity::createEntity(
            C_LocalTransform{pos, gridSpinRot},
            C_RotationMode{RotationMode::GRID},
            C_AutoSpin{kGridSpinAxes[i], gridSpinRate},
            C_VoxelSetNew{kGridSpinCubeSize, kGridSpinColors[i], true}
        );
    }

    // kDetachedSpacing must exceed the detached canvas footprint (canvasSize /
    // mainCanvasSize of the framebuffer) or the canvases overlap.
    const int detached = (state.settings_.soloRevox_ || !groupEnabled(state, kGroupCanary))
                             ? 0
                             : IRMath::max(0, state.settings_.detachedCount_);
    constexpr float kDetachedSpacing = 160.0f;
    const int cols = IRMath::max(
        1,
        static_cast<int>(IRMath::ceil(IRMath::sqrt(static_cast<float>(IRMath::max(detached, 1)))))
    );
    const int rows = (detached + cols - 1) / IRMath::max(cols, 1);
    const float colCenter = (static_cast<float>(cols) - 1.0f) * 0.5f;
    const float rowCenter = (static_cast<float>(IRMath::max(rows, 1)) - 1.0f) * 0.5f;
    // Axes cycle so the grid shows yaw, pitch, roll and a mixed diagonal.
    constexpr vec3 kAxes[]{
        {0.0f, 0.0f, 1.0f}, // yaw
        {1.0f, 0.0f, 0.0f}, // pitch
        {0.0f, 1.0f, 0.0f}, // roll
        {1.0f, 1.0f, 1.0f}, // mixed diagonal
    };
    constexpr Color kDetachedColors[]{
        {230, 70, 70, 255},
        {70, 210, 90, 255},
        {80, 110, 230, 255},
        {230, 200, 60, 255},
        {210, 90, 220, 255},
        {70, 210, 210, 255},
    };
    // World-placed canaries must clear the floor slab
    // (z ∈ [kFloorZ ± kFloorThickness/2] = [2, 6]): at z = 0 a
    // spinning 10³ cube (rotated half-diagonal 5√3 ≈ 8.66) sweeps into the
    // band and reads as sunk through the floor. z = -8 keeps the full SO(3)
    // sweep above the floor top (max extent z ≈ 0.66 < 2). Screen-locked
    // canaries never depth-sort against the floor, so --screen-lock-detached
    // keeps z = 0 and its reference scene stays byte-identical.
    const float canaryZ = state.settings_.screenLockDetached_ ? 0.0f : -8.0f;
    const int focusCanary = IREngine::args().getInt("--focus-canary");
    for (int i = 0; i < detached; ++i) {
        if (focusCanary >= 0 && i != focusCanary)
            continue;
        const int col = i % cols;
        const int row = i / cols;
        const vec3 worldPos{
            (static_cast<float>(col) - colCenter) * kDetachedSpacing,
            (static_cast<float>(row) - rowCenter) * kDetachedSpacing,
            canaryZ
        };
        // The rate scales with i so adjacent canvases de-sync within the capture
        // window.
        const float spinRate = state.settings_.noSpin_
                                   ? 0.0f
                                   : kDetachedSpinBaseRadPerFrame * static_cast<float>(i + 1);
        const EntityId canary = spawnDetachedVoxelObject(
            state,
            i,
            state.settings_.hoverCanarySession_ ? kHoverCanaryWorldPos
                                                : (focusCanary >= 0 ? vec3(0.0f) : worldPos),
            kAxes[i % 4],
            spinRate,
            kDetachedColors[i % 6]
        );
        if (state.settings_.hoverCanarySession_) {
            state.hoverCanary_ = canary;
        }
    }
    if (state.settings_.hoverCanarySession_) {
        state.hoverCanaryAssertions_ = {hoverCanaryAssertion(state)};
    }

    // Re-voxelize proof solids: a multi-color carved L-prism, where a mis-gated
    // face reads as a color break or hole, and a dense uniform cube as its
    // control. Both start off-cardinal so the first shot reads as rotated.
    const float reVoxSpin = (state.settings_.noSpin_ || IREngine::args().getFlag("--probe-upright"))
                                ? 0.0f
                                : kReVoxSpinPerFrame;
    const int focusRevox = IREngine::args().getInt("--focus-revox");
    const std::vector<float> &focusOffset = IREngine::args().getFloats("--focus-offset");
    const vec3 focusWorld{focusOffset[0], focusOffset[1], focusOffset[2]};
    const auto revoxWorld = [focusRevox, focusWorld](vec3 worldPos) {
        return focusRevox >= 0 ? focusWorld : worldPos;
    };
    if (state.settings_.soloRevox_ ||
        (groupEnabled(state, kGroupReVox) && (focusRevox < 0 || focusRevox == 0))) {
        spawnDetachedReVoxelizeSolid(
            0,
            state.settings_.soloRevox_ ? vec3(0.0f, 0.0f, 42.0f) : revoxWorld(kReVoxAsymWorld),
            (IREngine::args().getFlag("--probe-upright")
                 ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                 : IRMath::quatAxisAngle(
                       IRMath::normalize(vec3(1.0f, 0.6f, 0.3f)),
                       IRMath::kPi / 4.5f
                   )),
            vec3(1.0f, 1.0f, 0.4f),
            reVoxSpin,
            Color{255, 150, 60, 255},
            /*carveAsymmetric=*/true,
            /*multiColor=*/true,
            /*screenLocked=*/state.settings_.screenLockDetached_
        );
    }
    if (!state.settings_.soloRevox_ && groupEnabled(state, kGroupReVox) &&
        (focusRevox < 0 || focusRevox == 1)) {
        spawnDetachedReVoxelizeSolid(
            1,
            revoxWorld(kReVoxCubeWorld),
            (IREngine::args().getFlag("--probe-upright")
                 ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                 : IRMath::quatAxisAngle(
                       IRMath::normalize(vec3(0.3f, 1.0f, 0.5f)),
                       IRMath::kPi / 5.0f
                   )),
            vec3(0.4f, 1.0f, 0.6f),
            reVoxSpin,
            Color{70, 210, 210, 255},
            /*carveAsymmetric=*/false,
            /*multiColor=*/false,
            /*screenLocked=*/state.settings_.screenLockDetached_
        );
    }

    // Solo isolation: the L-prism above is the entire scene.
    if (state.settings_.soloRevox_) {
        IR_LOG_INFO("canvas_stress: --solo-revox — single rotated DETACHED_REVOXELIZE L-prism");
        return;
    }

    // Mixed-parity proof box, focus-only: two even axes and one odd, so the
    // resampled lattice carries a half-cell phase in-plane and in depth that a
    // shape sharing the canvas must consume.
    if (groupEnabled(state, kGroupReVox) && focusRevox == 3) {
        ivec3 parityExtent{12, 12, 11};
        if (IREngine::args().wasProvided("--parity-extent")) {
            const std::vector<float> &extent = IREngine::args().getFloats("--parity-extent");
            parityExtent = ivec3(
                static_cast<int>(extent[0]),
                static_cast<int>(extent[1]),
                static_cast<int>(extent[2])
            );
        }
        spawnDetachedReVoxelizeSolid(
            3,
            revoxWorld(kReVoxCubeWorld),
            (IREngine::args().getFlag("--probe-upright")
                 ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                 : IRMath::quatAxisAngle(
                       IRMath::normalize(vec3(0.3f, 1.0f, 0.5f)),
                       IRMath::kPi / 5.0f
                   )),
            vec3(0.4f, 1.0f, 0.6f),
            reVoxSpin,
            Color{90, 200, 120, 255},
            /*carveAsymmetric=*/false,
            /*multiColor=*/false,
            /*screenLocked=*/state.settings_.screenLockDetached_,
            parityExtent
        );
    }
    if (groupEnabled(state, kGroupReVox) && (focusRevox < 0 || focusRevox == 2)) {
        spawnDetachedReVoxelizeSolid(
            2,
            revoxWorld(kReVoxGroundedWorld),
            (IREngine::args().getFlag("--probe-upright")
                 ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                 : IRMath::quatAxisAngle(
                       IRMath::normalize(vec3(0.5f, 1.0f, 0.2f)),
                       IRMath::kPi / 4.2f
                   )),
            vec3(0.7f, 0.3f, 1.0f),
            reVoxSpin,
            Color{210, 120, 255, 255},
            /*carveAsymmetric=*/false,
            /*multiColor=*/false,
            /*screenLocked=*/state.settings_.screenLockDetached_
        );
    }

    if ((state.settings_.onlyGroups_ & kGroupShadowAttached) != 0u) {
        const vec4 rotation = IREngine::args().getFlag("--probe-upright")
                                  ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                                  : IRMath::quatAxisAngle(
                                        IRMath::normalize(vec3(0.3f, 1.0f, 0.5f)),
                                        IRMath::kPi / 5.0f
                                    );
        IREntity::createEntity(
            C_LocalTransform{vec3(-24.0f, 20.0f, kReVoxProbeHeight), rotation},
            C_RotationMode{RotationMode::GRID},
            C_AutoSpin{vec3(0.4f, 1.0f, 0.6f), reVoxSpin},
            C_VoxelSetNew{kReVoxSolidSize, Color{245, 160, 65, 255}, true, mainCanvas}
        );
    }

    if ((state.settings_.onlyGroups_ & kGroupRigid) != 0u) {
        constexpr vec3 axes[]{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 1.0f}};
        constexpr Color colors[]{{70, 190, 225, 255}, {235, 155, 65, 255}, {170, 115, 230, 255}};
        const int focus = IREngine::args().getInt("--focus-rigid");
        const float angle =
            state.settings_.frozenPose_ ? state.settings_.frozenPoseRad_ : IRMath::kQuarterPi;
        const float rate = state.settings_.noSpin_ || state.settings_.frozenPose_
                               ? 0.0f
                               : kDetachedSpinBaseRadPerFrame;
        for (int index = 0; index < 3; ++index) {
            if (focus >= 0 && focus != index)
                continue;
            spawnOrbitShape(
                state,
                100 + index,
                focus >= 0 ? vec3(0.0f) : vec3(float(index - 1) * 24.0f, 0.0f, -12.0f),
                index == 1 ? OrbitShape::FRAME : OrbitShape::CUBE,
                RotationMode::DETACHED,
                index == 2   ? 1
                : index == 1 ? 14
                             : 12,
                axes[index],
                rate,
                IRMath::quatAxisAngle(IRMath::normalize(axes[index]), angle),
                colors[index]
            );
        }
    }

    // The radius sits well outside the detached grid so the ring reads as a
    // distinct orbit in the wide framing shots.
    constexpr int kOrbitCount = 12;
    constexpr float kOrbitRadius = 200.0f;
    // Shape↔mode pairing is by robustness. Both CELL-REBAKING paths — GRID (main
    // world canvas) and DETACHED_REVOXELIZE (detached) — re-derive the exposed
    // mask against the rotated cells and inverse-resample the dest
    // lattice, so coverage is hole-free for solids
    // AND for thin carved shapes (the full-box span has slot slack ≫ covered
    // cells). The CROSS rides the GRID path deliberately as the standing thin-
    // geometry regression guard; the FRAME stays on forward-scatter
    // DETACHED, which deforms face SHAPES instead of moving cells (the
    // wireframe also showcases that technique's crisp thin detail). Spheres
    // appear on all three paths for a side-by-side of the techniques.
    constexpr OrbitShape kOrbitShapes[kOrbitCount]{
        OrbitShape::SPHERE,
        OrbitShape::FRAME,
        OrbitShape::SPHERE,
        OrbitShape::OCTAHEDRON,
        OrbitShape::CROSS,
        OrbitShape::OCTAHEDRON,
        OrbitShape::CUBE,
        OrbitShape::FRAME,
        OrbitShape::PYRAMID,
        OrbitShape::PYRAMID,
        OrbitShape::SPHERE,
        OrbitShape::CUBE,
    };
    constexpr RotationMode kOrbitModes[kOrbitCount]{
        RotationMode::GRID,
        RotationMode::DETACHED,
        RotationMode::DETACHED_REVOXELIZE,
        RotationMode::DETACHED, // octahedron
        RotationMode::GRID,     // cross — the standing GRID thin-geometry guard
        RotationMode::DETACHED_REVOXELIZE,
        RotationMode::GRID,
        RotationMode::DETACHED,
        RotationMode::DETACHED_REVOXELIZE,
        RotationMode::GRID,
        RotationMode::DETACHED,
        RotationMode::DETACHED_REVOXELIZE,
    };
    constexpr vec3 kOrbitAxes[]{
        {0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
    };
    constexpr Color kOrbitColors[kOrbitCount]{
        {240, 80, 80, 255},
        {245, 150, 60, 255},
        {240, 215, 70, 255},
        {130, 220, 70, 255},
        {70, 210, 130, 255},
        {70, 200, 220, 255},
        {80, 130, 235, 255},
        {150, 90, 235, 255},
        {220, 80, 220, 255},
        {235, 90, 160, 255},
        {120, 235, 200, 255},
        {200, 200, 210, 255},
    };
    // Per-shape base extent in voxels — a mix of large and small orbiters, with
    // a large + a small in every rotation mode so the size range shows on the
    // world canvas and both detached paths.
    constexpr int kOrbitExtents[kOrbitCount]{
        16,
        14,
        13,
        10,
        16,
        15,
        12,
        14,
        16,
        11,
        13,
        12,
    };
    const int orbitCount = groupEnabled(state, kGroupOrbit) ? kOrbitCount : 0;
    const int focusOrbit = IREngine::args().getInt("--focus-orbit");
    for (int i = 0; i < orbitCount; ++i) {
        if (focusOrbit >= 0 && i != focusOrbit)
            continue;
        const float angle =
            IRMath::kTwoPi * static_cast<float>(i) / static_cast<float>(kOrbitCount);
        const vec3 worldPos{
            kOrbitRadius * IRMath::cos(angle),
            kOrbitRadius * IRMath::sin(angle),
            0.0f
        };
        const vec3 axis = kOrbitAxes[i % 4];
        // Off-cardinal seed pose so even shot 0 reads as a true-3D solid; the
        // per-entity rate de-syncs neighbours across the capture window.
        const vec4 initialRotation =
            focusOrbit >= 0 && IREngine::args().getFlag("--focus-identity")
                ? vec4(0.0f, 0.0f, 0.0f, 1.0f)
                : IRMath::quatAxisAngle(IRMath::normalize(axis), IRMath::kQuarterPi);
        const float spinRate =
            state.settings_.noSpin_
                ? 0.0f
                : kDetachedSpinBaseRadPerFrame * (1.0f + 0.25f * static_cast<float>(i % 4));
        spawnOrbitShape(
            state,
            i,
            focusOrbit >= 0 ? vec3(0.0f) : worldPos,
            kOrbitShapes[i],
            focusOrbit >= 0 && IREngine::args().getFlag("--probe-grid") ? RotationMode::GRID
                                                                        : kOrbitModes[i],
            kOrbitExtents[i],
            axis,
            spinRate,
            initialRotation,
            kOrbitColors[i]
        );
    }

    // No pixel parity is asserted between the cells: GRID aliasing and the
    // detached SO(3) bake are intentionally different visuals.
    if (!state.settings_.soloRevox_ && groupRequested(state, kGroupCompare)) {
        // Cell 0 — GRID-attached spin: self-spins about Z; REBUILD_GRID_VOXELS
        // re-rasterizes its rotated cells into the shared world pool each frame.
        IREntity::createEntity(
            C_LocalTransform{compareCellWorld(0, state.settings_.spatialView_)},
            C_RotationMode{RotationMode::GRID},
            C_AutoSpin{
                vec3(0.0f, 0.0f, 1.0f),
                state.settings_.noSpin_ ? 0.0f : kGridSpinRadPerFrame
            },
            C_VoxelSetNew{kCompareCubeSize, kCompareColors[0], true}
        );
        // Cell 1 — world-Z-yaw GRID: static voxels (no C_AutoSpin); its only
        // motion is the camera Z-yaw via the main canvas per-axis world deform.
        IREntity::createEntity(
            C_LocalTransform{compareCellWorld(1, state.settings_.spatialView_)},
            C_RotationMode{RotationMode::GRID},
            C_VoxelSetNew{kCompareCubeSize, kCompareColors[1], true}
        );
        // Cell 2 — DETACHED SO(3): private-canvas re-voxelize bake, self-spinning
        // about an off-cardinal axis (the sole shipped detached SO(3) renderer).
        const EntityId comparisonCanvas = spawnDetachedVoxelObject(
            state,
            100,
            compareCellWorld(2, state.settings_.spatialView_),
            IRMath::normalize(vec3(1.0f, 0.6f, 0.4f)),
            state.settings_.noSpin_ ? 0.0f : kReVoxSpinPerFrame,
            kCompareColors[2]
        );
        if (state.settings_.spatialView_) {
            IREntity::getComponent<C_EntityCanvas>(comparisonCanvas).depthPriority_ = 0;
        }
    }

    IR_LOG_INFO(
        "canvas_stress: main grid {}x{} ({} cubes), {} GRID-spin cubes, {} detached "
        "canvases, 2 detached re-voxelize solids (L + cube), {} orbit-ring shapes",
        n,
        n,
        n * n,
        gridSpinCount,
        focusCanary >= 0 && detached > 0 ? 1 : detached,
        focusOrbit >= 0 && orbitCount > 0 ? 1 : orbitCount
    );
}

} // namespace CanvasStress
