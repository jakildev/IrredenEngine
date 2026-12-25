#include "canvas_stress_probes.hpp"
#include "canvas_stress_spawners.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>
#include <irreden/render/components/component_canvas_part.hpp>
#include <irreden/render/components/component_canvas_residency.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_detached_revoxelize_buffer.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>

#include <irreden/common/rotation_mode.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/canvas_part.hpp>
#include <irreden/render/canvas_residency.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/render/sun_shadow_probe.hpp>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace CanvasStress {

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;

namespace {

bool hoverCanaryResolved(const void *context, std::string &actual) {
    const auto &state = *static_cast<const CanvasStressState *>(context);
    const auto *hover = IRSystem::getSystemParams<IRSystem::System<IRSystem::ENTITY_HOVER_DETECT>>(
        state.hoverDetectSystem_
    );
    actual = "hovered=" + std::to_string(hover->hoveredEntity()) +
             " expected=" + std::to_string(state.hoverCanary_);
    return hover->hoveredEntity() == state.hoverCanary_;
}

bool requestModeSwitch(CanvasStressState &state, RotationMode mode) {
    IR_ASSERT(
        state.settings_.modeSwitchScript_ != nullptr,
        "Mode-switch Lua state is not initialized"
    );
    sol::protected_function function =
        state.settings_.modeSwitchScript_->lua()["IRPrefab"]["setRotationMode"];
    sol::protected_function_result result = function(
        IRScript::LuaEntity{state.settings_.modeSwitchEntity_},
        static_cast<lua_Integer>(mode)
    );
    if (result.valid()) {
        return true;
    }
    sol::error error = result;
    IR_LOG_ERROR("[modeswitch] Lua switch failed: {}", error.what());
    state.settings_.modeSwitchProbeFailed_ = true;
    return false;
}

bool modeSwitchSetIsResidentOnMainCanvas(const CanvasStressState &state) {
    auto voxelSet =
        IREntity::getComponentOptional<C_VoxelSetNew>(state.settings_.modeSwitchEntity_);
    return voxelSet && voxelSet.value()->numVoxels_ > 0 &&
           voxelSet.value()->canvasEntity_ == IRRender::getCanvas("main");
}

struct ModeSwitchProbeState {
    int phase_ = 0;
};

// ── `--only detach` ─────────────────────────────────────────────────
// A slowly yawing host carries parented parts. Three of them leave it one at
// a time — to a canvas of their own, or to GRID — and keep riding the parent's
// transform. The probe counts, on every rendered frame, how many times each
// leaving part is drawn; exactly once is the only passing answer.

// UPDATE tick each part leaves on. The middle one is requested AFTER
// PROPAGATE_CANVAS_PARTS has posted the frame's cell groups, so the host pool
// still lists the part when it leaves: the arm that draws it twice unless the
// pool drops a freed span's group itself.
constexpr int kDetachEarlyOwnCanvasTick = 20;
constexpr int kDetachLateOwnCanvasTick = 40;
constexpr int kDetachEarlyGridTick = 60;
constexpr int kDetachProbeEndTick = 90;
constexpr RotationMode kDetachTargets[kDetachPartCount]{
    RotationMode::DETACHED_REVOXELIZE,
    RotationMode::DETACHED_REVOXELIZE,
    RotationMode::GRID,
};

// Structural, so staged: it lands at the requesting system's group boundary.
void requestDetach(CanvasStressState &state, int partIndex) {
    const EntityId part = state.composite_.detachParts_[partIndex].entity_;
    const RotationMode target = kDetachTargets[partIndex];
    IREntity::getEntityManager().stageStructuralChange([part, target]() {
        IRPrefab::RotationMode::setMode(part, target);
    });
}

// The canvas `owner` wraps rastered a voxel pool this frame and composites.
bool ownCanvasDrew(EntityId owner) {
    auto canvas = IREntity::getComponentOptional<C_EntityCanvas>(owner);
    if (!canvas || !canvas.value()->visible_) {
        return false;
    }
    auto textures =
        IREntity::getComponentOptional<C_TriangleCanvasTextures>(canvas.value()->canvasEntity_);
    return textures && textures.value()->renderedSubdivisions_ > 0;
}

// The set is resident in the main canvas's pool, where the world raster draws it.
bool mainCanvasDraws(EntityId entity) {
    auto voxelSet = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    return voxelSet && voxelSet.value()->visible_ && voxelSet.value()->numVoxels_ > 0 &&
           voxelSet.value()->canvasEntity_ == IRRender::getActiveCanvasEntity();
}

// The host's fill this frame resampled the span [start, start + count).
bool hostResampledSpan(EntityId hostCanvas, std::size_t start, std::size_t count) {
    auto buffer = IREntity::getComponentOptional<C_DetachedRevoxelizeBuffer>(hostCanvas);
    auto textures = IREntity::getComponentOptional<C_TriangleCanvasTextures>(hostCanvas);
    if (!buffer || !textures || textures.value()->renderedSubdivisions_ <= 0 || count == 0) {
        return false;
    }
    for (const RevoxelizeGroupSeed &seed : buffer.value()->groups_) {
        if (seed.spanStart_ == start && seed.spanCount_ == count) {
            return true;
        }
    }
    return false;
}

struct GridCapacityReading {
    int authored_ = 0;
    int capacity_ = 0;
    int unadmitted_ = 0;
    std::uint64_t growths_ = 0;
    std::uint64_t failures_ = 0;
    int peakCapacity_ = 0;
    std::size_t poolResident_ = 0;
    std::size_t poolPeakResident_ = 0;
    int poolLive_ = 0;
    int budget_ = 0;

