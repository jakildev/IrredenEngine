#ifndef SYSTEM_COLLISION_NOTE_PLATFORM_H
#define SYSTEM_COLLISION_NOTE_PLATFORM_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/math/physics.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/collider_index.hpp>

#include <algorithm>
#include <cstdint>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {

namespace detail {
inline void getAabbWorld(
    const C_WorldTransform &transform,
    const C_ColliderIso3DAABB &collider,
    vec3 &outMin,
    vec3 &outMax
) {
    vec3 center = transform.translation_ + collider.centerOffset_;
    outMin = center - collider.halfExtents_;
    outMax = center + collider.halfExtents_;
}

inline bool broadPhaseIsoDepth(vec3 centerA, vec3 halfA, vec3 centerB, vec3 halfB) {
    vec2 isoA = pos3DtoPos2DIso(centerA);
    vec2 isoB = pos3DtoPos2DIso(centerB);
    float isoExtentAX = halfA.x + halfA.y;
    float isoExtentBX = halfB.x + halfB.y;
    float isoExtentAY = halfA.x + halfA.y + (2.0f * halfA.z);
    float isoExtentBY = halfB.x + halfB.y + (2.0f * halfB.z);

    float depthA = centerA.x + centerA.y + centerA.z;
    float depthB = centerB.x + centerB.y + centerB.z;
    float depthExtentA = halfA.x + halfA.y + halfA.z;
    float depthExtentB = halfB.x + halfB.y + halfB.z;

    return IRMath::abs(isoA.x - isoB.x) <= (isoExtentAX + isoExtentBX) &&
           IRMath::abs(isoA.y - isoB.y) <= (isoExtentAY + isoExtentBY) &&
           IRMath::abs(depthA - depthB) <= (depthExtentA + depthExtentB);
}

// Swept broad phase: A's box stretched back over `motion`, its displacement
// relative to B this frame, so a pair that crossed between frames survives.
inline bool broadPhaseIsoDepthSwept(
    const C_WorldTransform &transformA,
    const C_ColliderIso3DAABB &a,
    const C_WorldTransform &transformB,
    const C_ColliderIso3DAABB &b,
    vec3 motion
) {
    return broadPhaseIsoDepth(
        transformA.translation_ + a.centerOffset_ - motion * 0.5f,
        a.halfExtents_ + IRMath::abs(motion) * 0.5f,
        transformB.translation_ + b.centerOffset_,
        b.halfExtents_
    );
}

// Swept narrow phase: world-space AABB overlap over the frame, A moved by
// `motion` relative to B. A zero `motion` is the plain static overlap test.
inline SweptAabbHit narrowPhaseAabbSweptHit(
    const C_WorldTransform &transformA,
    const C_ColliderIso3DAABB &a,
    const C_WorldTransform &transformB,
    const C_ColliderIso3DAABB &b,
    vec3 motion,
    vec3 &outMinA,
    vec3 &outMaxA,
    vec3 &outMinB,
    vec3 &outMaxB
) {
    getAabbWorld(transformA, a, outMinA, outMaxA);
    getAabbWorld(transformB, b, outMinB, outMaxB);
    return sweptAabbHit(outMinA, outMaxA, outMinB, outMaxB, motion);
}

inline bool narrowPhaseAabbSwept(
    const C_WorldTransform &transformA,
    const C_ColliderIso3DAABB &a,
    const C_WorldTransform &transformB,
    const C_ColliderIso3DAABB &b,
    vec3 motion,
    vec3 &outMinA,
    vec3 &outMaxA,
    vec3 &outMinB,
    vec3 &outMaxB
) {
    return narrowPhaseAabbSweptHit(
               transformA,
               a,
               transformB,
               b,
               motion,
               outMinA,
               outMaxA,
               outMinB,
               outMaxB
    )
        .hit_;
}

// The collider's world displacement since the previous tick of this system:
// zero for a collider without a C_Velocity3D (static here) and on a
// collider's first tick (no previous position yet).
inline vec3 sweepDisplacement(
    const C_WorldTransform &transform, const C_ContactEvent &event, bool hasVelocity
) {
    if (!hasVelocity || !event.hasPreviousTranslation_) {
        return vec3(0.0f);
    }
    return transform.translation_ - event.previousTranslation_;
}

inline void markContact(C_ContactEvent &event, IREntity::EntityId otherEntity, vec3 normal) {
    event.touching_ = true;
    event.exited_ = false;
    event.otherEntity_ = otherEntity;
    event.normal_ = normal;
    if (event.wasTouching_) {
        event.stayed_ = true;
    } else {
        event.entered_ = true;
    }
}

inline vec3 contactNormal(int axis, int sign) {
    vec3 normal(0.0f);
    if (axis != kSweptAabbNoAxis) {
        normal[axis] = static_cast<float>(sign);
    }
    return normal;
}

} // namespace detail

