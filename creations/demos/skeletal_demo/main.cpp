// skeletal_demo — procedural skeletal voxel entities exercising the
// rig + skinning path:
//   1. Snake (30-joint linear chain, bent at midpoint)
//   2. Desk   (static, no skeleton)
//   3. Lamp   (4-joint linear chain, bent at top)
//   4. Cross  (9-joint branching tree, tips bent upward)
//
// All skeletal entities are authored programmatically so the demo
// builds and runs headlessly. Round-trip .rig save/load is verified
// for each skeletal entity at startup.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/fog_reveal_systems.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/asset/rig_format.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <list>
#include <string>
#include <vector>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_joint.hpp>
#include <irreden/voxel/components/component_skeleton.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_light_blocker.hpp>

// SYSTEMS
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_update_voxel_positions_gpu.hpp>
#include <irreden/render/systems/system_update_joint_matrices.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_build_light_occlusion_grid.hpp>
#include <irreden/render/systems/system_compute_voxel_ao.hpp>
#include <irreden/render/systems/system_resolve_per_axis_screen_depth.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_fog_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/camera_controls.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/fog_of_war.hpp>

// COMMAND SUITES
#include <irreden/common/command_suite_capture.hpp>

namespace {
struct C_SkeletalDemoSway {
    vec3 axis_;
    float amplitude_;
    float phase_;
    vec4 rest_;
};

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, vec2(0.0f, -73.0f), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {1.0f, vec2(0, 0), 0.0f, "zoom1"},
    {2.0f, vec2(0, 0), 0.0f, "zoom2"},
    {4.0f, vec2(0, 0), 0.0f, "zoom4"},
    {4.0f, vec2(0, 0), IRMath::kHalfPi, "zoom4_yaw90"},
    kDefaultView,
};

struct SwayState {
    float speed_ = 1.0f;
    float phase_ = 0.0f;
};
} // namespace

void initSystems(SwayState &sway);
void initCommands(SwayState &sway);
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: skeletal_demo");
    IREngine::init(argc, argv);
    SwayState sway;
    initSystems(sway);
    initCommands(sway);
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);
    IREngine::gameLoop();
    return 0;
}

void initSystems(SwayState &sway) {
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate();
    if (IREngine::args().autoScreenshotWarmupFrames() == 0) {
        const auto swaySystem =
            IRSystem::createSystem<C_Joint, C_LocalTransform, C_SkeletalDemoSway>(
                "SkeletalDemoSway",
                [&sway](
                    const C_Joint &,
                    C_LocalTransform &transform,
                    const C_SkeletalDemoSway &joint
                ) {
                    const float angle = joint.amplitude_ * IRMath::sin(sway.phase_ + joint.phase_);
                    transform.rotation_ =
                        IRMath::quatMul(joint.rest_, IRMath::quatAxisAngle(joint.axis_, angle));
                },
                [&sway]() {
                    // Integrating the phase lets a speed change hold or resume the current pose.
                    sway.phase_ +=
                        static_cast<float>(IRTime::deltaTime(IRTime::Events::UPDATE)) * sway.speed_;
                    if (sway.phase_ >= IRMath::kTwoPi) {
                        sway.phase_ -= IRMath::kTwoPi;
                    }
                }
            );
        IRSystem::insertBefore(updatePipeline, IRSystem::PROPAGATE_TRANSFORM, swaySystem);
    }
    for (IRSystem::SystemId system : IRPrefab::Fog::revealSystems()) {
        IRSystem::insertBefore(updatePipeline, IRSystem::UPDATE_VOXEL_SET_CHILDREN, system);
    }
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);
    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender({
            IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>(),
            IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
            IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>(),
            IRPrefab::Pipeline::stage<IRSystem::RESOLVE_PER_AXIS_SCREEN_DEPTH>(),
            IRPrefab::Pipeline::stage<IRSystem::FOG_TO_TRIXEL>(),
        })
    );
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({
            .with_ = {
                IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>(),
                IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>(),
            },
        })
    );

    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands(SwayState &sway) {
    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRCommand::registerCaptureCommands();
    IRPrefab::Presentation::registerCommands();
    IRPrefab::Settings::registerFloat(
        "Animation speed",
        0.0f,
        3.0f,
        [&sway]() { return sway.speed_; },
        [&sway](float speed) { sway.speed_ = speed; },
        "How fast the rigs move; 0 holds the pose"
    );
}