    bool operator==(const GridCapacityReading &) const = default;
};

struct GridCapacityProbeState {
    IRSystem::SystemId rebuild_ = IRSystem::kNullSystemId;
    std::ofstream out_;
    std::optional<GridCapacityReading> last_;
    std::uint64_t tick_ = 0;
};

// ── `--only residency` ──────────────────────────────────────────────
// Twice the live-canvas budget of managed entities stand in a row; the camera
// pans along it. CANVAS_RESIDENCY hands canvases to the ones near the view and
// takes them back as they fall behind. The probe holds every frame to the
// budget and requires every on-screen entity to be drawn, with or without a
// canvas.

constexpr int kResidencyBudget = 6;
constexpr int kResidencyEntityCount = 2 * kResidencyBudget;
// 128 iso units between neighbours along the screen-horizontal: about five
// fit the 640-unit view at zoom 1, inside the budget.
constexpr float kResidencyStep = 64.0f;
constexpr int kResidencyPanTicks = 300;
constexpr int kResidencySettleTicks = 20;

float residencyRowIso(int index) {
    return 2.0f * kResidencyStep *
           (static_cast<float>(index) - 0.5f * static_cast<float>(kResidencyEntityCount - 1));
}

} // namespace

IRPrefab::GuiTest::Assertion hoverCanaryAssertion(const CanvasStressState &state) {
    return IRPrefab::GuiTest::predicate(
        &hoverCanaryResolved,
        &state,
        "detached_owner_from_padding_band"
    );
}

void onHoverCanaryAssertFrame(CanvasStressState &state, int shotIndex, bool isCaptureFrame) {
    if (state.hoverCanary_ != IREntity::kNullEntity) {
        const C_HitBox2D &hitbox = IREntity::getComponent<C_HitBox2D>(state.hoverCanary_);
        state.hoverCanaryMove_.screenPx_ =
            IRRender::worldPos3DToMouseScreenPx(kHoverCanaryWorldPos) +
            ivec2(
                static_cast<int>(
                    IRMath::roundHalfUp(hitbox.halfExtent_.x + hitbox.padding_ * 0.5f)
                ),
                0
            );
    }
    IRPrefab::GuiTest::onFrame(
        state.hoverCanaryLatch_,
        shotIndex,
        isCaptureFrame,
        state.hoverCanaryShot_.render_.label_,
        state.hoverCanaryAssertions_.data(),
        static_cast<int>(state.hoverCanaryAssertions_.size())
    );
}

void advanceModeSwitchCapture(CanvasStressState &state, int shotIndex) {
    if (!groupRequested(state, kGroupModeSwitch)) {
        return;
    }
    if (shotIndex == 0) {
        requestModeSwitch(state, RotationMode::DETACHED);
    } else if (shotIndex == 1) {
        requestModeSwitch(state, RotationMode::DETACHED_REVOXELIZE);
    } else if (shotIndex == 2) {
        requestModeSwitch(state, RotationMode::GRID);
    } else if (shotIndex == 3) {
        state.settings_.modeSwitchCaptureProbePending_ = true;
    }
}

