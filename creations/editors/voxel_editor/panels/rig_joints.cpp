#include "panel_dependencies.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

// --- Skeletal joint authoring + FK posing -------------
//
// One rig per editor session: a rig-root entity carrying C_Skeleton, with
// joint entities parented under it via CHILD_OF. Each joint carries C_Joint
// and the engine's C_LocalTransform; an orange JOINT_MARKER sphere
// (IRPrefab::Gizmo::createJointMarker), a translate gizmo for placement, and
// a rotate gizmo for FK posing — all anchored to the joint itself. The index
// of a joint in C_Skeleton.joints_ IS its bone_id; bindPose_ is kept parallel.
// The "active" joint is the parent for the next add (B); R starts a fresh
// chain off the rig root.
//
// Placement vs posing: a TRANSLATE_ARROW drag on a joint is
// authoring — bindPose_ recaptures at gesture end so the bind tracks the
// authored rest. A ROTATE_RING drag is FK posing — GIZMO_DRAG writes the
// joint's C_LocalTransform.rotation_, PROPAGATE_TRANSFORM composes the
// chain, and UPDATE_JOINT_MATRICES skins the rig's voxels live; the bind is
// deliberately NOT recaptured, so the deformation stays visible. T captures
// the current pose as the new bind explicitly (skin matrices → identity).

// Local offset of each newly-added joint from its parent (refined by drag).
// Clears the 8-unit translate arrows (shaft 6 + head 2) so one joint's +X
// handle doesn't pierce the next joint in a default-spawned chain.
constexpr vec3 kJointSpawnLocalOffset{10.0f, 0.0f, 0.0f};
// Where a freshly-created rig root sits — clear of the editable scene
// (x,y ∈ [-8,8]) AND the perimeter gizmo-reference row (y = ±12) so the
// starter chain's handles don't overlap the showcase gizmos' hover targets,
// while staying inside the lit band around the scene (further out the
// sun-shadow / light volume coverage ends and markers read near-black).
constexpr vec3 kJointRigOrigin{-12.0f, 16.0f, -4.0f};

void disableJointAuthoringForLocalEdit(EditorState &editor) {
    editor.jointTool_.active_ = false;
}

bool hasRigForCompositeConversion(const EditorState &editor) {
    return !editor.jointTool_.parentIdx_.empty();
}

// Ensures the session's rig-root entity (the C_Skeleton owner) exists,
// creating it at kJointRigOrigin on first use. Joints parent under it.
IREntity::EntityId ensureRigRoot(EditorState &editor) {
    if (editor.jointTool_.rigRoot_ == IREntity::kNullEntity) {
        editor.jointTool_.rigRoot_ =
            IREntity::createEntity(C_LocalTransform{kJointRigOrigin}, C_Skeleton{});
    }
    return editor.jointTool_.rigRoot_;
}

// Recomputes C_Skeleton.bindPose_ from each joint's live C_LocalTransform,
// folding the parent chain with the same sqtCompose convention
// SYSTEM_PROPAGATE_TRANSFORM uses — so a joint left at rest has
// C_WorldTransform == bindPose_[i] and IRPrefab::Skeleton::skinMatrix returns
// identity at the bind pose. joints_ is in creation order, so a parent's bind
// slot is always resolved before its children's.
void recomputeJointBindPose(EditorState &editor) {
    markDocumentEdited(editor);
    if (editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return;
    auto &skeleton = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_);
    IR_ASSERT(
        editor.jointTool_.parentIdx_.size() == skeleton.joints_.size(),
        "parentIdx_ / joints_ size mismatch"
    );
    const std::size_t count = skeleton.joints_.size();
    skeleton.bindPose_.assign(count, IRMath::SQT{});
    for (std::size_t i = 0; i < count; ++i) {
        const auto &local = IREntity::getComponent<C_LocalTransform>(skeleton.joints_[i]);
        const IRMath::SQT localSqt{local.scale_, local.rotation_, local.translation_};
        const int parent = editor.jointTool_.parentIdx_[i];
        skeleton.bindPose_[i] =
            (parent < 0) ? localSqt : IRMath::sqtCompose(skeleton.bindPose_[parent], localSqt);
    }
}

