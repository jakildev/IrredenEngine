#include "canvas_stress_probes.hpp"
#include "canvas_stress_scene.hpp"
#include "canvas_stress_spawners.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_detached_canvas.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_light_blocker.hpp>
#include <irreden/render/components/component_light_source.hpp>
#include <irreden/render/components/component_stateless_particle_emitters.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/entity_canvas.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <optional>

using namespace IRComponents;
using namespace IREntity;
using namespace IRMath;

namespace CanvasStress {

namespace {

// `setSunDirection` points world→sun and asserts z <= 0 (+Z is down). A sun
// toward -x/-y throws the GRID spin cubes' shadows onto the open floor behind
// them, and a moderate |z| keeps those shadows long enough to read.
constexpr vec3 kSunDirection = vec3(-0.42f, -0.60f, -0.55f); // setSunDirection normalizes
constexpr float kSunIntensity = 1.0f;
constexpr Color kProbeLocalLightColor{255, 128, 0, 255};
constexpr uint8_t kProbeLocalLightRadius = 24;

// Shadow floor: an SDF box, so the plate costs nothing in the world pool, a few
// units below the 12^3 spin cubes (whose bottoms sit at z=0). A floor much
// farther below them leaves no readable shadow. The span covers the cluster
// and grid without reaching the orbit ring or the re-voxelize column.
constexpr float kFloorSpan = 120.0f; // covers the cluster + grid, short of orbit
// Light gray: shadows drop to ambient, which a dark floor would wash out.
constexpr Color kFloorColor{150, 152, 160, 255};
constexpr float kProbeFloorClearance = kFloorZ - kFloorThickness * 0.5f - kReVoxProbeHeight - 1.0f;
static_assert(
    kProbeFloorClearance > 0.0f &&
        kProbeFloorClearance * kProbeFloorClearance >
            0.25f * (kReVoxSolidSize.x * kReVoxSolidSize.x + kReVoxSolidSize.y * kReVoxSolidSize.y +
                     kReVoxSolidSize.z * kReVoxSolidSize.z),
    "Rotated probes plus lattice rounding must clear the floor top"
);

// One static stateless emitter beside the floor; registering the particle pass
// is what selects the raster-only sun bake.
constexpr vec3 kParticleRasterOrigin{-40.0f, 40.0f, 0.0f};
constexpr std::uint32_t kParticleRasterCount = 16u;

std::optional<C_ShapeDescriptor> analyticProbeDescriptor(Color color) {
    const auto &args = IREngine::args();
    const std::string selection = args.getEnum("--probe-analytic-shape");
    if (selection == "off" && !args.getFlag("--probe-analytic-sphere"))
        return std::nullopt;
    IRRender::ShapeType type = IRRender::ShapeType::SPHERE;
    vec4 params(4.0f);
    if (selection == "cylinder") {
        type = IRRender::ShapeType::CYLINDER;
        params = vec4(4.0f, 4.0f, 8.0f, 0.0f);
    } else if (selection == "cone") {
        type = IRRender::ShapeType::CONE;
        params = vec4(4.0f, 4.0f, 8.0f, 0.0f);
    } else if (selection == "torus") {
        type = IRRender::ShapeType::TORUS;
        params = vec4(4.0f, 1.5f, 0.0f, 0.0f);
    }
    C_ShapeDescriptor descriptor{type, params, color};
    if (args.getFlag("--probe-analytic-hollow"))
        descriptor.flags_ |= IRRender::SHAPE_FLAG_HOLLOW;
    return descriptor;
}

} // namespace

void spawnModeScenes(CanvasStressState &state, EntityId mainCanvas) {
    if (groupRequested(state, kGroupModeSwitch)) {
        state.settings_.modeSwitchBaselineCanvasCount_ =
            IREntity::countComponents<C_DetachedCanvas>();
        state.settings_.modeSwitchEntity_ = IREntity::createEntity(
            C_LocalTransform{
                vec3(0.0f),
                IRMath::quatAxisAngle(IRMath::normalize(vec3(1.0f, 0.6f, 0.3f)), IRMath::kPi / 5.0f)
            },
            C_RotationMode{RotationMode::GRID},
            C_VoxelSetNew{ivec3(10, 8, 6), Color{235, 145, 70, 255}, true}
        );
        IREntity::getComponent<C_VoxelSetNew>(state.settings_.modeSwitchEntity_)
            .carve([](vec3 position) { return position.x > 0.0f && position.y > 0.0f; });
    }

    if (groupRequested(state, kGroupSharedParts)) {
        spawnSharedParts(state);
    }
    if (groupRequested(state, kGroupDetach)) {
        spawnDetachScene(state);
    }
    if (groupRequested(state, kGroupResidency)) {
        spawnResidencyScene(state);
    }

    if (!state.settings_.noLighting_) {
        vec3 sunDirection = kSunDirection;
        if (IREngine::args().wasProvided("--sun-direction")) {
            const auto &values = IREngine::args().getFloats("--sun-direction");
            const vec3 requested(values[0], values[1], values[2]);
            const float scale = IRMath::max(
                IRMath::max(IRMath::abs(requested.x), IRMath::abs(requested.y)),
                IRMath::abs(requested.z)
            );
            if (scale > 0.0f && scale <= std::numeric_limits<float>::max() && requested.z <= 0.0f &&
                requested.x == requested.x && requested.y == requested.y) {
                sunDirection = requested / scale;
            } else {
                IR_LOG_WARN("Invalid --sun-direction; using the default sun direction");
            }
        }
        IRRender::setSunDirection(sunDirection);
        IRRender::setSunIntensity(kSunIntensity);
        IRRender::setSunAmbient(IREngine::args().getFloat("--sun-ambient"));
        const vec3 normalizedSun = IRRender::getSunDirection();
        IR_LOG_INFO(
            "LIGHTING-PROBE sun=({},{},{}) ambient={} shadows={} ao={}",
            normalizedSun.x,
            normalizedSun.y,
            normalizedSun.z,
            IRRender::getSunAmbient(),
            !IREngine::args().getFlag("--no-shadows"),
            !IREngine::args().getFlag("--no-ao")
        );
        if (IREngine::args().wasProvided("--probe-local-light")) {
            const auto &values = IREngine::args().getFloats("--probe-local-light");
            const vec3 lightPosition(values[0], values[1], values[2]);
            const float intensity = IREngine::args().getFloat("--probe-local-light-intensity");
            IREntity::createEntity(
                C_LocalTransform{lightPosition},
                C_LightSource{
                    LightType::POINT,
                    kProbeLocalLightColor,
                    intensity,
                    kProbeLocalLightRadius
                }
            );
            IR_LOG_INFO(
                "LOCAL-LIGHT-PROBE position=({},{},{}) intensity={} radius={}",
                lightPosition.x,
                lightPosition.y,
                lightPosition.z,
                intensity,
                kProbeLocalLightRadius
            );
        }
        IRRender::setSunShadowsEnabled(!IREngine::args().getFlag("--no-shadows"));
        IRRender::setAOEnabled(!IREngine::args().getFlag("--no-ao"));
        if (IREngine::args().getFlag("--probe-sky")) {
            IRRender::setHDREnabled(true);
            IRRender::setExposure(1.0f);
            IRRender::setSkyColor(vec3(1.0f));
            IRRender::setSkyIntensity(1.0f);
            IRRender::setSunIntensity(0.0f);
        }

        // Screen-locked DETACHED entities cast nothing onto the floor: they composite
        // as overlays after the shadow bake and never write world depth.
        if (!state.settings_.soloRevox_ && groupEnabled(state, kGroupFloor)) {
            const auto floorMode = IREngine::args().getEnum("--probe-floor-mode");
            const int requestedSpan = IREngine::args().getInt("--probe-floor-span");
            const float floorSpan = IREngine::args().getFlag("--probe-single-voxel") ? 12.0f
                                    : requestedSpan != 0
                                        ? float(IRMath::clamp(requestedSpan, 8, 120))
                                    : floorMode == "sdf" ? kFloorSpan
                                                         : 32.0f;
            if (floorMode == "sdf") {
                const EntityId floor = IREntity::createEntity(
                    C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
                    C_ShapeDescriptor{
                        IRRender::ShapeType::BOX,
                        vec4(floorSpan, floorSpan, kFloorThickness, 0.0f),
                        kFloorColor
                    }
                );
                IREntity::setComponent(floor, C_LightBlocker{false, false, 0.0f});
            } else {
                const bool grid = floorMode == "grid";
                C_EntityCanvas canvas{};
                if (!grid) {
                    canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
                        "shadow_floor",
                        ivec2(512),
                        ivec3(64),
                        false
                    );
                }
                IREntity::createEntity(
                    C_LocalTransform{grid ? vec3(0.0f, 0.0f, kFloorZ) : vec3(0.0f)},
                    C_VoxelSetNew{
                        ivec3(int(floorSpan), int(floorSpan), int(kFloorThickness)),
                        kFloorColor,
                        true,
                        grid ? mainCanvas : canvas.canvasEntity_
                    }
                );
                if (!grid) {
                    IREntity::createEntity(
                        C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
                        C_RotationMode{
                            floorMode == "source" ? RotationMode::DETACHED
                                                  : RotationMode::DETACHED_REVOXELIZE
                        },
                        canvas
                    );
                }
            }
        }
    }