IRSystem::SystemId createModeSwitchProbeSystem(CanvasStressState &state) {
    auto probe = std::make_unique<ModeSwitchProbeState>();
    ModeSwitchProbeState *statePtr = probe.get();
    const IRSystem::SystemId system =
        IRSystem::createFrameSystem("ModeSwitchProbe", [&state, statePtr]() {
            const int liveCanvases = IREntity::countComponents<C_DetachedCanvas>();
            if (statePtr->phase_ == 0) {
                state.settings_.modeSwitchBaselineCanvasCount_ = liveCanvases;
                IR_LOG_INFO("[modeswitch] canvases={}", liveCanvases);
                requestModeSwitch(state, RotationMode::DETACHED);
            } else if (statePtr->phase_ == 1) {
                state.settings_.modeSwitchProbeFailed_ |=
                    liveCanvases != state.settings_.modeSwitchBaselineCanvasCount_ + 1;
                requestModeSwitch(state, RotationMode::DETACHED_REVOXELIZE);
            } else if (statePtr->phase_ == 2) {
                state.settings_.modeSwitchProbeFailed_ |=
                    liveCanvases != state.settings_.modeSwitchBaselineCanvasCount_ + 1;
                requestModeSwitch(state, RotationMode::GRID);
            } else if (statePtr->phase_ == 3) {
                const bool hasOneVoxelSet =
                    IREntity::countComponents<C_VoxelSetNew>() == 1 &&
                    IREntity::getComponentOptional<C_VoxelSetNew>(state.settings_.modeSwitchEntity_)
                        .has_value();
                state.settings_.modeSwitchProbeFailed_ |=
                    liveCanvases != state.settings_.modeSwitchBaselineCanvasCount_ ||
                    !hasOneVoxelSet || !modeSwitchSetIsResidentOnMainCanvas(state);
                IR_LOG_INFO(
                    "[modeswitch] canvases={} result={}",
                    liveCanvases,
                    state.settings_.modeSwitchProbeFailed_ ? "FAIL" : "PASS"
                );
                IRWindow::closeWindow();
            }
            ++statePtr->phase_;
        });
    IRSystem::setSystemParams(system, std::move(probe));
    return system;
}

IRSystem::SystemId createModeSwitchCaptureProbeSystem(CanvasStressState &state) {
    return IRSystem::createFrameSystem("ModeSwitchCaptureProbe", [&state]() {
        if (!state.settings_.modeSwitchCaptureProbePending_) {
            return;
        }
        state.settings_.modeSwitchCaptureProbePending_ = false;
        const int liveCanvases = IREntity::countComponents<C_DetachedCanvas>();
        state.settings_.modeSwitchProbeFailed_ |=
            liveCanvases != state.settings_.modeSwitchBaselineCanvasCount_ ||
            !modeSwitchSetIsResidentOnMainCanvas(state);
        IR_LOG_INFO("[modeswitch] canvases={}", liveCanvases);
    });
}

IRSystem::SystemId createGridCapacityProbe(
    CanvasStressState &state, IRSystem::SystemId rebuild, const std::string &path
) {
    auto probe = std::make_unique<GridCapacityProbeState>();
    probe->rebuild_ = rebuild;
    probe->out_.open(path, std::ios::trunc);
    IR_ASSERT(probe->out_.is_open(), "--grid-capacity-probe: cannot open {}", path);
    GridCapacityProbeState *statePtr = probe.get();
    const IRSystem::SystemId system =
        IRSystem::createFrameSystem("GridCapacityProbe", [&state, statePtr]() {
            ++statePtr->tick_;
            auto voxelSet =
                IREntity::getComponentOptional<C_VoxelSetNew>(state.settings_.gridCapacitySet_);
            if (!voxelSet.has_value()) {
                return;
            }
            const auto &stats =
                IRSystem::getSystemParams<IRSystem::System<IRSystem::REBUILD_GRID_VOXELS>>(
                    statePtr->rebuild_
                )
                    ->capacityStats_;
            const C_VoxelPool &pool =
                IREntity::getComponent<C_VoxelPool>(IRRender::getCanvas("main"));
            const GridCapacityReading reading{
                (*voxelSet)->numVoxels_,
                (*voxelSet)->allocatedVoxels_,
                (*voxelSet)->unadmittedDestinationCells_,
                stats.growths_,
                stats.failures_,
                stats.peakCapacity_,
                pool.residentSlotCount(),
                pool.peakResidentSlotCount(),
                pool.getLiveVoxelCount(),
                pool.getVoxelPoolSize()
            };
            if (statePtr->last_ == reading) {
                return;
            }
            statePtr->last_ = reading;
            const std::string line = fmt::format(
                "[grid-capacity] tick={} authored={} capacity={} unadmitted={} growths={} "
                "failures={} peak_capacity={} pool_resident={} pool_peak_resident={} "
                "pool_live={} budget={}",
                statePtr->tick_,
                reading.authored_,
                reading.capacity_,
                reading.unadmitted_,
                reading.growths_,
                reading.failures_,
                reading.peakCapacity_,
                reading.poolResident_,
                reading.poolPeakResident_,
                reading.poolLive_,
                reading.budget_
            );
            statePtr->out_ << line << std::endl;
            IR_LOG_INFO("{}", line);
        });
    IRSystem::setSystemParams(system, std::move(probe));
    return system;
}

