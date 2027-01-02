#ifndef SYSTEM_RHYTHMIC_LAUNCH_H
#define SYSTEM_RHYTHMIC_LAUNCH_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_entity.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_rhythmic_launch.hpp>
#include <irreden/update/components/component_spring_platform.hpp>

#include <unordered_map>
#include <utility>
#include <vector>

using namespace IRComponents;
using namespace IRMath;

namespace IRSystem {

template <> struct System<RHYTHMIC_LAUNCH> {
    struct PlatformSnapshot {
        vec3 position_;
        vec3 velocity_;
    };

    // Platform reads made during this pipeline execution, keyed by platform
    // entity. Emptied in beginTick: a platform moves between executions.
    std::unordered_map<IREntity::EntityId, PlatformSnapshot> platformCache_;

    // Only snapshots carry state. Spare node handles are move-only scratch.
    System() = default;
    System(const System &other)
        : platformCache_(other.platformCache_) {}
    System &operator=(const System &other) {
        if (this != &other) {
            platformCache_ = other.platformCache_;
            m_spares.clear();
        }
        return *this;
    }
    System(System &&) = default;
    System &operator=(System &&) = default;

    void beginTick() {
        while (!platformCache_.empty()) {
            m_spares.push_back(platformCache_.extract(platformCache_.begin()));
        }

        // A landing and the grounded snap use the same platform, so even
        // simultaneous landings need at most one node per launch body.
        auto &manager = IREntity::getEntityManager();
        const auto type = manager.findComponentType<C_RhythmicLaunch>();
        if (type == IREntity::kNullComponent) {
            return;
        }
        std::size_t bodies = 0;
        for (const auto &node : manager.getArchetypeNodes()) {
            if (node->length_ > 0 && node->components_.contains(type)) {
                bodies += node->length_;
            }
        }
        if (bodies <= m_spares.size()) {
            return;
        }
        m_spares.reserve(bodies);
        platformCache_.reserve(bodies);
        while (m_spares.size() < bodies) {
            platformCache_.try_emplace(IREntity::kNullEntity);
            m_spares.push_back(platformCache_.extract(platformCache_.begin()));
        }
    }

    void tick(
        C_LocalTransform &localXform,
        C_Velocity3D &velocity,
        const C_ContactEvent &contact,
        C_RhythmicLaunch &launch
    ) {
        const float dt = IRTime::deltaTime(IRTime::UPDATE);

        // Platform position is the platform entity's resolved
        // world translation (C_WorldTransform, composed by
        // PROPAGATE_TRANSFORM). Velocity stays on C_Velocity3D —
        // not a position component.
        auto fetchPlatform = [this](IREntity::EntityId id) -> PlatformSnapshot {
            auto it = platformCache_.find(id);
            if (it != platformCache_.end()) {
                return it->second;
            }
            PlatformSnapshot snap{vec3(0.0f), vec3(0.0f)};
            if (!IREntity::entityExists(id)) {
                return snap;
            }
            auto worldOpt = IREntity::getComponentOptional<C_WorldTransform>(id);
            if (worldOpt.has_value()) {
                snap.position_ = worldOpt.value()->translation_;
            }
            auto velOpt = IREntity::getComponentOptional<C_Velocity3D>(id);
            if (velOpt.has_value()) {
                snap.velocity_ = velOpt.value()->velocity_;
            }
            if (!m_spares.empty()) {
                auto &node = m_spares.back();
                node.key() = id;
                node.mapped() = snap;
                platformCache_.insert(std::move(node));
                m_spares.pop_back();
            }
            return snap;
        };

        if (launch.frozen_) {
            localXform.translation_ = launch.frozenPos_;
            velocity.velocity_ = vec3(0.0f);
            return;
        }

        if (launch.atMaxLaunches()) {
            if (launch.freezeAtApexWhenDone_ && !launch.grounded_ && velocity.velocity_.z >= 0.0f) {
                launch.frozen_ = true;
                launch.frozenPos_ = localXform.translation_;
                velocity.velocity_ = vec3(0.0f);
                return;
            }
            // Fall through: always run landing/grounded snap so block stays on platform
            // (skipping return when grounded was preventing grounded snap from running)
        }

        launch.elapsedSeconds_ += dt;

        // ── Landing ──
        if (contact.entered_ && !launch.grounded_) {
            launch.grounded_ = true;
            launch.lastPlatformEntity_ = contact.otherEntity_;
            PlatformSnapshot plat = fetchPlatform(contact.otherEntity_);
            localXform.translation_.z = plat.position_.z - launch.restOffsetZ_;
            velocity.velocity_ = plat.velocity_;
        }

        // ── Grounded snap ──
        // A grounded block rides the platform it touches: one built
        // grounded on its platform (no landing to name it) adopts it
        // here, so gravity never carries it through.
        if (launch.grounded_) {
            if (contact.touching_ && contact.otherEntity_ != IREntity::kNullEntity) {
                launch.lastPlatformEntity_ = contact.otherEntity_;
            }
            if (launch.lastPlatformEntity_ != IREntity::kNullEntity) {
                if (velocity.velocity_.z > 0.0f) {
                    velocity.velocity_.z = 0.0f;
                }
                PlatformSnapshot plat = fetchPlatform(launch.lastPlatformEntity_);
                localXform.translation_.z = plat.position_.z - launch.restOffsetZ_;
                velocity.velocity_ = plat.velocity_;
            }
        }

        // ── Launch check ──
        if (launch.grounded_ && launch.elapsedSeconds_ >= launch.periodSeconds_ &&
            !launch.atMaxLaunches()) {
            if (launch.lastPlatformEntity_ != IREntity::kNullEntity) {
                auto springOpt =
                    IREntity::getComponentOptional<C_SpringPlatform>(launch.lastPlatformEntity_);
                if (springOpt.has_value()) {
                    springOpt.value()->launchRequested_ = true;
                }
            }

            velocity.velocity_ = launch.impulseVelocity_;
            launch.grounded_ = false;
            launch.lastPlatformEntity_ = IREntity::kNullEntity;
            launch.launchCount_++;
            if (launch.elapsedSeconds_ >= launch.periodSeconds_) {
                launch.elapsedSeconds_ -= launch.periodSeconds_;
            }
        }
    }

    static SystemId create() {
        return registerSystem<
            RHYTHMIC_LAUNCH,
            C_LocalTransform,
            C_Velocity3D,
            C_ContactEvent,
            C_RhythmicLaunch>("RhythmicLaunch");
    }

  private:
    std::vector<decltype(platformCache_)::node_type> m_spares;
};

} // namespace IRSystem

#endif /* SYSTEM_RHYTHMIC_LAUNCH_H */