// Contacts are swept over the frame: a collider with a C_Velocity3D is tested
// over its world displacement since the previous tick of this system (the
// translation stored in C_ContactEvent by endTick), and a pair counts as
// touching if the two boxes met at any moment in between. A fast body
// therefore never passes through a thin one between two ticks. The
// displacement is measured on C_WorldTransform, so it holds under a rotated
// or scaled parent and whatever moved the collider. Colliders without a
// velocity are static here, and a collider's first tick is not swept. A
// velocity-bearing collider moved by a direct write (a teleport) is swept
// along the jump.
//
// `rows_` and `pairs_` count one dispatch's work, read after it through
// getSystemParams (docs/design/collision-broad-phase.md, "The measurement
// slice"). `rows_` counts a row once per hook visit: each collider row
// walked as the near side of the scan, each listener whose event endTick
// writes, and each collider row endTick walks to refresh its previous
// translation. `pairs_` is each far row the scan visits for a near row,
// including those the lower-id rule then drops: L(L-1) for L colliders.
template <> struct System<COLLISION_NOTE_PLATFORM> {
    C_ContactBuffer *buffer_ = nullptr;
    IREntity::ComponentId sleepingType_ = IREntity::kNullComponent;
    std::uint64_t rows_ = 0;
    std::uint64_t pairs_ = 0;

    void beginTick() {
        buffer_ = &IREntity::singleton<C_ContactBuffer>();
        sleepingType_ = IREntity::getEntityManager().findComponentType<C_Sleeping>();
        std::erase_if(buffer_->responsePending_, [](const ContactRecord &record) {
            return !IREntity::entityExists(record.self_) ||
                   !IREntity::getComponentOptional<C_ContactEvent>(record.self_) ||
                   !IREntity::entityExists(record.other_);
        });
        buffer_->records_.assign(
            buffer_->responsePending_.begin(),
            buffer_->responsePending_.end()
        );
        buffer_->responsePending_.clear();
        ++buffer_->tick_;
        rows_ = 0;
        pairs_ = 0;
    }

    void tick(
        const Archetype &selfArchetype,
        std::vector<IREntity::EntityId> &entities,
        std::vector<C_WorldTransform> &transforms,
        std::vector<C_ColliderIso3DAABB> &colliders,
        std::vector<C_CollisionLayer> &layers,
        std::vector<C_ContactEvent> &events
    ) {
        IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
        auto allColliderNodes = IREntity::queryArchetypeNodesSimple(
            IREntity::getArchetype<
                C_WorldTransform,
                C_ColliderIso3DAABB,
                C_CollisionLayer,
                C_ContactEvent>()
        );
        const IREntity::ComponentId velocityType = IREntity::getComponentType<C_Velocity3D>();
        const bool selfHasVelocity = selfArchetype.contains(velocityType);
        std::uint64_t colliderRows = 0;
        for (const auto *otherNode : allColliderNodes) {
            colliderRows += static_cast<std::uint64_t>(otherNode->length_);
        }
        rows_ += entities.size();
        pairs_ += entities.size() * (colliderRows - 1u);

        for (int i = 0; i < static_cast<int>(entities.size()); ++i) {
            IR_PROFILE_BLOCK("CollisionBlockScan", IR_PROFILER_COLOR_UPDATE);
            const IREntity::EntityId selfEntity = entities[i];
            const C_WorldTransform &selfTransform = transforms[i];
            const C_ColliderIso3DAABB &selfCollider = colliders[i];
            const C_CollisionLayer &selfLayer = layers[i];
            const vec3 selfDisplacement =
                detail::sweepDisplacement(selfTransform, events[i], selfHasVelocity);

            vec3 selfMin(0.0f);
            vec3 selfMax(0.0f);
            vec3 otherMin(0.0f);
            vec3 otherMax(0.0f);
            for (auto *otherNode : allColliderNodes) {
                auto &otherEntities = otherNode->entities_;
                auto &otherTransforms = IREntity::getComponentData<C_WorldTransform>(otherNode);
                auto &otherColliders = IREntity::getComponentData<C_ColliderIso3DAABB>(otherNode);
                auto &otherLayers = IREntity::getComponentData<C_CollisionLayer>(otherNode);
                auto &otherEvents = IREntity::getComponentData<C_ContactEvent>(otherNode);
                const bool otherHasVelocity = otherNode->type_.contains(velocityType);
                const bool otherSleeping = sleepingType_ != IREntity::kNullComponent &&
                                           otherNode->type_.contains(sleepingType_);

                for (int j = 0; j < otherNode->length_; ++j) {
                    // A sleeper never owns the lower-id half of the pair,
                    // so its awake counterpart must process it regardless
                    // of id ordering.
                    if (!otherSleeping && otherEntities[j] <= selfEntity) {
                        continue;
                    }
                    const C_CollisionLayer &otherLayer = otherLayers[j];
                    if (!selfLayer.canCollideWith(otherLayer) ||
                        !otherLayer.canCollideWith(selfLayer)) {
                        continue;
                    }

                    const C_WorldTransform &otherTransform = otherTransforms[j];
                    const C_ColliderIso3DAABB &otherCollider = otherColliders[j];
                    const vec3 motion =
                        selfDisplacement -
                        detail::sweepDisplacement(otherTransform, otherEvents[j], otherHasVelocity);
                    if (!detail::broadPhaseIsoDepthSwept(
                            selfTransform,
                            selfCollider,
                            otherTransform,
                            otherCollider,
                            motion
                        )) {
                        continue;
                    }
                    SweptAabbHit hit = detail::narrowPhaseAabbSweptHit(
                        selfTransform,
                        selfCollider,
                        otherTransform,
                        otherCollider,
                        motion,
                        selfMin,
                        selfMax,
                        otherMin,
                        otherMax
                    );
                    if (!hit.hit_) {
                        hit = sweptAabbHit(otherMin, otherMax, selfMin, selfMax, -motion);
                        hit.sign_ = -hit.sign_;
                    }
                    if (!hit.hit_) {
                        continue;
                    }
                    if (otherSleeping) {
                        const IRPrefab::Spatial::ColliderBox startBox{
                            selfMin - motion,
                            selfMax - motion
                        };
                        const IRPrefab::Spatial::ColliderBox targetBox{otherMin, otherMax};
                        if (IRPrefab::ColliderIndex::detail::boxesOpenOverlap(
                                startBox,
                                targetBox
                            ) ||
                            hit.axis_ != kSweptAabbNoAxis) {
                            IRPrefab::Collision::wake(otherEntities[j]);
                        }
                    }
                    buffer_->records_.push_back(
                        ContactRecord{
                            otherEntities[j],
                            selfEntity,
                            hit.fraction_ - 1.0f,
                            hit.axis_,
                            -hit.sign_,
                            otherLayer.layer_,
                            selfLayer.layer_
                        }
                    );
                    buffer_->records_.push_back(
                        ContactRecord{
                            selfEntity,
                            otherEntities[j],
                            hit.fraction_ - 1.0f,
                            hit.axis_,
                            hit.sign_,
                            selfLayer.layer_,
                            otherLayer.layer_
                        }
                    );
                }
            }
        }
    }

    void endTick() {
        auto &records = buffer_->records_;
        std::sort(
            records.begin(),
            records.end(),
            [](const ContactRecord &a, const ContactRecord &b) {
                if (a.self_ != b.self_) {
                    return a.self_ < b.self_;
                }
                if (a.other_ != b.other_) {
                    return a.other_ < b.other_;
                }
                if (a.time_ != b.time_) {
                    return a.time_ < b.time_;
                }
                const bool aHasFace = a.axis_ != kSweptAabbNoAxis;
                const bool bHasFace = b.axis_ != kSweptAabbNoAxis;
                if (aHasFace != bHasFace) {
                    return aHasFace;
                }
                if (a.axis_ != b.axis_) {
                    return a.axis_ < b.axis_;
                }
                return a.sign_ < b.sign_;
            }
        );
        records.erase(
            std::unique(
                records.begin(),
                records.end(),
                [](const ContactRecord &a, const ContactRecord &b) {
                    return a.self_ == b.self_ && a.other_ == b.other_;
                }
            ),
            records.end()
        );
        std::sort(
            records.begin(),
            records.end(),
            [](const ContactRecord &a, const ContactRecord &b) {
                if (a.self_ != b.self_) {
                    return a.self_ < b.self_;
                }
                if (a.time_ != b.time_) {
                    return a.time_ < b.time_;
                }
                return a.other_ < b.other_;
            }
        );

        for (std::size_t first = 0; first < records.size();) {
            std::size_t end = first + 1;
            while (end < records.size() && records[end].self_ == records[first].self_) {
                ++end;
            }
            C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(records[first].self_);
            detail::markContact(
                event,
                records[first].other_,
                detail::contactNormal(records[first].axis_, records[first].sign_)
            );
            event.first_ = first;
            event.count_ = end - first;
            event.tick_ = buffer_->tick_;
            event.time_ = records[first].time_;
            first = end;
            ++rows_;
        }

        auto colliderNodes = IREntity::queryArchetypeNodesSimple(
            IREntity::getArchetype<
                C_WorldTransform,
                C_ColliderIso3DAABB,
                C_CollisionLayer,
                C_ContactEvent>()
        );
        for (auto *node : colliderNodes) {
            auto &transforms = IREntity::getComponentData<C_WorldTransform>(node);
            auto &events = IREntity::getComponentData<C_ContactEvent>(node);
            rows_ += static_cast<std::uint64_t>(node->length_);
            for (int i = 0; i < node->length_; ++i) {
                events[i].previousTranslation_ = transforms[i].translation_;
                events[i].hasPreviousTranslation_ = true;
            }
        }
    }

    static SystemId create() {
        IREntity::singletonEntity<C_ContactBuffer>();
        return registerSystem<
            COLLISION_NOTE_PLATFORM,
            const C_WorldTransform,
            C_ColliderIso3DAABB,
            C_CollisionLayer,
            C_ContactEvent,
            Exclude<C_Sleeping>>("CollisionNotePlatform");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_COLLISION_NOTE_PLATFORM_H */