// ---------------------------------------------------------------------------
// Rig round-trip verification. Builds an IRAsset::Rig from the C_Skeleton,
// writes it to memory, reads it back, and checks joint count.
// ---------------------------------------------------------------------------
static void
verifyRigRoundTrip(const C_Skeleton &skeleton, const std::string &label, int expectedJoints) {
    IRAsset::Rig rig;
    rig.joints_.reserve(skeleton.joints_.size());
    for (std::size_t i = 0; i < skeleton.joints_.size(); ++i) {
        IRAsset::RigJoint j;
        j.translation_ = vec4(skeleton.bindPose_[i].translation_, 0.0f);
        j.rotation_ = skeleton.bindPose_[i].rotation_;
        j.parentIndex_ =
            (i == 0)
                ? 0u
                : static_cast<std::uint32_t>(i - 1); // linear chain; hierarchy not round-tripped
        rig.joints_.push_back(j);
    }
    IRAsset::MemoryBinaryWriter w;
    auto status = IRAsset::writeRig(w, rig);
    if (!status.ok()) {
        IR_LOG_ERROR("{}: rig write failed", label);
        return;
    }
    const auto &buf = w.buffer();
    IRAsset::MemoryBinaryReader r{buf.data(), buf.size()};
    auto loaded = IRAsset::readRig(r);
    if (!loaded.ok()) {
        IR_LOG_ERROR("{}: rig read-back failed", label);
        return;
    }
    const int got = static_cast<int>(loaded.value_.joints_.size());
    if (got != expectedJoints) {
        IR_LOG_ERROR(
            "{}: round-trip joint count mismatch: expected={} got={}",
            label,
            expectedJoints,
            got
        );
    } else {
        IR_LOG_INFO("{}: rig round-trip OK ({} joints)", label, got);
    }
}

// ---------------------------------------------------------------------------
// Snake — 30-joint linear chain along the Z axis, joint 15 posed 25 degrees
// around the X axis so the rear half of the body deforms visibly.
// ---------------------------------------------------------------------------
static void createSnake(vec3 worldPos) {
    constexpr int kNumJoints = 30;
    constexpr int kSegLen = 3;                    // voxels per segment along Z
    const ivec3 size{3, 3, kNumJoints * kSegLen}; // 3x3x90
    const Color baseColor{60, 200, 90, 255};

    IREntity::EntityId rigRoot =
        IREntity::createEntity(C_LocalTransform{worldPos}, C_VoxelSetNew{size, baseColor, false});
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(rigRoot);

    vs.editVoxels([&](int, C_Voxel &voxel, vec3 localPos) {
        int seg = static_cast<int>(localPos.z) / kSegLen;
        voxel.bone_id_ = static_cast<std::uint8_t>(seg);
        // Alternate shading per segment so joint boundaries are visible.
        if (seg & 1) {
            voxel.color_ = Color{40, 160, 70, 255};
        }
    });

    constexpr vec4 kIdentity{0.0f, 0.0f, 0.0f, 1.0f};
    const vec4 kBendPose = IRMath::quatAxisAngle(vec3(1.0f, 0.0f, 0.0f), IRMath::kPi / 7.2f);

    C_Skeleton skeleton;
    skeleton.joints_.reserve(kNumJoints);
    skeleton.bindPose_.reserve(kNumJoints);

    IREntity::EntityId prevJoint = IREntity::kNullEntity;
    for (int i = 0; i < kNumJoints; ++i) {
        const vec3 localPos =
            (i == 0) ? vec3(1.0f, 1.0f, 0.0f) : vec3(0.0f, 0.0f, static_cast<float>(kSegLen));
        const vec4 rot = (i == kNumJoints / 2) ? kBendPose : kIdentity;

        IREntity::EntityId joint = IREntity::createEntity(
            C_Joint{},
            C_LocalTransform{localPos, rot},
            C_SkeletalDemoSway{vec3(1.0f, 0.0f, 0.0f), 0.09f, 0.35f * i, rot}
        );
        if (i == 0) {
            IREntity::setParent(joint, rigRoot);
        } else {
            IREntity::setParent(joint, prevJoint);
        }
        skeleton.joints_.push_back(joint);
        skeleton.bindPose_.push_back(
            IRMath::SQT{vec3(1.0f), kIdentity, vec3(1.0f, 1.0f, static_cast<float>(i * kSegLen))}
        );
        prevJoint = joint;
    }
    const int snakeVoxels = vs.numVoxels_;
    IREntity::setComponent(rigRoot, skeleton);
    IRPrefab::HoverHelp::set(
        rigRoot,
        "Snake: thirty joints in a chain; each voxel follows one bone."
    );
    IR_LOG_INFO("Snake: entity={} joints={} voxels={}", rigRoot, kNumJoints, snakeVoxels);
    verifyRigRoundTrip(skeleton, "snake", kNumJoints);
}