    if (IREngine::args().getFlag("--probe-particle-raster")) {
        IREntity::setComponent(mainCanvas, C_StatelessParticleEmitters{});
        auto &emitters = IREntity::getComponent<C_StatelessParticleEmitters>(mainCanvas);
        GpuParticleEmitter emitter{};
        emitter.origin_ = kParticleRasterOrigin;
        emitter.baseLifetimeSeconds_ = 1.0f;
        emitter.spawnRate_ = static_cast<float>(kParticleRasterCount);
        emitter.baseColorPacked_ = Color{255, 120, 40, 255}.toPackedRGBA();
        emitter.particlesPerEmitter_ = kParticleRasterCount;
        emitters.addEmitter(emitter);
        IR_LOG_INFO(
            "PARTICLE-RASTER origin=({},{},{}) particles={}",
            kParticleRasterOrigin.x,
            kParticleRasterOrigin.y,
            kParticleRasterOrigin.z,
            kParticleRasterCount
        );
    }

    if ((state.settings_.onlyGroups_ & kGroupShadowOcclusion) != 0u) {
        const bool blocked = !IREngine::args().getFlag("--probe-unblocked");
        const bool external = IREngine::args().getFlag("--probe-external-blocker");
        const bool staircase = IREngine::args().getFlag("--probe-staircase");
        const auto spawnPart = [&](bool receiver, bool wall) {
            const bool grid = IREngine::args().getFlag("--probe-grid");
            C_EntityCanvas canvas{};
            if (!grid) {
                canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
                    receiver ? "occlusion_receiver" : "occlusion_wall",
                    ivec2(IRMath::clamp(IREngine::args().getInt("--probe-canvas-size"), 256, 2048)),
                    ivec3(64),
                    false
                );
            }
            const vec3 origin{0.0f, 0.0f, staircase ? -4.0f : -10.0f};
            const EntityId solid = IREntity::createEntity(
                C_LocalTransform{grid ? origin : vec3(0.0f)},
                C_VoxelSetNew{
                    ivec3(32, 32, staircase ? 32 : 24),
                    Color{160, 200, 240, 255},
                    true,
                    grid ? mainCanvas : canvas.canvasEntity_
                }
            );
            IREntity::getComponent<C_VoxelSetNew>(solid).carve([&](vec3 p) {
                const float top = staircase ? 4.0f - IRMath::floor(p.x / 4.0f) : 10.0f;
                const bool plateCell = p.z >= top;
                return !((receiver && plateCell) || (wall && !plateCell && p.y < -12.0f));
            });
            if (!grid) {
                IREntity::createEntity(
                    C_LocalTransform{origin},
                    C_RotationMode{RotationMode::DETACHED_REVOXELIZE},
                    canvas
                );
            }
        };
        spawnPart(true, blocked && !external && !staircase);
        if (blocked && staircase) {
            if (IREngine::args().getFlag("--probe-analytic-blocker")) {
                IREntity::createEntity(
                    C_LocalTransform{vec3(0.0f, -2.0f, -2.0f)},
                    C_ShapeDescriptor{
                        IRRender::ShapeType::BOX,
                        vec4(16.0f, 8.0f, 1.0f, 0.0f),
                        Color{245, 160, 65, 255}
                    }
                );
            } else {
                IREntity::createEntity(
                    C_LocalTransform{vec3(0.0f, -2.0f, -2.0f)},
                    C_VoxelSetNew{ivec3(16, 8, 1), Color{245, 160, 65, 255}, true, mainCanvas}
                );
            }
        } else if (blocked && external) {
            spawnPart(false, true);
        }
    }

    if ((state.settings_.onlyGroups_ & kGroupShadowReceiver) != 0u) {
        spawnPriorityDetachedUnit(
            state,
            {"interpenetrate_canvas_", 100, vec3(0.0f), Color{80, 120, 240, 255}}
        );
    }
    if ((state.settings_.onlyGroups_ & kGroupShadowCaster) != 0u) {
        IREntity::createEntity(
            C_LocalTransform{vec3(-8.0f, -10.0f, -15.0f)},
            C_VoxelSetNew{ivec3(5, 5, 5), Color{240, 160, 70, 255}, true, mainCanvas}
        );
    }
    const int analyticCanvasMask =
        IRMath::clamp(IREngine::args().getInt("--probe-analytic-canvases"), 0, 3);
    for (int index = 0; index < 2; ++index) {
        if ((analyticCanvasMask & (1 << index)) == 0)
            continue;
        const ivec2 canvasSize(index == 0 ? 128 : 256);
        const EntityId canvas = IREntity::createEntity(
            C_TriangleCanvasTextures{canvasSize},
            C_CanvasSunShadow{canvasSize},
            C_TrixelCanvasRenderBehavior{}
        );
        C_ShapeDescriptor sphere{IRRender::ShapeType::SPHERE, vec4(4.0f), Color{80, 120, 240, 255}};
        sphere.canvasEntity_ = canvas;
        IREntity::createEntity(
            C_LocalTransform{vec3(index == 0 ? -18.0f : 18.0f, -6.0f, -12.0f)},
            sphere
        );
    }

    if ((state.settings_.onlyGroups_ & kGroupShadowBox) != 0u) {
        const bool singleVoxel = IREngine::args().getFlag("--probe-single-voxel");
        const ivec3 size = singleVoxel ? ivec3(1) : ivec3(18, 6, 8);
        const auto boxOffset = IREngine::args().getFloats("--probe-box-offset");
        const vec3 position =
            vec3(0.0f, 0.0f, singleVoxel ? -2.0f : -12.0f) +
            (boxOffset.empty() ? vec3(0.0f) : vec3(boxOffset[0], boxOffset[1], boxOffset[2]));
        const Color color{80, 120, 240, 255};
        state.sunPrimaryProbeWorld_ = position;
        const auto rayCasterValues = IREngine::args().getFloats("--probe-ray-casters");
        const bool rayCastersFirst = IREngine::args().getFlag("--probe-ray-casters-first");
        const auto spawnRayCasters = [&]() {
            if (!IREngine::args().wasProvided("--probe-ray-casters")) {
                return;
            }
            const int count = IRMath::clamp(static_cast<int>(rayCasterValues[0]), 1, 8);
            state.rayCasters_.reserve(static_cast<std::size_t>(count));
            const bool moving = IREngine::args().wasProvided("--probe-ray-casters-velocity");
            const auto velocity = IREngine::args().getFloats("--probe-ray-casters-velocity");
            const vec3 toSun = IRRender::getSunDirection();
            for (int index = 0; index < count; ++index) {
                const float distance = rayCasterValues[1] + float(index) * rayCasterValues[2];
                const vec3 casterPosition = position + toSun * distance;
                const EntityId caster = IREntity::createEntity(
                    C_LocalTransform{casterPosition},
                    C_VoxelSetNew{size, Color{230, 170, 60, 255}, true, mainCanvas}
                );
                if (moving) {
                    IREntity::setComponent(
                        caster,
                        C_Velocity3D{velocity[0], velocity[1], velocity[2]}
                    );
                    if (index == 0) {
                        state.probeDriftLead_ = caster;
                        state.probeDriftOrigin_ = casterPosition;
                    }
                }
                state.rayCasters_.push_back(caster);
                IR_LOG_INFO(
                    "RAY-CASTER index={} distance={} position=({},{},{})",
                    index,
                    distance,
                    casterPosition.x,
                    casterPosition.y,
                    casterPosition.z
                );
            }
        };
        if (rayCastersFirst) {
            spawnRayCasters();
        }
        // Bake dispatches allocate records in creation order, so the filler's
        // position in that order decides whether the shadowbox casters keep theirs.
        const int fillerSide =
            IRMath::clamp(IREngine::args().getInt("--probe-record-pool-filler"), 0, 512);
        const bool fillerLast = IREngine::args().getFlag("--probe-record-pool-filler-last");
        // By value: the deferred spawn outlives this scope.
        const auto spawnRecordPoolFiller = [=]() {
            const auto offsetValues =
                IREngine::args().getFloats("--probe-record-pool-filler-offset");
            const vec3 offset = offsetValues.empty()
                                    ? vec3(0.0f)
                                    : vec3(offsetValues[0], offsetValues[1], offsetValues[2]);
            auto filler = IRPrefab::EntityCanvas::createWithVoxelPool(
                "record_pool_filler",
                ivec2(1024),
                ivec3(fillerSide, fillerSide, 1)
            );
            IREntity::createEntity(
                C_LocalTransform{vec3(0.0f)},
                C_VoxelSetNew{
                    ivec3(fillerSide, fillerSide, 1),
                    Color{120, 200, 120, 255},
                    true,
                    filler.canvasEntity_
                }
            );
            IREntity::createEntity(
                C_LocalTransform{position + offset},
                C_RotationMode{RotationMode::DETACHED},
                filler
            );
            IR_LOG_INFO(
                "RECORD-POOL-FILLER side={} order={} offset=({},{},{})",
                fillerSide,
                fillerLast ? "last" : "first",
                offset.x,
                offset.y,
                offset.z
            );
        };
        if (fillerSide > 0 && state.recordPoolFillerFrame_ > 0) {
            state.spawnRecordPoolFiller_ = spawnRecordPoolFiller;
        } else if (fillerSide > 0 && !fillerLast) {
            spawnRecordPoolFiller();
        }
        const bool overlappingSources = IREngine::args().getFlag("--probe-overlapping-source");
        const bool overlappingSourcesLast =
            IREngine::args().getFlag("--probe-overlapping-source-last");
        const auto spawnOverlappingSources = [&]() {
            const auto sourceOffsetValues =
                IREngine::args().getFloats("--probe-overlapping-source-offset");
            const vec3 sourceOffset =
                sourceOffsetValues.empty()
                    ? vec3(0.0f)
                    : vec3(sourceOffsetValues[0], sourceOffsetValues[1], sourceOffsetValues[2]);
            const int requestedCount = IREngine::args().getInt("--probe-overlapping-source-count");
            const int sourceCount = IRMath::clamp(requestedCount, 1, 256);
            if (sourceCount != requestedCount) {
                IR_LOG_WARN(
                    "probe-overlapping-source-count clamped to {} (valid range 1-256)",
                    sourceCount
                );
            }
            const auto velocityValues =
                IREngine::args().getFloats("--probe-overlapping-source-velocity");
            const vec3 sourceOrigin = position + IRRender::getSunDirection() * 12.0f;
            // Layers repeat the stack along the sun ray, one layer per depth band.
            const int layers =
                IRMath::clamp(IREngine::args().getInt("--probe-overlapping-source-layers"), 1, 8);
            const float layerStep =
                IREngine::args().getFloat("--probe-overlapping-source-layer-step");
            const auto mode = IREngine::args().getEnum("--probe-overlapping-source-mode");
            const bool gridCasters = mode == "grid";
            const bool revoxelizedCasters = mode == "revoxelize";
            const Color casterColor{230, 170, 60, 255};
            const auto casterRotation = IRMath::quatAxisAngle(IRMath::normalize(vec3(1.0f)), 0.47f);
            for (int index = 0; index < sourceCount * layers; ++index) {
                const vec3 layerOffset =
                    IRRender::getSunDirection() * (layerStep * float(index / sourceCount));
                const C_LocalTransform casterTransform{
                    sourceOrigin + sourceOffset + layerOffset,
                    casterRotation
                };
                EntityId caster;
                if (gridCasters) {
                    caster = IREntity::createEntity(
                        casterTransform,
                        C_VoxelSetNew{ivec3(3), casterColor, true, mainCanvas}
                    );
                } else {
                    auto overlap = IRPrefab::EntityCanvas::createWithVoxelPool(
                        "overlapping_source_caster",
                        ivec2(64),
                        ivec3(8),
                        false
                    );
                    IREntity::createEntity(
                        C_LocalTransform{vec3(0.0f)},
                        C_VoxelSetNew{ivec3(3), casterColor, true, overlap.canvasEntity_}
                    );
                    caster = IREntity::createEntity(
                        casterTransform,
                        C_RotationMode{
                            revoxelizedCasters ? RotationMode::DETACHED_REVOXELIZE
                                               : RotationMode::DETACHED
                        },
                        overlap
                    );
                }
                if (!velocityValues.empty()) {
                    IREntity::setComponent(
                        caster,
                        C_Velocity3D{velocityValues[0], velocityValues[1], velocityValues[2]}
                    );
                    if (index == 0) {
                        state.probeDriftLead_ = caster;
                        state.probeDriftOrigin_ = sourceOrigin;
                    }
                }
            }
        };
        if (overlappingSources && !overlappingSourcesLast) {
            spawnOverlappingSources();
        }
        if (auto descriptor = analyticProbeDescriptor(color)) {
            const float tilt = IREngine::args().getFloat("--analytic-shape-tilt");
            const auto rotation = IRMath::quatAxisAngle(vec3(1.0f, 0.0f, 0.0f), tilt);
            IREntity::createEntity(C_LocalTransform{position, rotation}, *descriptor);
            IR_LOG_INFO(
                "ANALYTIC-RECEIVER type={} params=({},{},{},{}) tilt={} hollow={}",
                static_cast<int>(descriptor->shapeType_),
                descriptor->params_.x,
                descriptor->params_.y,
                descriptor->params_.z,
                descriptor->params_.w,
                tilt,
                IREngine::args().getFlag("--probe-analytic-hollow")
            );
        } else if (IREngine::args().getFlag("--probe-analytic-box")) {
            const auto offsetValues = IREngine::args().getFloats("--analytic-box-offset");
            const vec3 offset = offsetValues.empty()
                                    ? vec3(0.0f)
                                    : vec3(offsetValues[0], offsetValues[1], offsetValues[2]);
            const float yaw = IREngine::args().getFloat("--analytic-box-yaw");
            const auto rotation = IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), yaw);
            const int requestedSpan = IREngine::args().getInt("--analytic-box-span");
            const vec3 extent = requestedSpan == 0
                                    ? vec3(size)
                                    : vec3(
                                          float(IRMath::clamp(requestedSpan, 1, 512)),
                                          float(IRMath::clamp(requestedSpan, 1, 512)),
                                          float(size.z)
                                      );
            const int count =
                IRMath::clamp(IREngine::args().getInt("--analytic-box-count"), 1, 128);
            const auto stepValues = IREngine::args().getFloats("--analytic-box-step");
            const vec3 step =
                stepValues.empty() ? vec3(0.0f) : vec3(stepValues[0], stepValues[1], stepValues[2]);
            const float yawStep = IREngine::args().getFloat("--analytic-box-yaw-step");
            for (int index = 0; index < count; ++index) {
                const auto instanceRotation = index == 0 || yawStep == 0.0f
                                                  ? rotation
                                                  : IRMath::quatAxisAngle(
                                                        vec3(0.0f, 0.0f, 1.0f),
                                                        yaw + float(index) * yawStep
                                                    );
                IREntity::createEntity(
                    C_LocalTransform{position + offset + float(index) * step, instanceRotation},
                    C_ShapeDescriptor{IRRender::ShapeType::BOX, vec4(extent, 0.0f), color}
                );
            }
            if (IREngine::args().getFlag("--probe-sdf-depth-tie")) {
                IREntity::createEntity(
                    C_LocalTransform{position + offset, rotation},
                    C_ShapeDescriptor{
                        IRRender::ShapeType::BOX,
                        vec4(extent, 0.0f),
                        Color{240, 120, 60, 255}
                    }
                );
            }
        } else if (IREngine::args().getFlag("--probe-grid")) {
            if (!IREngine::args().getFlag("--probe-hidden-box")) {
                state.lowerRayCaster_ = IREntity::createEntity(
                    C_LocalTransform{position},
                    C_VoxelSetNew{size, color, true, mainCanvas}
                );
            }
        } else {
            const int canvasSize =
                IRMath::clamp(IREngine::args().getInt("--probe-box-canvas-size"), 128, 1024);
            auto canvas = IRPrefab::EntityCanvas::createWithVoxelPool(
                "shadow_box",
                ivec2(canvasSize),
                ivec3(32),
                state.settings_.screenLockDetached_
            );
            canvas.visible_ = !IREngine::args().getFlag("--probe-hidden-box");
            IREntity::createEntity(
                C_LocalTransform{vec3(0.0f)},
                C_VoxelSetNew{size, color, true, canvas.canvasEntity_}
            );
            IREntity::createEntity(
                C_LocalTransform{
                    position,
                    IRMath::quatAxisAngle(
                        IRMath::normalize(vec3(1.0f)),
                        state.settings_.frozenPose_ ? state.settings_.frozenPoseRad_ : 0.0f
                    )
                },
                C_RotationMode{
                    IREngine::args().getFlag("--probe-source-box")
                        ? RotationMode::DETACHED
                        : RotationMode::DETACHED_REVOXELIZE
                },
                canvas
            );
        }
        if (fillerSide > 0 && fillerLast && state.recordPoolFillerFrame_ == 0) {
            spawnRecordPoolFiller();
        }
        if (!rayCastersFirst) {
            spawnRayCasters();
        }
        if (overlappingSources && overlappingSourcesLast) {
            spawnOverlappingSources();
        }
    }

    // OPT-IN (`--only interpenetrate`): the far cube carries a per-trixel tier and
    // rotates, so the carrier has to survive the re-voxelize MODE 1 fill. With
    // --no-spin --no-auto-rotate --depth-probe <overlap-px> the tier reads
    // deterministically.
    if (groupRequested(state, kGroupInterpenetrate)) {
        spawnPerTrixelInterpenetration(state);
    }

    // Small/low-zoom gap + size repro (opt-in via `--only smallzoom`).
    if (groupRequested(state, kGroupSmallZoom)) {
        spawnSmallZoomRepro(state);
    }

    // OPT-IN (`--only orbitswap`): the far unit's C_EntityCanvas::depthPriority_ = 1
    // wins the composite depth contest at every camera yaw. Headless gate:
    // scripts/depth-tier-verify.py --only orbitswap --tier 1.
    if (groupRequested(state, kGroupOrbitSwap)) {
        spawnPerEntityPrioritySwap(state);
    }

    // Angular-impulse demo — OPT-IN only (`--only impulse`).
    if (groupRequested(state, kGroupImpulse)) {
        spawnImpulseSolids();
    }
}

} // namespace CanvasStress