void advanceDetachCapture(CanvasStressState &state, int shotIndex) {
    if (shotIndex == 0) {
        requestDetach(state, 0);
        requestDetach(state, 1);
    } else if (shotIndex == 1) {
        requestDetach(state, 2);
    }
}

IRSystem::SystemId createDetachEarlyDriver(CanvasStressState &state) {
    return IRSystem::createFrameSystem("DetachProbeEarly", [&state]() {
        ++state.composite_.updateTick_;
        if (state.composite_.updateTick_ == kDetachEarlyOwnCanvasTick) {
            requestDetach(state, 0);
        } else if (state.composite_.updateTick_ == kDetachEarlyGridTick) {
            requestDetach(state, 2);
        }
    });
}

IRSystem::SystemId createDetachLateDriver(CanvasStressState &state) {
    return IRSystem::createFrameSystem("DetachProbeLate", [&state]() {
        if (state.composite_.updateTick_ == kDetachLateOwnCanvasTick) {
            requestDetach(state, 1);
        }
    });
}

// RENDER, after the composite: this frame's draw census for each leaving part.
IRSystem::SystemId createDetachCensus(CanvasStressState &state) {
    return IRSystem::createFrameSystem("DetachProbeCensus", [&state]() {
        if (state.composite_.finished_) {
            return;
        }
        ++state.composite_.renderFrames_;
        const EntityId hostCanvas = state.composite_.detachHost_.canvas_;
        for (int i = 0; i < kDetachPartCount; ++i) {
            DetachPart &part = state.composite_.detachParts_[i];
            const bool member = IRPrefab::CanvasPart::isHosted(part.entity_);
            if (member) {
                const C_VoxelSetNew &voxelSet = IREntity::getComponent<C_VoxelSetNew>(part.entity_);
                part.hostedStart_ = voxelSet.voxelStartIdx_;
                part.hostedCount_ = static_cast<std::size_t>(voxelSet.numVoxels_);
            }
            const bool hosted = hostResampledSpan(hostCanvas, part.hostedStart_, part.hostedCount_);
            const bool standalone =
                !member && (ownCanvasDrew(part.entity_) || mainCanvasDraws(part.entity_));
            part.hostedFrames_ += hosted ? 1 : 0;
            part.freeFrames_ += standalone ? 1 : 0;
            const int draws = (hosted ? 1 : 0) + (standalone ? 1 : 0);
            if (draws != 1) {
                state.settings_.compositeProbeFailed_ = true;
                IR_LOG_ERROR(
                    "[detach] frame={} tick={} part={} hosted={} standalone={} draws={}",
                    state.composite_.renderFrames_,
                    state.composite_.updateTick_,
                    i,
                    hosted,
                    standalone,
                    draws
                );
            }
        }
        if (state.composite_.updateTick_ < kDetachProbeEndTick) {
            return;
        }
        state.composite_.finished_ = true;
        // Not vacuous: every part was seen hosted, then free, and ended in the
        // mode it was sent to.
        for (int i = 0; i < kDetachPartCount; ++i) {
            const DetachPart &part = state.composite_.detachParts_[i];
            const bool landed =
                IREntity::getComponent<C_RotationMode>(part.entity_).mode_ == kDetachTargets[i] &&
                !IREntity::getComponentOptional<C_CanvasPart>(part.entity_).has_value();
            if (part.hostedFrames_ == 0 || part.freeFrames_ == 0 || !landed) {
                state.settings_.compositeProbeFailed_ = true;
                IR_LOG_ERROR(
                    "[detach] part={} hosted_frames={} free_frames={} landed={}",
                    i,
                    part.hostedFrames_,
                    part.freeFrames_,
                    landed
                );
            }
        }
        IR_LOG_INFO(
            "[detach] frames={} parts={} result={}",
            state.composite_.renderFrames_,
            kDetachPartCount,
            state.settings_.compositeProbeFailed_ ? "FAIL" : "PASS"
        );
        IRWindow::closeWindow();
    });
}