// ---------------------------------------------------------------------------
// Desk — static showcase entity (no skeleton). Tabletop + four legs via
// C_ShapeDescriptor so the GPU evaluates the SDF directly (no voxel alloc).
// ---------------------------------------------------------------------------
static void createDesk(vec3 worldPos) {
    const Color tableColor{160, 105, 60, 255};
    const Color legColor{130, 80, 45, 255};

    // Tabletop: wide flat BOX
    constexpr const char *kDeskHelp = "Desk: static shapes with no skeleton.";
    const IREntity::EntityId tabletop = IREntity::createEntity(
        C_LocalTransform{worldPos + vec3(0.0f, 0.0f, 0.0f)},
        C_ShapeDescriptor{IRMath::SDF::ShapeType::BOX, vec4(14.0f, 1.0f, 8.0f, 0.0f), tableColor}
    );
    IRPrefab::HoverHelp::set(tabletop, kDeskHelp);
    IRPrefab::HoverHelp::setProbeTarget(tabletop);
    // Four legs: cylinders at each corner
    constexpr float kR = 0.8f;
    constexpr float kH = 6.0f;
    const vec4 legParams{kR, kR, kH, 0.0f};
    const vec3 legOffsets[4] = {
        {-6.0f, kH * 0.5f + 0.5f, -3.0f},
        {6.0f, kH * 0.5f + 0.5f, -3.0f},
        {-6.0f, kH * 0.5f + 0.5f, 3.0f},
        {6.0f, kH * 0.5f + 0.5f, 3.0f},
    };
    for (const auto &off : legOffsets) {
        const IREntity::EntityId leg = IREntity::createEntity(
            C_LocalTransform{worldPos + off},
            C_ShapeDescriptor{IRMath::SDF::ShapeType::CYLINDER, legParams, legColor}
        );
        IRPrefab::HoverHelp::set(leg, kDeskHelp);
    }
    IR_LOG_INFO("Desk: static entity at ({},{},{})", worldPos.x, worldPos.y, worldPos.z);
}

// ---------------------------------------------------------------------------
// Lamp — 4-joint linear chain along the Y axis, top joint posed 60 degrees
// around the Z axis so the lamp head angles outward.
// ---------------------------------------------------------------------------
static void createLamp(vec3 worldPos) {
    constexpr int kNumJoints = 4;
    constexpr int kSegLen = 5;                    // voxels per segment along Y
    const ivec3 size{2, kNumJoints * kSegLen, 2}; // 2x20x2
    const Color baseColor{220, 185, 50, 255};

    IREntity::EntityId rigRoot =
        IREntity::createEntity(C_LocalTransform{worldPos}, C_VoxelSetNew{size, baseColor, false});
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(rigRoot);

    vs.editVoxels([&](int, C_Voxel &voxel, vec3 localPos) {
        int seg = static_cast<int>(localPos.y) / kSegLen;
        voxel.bone_id_ = static_cast<std::uint8_t>(seg);
        // Lighten toward the top to simulate a warm glow gradient.
        const float t = static_cast<float>(seg) / static_cast<float>(kNumJoints - 1);
        const auto r = static_cast<std::uint8_t>(220u + static_cast<std::uint8_t>(35u * t));
        voxel.color_ = Color{
            r,
            static_cast<std::uint8_t>(185u - static_cast<std::uint8_t>(40u * t)),
            50u,
            255u
        };
    });

    constexpr vec4 kIdentity{0.0f, 0.0f, 0.0f, 1.0f};
    const vec4 kHeadPose = IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 3.0f);

    C_Skeleton skeleton;
    skeleton.joints_.reserve(kNumJoints);
    skeleton.bindPose_.reserve(kNumJoints);

    IREntity::EntityId prevJoint = IREntity::kNullEntity;
    for (int i = 0; i < kNumJoints; ++i) {
        const vec3 localPos =
            (i == 0) ? vec3(0.5f, 0.0f, 0.5f) : vec3(0.0f, static_cast<float>(kSegLen), 0.0f);
        const vec4 rot = (i == kNumJoints - 1) ? kHeadPose : kIdentity;

        IREntity::EntityId joint =
            IREntity::createEntity(C_Joint{}, C_LocalTransform{localPos, rot});
        if (i == 1 || i == 2) {
            IREntity::setComponent(
                joint,
                C_SkeletalDemoSway{vec3(1.0f, 0.0f, 0.0f), 0.25f, 0.6f * i, rot}
            );
        }
        if (i == 0) {
            IREntity::setParent(joint, rigRoot);
        } else {
            IREntity::setParent(joint, prevJoint);
        }
        skeleton.joints_.push_back(joint);
        skeleton.bindPose_.push_back(
            IRMath::SQT{vec3(1.0f), kIdentity, vec3(0.5f, static_cast<float>(i * kSegLen), 0.5f)}
        );
        prevJoint = joint;
    }
    const int lampVoxels = vs.numVoxels_;
    IREntity::setComponent(rigRoot, skeleton);
    IR_LOG_INFO("Lamp: entity={} joints={} voxels={}", rigRoot, kNumJoints, lampVoxels);
    IRPrefab::HoverHelp::set(rigRoot, "Lamp: four joints.");
    verifyRigRoundTrip(skeleton, "lamp", kNumJoints);
}