// True when `entity` is one of the session rig's joints (the drag anchor of
// a per-joint gizmo handle). O(joints) scan — called once per drag release.
bool isRigJoint(const EditorState &editor, IREntity::EntityId entity) {
    if (entity == IREntity::kNullEntity || editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return false;
    const auto &joints = IREntity::getComponent<C_Skeleton>(editor.jointTool_.rigRoot_).joints_;
    return std::find(joints.begin(), joints.end(), entity) != joints.end();
}

// "Set current pose as bind": capture every joint's live local
// transform chain into bindPose_. The posed shape becomes the new rest —
// skin matrices return to identity and the rig's voxels relax in place.
void setCurrentPoseAsBind(EditorState &editor) {
    if (editor.jointTool_.rigRoot_ == IREntity::kNullEntity)
        return;
    recomputeJointBindPose(editor);
    IR_LOG_INFO("Bind pose captured from the current pose (skin matrices -> identity).");
}

// Spawns one joint parented to the active joint (or the rig root when none /
// after R), appends it to C_Skeleton.joints_ (its index is the bone_id),
// refreshes the parallel bind pose, and makes it the new active joint. The
// joint renders as an orange sphere and carries a translate gizmo anchored to
// itself for placement.
IREntity::EntityId addJointAuthored(EditorState &editor) {
    const IREntity::EntityId rigRoot = ensureRigRoot(editor);
    const int parentIdx = editor.jointTool_.activeJointIdx_;
    const IREntity::EntityId parentEntity =
        (parentIdx < 0) ? rigRoot : IREntity::getComponent<C_Skeleton>(rigRoot).joints_[parentIdx];

    // Structural changes — spawn the joint and its marker/gizmo children
    // first, then re-fetch C_Skeleton so the stored reference can't dangle if
    // any createEntity reshuffled the rig root's archetype storage.
    const IREntity::EntityId joint =
        IREntity::createEntity(C_LocalTransform{kJointSpawnLocalOffset}, C_Joint{});
    IREntity::setParent(joint, parentEntity);
    // Orange JOINT_MARKER sphere (hover-highlight + xray silhouette + the
    // screen-space size pass), per-joint translate arrows for placement, and
    // per-joint rotate rings for FK posing — every drag mutates the
    // joint's own C_LocalTransform (translation vs rotation by handle kind).
    IRPrefab::Gizmo::createJointMarker(joint);
    IRPrefab::Gizmo::createTranslateGizmoForAnchor(joint);
    IRPrefab::Gizmo::createRotateGizmoForAnchor(joint);

    auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
    skeleton.joints_.push_back(joint);
    editor.jointTool_.parentIdx_.push_back(parentIdx);
    markDocumentEdited(editor);
    editor.jointTool_.activeJointIdx_ = static_cast<int>(skeleton.joints_.size()) - 1;
    recomputeJointBindPose(editor);

    IR_LOG_INFO(
        "Joint added: bone {} (parent bone {})",
        editor.jointTool_.activeJointIdx_,
        parentIdx
    );
    return joint;
}

// Starts a fresh bone chain: the next B-add parents to the rig root rather
// than chaining off the last-added joint.
void resetJointChain(EditorState &editor) {
    editor.jointTool_.activeJointIdx_ = -1;
    IR_LOG_INFO("Joint chain reset — next joint parents to the rig root.");
}

// Author a short starter chain so the feature is visible on launch and in
// auto-screenshots, mirroring the perimeter gizmo references in initEntities.
//
// This also rigs the chain with a skinned voxel bar (the FK verification
// vehicle): a 31×3×3 bar on the rig root, painted one bone per third by
// nearest joint. UPDATE_JOINT_MATRICES allocates the skeleton's slot block on
// its first tick and auto-seeds the per-voxel bone→slot indices, so
// dragging a rotate ring on a mid-chain joint visibly bends the bar live.
void seedDemoSkeleton(EditorState &editor) {
    const IREntity::EntityId rigRoot = ensureRigRoot(editor);
    editor.jointTool_.activeJointIdx_ = -1;
    addJointAuthored(editor);
    addJointAuthored(editor);
    addJointAuthored(editor);

    // Center the chain in the bar's 3×3 cross-section: the bar's local
    // coords span y,z ∈ [0..2], so lift the first joint to (10,1,1) and the
    // chained joints (+10 x each) follow on the y=1,z=1 line through the
    // bar. Re-capture the bind so the lifted chain is the rest pose.
    {
        auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
        auto &firstLocal = IREntity::getComponent<C_LocalTransform>(skeleton.joints_[0]);
        firstLocal.translation_ = vec3(10.0f, 1.0f, 1.0f);
        recomputeJointBindPose(editor);
    }

    // The skinned bar: local x ∈ [0..30] spans the joints at x = 10/20/30.
    // Painted per-segment colors make each bone's span legible while posing.
    IREntity::setComponent(rigRoot, C_VoxelSetNew{ivec3(31, 3, 3), Color{210, 160, 110, 255}});
    IREntity::setComponent(rigRoot, C_EditorReference{});
    auto &voxelSet = IREntity::getComponent<C_VoxelSetNew>(rigRoot);
    const auto &skeleton = IREntity::getComponent<C_Skeleton>(rigRoot);
    constexpr Color kBoneSegmentColors[] = {
        Color{220, 130, 110, 255},
        Color{130, 200, 120, 255},
        Color{120, 150, 220, 255},
    };
    for (std::size_t i = 0; i < voxelSet.voxels().size(); ++i) {
        // Nearest joint along the chain axis owns the voxel.
        const float x = voxelSet.positions()[i].pos_.x;
        std::uint8_t bone = 0;
        float best = IRMath::abs(x - skeleton.bindPose_[0].translation_.x);
        for (std::uint8_t j = 1; j < skeleton.joints_.size(); ++j) {
            const float d = IRMath::abs(x - skeleton.bindPose_[j].translation_.x);
            if (d < best) {
                best = d;
                bone = j;
            }
        }
        voxelSet.voxels()[i].bone_id_ = bone;
        voxelSet.voxels()[i].color_ = kBoneSegmentColors[bone];
    }
    voxelSet.markPoolRecordsChanged();
}

// True while the cursor is over the module UI. A rectangle test rather than
// widget hover: a docked panel holds widgets the module built, and a click on
// any of them must not fall through to the scene.

} // namespace IRVoxelEditor