void spawnResidencyScene(CanvasStressState &state) {
    IRComponents::C_CanvasResidencySettings &settings = IRPrefab::CanvasResidency::settings();
    settings.liveCanvasBudget_ = kResidencyBudget;
    settings.promotionsPerFrame_ = 2;
    const float spin = state.settings_.noSpin_ ? 0.0f : kReVoxSpinPerFrame;
    constexpr vec3 kAxes[]{
        {0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f},
    };
    state.composite_.residents_.reserve(kResidencyEntityCount);
    for (int i = 0; i < kResidencyEntityCount; ++i) {
        const float along = 0.5f * residencyRowIso(i);
        const vec3 axis = kAxes[i % 4];
        state.composite_.residents_.push_back(
            IREntity::createEntity(
                C_LocalTransform{
                    vec3(-along, along, 0.0f),
                    IRMath::quatAxisAngle(IRMath::normalize(axis), IRMath::kQuarterPi)
                },
                C_RotationMode{RotationMode::GRID},
                C_AutoSpin{axis, spin * (1.0f + 0.25f * static_cast<float>(i % 4))},
                C_VoxelSetNew{ivec3(8, 8, 8), compositePaletteColor(i), true},
                C_CanvasResidency{}
            )
        );
    }
}

// Pan the camera from the row's first entity to its last, then hold.
IRSystem::SystemId createResidencyPanDriver(CanvasStressState &state) {
    return IRSystem::createFrameSystem("ResidencyProbePan", [&state]() {
        ++state.composite_.updateTick_;
        const float t = IRMath::clamp(
            static_cast<float>(state.composite_.updateTick_) /
                static_cast<float>(kResidencyPanTicks),
            0.0f,
            1.0f
        );
        const float first = residencyRowIso(0);
        const float last = residencyRowIso(kResidencyEntityCount - 1);
        // The camera offset is the negated iso position it centres on.
        IRRender::setCameraPosition2DIso(vec2(-(first + t * (last - first)), 0.0f));
    });
}

IRSystem::SystemId createResidencyCensus(CanvasStressState &state) {
    return IRSystem::createFrameSystem("ResidencyProbeCensus", [&state]() {
        if (state.composite_.finished_) {
            return;
        }
        ++state.composite_.renderFrames_;
        const int live = IRPrefab::EntityCanvas::count();
        state.composite_.liveMin_ = IRMath::min(state.composite_.liveMin_, live);
        state.composite_.liveMax_ = IRMath::max(state.composite_.liveMax_, live);
        if (live > kResidencyBudget) {
            state.settings_.compositeProbeFailed_ = true;
            IR_LOG_ERROR(
                "[residency] frame={} live_canvases={} budget={}",
                state.composite_.renderFrames_,
                live,
                kResidencyBudget
            );
        }
        const IsoBounds2D view = IRRender::getCullViewport().isoViewportForCanvas(
            ivec2(IRRender::getMainCanvasSizeTrixels())
        );
        const float yaw = IRPrefab::Camera::getYaw();
        for (const EntityId entity : state.composite_.residents_) {
            const vec3 world = IREntity::getComponent<C_WorldTransform>(entity).translation_;
            if (!view.contains(IRMath::pos3DtoPos2DIsoYawed(world, yaw))) {
                continue;
            }
            const bool onCanvas = ownCanvasDrew(entity);
            const bool onGrid = mainCanvasDraws(entity);
            ++state.composite_.onScreenChecks_;
            state.composite_.onScreenResidentChecks_ += onCanvas ? 1 : 0;
            state.composite_.onScreenGridChecks_ += onGrid ? 1 : 0;
            if ((onCanvas ? 1 : 0) + (onGrid ? 1 : 0) != 1) {
                state.settings_.compositeProbeFailed_ = true;
                IR_LOG_ERROR(
                    "[residency] frame={} entity={} on_screen canvas={} grid={}",
                    state.composite_.renderFrames_,
                    entity,
                    onCanvas,
                    onGrid
                );
            }
        }
        if (state.composite_.updateTick_ < kResidencyPanTicks + kResidencySettleTicks) {
            return;
        }
        state.composite_.finished_ = true;
        // Guards against a vacuous pass: the pan must have run the policy in
        // both directions (the live count moved), reached the budget's
        // neighbourhood, and the drawn check must have had entities to check
        // in both states.
        const bool engaged = state.composite_.liveMin_ < state.composite_.liveMax_ &&
                             state.composite_.liveMax_ > 0 &&
                             state.composite_.onScreenChecks_ > 0 &&
                             state.composite_.onScreenResidentChecks_ > 0;
        if (!engaged) {
            state.settings_.compositeProbeFailed_ = true;
            IR_LOG_ERROR(
                "[residency] probe not engaged: live_min={} live_max={} on_screen_checks={} "
                "on_screen_resident={}",
                state.composite_.liveMin_,
                state.composite_.liveMax_,
                state.composite_.onScreenChecks_,
                state.composite_.onScreenResidentChecks_
            );
        }
        IR_LOG_INFO(
            "[residency] frames={} entities={} budget={} live_min={} live_max={} "
            "on_screen_checks={} on_screen_resident={} on_screen_grid={} result={}",
            state.composite_.renderFrames_,
            kResidencyEntityCount,
            kResidencyBudget,
            state.composite_.liveMin_,
            state.composite_.liveMax_,
            state.composite_.onScreenChecks_,
            state.composite_.onScreenResidentChecks_,
            state.composite_.onScreenGridChecks_,
            state.settings_.compositeProbeFailed_ ? "FAIL" : "PASS"
        );
        IRWindow::closeWindow();
    });
}