// ---------------------------------------------------------------------------
// Cross — 9-joint branching tree. Central hub with four arms, each arm has
// a shoulder joint and a wrist joint; wrists are posed 40 degrees upward.
// Demonstrates non-linear (tree) topology vs the linear snake/lamp chains.
//
// Layout (top view, XZ plane):
//   . . F F . .
//   L L C C R R
//   . . B B . .
// where C=center, L=left arm, R=right arm, F=front arm, B=back arm.
// Arm voxels outside the cross shape are deactivated.
// ---------------------------------------------------------------------------
static void createCross(vec3 worldPos) {
    // One 10x3x10 box; arms occupy a cross footprint, interior deactivated.
    const ivec3 size{10, 3, 10};
    const Color armColor{80, 140, 220, 255};

    IREntity::EntityId rigRoot =
        IREntity::createEntity(C_LocalTransform{worldPos}, C_VoxelSetNew{size, armColor, false});
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(rigRoot);

    // Classify each voxel into a body region and assign bone_id.
    // Voxels outside the cross footprint are deactivated. editVoxels resyncs
    // the active mask AND face occupancy — the deactivated interior would
    // otherwise render black under the lit path (the recompute a bare
    // syncActiveMask() misses).
    vs.editVoxels([&](int, C_Voxel &voxel, vec3 localPos) {
        const int x = static_cast<int>(localPos.x);
        const int z = static_cast<int>(localPos.z);
        const bool inCenter = (x >= 3 && x <= 6 && z >= 3 && z <= 6);
        const bool inLeft = (x >= 0 && x <= 2 && z >= 3 && z <= 6);
        const bool inRight = (x >= 7 && x <= 9 && z >= 3 && z <= 6);
        const bool inFront = (x >= 3 && x <= 6 && z >= 0 && z <= 2);
        const bool inBack = (x >= 3 && x <= 6 && z >= 7 && z <= 9);

        if (inCenter) {
            voxel.bone_id_ = 0;
            voxel.color_ = Color{100, 160, 240, 255};
        } else if (inLeft) {
            // x=2 → shoulder (bone 1), x=0..1 → wrist (bone 2)
            voxel.bone_id_ = (x == 2) ? 1u : 2u;
            voxel.color_ = (x == 2) ? Color{80, 140, 220, 255} : Color{60, 110, 190, 255};
        } else if (inRight) {
            voxel.bone_id_ = (x == 7) ? 3u : 4u;
            voxel.color_ = (x == 7) ? Color{80, 140, 220, 255} : Color{60, 110, 190, 255};
        } else if (inFront) {
            voxel.bone_id_ = (z == 2) ? 5u : 6u;
            voxel.color_ = (z == 2) ? Color{80, 140, 220, 255} : Color{60, 110, 190, 255};
        } else if (inBack) {
            voxel.bone_id_ = (z == 7) ? 7u : 8u;
            voxel.color_ = (z == 7) ? Color{80, 140, 220, 255} : Color{60, 110, 190, 255};
        } else {
            voxel.deactivate();
        }
    });

    constexpr vec4 kIdentity{0.0f, 0.0f, 0.0f, 1.0f};
    // Wrist-bend poses: left/right bend around Z; front/back bend around X.
    const vec4 kWristBendLR = IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 4.5f);
    const vec4 kWristBendFB = IRMath::quatAxisAngle(vec3(1.0f, 0.0f, 0.0f), IRMath::kPi / 4.5f);

    // joint[0]  center hub      — (4.5, 1, 4.5), CHILD_OF rigRoot
    // joint[1]  left shoulder   — (-2.5, 0, 0) from hub, CHILD_OF hub
    // joint[2]  left wrist      — (-2, 0, 0) from shoulder, CHILD_OF shoulder
    // joint[3]  right shoulder  — (+2.5, 0, 0), CHILD_OF hub
    // joint[4]  right wrist     — (+2, 0, 0), CHILD_OF right shoulder
    // joint[5]  front shoulder  — (0, 0, -2.5), CHILD_OF hub
    // joint[6]  front wrist     — (0, 0, -2), CHILD_OF front shoulder
    // joint[7]  back shoulder   — (0, 0, +2.5), CHILD_OF hub
    // joint[8]  back wrist      — (0, 0, +2), CHILD_OF back shoulder

    struct JointDef {
        vec3 localPos_;
        vec4 rot_;
        int parentIdx_; // -1 = rigRoot, else index in joints_
        vec3 bindPos_;  // rig-root-local rest position
    };
    const JointDef defs[9] = {
        {vec3(4.5f, 1.0f, 4.5f), kIdentity, -1, vec3(4.5f, 1.0f, 4.5f)},
        {vec3(-2.5f, 0.0f, 0.0f), kIdentity, 0, vec3(2.0f, 1.0f, 4.5f)},
        {vec3(-2.0f, 0.0f, 0.0f), kWristBendLR, 1, vec3(0.0f, 1.0f, 4.5f)},
        {vec3(2.5f, 0.0f, 0.0f), kIdentity, 0, vec3(7.0f, 1.0f, 4.5f)},
        {vec3(2.0f, 0.0f, 0.0f), kWristBendLR, 3, vec3(9.0f, 1.0f, 4.5f)},
        {vec3(0.0f, 0.0f, -2.5f), kIdentity, 0, vec3(4.5f, 1.0f, 2.0f)},
        {vec3(0.0f, 0.0f, -2.0f), kWristBendFB, 5, vec3(4.5f, 1.0f, 0.0f)},
        {vec3(0.0f, 0.0f, 2.5f), kIdentity, 0, vec3(4.5f, 1.0f, 7.0f)},
        {vec3(0.0f, 0.0f, 2.0f), kWristBendFB, 7, vec3(4.5f, 1.0f, 9.0f)},
    };

    C_Skeleton skeleton;
    skeleton.joints_.reserve(9);
    skeleton.bindPose_.reserve(9);
    IREntity::EntityId jointIds[9] = {};

    for (int i = 0; i < 9; ++i) {
        jointIds[i] =
            IREntity::createEntity(C_Joint{}, C_LocalTransform{defs[i].localPos_, defs[i].rot_});
        if (defs[i].parentIdx_ < 0) {
            IREntity::setParent(jointIds[i], rigRoot);
        } else {
            IREntity::setParent(jointIds[i], jointIds[defs[i].parentIdx_]);
        }
        skeleton.joints_.push_back(jointIds[i]);
        skeleton.bindPose_.push_back(IRMath::SQT{vec3(1.0f), kIdentity, defs[i].bindPos_});
    }
    IREntity::setComponent(
        jointIds[0],
        C_SkeletalDemoSway{vec3(0.0f, 1.0f, 0.0f), 0.4f, 0.0f, defs[0].rot_}
    );
    const int crossVoxels = vs.numVoxels_;
    IREntity::setComponent(rigRoot, skeleton);
    IRPrefab::HoverHelp::set(rigRoot, "Cross: nine joints on four arms.");
    IR_LOG_INFO("Cross: entity={} joints=9 voxels={}", rigRoot, crossVoxels);
    verifyRigRoundTrip(skeleton, "cross", 9);
}

void initEntities() {
    // Scene: four entities spread along the X axis.
    // Snake at x=-40, desk at x=-10, lamp at x=10, cross at x=35.
    createSnake(vec3(-40.0f, 0.0f, -5.0f));
    createDesk(vec3(-10.0f, 0.0f, 0.0f));
    createLamp(vec3(10.0f, 0.0f, -5.0f));
    createCross(vec3(35.0f, 0.0f, -5.0f));

    // Floor so AO / sun-shadow lighting has a surface.
    constexpr float kFloorZ = 5.0f;
    IREntity::EntityId floorEntity = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, kFloorZ)},
        C_ShapeDescriptor{
            IRMath::SDF::ShapeType::BOX,
            vec4(120.0f, 40.0f, 2.0f, 0.0f),
            Color{140, 140, 150, 255}
        }
    );
    IREntity::setComponent(floorEntity, C_LightBlocker{false, false, 0.0f});
    IRPrefab::HoverHelp::set(
        floorEntity,
        "Floor: a static surface that receives the rigs' shadows."
    );

    // Canvas setup: fog of war.
    IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    IRPrefab::Fog::attachToCanvas(mainCanvas, 80);

    IRRender::setSunDirection(vec3(0.35f, 0.85f, -0.4f));
}