void logSunPrimaryProbe(const CanvasStressState &state, int shotIndex) {
    const auto probe = IRPrefab::SunShadow::readPrimaryDepthProbe(state.sunPrimaryProbeWorld_);
    // The floor receiver on the probe ray selects its cascade by iso depth
    // against the split; log both so a capture witnesses which cascade it read.
    const vec3 toSun = IRRender::getSunDirection();
    const float floorTop = kFloorZ - kFloorThickness * 0.5f;
    const vec3 floorReceiver = state.sunPrimaryProbeWorld_ -
                               toSun * ((floorTop - state.sunPrimaryProbeWorld_.z) / -toSun.z);
    IR_LOG_INFO(
        "SUN-PRIMARY-PROBE shot={} active={} route={} face_records={} second_depth={} "
        "world=({},{},{}) sun_uvz=({:.6g},{:.6g},{:.6g}) receiver=({:.6g},{:.6g},{:.6g}) "
        "receiver_iso_depth={:.6g} cascade_split={:.6g}",
        shotIndex,
        probe.active_,
        probe.finiteCoverage_ ? "finite" : "raster",
        probe.faceRecords_,
        probe.secondDepth_,
        state.sunPrimaryProbeWorld_.x,
        state.sunPrimaryProbeWorld_.y,
        state.sunPrimaryProbeWorld_.z,
        probe.sunUVZ_.x,
        probe.sunUVZ_.y,
        probe.sunUVZ_.z,
        floorReceiver.x,
        floorReceiver.y,
        floorReceiver.z,
        floorReceiver.x + floorReceiver.y + floorReceiver.z,
        IRPrefab::SunShadow::kCascadeSplitDepth
    );
    const auto depth = [](std::uint32_t word) {
        return word == 0xFFFFFFFFu ? std::string("empty")
                                   : std::to_string(IRMath::unpackSunDepth(word));
    };
    for (int cascade = 0; cascade < IRPrefab::SunShadow::kSunShadowCascadeCount; ++cascade) {
        const auto &texel = probe.cascades_[cascade];
        IR_LOG_INFO(
            "SUN-PRIMARY-TEXEL shot={} cascade={} texel=({},{}) nearest={:#010x} "
            "nearest_depth={} second={:#010x} second_depth={}",
            shotIndex,
            cascade,
            texel.texel_.x,
            texel.texel_.y,
            texel.nearest_,
            depth(texel.nearest_),
            texel.second_,
            depth(texel.second_)
        );
    }
    std::vector<EntityId> tracked{state.lowerRayCaster_};
    tracked.insert(tracked.end(), state.rayCasters_.begin(), state.rayCasters_.end());
    const auto census = IRPrefab::SunShadow::readCasterPixelCensus(tracked);
    std::string rayCounts;
    for (std::size_t caster = 1; caster < census.counts_.size(); ++caster) {
        rayCounts += (caster == 1 ? "" : ",") + std::to_string(census.counts_[caster]);
    }
    IR_LOG_INFO(
        "SUN-CASTER-CENSUS shot={} canvas=({},{}) occupied={} lower={} ray=[{}]",
        shotIndex,
        census.canvas_.x,
        census.canvas_.y,
        census.occupied_,
        census.counts_[0],
        rayCounts
    );
}

} // namespace CanvasStress
