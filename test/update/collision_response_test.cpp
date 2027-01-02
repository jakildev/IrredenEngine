#include "common/allocation_counter.hpp"
#include "common/scoped_temp_dir.hpp"

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>
#include <irreden/world/world_snapshot.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/common/components/component_modifiers.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_gravity_3d.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_acceleration.hpp>
#include <irreden/update/systems/system_build_collider_index.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>
#include <irreden/render/components/component_gizmo_handle.hpp>
#include <irreden/render/systems/system_gizmo_screen_space_size.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <list>
#include <limits>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

// COLLISION_RESPONSE end to end behind ACCELERATION_3D, VELOCITY_3D and
// PROPAGATE_TRANSFORM, with gravity 60 blocks/s^2 (+z is down). Expected
// flush positions are computed in the system's own operation order (solid
// face minus the body's centerOffset + halfExtents), so exact comparisons
// hold on non-dyadic geometry. The tolerance controls run the same fixture
// with contactTolUlps_ = 0, which must fail.

namespace {

using IRComponents::C_Acceleration3D;
using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_CollisionLayer;
using IRComponents::C_CollisionResponse;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_Velocity3D;
using IRComponents::C_WorldTransform;
using IREntity::EntityId;
using IRMath::vec3;

constexpr std::uint32_t kBoxLayer = IRComponents::COLLISION_LAYER_DEFAULT;
constexpr std::uint32_t kBodyLayer = IRComponents::COLLISION_LAYER_PARTICLE;
constexpr float kGravity = 60.0f;

struct BodySpec {
    vec3 position_ = vec3(0.0f);
    vec3 velocity_ = vec3(0.0f);
    vec3 halfExtents_ = vec3(0.5f);
    vec3 centerOffset_ = vec3(0.0f);
    std::uint32_t mask_ = kBoxLayer;
    bool solid_ = true;
    C_CollisionResponse response_{};
    bool responds_ = true;
};

struct C_SleepRoundProbe {};

struct C_WakeAfterColliderBuild {
    EntityId body_ = IREntity::kNullEntity;
    bool armed_ = false;
};

struct C_LateSleepExclude {};

enum class SleepRebuildTrigger {
    GRAVITY,
    GLOBAL_MODIFIER,
    EXPLICIT_WAKE,
};

class CollisionResponseTest : public testing::Test {
  protected:
    using ResponseFactory = IRSystem::SystemId (*)();
    explicit CollisionResponseTest(
        bool registerBuildSystem = false,
        ResponseFactory createResponse = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>
    )
        : m_time_manager{}
        , m_entity_manager{}
        , m_system_manager{}
        , m_response{createResponse()} {
        std::list<IRSystem::SystemId> pipeline{
            IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
            IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()
        };
        if (registerBuildSystem) {
            pipeline.push_back(IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>());
        }
        pipeline.push_back(m_response);
        m_system_manager.registerPipeline(IRTime::Events::UPDATE, std::move(pipeline));
        m_dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    }

    void tick() {
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    void setTolUlps(float tolUlps) {
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response)
            ->contactTolUlps_ = tolUlps;
    }

    void setDirectSolidLimit(std::size_t limit) {
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response)
            ->directSolidLimit_ = limit;
    }

    const IRSystem::System<IRSystem::COLLISION_RESPONSE> &responseSystem() const {
        return *IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
            m_response
        );
    }

    std::size_t deferredSleepResultCount() const {
        std::size_t count = 0;
        for (const auto &results : responseSystem().sleepResultsByWorker_) {
            count += results.size();
        }
        return count;
    }

    static EntityId makeBox(vec3 translation, vec3 halfExtents, vec3 centerOffset = vec3(0.0f)) {
        return IREntity::createEntity(
            C_LocalTransform{translation},
            C_ColliderIso3DAABB{halfExtents, centerOffset},
            C_CollisionLayer{kBoxLayer, 0u, true}
        );
    }

    static EntityId makeBody(const BodySpec &spec) {
        if (!spec.responds_) {
            return IREntity::createEntity(
                C_LocalTransform{spec.position_},
                C_Velocity3D{spec.velocity_},
                C_Acceleration3D{0.0f, 0.0f, kGravity},
                C_ColliderIso3DAABB{spec.halfExtents_, spec.centerOffset_},
                C_CollisionLayer{kBodyLayer, spec.mask_, spec.solid_}
            );
        }
        return IREntity::createEntity(
            C_LocalTransform{spec.position_},
            C_Velocity3D{spec.velocity_},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{spec.halfExtents_, spec.centerOffset_},
            C_CollisionLayer{kBodyLayer, spec.mask_, spec.solid_},
            spec.response_
        );
    }

    // The top face (min z, up is -z) of a box, as the system's snapshot
    // builds it.
    static float boxTop(vec3 translation, vec3 halfExtents, vec3 centerOffset = vec3(0.0f)) {
        return ((translation + centerOffset) - halfExtents).z;
    }

    static float boxBottom(vec3 translation, vec3 halfExtents, vec3 centerOffset = vec3(0.0f)) {
        return ((translation + centerOffset) + halfExtents).z;
    }

    // The body translation z that puts its bottom on `top`.
    static float flushZ(float top, const BodySpec &spec) {
        return top - (spec.centerOffset_ + spec.halfExtents_).z;
    }

    static float topOf(const BodySpec &spec, EntityId body) {
        return z(body) + spec.centerOffset_.z - spec.halfExtents_.z;
    }

    static vec3 translation(EntityId entity) {
        return IREntity::getComponent<C_WorldTransform>(entity).translation_;
    }
    static float z(EntityId entity) {
        return translation(entity).z;
    }
    static vec3 velocity(EntityId entity) {
        return IREntity::getComponent<C_Velocity3D>(entity).velocity_;
    }
    static bool resting(EntityId entity) {
        return IREntity::getComponent<C_CollisionResponse>(entity).resting_;
    }

    float tolAt(
        vec3 bodyPosition, const BodySpec &spec, vec3 boxTranslation, vec3 boxHalf, vec3 boxOffset
    ) const {
        const float bodyMagnitude = IRSystem::detail::maxAbsComponent(bodyPosition) +
                                    IRSystem::detail::maxAbsComponent(spec.centerOffset_) +
                                    IRSystem::detail::maxAbsComponent(spec.halfExtents_);
        const float solidMagnitude = IRSystem::detail::maxAbsComponent(boxTranslation) +
                                     IRSystem::detail::maxAbsComponent(boxOffset) +
                                     IRSystem::detail::maxAbsComponent(boxHalf);
        return IRSystem::detail::collisionContactTolerance(
            IRMath::max(bodyMagnitude, solidMagnitude),
            IRSystem::kCollisionContactTolUlps
        );
    }

    // Drops `body` from its bottom 8 above the support whose flush
    // translation z is `flush`, with restitution 0.5.
    void expectBounceToRest(EntityId body, float flush) {
        const float gStep = kGravity * m_dt;
        int impacts = 0;
        float apexZ = 0.0f;
        std::vector<float> apexHeights{8.0f};
        bool rising = false;
        int tickIndex = 0;
        for (; tickIndex < 600; ++tickIndex) {
            const float before = velocity(body).z;
            tick();
            const float after = velocity(body).z;
            if (resting(body)) {
                break;
            }
            if (after < 0.0f && before + gStep > 0.0f) {
                ++impacts;
                EXPECT_NEAR(after, -0.5f * (before + gStep), 1e-4f) << "impact " << impacts;
                EXPECT_EQ(z(body), flush) << "impact " << impacts;
                if (rising) {
                    apexHeights.push_back(flush - apexZ);
                }
                rising = true;
                apexZ = z(body);
            } else if (rising) {
                apexZ = IRMath::min(apexZ, z(body));
            }
        }
        ASSERT_LT(tickIndex, 600) << "never came to rest";
        if (rising) {
            apexHeights.push_back(flush - apexZ);
        }
        EXPECT_GE(impacts, 3);
        ASSERT_GE(apexHeights.size(), 3u);
        for (std::size_t i = 1; i <= 2; ++i) {
            const float ratio = apexHeights[i] / apexHeights[i - 1];
            EXPECT_GE(ratio, 0.18f) << "apex " << i;
            EXPECT_LE(ratio, 0.30f) << "apex " << i;
        }

        const vec3 rested = translation(body);
        EXPECT_EQ(rested.z, flush);
        for (int i = 0; i < 30; ++i) {
            if (i > 0) {
                tick();
            }
            EXPECT_TRUE(resting(body)) << "tick " << i;
            EXPECT_EQ(velocity(body), vec3(0.0f)) << "tick " << i;
            EXPECT_EQ(translation(body), rested) << "tick " << i;
        }
    }

    // A body resting on its support sliding at 16 blocks/s, friction 0.25.
    void expectSlideDecaysThenStops(EntityId body) {
        float expected = 16.0f;
        for (int k = 1; k <= 7; ++k) {
            tick();
            expected *= 0.75f;
            EXPECT_NEAR(velocity(body).x, expected, expected * 1e-4f) << "tick " << k;
        }
        tick();
        const float stoppedX = translation(body).x;
        for (int k = 8; k < 38; ++k) {
            EXPECT_EQ(velocity(body).x, 0.0f) << "tick " << k;
            EXPECT_EQ(translation(body).x, stoppedX) << "tick " << k;
            tick();
        }
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRSystem::SystemId m_response;
    float m_dt = 0.0f;
};

// ---- Bounce ------------------------------------------------------------------

TEST_F(CollisionResponseTest, BounceHalvesEachImpactThenRests) {
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(5.0f, 5.0f, 0.5f);
    makeBox(boxAt, boxHalf);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.5f, 0.0f, true};
    const float flush = flushZ(boxTop(boxAt, boxHalf), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush - 8.0f);
    const EntityId body = makeBody(spec);
    expectBounceToRest(body, flush);
}

TEST_F(CollisionResponseTest, FloorPlaneBounceHalvesEachImpactThenRests) {
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.5f, 0.0f, true, 0.5f};
    const float flush = flushZ(0.5f, spec);
    spec.position_ = vec3(0.0f, 0.0f, flush - 8.0f);
    const EntityId body = makeBody(spec);
    expectBounceToRest(body, flush);
}

// ---- Slide -------------------------------------------------------------------

TEST_F(CollisionResponseTest, FrictionDecaysASlideThenStopsIt) {
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(50.0f, 5.0f, 0.5f);
    makeBox(boxAt, boxHalf);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.25f, true};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(boxAt, boxHalf), spec));
    spec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    expectSlideDecaysThenStops(makeBody(spec));
}

TEST_F(CollisionResponseTest, FloorPlaneFrictionDecaysASlideThenStopsIt) {
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.25f, true, 0.5f};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(0.5f, spec));
    spec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    expectSlideDecaysThenStops(makeBody(spec));
}

TEST_F(CollisionResponseTest, FrictionlessSlideKeepsItsSpeed) {
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(50.0f, 5.0f, 0.5f);
    makeBox(boxAt, boxHalf);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const float flush = flushZ(boxTop(boxAt, boxHalf), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush);
    spec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    const EntityId body = makeBody(spec);
    for (int k = 0; k < 60; ++k) {
        tick();
        EXPECT_EQ(velocity(body).x, 16.0f) << "tick " << k;
        EXPECT_EQ(z(body), flush) << "tick " << k;
    }
}

// ---- One-sided layers -------------------------------------------------------

class CollisionResponseLayerTest : public CollisionResponseTest {
  protected:
    const vec3 m_box_at{0.0f, 0.0f, 1.0f};
    const vec3 m_box_half{5.0f, 5.0f, 0.5f};

    EntityId dropOntoBox(std::uint32_t mask, bool solid) {
        makeBox(m_box_at, m_box_half);
        BodySpec spec;
        spec.mask_ = mask;
        spec.solid_ = solid;
        spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(m_box_at, m_box_half), spec) - 2.0f);
        return makeBody(spec);
    }
};

TEST_F(CollisionResponseLayerTest, BodyMaskIncludingTheBoxLayerLands) {
    const EntityId body = dropOntoBox(kBoxLayer, true);
    for (int k = 0; k < 120; ++k) {
        tick();
    }
    EXPECT_TRUE(resting(body));
    EXPECT_EQ(z(body), boxTop(m_box_at, m_box_half) - 0.5f);
}

TEST_F(CollisionResponseLayerTest, BodyMaskWithoutTheBoxLayerFallsThrough) {
    BodySpec spec;
    const EntityId body = dropOntoBox(0u, true);
    for (int k = 0; k < 120; ++k) {
        tick();
    }
    EXPECT_GT(topOf(spec, body), boxBottom(m_box_at, m_box_half));
}

TEST_F(CollisionResponseLayerTest, NonSolidBodyFallsThrough) {
    BodySpec spec;
    const EntityId body = dropOntoBox(kBoxLayer, false);
    for (int k = 0; k < 120; ++k) {
        tick();
    }
    EXPECT_GT(topOf(spec, body), boxBottom(m_box_at, m_box_half));
}

// ---- Seams -------------------------------------------------------------------

TEST_F(CollisionResponseTest, SlideCrossesAFlushSeam) {
    const vec3 boxHalfA(2.0f, 2.0f, 0.5f);
    const vec3 boxHalfB(4.0f, 2.0f, 0.5f);
    makeBox(vec3(0.0f, 0.0f, 1.0f), boxHalfA);
    makeBox(vec3(6.0f, 0.0f, 1.0f), boxHalfB);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const float flush = flushZ(boxTop(vec3(0.0f, 0.0f, 1.0f), boxHalfA), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush);
    spec.velocity_ = vec3(6.0f, 0.0f, 0.0f);
    const EntityId body = makeBody(spec);
    for (int k = 0; k < 60; ++k) {
        tick();
        EXPECT_EQ(velocity(body).x, 6.0f) << "tick " << k;
        EXPECT_EQ(z(body), flush) << "tick " << k;
    }
    EXPECT_GT(translation(body).x - 0.5f, 2.0f);
}

// 64 seams on non-dyadic geometry. Box B's top is half a tolerance higher
// than A's, so a slider resting on A lies inside B on z by less than the
// rounding allowance: B must not read as a wall.
class CollisionResponseSeamTest : public CollisionResponseTest {
  protected:
    struct SeamOutcome {
        // Kept 6 blocks/s on every tick and crossed the seam.
        int crossed_ = 0;
        // Ended at rest in x, flush against box B's -x face.
        int stoppedAtSeam_ = 0;
    };

    SeamOutcome slideOverSeams() {
        SeamOutcome outcome;
        for (int i = 0; i < 64; ++i) {
            m_entity_manager.destroyAllEntities();
            const float topA = 8.3f + 0.0371f * static_cast<float>(i);
            const vec3 boxHalfA(2.0f, 2.0f, 0.3f);
            const vec3 boxHalfB(4.0f, 2.0f, 0.3f);
            const vec3 boxA(0.0f, 0.0f, topA + 0.3f);
            const float builtTopA = boxTop(boxA, boxHalfA);

            BodySpec spec;
            spec.halfExtents_ = vec3(0.3f);
            spec.centerOffset_ = vec3(0.0f, 0.0f, 0.07f);
            spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
            spec.velocity_ = vec3(6.0f, 0.0f, 0.0f);
            spec.position_ = vec3(0.0f, 0.0f, flushZ(builtTopA, spec));

            const vec3 boxBGuess(6.0f, 0.0f, builtTopA + 0.3f);
            const float tol = tolAt(spec.position_, spec, boxBGuess, boxHalfB, vec3(0.0f));
            const vec3 boxB(6.0f, 0.0f, (builtTopA - 0.5f * tol) + 0.3f);
            EXPECT_LT(boxTop(boxB, boxHalfB), builtTopA) << "fixture " << i;
            EXPECT_GT(boxTop(boxB, boxHalfB), builtTopA - tol) << "fixture " << i;
            // The body translation x that puts its +x face on B's -x face,
            // in the system's operation order.
            const float seamStopX =
                (boxB - boxHalfB).x - (spec.centerOffset_ + spec.halfExtents_).x;

            makeBox(boxA, boxHalfA);
            makeBox(boxB, boxHalfB);
            const EntityId body = makeBody(spec);
            bool keptSpeed = true;
            for (int k = 0; k < 60; ++k) {
                tick();
                keptSpeed = keptSpeed && velocity(body).x == 6.0f;
            }
            if (keptSpeed && translation(body).x - 0.3f > 2.0f) {
                ++outcome.crossed_;
            }
            if (velocity(body).x == 0.0f && translation(body).x == seamStopX) {
                ++outcome.stoppedAtSeam_;
            }
        }
        std::printf(
            "[seam] crossed %d/64, stopped at seam %d/64\n",
            outcome.crossed_,
            outcome.stoppedAtSeam_
        );
        return outcome;
    }
};

TEST_F(CollisionResponseSeamTest, SlideCrossesSeamsBetweenTopsBuiltDifferently) {
    const SeamOutcome outcome = slideOverSeams();
    EXPECT_EQ(outcome.crossed_, 64);
    EXPECT_EQ(outcome.stoppedAtSeam_, 0);
}

TEST_F(CollisionResponseSeamTest, ExactIntervalsHitAGhostWallAtSuchSeams) {
    setTolUlps(0.0f);
    const SeamOutcome outcome = slideOverSeams();
    EXPECT_GE(outcome.stoppedAtSeam_, 1);
}

// ---- Rest on non-dyadic tops -------------------------------------------------

class CollisionResponseRestTest : public CollisionResponseTest {
  protected:
    struct Outcome {
        int stayedFlush_ = 0;
        int fellThrough_ = 0;
    };

    // Rests a body on 64 non-dyadic box tops for 600 ticks, starting
    // `insideFraction` of a tolerance inside the top.
    Outcome restOnTops(float insideFraction) {
        Outcome outcome;
        for (int i = 0; i < 64; ++i) {
            m_entity_manager.destroyAllEntities();
            const float top = 8.3f + 0.0371f * static_cast<float>(i);
            const vec3 boxHalf(2.0f, 2.0f, 0.3f);
            const vec3 boxOffset(0.0f, 0.0f, 0.13f);
            const vec3 boxAt(0.0f, 0.0f, top + 0.3f - 0.13f);
            const float builtTop = boxTop(boxAt, boxHalf, boxOffset);

            BodySpec spec;
            spec.halfExtents_ = vec3(0.3f);
            spec.centerOffset_ = vec3(0.0f, 0.0f, 0.07f);
            const float flush = flushZ(builtTop, spec);
            const float tol = tolAt(vec3(0.0f, 0.0f, flush), spec, boxAt, boxHalf, boxOffset);
            spec.position_ = vec3(0.0f, 0.0f, flush + insideFraction * tol);

            makeBox(boxAt, boxHalf, boxOffset);
            const EntityId body = makeBody(spec);
            bool flushEveryTick = true;
            for (int k = 0; k < 600; ++k) {
                tick();
                flushEveryTick = flushEveryTick && z(body) == flush && resting(body);
            }
            const double bottom = static_cast<double>(z(body)) +
                                  static_cast<double>(spec.centerOffset_.z) +
                                  static_cast<double>(spec.halfExtents_.z);
            if (flushEveryTick && IRMath::abs(bottom - static_cast<double>(builtTop)) <= tol) {
                ++outcome.stayedFlush_;
            }
            if (topOf(spec, body) > boxBottom(boxAt, boxHalf, boxOffset)) {
                ++outcome.fellThrough_;
            }
        }
        return outcome;
    }
};

TEST_F(CollisionResponseRestTest, FlushBodyStaysBitIdenticalOnNonDyadicTops) {
    const Outcome outcome = restOnTops(0.0f);
    EXPECT_EQ(outcome.stayedFlush_, 64);
    EXPECT_EQ(outcome.fellThrough_, 0);
}

TEST_F(CollisionResponseRestTest, BodyRoundedInsideItsSupportIsPulledFlush) {
    const Outcome outcome = restOnTops(0.5f);
    EXPECT_EQ(outcome.stayedFlush_, 64);
    EXPECT_EQ(outcome.fellThrough_, 0);
}

TEST_F(CollisionResponseRestTest, ExactIntervalsDropABodyRoundedInsideItsSupport) {
    setTolUlps(0.0f);
    EXPECT_GE(restOnTops(0.5f).fellThrough_, 1);
}

// ---- Indexed gathering -------------------------------------------------------

// Unit bodies that sweep two blocks along x in one update, through small solids
// and sleepers stacked at one site. `beginTick` runs outside the pipeline so a
// test can call `gatherSolids` on the slot and thread it picks.
class CollisionResponseGatherTest : public CollisionResponseTest {
  protected:
    using Response = IRSystem::System<IRSystem::COLLISION_RESPONSE>;

    static constexpr int kSiteStatics = 59;
    static constexpr int kSiteMovers = 21;
    static constexpr std::size_t kSiteSolids = kSiteStatics + kSiteMovers;
    // Where a unit body sweeping toward +x stops on the site's solids.
    static constexpr float kStopX = -0.75f;

    struct Gathered {
        std::size_t allocations_ = 0;
        std::size_t rawHits_ = 0;
        std::vector<IRSystem::detail::CollisionSolid> solids_;
    };

    struct Resolved {
        vec3 translation_ = vec3(0.0f);
        vec3 velocity_ = vec3(0.0f);
        std::vector<std::tuple<EntityId, int, int>> contacts_;

        bool operator==(const Resolved &) const = default;
    };

    Response &response() {
        return *IRSystem::getSystemParams<Response>(m_response);
    }

    static EntityId makeStaticSolid(vec3 at) {
        return IREntity::createEntity(
            C_LocalTransform{at},
            C_ColliderIso3DAABB{vec3(0.25f)},
            C_CollisionLayer{kBoxLayer, 0u, true},
            IRComponents::C_Static{}
        );
    }

    static EntityId makeClassOneSolid(vec3 at) {
        return IREntity::createEntity(
            C_LocalTransform{at},
            C_ColliderIso3DAABB{vec3(0.25f)},
            C_CollisionLayer{kBoxLayer, 0u, true},
            IRComponents::C_CadenceClass<1>{}
        );
    }

    // A body that rests on its own floor plane and meets no collider.
    static EntityId makeSleeper(vec3 at) {
        return IREntity::createEntity(
            C_LocalTransform{at},
            C_Velocity3D{vec3(0.0f)},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.25f)},
            C_CollisionLayer{kBoxLayer, 0u, true},
            C_CollisionResponse{0.0f, 0.0f, true, at.z + 0.25f}
        );
    }

    EntityId makeSweeper(vec3 site) const {
        const vec3 integrated = site + vec3(1.0f, 0.0f, 0.0f);
        return IREntity::createEntity(
            C_LocalTransform{integrated},
            C_WorldTransform{integrated, IRMath::vec4(0.0f, 0.0f, 0.0f, 1.0f), vec3(1.0f)},
            C_Velocity3D{vec3(2.0f / m_dt, 0.0f, 0.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{0.0f, 0.0f, false}
        );
    }

    static void makeSite(vec3 at) {
        for (int i = 0; i < kSiteStatics; ++i) {
            makeStaticSolid(at);
        }
        for (int i = 0; i < kSiteMovers; ++i) {
            makeClassOneSolid(at);
        }
    }

    void sleepAll(const std::vector<EntityId> &bodies) {
        const auto asleep = [&bodies] {
            return std::all_of(bodies.begin(), bodies.end(), [](EntityId body) {
                return IRPrefab::Collision::isSleeping(body);
            });
        };
        for (int update = 0; update < 40 && !asleep(); ++update) {
            tick();
        }
        ASSERT_TRUE(asleep());
    }

    // Drops every executor's gathered storage, then starts an update over the
    // colliders as they stand.
    Response &beginOnFreshSlots() {
        Response &system = response();
        for (auto &hits : system.hitsByWorker_) {
            hits = std::vector<IRPrefab::Spatial::ColliderHit>{};
        }
        for (auto &solids : system.solidsByWorker_) {
            solids = std::vector<IRSystem::detail::CollisionSolid>{};
        }
        for (auto &sleepers : system.reachableSleepersByWorker_) {
            sleepers = std::vector<EntityId>{};
        }
        for (auto &wakeIds : system.wakeIdsByWorker_) {
            wakeIds = std::vector<EntityId>{};
        }
        system.sleeperWakes_ = IRSystem::detail::SleeperWakes{};
        IREntity::singleton<IRComponents::C_ColliderIndex>().rebuildRequired_ = true;
        system.beginTick();
        return system;
    }

    static Gathered gatherInto(
        Response &system,
        EntityId body,
        std::size_t slot,
        std::vector<IRPrefab::Spatial::ColliderHit> &hits,
        std::vector<IRSystem::detail::CollisionSolid> &solids
    ) {
        const auto &world = IREntity::getComponent<C_WorldTransform>(body);
        const auto &velocity = IREntity::getComponent<C_Velocity3D>(body);
        const auto &collider = IREntity::getComponent<C_ColliderIso3DAABB>(body);
        const auto &layer = IREntity::getComponent<C_CollisionLayer>(body);
        const auto &settings = IREntity::getComponent<C_CollisionResponse>(body);
        auto &wakeMarks = system.sleeperWakes_.marksOf(slot);
        auto &wakeIds = system.wakeIdsByWorker_[slot];
        const IRTest::AllocationCounter counter;
        const auto gathered = system.gatherSolidsWaking(
            body,
            world,
            velocity,
            collider,
            layer,
            settings,
            0u,
            system.deltaTime_,
            hits,
            solids,
            [&](EntityId id) { system.sleeperWakes_.list(id, wakeMarks, wakeIds); },
            system.countsByWorker_[slot]
        );
        const std::size_t allocations = counter.allocations();
        return Gathered{allocations, hits.size(), {gathered.begin(), gathered.end()}};
    }

    static Gathered gather(Response &system, EntityId body, std::size_t slot = 0u) {
        return gatherInto(
            system,
            body,
            slot,
            system.hitsByWorker_[slot],
            system.solidsByWorker_[slot]
        );
    }

    // One body's row of the dispatch, as the system runs it.
    static void tickRow(Response &system, EntityId body) {
        system.tick(
            body,
            IREntity::getComponent<C_LocalTransform>(body),
            IREntity::getComponent<C_WorldTransform>(body),
            IREntity::getComponent<C_Velocity3D>(body),
            IREntity::getComponent<C_ColliderIso3DAABB>(body),
            IREntity::getComponent<C_CollisionLayer>(body),
            IREntity::getComponent<C_CollisionResponse>(body)
        );
    }

    // Every sleeper some executor listed, once each, by ascending id.
    static std::vector<EntityId> wokenIn(const Response &system) {
        std::set<EntityId> woken;
        for (const std::vector<EntityId> &ids : system.wakeIdsByWorker_) {
            woken.insert(ids.begin(), ids.end());
        }
        return {woken.begin(), woken.end()};
    }

    // The same query into storage of its own, filtered without the system.
    struct Reference {
        std::vector<IRSystem::detail::CollisionSolid> solids_;
        std::vector<EntityId> wakes_;
        std::size_t statics_ = 0;
        std::size_t movers_ = 0;
    };

    static Reference referenceFor(const Response &system, EntityId body) {
        using namespace IRPrefab::ColliderIndex;
        const auto &world = IREntity::getComponent<C_WorldTransform>(body);
        const auto &velocity = IREntity::getComponent<C_Velocity3D>(body);
        const auto &collider = IREntity::getComponent<C_ColliderIso3DAABB>(body);
        const auto &layer = IREntity::getComponent<C_CollisionLayer>(body);
        const auto &settings = IREntity::getComponent<C_CollisionResponse>(body);
        std::vector<IRPrefab::Spatial::ColliderHit> hits;
        IRPrefab::ColliderIndex::detail::queryColliders(
            *system.index_,
            system.gridQuery(body, world, velocity, collider, layer, settings, system.deltaTime_),
            hits,
            kSolid,
            kResponseBody
        );
        const IRPrefab::Spatial::ColliderHit unpadded{
            IRPrefab::ColliderIndex::detail::record(body, world, collider, layer, 0u),
            velocity.velocity_ * vec3(system.deltaTime_)
        };
        Reference reference;
        for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
            ++((hit.record_.flags_ & kAwake) != 0u ? reference.movers_ : reference.statics_);
            if (IRSystem::detail::wakesSleeper(unpadded, hit.record_)) {
                reference.wakes_.push_back(hit.record_.id_);
            }
            if (IRPrefab::ColliderIndex::detail::responseSolid(hit.record_.flags_)) {
                reference.solids_.push_back(IRSystem::detail::makeCollisionSolid(hit.record_));
            }
        }
        std::sort(reference.wakes_.begin(), reference.wakes_.end());
        return reference;
    }

    static std::vector<EntityId>
    idsOf(const std::vector<IRSystem::detail::CollisionSolid> &solids) {
        std::vector<EntityId> ids;
        for (const IRSystem::detail::CollisionSolid &solid : solids) {
            ids.push_back(solid.entity_);
        }
        return ids;
    }

    static Resolved resolve(
        const Response &system,
        EntityId body,
        std::span<const IRSystem::detail::CollisionSolid> solids
    ) {
        Resolved resolved;
        resolved.translation_ = translation(body);
        resolved.velocity_ = velocity(body);
        C_CollisionResponse settings = IREntity::getComponent<C_CollisionResponse>(body);
        std::vector<IRSystem::detail::CollisionCandidate> candidates;
        std::vector<IRSystem::detail::ResolvedCollisionContact> contacts;
        IRSystem::detail::resolveCollisionBody(
            resolved.translation_,
            resolved.velocity_,
            settings,
            IREntity::getComponent<C_ColliderIso3DAABB>(body),
            IREntity::getComponent<C_CollisionLayer>(body),
            solids,
            system.deltaTime_,
            system.contactTolUlps_,
            candidates,
            &contacts
        );
        for (const IRSystem::detail::ResolvedCollisionContact &contact : contacts) {
            resolved.contacts_.emplace_back(contact.solid_, contact.axis_, contact.sign_);
        }
        return resolved;
    }

    static void expectMatches(
        const Response &system, EntityId body, const Gathered &gathered, const Reference &reference
    ) {
        EXPECT_EQ(idsOf(gathered.solids_), idsOf(reference.solids_));
        EXPECT_EQ(
            resolve(system, body, gathered.solids_),
            resolve(system, body, reference.solids_)
        );
    }
};

TEST_F(CollisionResponseGatherTest, DenseSweepOnAFreshSlotAllocatesNothing) {
    makeSite(vec3(0.0f));
    const EntityId sleeper = makeSleeper(vec3(0.0f));
    // Clear of the sweep's side by less than the query's padding.
    const EntityId beside = makeSleeper(vec3(0.0f, 0.750002f, 0.0f));
    sleepAll({sleeper, beside});
    const EntityId body = makeSweeper(vec3(0.0f));

    Response &system = beginOnFreshSlots();
    const Reference reference = referenceFor(system, body);
    ASSERT_FALSE(system.useDirectSolids_);
    ASSERT_EQ(reference.solids_.size(), kSiteSolids);
    ASSERT_EQ(reference.statics_, static_cast<std::size_t>(kSiteStatics) + 2u);
    ASSERT_EQ(reference.movers_, static_cast<std::size_t>(kSiteMovers));
    ASSERT_EQ(reference.wakes_, std::vector<EntityId>{sleeper});

    const Gathered gathered = gather(system, body);
    EXPECT_EQ(gathered.allocations_, 0u);
    EXPECT_EQ(gathered.rawHits_, kSiteSolids + 2u);
    EXPECT_EQ(system.sleeperWakes_.sleeperCount(), 2u);
    EXPECT_EQ(wokenIn(system), reference.wakes_);
    expectMatches(system, body, gathered, reference);

    const Resolved resolved = resolve(system, body, gathered.solids_);
    EXPECT_EQ(resolved.translation_.x, kStopX);
    EXPECT_EQ(resolved.velocity_, vec3(0.0f));
    EXPECT_EQ(resolved.contacts_.size(), kSiteSolids);

    // The same call into storage of the fixed allowance alone has to grow it.
    std::vector<IRPrefab::Spatial::ColliderHit> smallHits;
    std::vector<IRSystem::detail::CollisionSolid> smallSolids;
    smallHits.reserve(64u);
    smallSolids.reserve(64u);
    EXPECT_EQ(gatherInto(system, body, 0u, smallHits, smallSolids).allocations_, 2u);
}

TEST_F(CollisionResponseGatherTest, MixedQueryKeepsOnlySolidsAndAllocatesNothing) {
    makeSite(vec3(0.0f));
    // Awake response bodies come back from the query beside an awake solid.
    for (int i = 0; i < 70; ++i) {
        makeSleeper(vec3(0.0f, 0.0f, -0.25f));
    }
    makeBox(vec3(0.0f), vec3(0.25f));
    tick();
    const EntityId body = makeSweeper(vec3(0.0f));

    Response &system = beginOnFreshSlots();
    const Reference reference = referenceFor(system, body);
    ASSERT_EQ(reference.solids_.size(), kSiteSolids + 1u);
    ASSERT_TRUE(reference.wakes_.empty());

    const Gathered gathered = gather(system, body);
    EXPECT_EQ(gathered.allocations_, 0u);
    EXPECT_EQ(gathered.rawHits_, kSiteSolids + 1u + 70u);
    EXPECT_EQ(system.sleeperWakes_.sleeperCount(), 0u);
    expectMatches(system, body, gathered, reference);
}

TEST_F(CollisionResponseGatherTest, DenseSiteAfterASparseUpdateNeedsNoWarmUp) {
    makeStaticSolid(vec3(40.0f, 0.0f, 0.0f));
    setDirectSolidLimit(0u);
    tick();
    EXPECT_LE(responseSystem().hitsByWorker_.front().capacity(), 64u);

    makeSite(vec3(0.0f));
    const EntityId body = makeSweeper(vec3(0.0f));
    IREntity::singleton<IRComponents::C_ColliderIndex>().rebuildRequired_ = true;
    Response &system = response();
    system.beginTick();

    const Gathered gathered = gather(system, body);
    EXPECT_EQ(gathered.allocations_, 0u);
    EXPECT_EQ(gathered.solids_.size(), kSiteSolids);
}

TEST_F(CollisionResponseGatherTest, ManyWakesOfOneSleeperHoldOneTarget) {
    makeSite(vec3(0.0f));
    const EntityId sleeper = makeSleeper(vec3(0.0f));
    sleepAll({sleeper});
    std::vector<EntityId> bodies;
    for (int i = 0; i < 1000; ++i) {
        bodies.push_back(makeSweeper(vec3(0.0f)));
    }

    Response &system = beginOnFreshSlots();
    std::size_t allocations = 0;
    for (EntityId body : bodies) {
        allocations += gather(system, body).allocations_;
    }
    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(system.sleeperWakes_.sleeperCount(), 1u);
    EXPECT_EQ(system.wakeIdsByWorker_.front(), std::vector<EntityId>{sleeper});
    EXPECT_EQ(system.wakeIdsByWorker_.front().capacity(), 1u);
    EXPECT_EQ(system.sleeperWakes_.marksOf(0u).capacity(), 1u);
    EXPECT_LE(system.reachableSleepersByWorker_.front().capacity(), 32u);
}

TEST_F(CollisionResponseGatherTest, DistantPopulationAddsNothingToAnExecutor) {
    struct Capacities {
        std::size_t hits_ = 0;
        std::size_t solids_ = 0;
        std::size_t reachable_ = 0;
        std::size_t wakes_ = 0;
        std::size_t marks_ = 0;
        std::size_t sleepers_ = 0;

        bool operator==(const Capacities &) const = default;
    };
    const auto capacitiesBeside = [this](int distantSolids, int distantSleepers) {
        m_entity_manager.destroyAllEntities();
        makeSite(vec3(0.0f));
        std::vector<EntityId> sleepers{makeSleeper(vec3(0.0f))};
        for (int i = 0; i < distantSolids; ++i) {
            makeStaticSolid(vec3(100.0f + static_cast<float>(i % 50), 100.0f + i / 50, 0.0f));
        }
        for (int i = 0; i < distantSleepers; ++i) {
            sleepers.push_back(makeSleeper(vec3(-100.0f - static_cast<float>(i), 0.0f, 0.0f)));
        }
        sleepAll(sleepers);
        const EntityId body = makeSweeper(vec3(0.0f));
        Response &system = beginOnFreshSlots();
        EXPECT_EQ(system.solidCount(), kSiteSolids + static_cast<std::size_t>(distantSolids));
        EXPECT_EQ(gather(system, body).allocations_, 0u);
        return Capacities{
            system.hitsByWorker_.front().capacity(),
            system.solidsByWorker_.front().capacity(),
            system.reachableSleepersByWorker_.front().capacity(),
            system.wakeIdsByWorker_.front().capacity(),
            system.sleeperWakes_.marksOf(0u).capacity(),
            system.sleeperWakes_.sleeperCount()
        };
    };

    const Capacities near = capacitiesBeside(200, 20);
    const Capacities crowded = capacitiesBeside(2000, 200);
    EXPECT_EQ(near, crowded);
    EXPECT_LE(near.hits_, 2u * (kSiteSolids + 1u));
    EXPECT_LE(near.solids_, 2u * (kSiteSolids + 1u));
    EXPECT_EQ(near.sleepers_, 1u);
    EXPECT_EQ(near.wakes_, 1u);
    EXPECT_EQ(near.marks_, 1u);
    RecordProperty("hitsCapacity", static_cast<int>(near.hits_));
    RecordProperty("solidsCapacity", static_cast<int>(near.solids_));
    RecordProperty("reachableCapacity", static_cast<int>(near.reachable_));
    RecordProperty("wakesCapacity", static_cast<int>(near.wakes_));
    RecordProperty("marksCapacity", static_cast<int>(near.marks_));
}

TEST(CollisionResponseSleeperWakesTest, ListsAnAdmittedSleeperOnce) {
    IRSystem::detail::SleeperWakes wakes;
    std::vector<EntityId> first;
    std::vector<EntityId> second;
    wakes.reset(2u);
    wakes.admit(std::array<EntityId, 3>{9u, 4u, 9u});
    wakes.list(9u, wakes.marksOf(0u), first);
    wakes.list(9u, wakes.marksOf(1u), second);
    // A later dispatch's sleepers join without clearing the earlier marks.
    wakes.admit(std::array<EntityId, 2>{4u, 2u});
    EXPECT_EQ(wakes.sleeperCount(), 3u);
    for (EntityId id : {9u, 2u, 9u, 2u}) {
        wakes.list(id, wakes.marksOf(1u), second);
    }
    EXPECT_EQ(first, std::vector<EntityId>{9u});
    EXPECT_EQ(second, (std::vector<EntityId>{9u, 2u}));

    // One never admitted has no mark.
    wakes.list(5u, wakes.marksOf(1u), second);
    wakes.list(5u, wakes.marksOf(1u), second);
    EXPECT_EQ(second, (std::vector<EntityId>{9u, 2u, 5u, 5u}));

    wakes.reset(2u);
    EXPECT_EQ(wakes.sleeperCount(), 0u);
    wakes.admit(std::array<EntityId, 1>{9u});
    first.clear();
    wakes.list(9u, wakes.marksOf(0u), first);
    EXPECT_EQ(first, std::vector<EntityId>{9u});
}

TEST(CollisionResponseSleeperWakesTest, ThousandSleepersHitThriceFillTheReservedList) {
    constexpr std::size_t kSleepers = 1024;
    // How many sleepers later each one is hit again.
    constexpr std::array<std::size_t, 3> kHitLags{0u, 1u, 500u};
    // Distinct ids out of order: an odd multiplier permutes a power of two.
    std::vector<EntityId> sleepers;
    for (std::size_t i = 0; i < kSleepers; ++i) {
        sleepers.push_back(1u + (i * 617u) % kSleepers);
    }
    IRSystem::detail::SleeperWakes wakes;
    wakes.reset(1u);
    wakes.admit(sleepers);
    ASSERT_EQ(wakes.sleeperCount(), kSleepers);
    std::vector<EntityId> ids;
    ids.reserve(wakes.sleeperCount());
    const std::size_t capacity = ids.capacity();
    auto &marks = wakes.marksOf(0u);

    std::size_t hits = 0;
    const IRTest::AllocationCounter counter;
    for (std::size_t step = 0; step < kSleepers + kHitLags.back(); ++step) {
        for (std::size_t lag : kHitLags) {
            if (step >= lag && step - lag < kSleepers) {
                wakes.list(sleepers[step - lag], marks, ids);
                ++hits;
            }
        }
    }
    const std::size_t allocations = counter.allocations();
    EXPECT_EQ(hits, 3u * kSleepers);
    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(ids, sleepers);
    EXPECT_EQ(ids.capacity(), capacity);
}

TEST_F(CollisionResponseGatherTest, ListGatherAppendsEachWakeInQueryOrder) {
    makeSite(vec3(0.0f));
    const EntityId first = makeSleeper(vec3(0.0f));
    const EntityId second = makeSleeper(vec3(0.0f));
    sleepAll({first, second});
    const EntityId body = makeSweeper(vec3(0.0f));
    Response &system = beginOnFreshSlots();

    std::vector<IRPrefab::Spatial::ColliderHit> hits;
    std::vector<IRSystem::detail::CollisionSolid> solids;
    std::vector<EntityId> wakeIds{body};
    const auto gatherIntoList = [&] {
        const auto gathered = system.gatherSolids(
            body,
            IREntity::getComponent<C_WorldTransform>(body),
            IREntity::getComponent<C_Velocity3D>(body),
            IREntity::getComponent<C_ColliderIso3DAABB>(body),
            IREntity::getComponent<C_CollisionLayer>(body),
            IREntity::getComponent<C_CollisionResponse>(body),
            0u,
            system.deltaTime_,
            hits,
            solids,
            wakeIds,
            system.countsByWorker_[0]
        );
        return std::vector<IRSystem::detail::CollisionSolid>{gathered.begin(), gathered.end()};
    };
    const Reference reference = referenceFor(system, body);
    EXPECT_EQ(idsOf(gatherIntoList()), idsOf(reference.solids_));
    gatherIntoList();

    std::vector<EntityId> expected{body};
    for (int call = 0; call < 2; ++call) {
        for (const IRPrefab::Spatial::ColliderHit &hit : hits) {
            if (hit.record_.id_ == first || hit.record_.id_ == second) {
                expected.push_back(hit.record_.id_);
            }
        }
    }
    EXPECT_EQ(expected.size(), 5u);
    EXPECT_EQ(wakeIds, expected);
    EXPECT_TRUE(wokenIn(system).empty());
}

// Edits the wake list by hand between hooks, which no pipeline does. The end of
// the update wakes every id then listed. Rows never read the list, so a removed
// entry is not listed again by that executor in that update.
class CollisionResponseWakeListTest : public CollisionResponseGatherTest {
  protected:
    void SetUp() override {
        makeSite(vec3(0.0f));
        m_hit = makeSleeper(vec3(0.0f));
        m_alsoHit = makeSleeper(vec3(0.0f));
        m_distant = makeSleeper(vec3(50.0f, 0.0f, 0.0f));
        sleepAll({m_hit, m_alsoHit, m_distant});
        m_body = makeSweeper(vec3(0.0f));
        m_secondBody = makeSweeper(vec3(0.0f));
    }

    // Starts an update and runs the first body's row, which wakes both sleepers
    // of the site.
    Response &tickFirstBody() {
        Response &system = beginOnFreshSlots();
        tickRow(system, m_body);
        EXPECT_EQ(system.wakeIdsByWorker_.front().size(), 2u);
        EXPECT_EQ(wokenIn(system), sorted({m_hit, m_alsoHit}));
        return system;
    }

    static std::vector<EntityId> sorted(std::vector<EntityId> ids) {
        std::sort(ids.begin(), ids.end());
        return ids;
    }

    // Of the three sleepers, the ones the end of the update woke.
    std::vector<EntityId> wokenByEndOf(Response &system) {
        system.endUpdate();
        m_entity_manager.flushStructuralChanges();
        std::vector<EntityId> awake;
        for (EntityId sleeper : {m_hit, m_alsoHit, m_distant}) {
            if (!IRPrefab::Collision::isSleeping(sleeper)) {
                awake.push_back(sleeper);
            }
        }
        return sorted(awake);
    }

    EntityId m_hit = IREntity::kNullEntity;
    EntityId m_alsoHit = IREntity::kNullEntity;
    EntityId m_distant = IREntity::kNullEntity;
    EntityId m_body = IREntity::kNullEntity;
    EntityId m_secondBody = IREntity::kNullEntity;
};

TEST_F(CollisionResponseWakeListTest, UneditedListWakesWhatTheRowsHit) {
    EXPECT_EQ(wokenByEndOf(tickFirstBody()), sorted({m_hit, m_alsoHit}));
}

TEST_F(CollisionResponseWakeListTest, AddedSleeperIsWokenBesideTheListedOnes) {
    Response &system = tickFirstBody();
    system.wakeIdsByWorker_.front().push_back(m_distant);
    EXPECT_EQ(wokenByEndOf(system), sorted({m_hit, m_alsoHit, m_distant}));
}

TEST_F(CollisionResponseWakeListTest, ClearedListWakesNothing) {
    Response &system = tickFirstBody();
    system.wakeIdsByWorker_.front().clear();
    EXPECT_TRUE(wokenByEndOf(system).empty());
}

TEST_F(CollisionResponseWakeListTest, ErasedSleeperSleepsOn) {
    Response &system = tickFirstBody();
    std::erase(system.wakeIdsByWorker_.front(), m_hit);
    EXPECT_EQ(wokenByEndOf(system), std::vector<EntityId>{m_alsoHit});
}

// The erase moves the entry that stays listed, and the next row hits both.
TEST_F(CollisionResponseWakeListTest, RowAfterAnEraseRepeatsNoEntryAndKeepsTheCapacity) {
    Response &system = tickFirstBody();
    std::vector<EntityId> &ids = system.wakeIdsByWorker_.front();
    const std::size_t capacity = ids.capacity();
    ids.erase(ids.begin());
    tickRow(system, m_secondBody);
    EXPECT_EQ(std::set<EntityId>(ids.begin(), ids.end()).size(), ids.size());
    EXPECT_EQ(ids.capacity(), capacity);
}

// A sweep the preparation never saw reaches a sleeper it never admitted.
TEST_F(CollisionResponseWakeListTest, BodySpedUpAfterThePreparationStillWakes) {
    Response &system = tickFirstBody();
    ASSERT_EQ(system.sleeperWakes_.sleeperCount(), 2u);
    IREntity::getComponent<C_Velocity3D>(m_secondBody).velocity_ = vec3(-100.0f / m_dt, 0.0f, 0.0f);
    tickRow(system, m_secondBody);
    EXPECT_EQ(wokenByEndOf(system), sorted({m_hit, m_alsoHit, m_distant}));
}

class CollisionResponseGatherWorkersTest : public CollisionResponseGatherTest {
  protected:
    CollisionResponseGatherWorkersTest()
        : m_jobs{std::make_unique<IRJob::JobManager>(2)} {}

    std::unique_ptr<IRJob::JobManager> m_jobs;
};

TEST_F(CollisionResponseGatherWorkersTest, EveryExecutorGathersTheReferenceWithoutAllocating) {
    const vec3 secondSite(8.0f, 0.0f, 0.0f);
    makeSite(vec3(0.0f));
    makeSite(secondSite);
    const EntityId first = makeSleeper(vec3(0.0f));
    const EntityId second = makeSleeper(secondSite);
    sleepAll({first, second});
    const std::array<EntityId, 4> bodies{
        makeSweeper(vec3(0.0f)),
        makeSweeper(secondSite),
        makeSweeper(vec3(0.0f)),
        makeSweeper(secondSite)
    };

    Response &system = beginOnFreshSlots();
    for (std::size_t slot = 0; slot < system.hitsByWorker_.size(); ++slot) {
        EXPECT_GE(system.hitsByWorker_[slot].capacity(), kSiteSolids + 1u) << slot;
        EXPECT_GE(system.solidsByWorker_[slot].capacity(), kSiteSolids) << slot;
    }

    std::array<Gathered, bodies.size()> gathered;
    std::array<int, bodies.size()> workers{};
    std::atomic<int> arrived{0};
    IRJob::parallelFor(0, static_cast<int>(bodies.size()), 1, [&](int begin, int end) {
        for (int i = begin; i < end; ++i) {
            // Holds the first body until a second thread has taken another.
            ++arrived;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (arrived.load() < 2 && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            workers[i] = IRJob::workerId();
            gathered[i] = gather(system, bodies[i], static_cast<std::size_t>(workers[i]));
        }
    });

    EXPECT_GE(std::set<int>(workers.begin(), workers.end()).size(), 2u);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        EXPECT_EQ(gathered[i].allocations_, 0u) << i;
        const Reference reference = referenceFor(system, bodies[i]);
        ASSERT_EQ(reference.solids_.size(), kSiteSolids) << i;
        expectMatches(system, bodies[i], gathered[i], reference);
    }
    std::vector<EntityId> wakes{first, second};
    std::sort(wakes.begin(), wakes.end());
    EXPECT_EQ(wokenIn(system), wakes);
}

// ---- Floor plane -------------------------------------------------------------

TEST_F(CollisionResponseTest, BodyBelowTheFloorIsLiftedOntoIt) {
    BodySpec spec;
    spec.halfExtents_ = vec3(0.3f, 0.3f, 0.45f);
    spec.centerOffset_ = vec3(0.0f, 0.0f, 0.11f);
    constexpr float kFloorZ = 4.7f;
    spec.response_ = C_CollisionResponse{0.5f, 0.0f, true, kFloorZ};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(kFloorZ, spec) + 3.0f);
    const EntityId body = makeBody(spec);
    tick();
    EXPECT_EQ(z(body), kFloorZ - (spec.centerOffset_.z + spec.halfExtents_.z));
}

// ---- Candidate scratch -------------------------------------------------------

// Every executor's slot is reserved before the parallel tick: for every solid in
// a small scene, and for a bounded cache in a large one.
class CollisionResponseScratchTest : public CollisionResponseTest {
  protected:
    CollisionResponseScratchTest()
        : m_jobs{std::make_unique<IRJob::JobManager>(2)} {}

    void expectEverySlotHoldsEverySolid() {
        const auto *system =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response);
        ASSERT_EQ(
            system->candidatesByWorker_.size(),
            static_cast<std::size_t>(IRJob::workerCount()) + 1u
        );
        for (const auto &slot : system->candidatesByWorker_) {
            EXPECT_GE(slot.capacity(), system->solidCount());
        }
    }

    std::unique_ptr<IRJob::JobManager> m_jobs;
};

TEST_F(CollisionResponseScratchTest, EveryWorkerSlotIsReservedForEverySolid) {
    for (int i = 0; i < 4; ++i) {
        makeBox(vec3(3.0f * static_cast<float>(i), 0.0f, 1.0f), vec3(1.0f, 1.0f, 0.5f));
    }
    BodySpec spec;
    makeBody(spec);
    tick();
    expectEverySlotHoldsEverySolid();

    for (int i = 0; i < 60; ++i) {
        makeBox(vec3(3.0f * static_cast<float>(i), 9.0f, 1.0f), vec3(1.0f, 1.0f, 0.5f));
    }
    tick();
    expectEverySlotHoldsEverySolid();
}

TEST_F(CollisionResponseScratchTest, UntouchedSlotsStayBoundedAndOneSlotRetainsDemand) {
    auto *system =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response);
    system->solidCount_ = 100000;
    system->clearScratch();

    const std::size_t slots = static_cast<std::size_t>(IRJob::workerCount()) + 1u;
    ASSERT_EQ(system->candidatesByWorker_.size(), slots);
    std::size_t aggregateBytes = 0;
    for (const auto &slot : system->candidatesByWorker_) {
        EXPECT_LE(slot.capacity(), 64u);
        aggregateBytes += slot.capacity() * sizeof(IRSystem::detail::CollisionCandidate);
    }
    EXPECT_LE(aggregateBytes, 64u * sizeof(IRSystem::detail::CollisionCandidate) * slots);

    system->candidatesByWorker_.front().resize(65u);
    const std::size_t grownCapacity = system->candidatesByWorker_.front().capacity();
    system->clearScratch();
    EXPECT_GE(system->candidatesByWorker_.front().capacity(), grownCapacity);
    for (std::size_t slot = 1; slot < slots; ++slot) {
        EXPECT_LE(system->candidatesByWorker_[slot].capacity(), 64u);
    }
}

// ---- Dense sweeps ------------------------------------------------------------

// One body swept 260 blocks along +x from the origin past unit boxes, on
// scratch fresh from clearScratch. The box at x = 2 is the nearest: its near
// face stops the body at x = 1.
class CollisionResponseDenseSweepTest : public CollisionResponseScratchTest {
  protected:
    static constexpr std::size_t kCachedCandidates = 64u;

    struct Outcome {
        vec3 translation_ = vec3(0.0f);
        vec3 velocity_ = vec3(0.0f);
        std::vector<IRSystem::detail::ResolvedCollisionContact> contacts_;
        bool startsInside_ = false;
        bool hasAwakeContact_ = false;
        std::size_t allocations_ = 0;
    };

    static IRSystem::detail::CollisionSolid
    unitSolid(vec3 position, EntityId entity, std::uint32_t flags = 0u) {
        return IRSystem::detail::makeCollisionSolid(
            position,
            C_ColliderIso3DAABB{vec3(0.5f)},
            kBoxLayer,
            entity,
            flags
        );
    }

    // `count` boxes at x = 2 * entity, the farthest first.
    static std::vector<IRSystem::detail::CollisionSolid>
    descendingSolids(std::size_t count, EntityId nearest = 1u) {
        std::vector<IRSystem::detail::CollisionSolid> solids;
        for (std::size_t i = count; i > 0u; --i) {
            const EntityId entity = nearest + i - 1u;
            solids.push_back(
                unitSolid(vec3(2.0f * static_cast<float>(entity), 0.0f, 0.0f), entity)
            );
        }
        return solids;
    }

    std::vector<IRSystem::detail::CollisionCandidate> &freshScratch(std::size_t solidCount) {
        auto *system =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response);
        system->solidCount_ = solidCount;
        system->candidatesByWorker_.clear();
        system->clearScratch();
        return system->candidatesByWorker_.front();
    }

    static Outcome resolve(
        std::span<const IRSystem::detail::CollisionSolid> solids,
        std::vector<IRSystem::detail::CollisionCandidate> &scratch,
        vec3 initialVelocity = vec3(260.0f, 0.0f, 0.0f),
        bool omitAwakeContacts = false
    ) {
        const C_ColliderIso3DAABB collider{vec3(0.5f)};
        const C_CollisionLayer layer{kBodyLayer, kBoxLayer, true};
        C_CollisionResponse response{0.5f, 0.0f, true};
        Outcome outcome;
        outcome.translation_ = initialVelocity;
        outcome.velocity_ = initialVelocity;
        outcome.contacts_.reserve(solids.size());
        const IRTest::AllocationCounter counter;
        IRSystem::detail::resolveCollisionBody(
            outcome.translation_,
            outcome.velocity_,
            response,
            collider,
            layer,
            solids,
            1.0f,
            IRSystem::kCollisionContactTolUlps,
            scratch,
            &outcome.contacts_,
            &outcome.startsInside_,
            &outcome.hasAwakeContact_,
            omitAwakeContacts
        );
        outcome.allocations_ = counter.allocations();
        return outcome;
    }

    static void expectContact(
        const IRSystem::detail::ResolvedCollisionContact &contact,
        EntityId solid,
        int axis,
        int sign
    ) {
        EXPECT_EQ(contact.solid_, solid);
        EXPECT_EQ(contact.axis_, axis);
        EXPECT_EQ(contact.sign_, sign);
    }
};

TEST_F(CollisionResponseDenseSweepTest, FirstSweepStopsAtTheLastListedSolidWithoutAllocating) {
    for (const std::size_t count : {std::size_t{64}, std::size_t{65}, std::size_t{129}}) {
        SCOPED_TRACE(count);
        const Outcome outcome = resolve(descendingSolids(count), freshScratch(count));
        EXPECT_EQ(outcome.allocations_, 0u);
        EXPECT_EQ(outcome.translation_, vec3(1.0f, 0.0f, 0.0f));
        EXPECT_EQ(outcome.velocity_, vec3(-130.0f, 0.0f, 0.0f));
        EXPECT_FALSE(outcome.startsInside_);
        ASSERT_EQ(outcome.contacts_.size(), 1u);
        expectContact(outcome.contacts_.front(), 1u, 0, -1);
    }
}

TEST_F(CollisionResponseDenseSweepTest, TieAcrossTheCacheBoundaryReportsBothInInputOrder) {
    constexpr EntityId kLastCached = 901u;
    constexpr EntityId kFirstUncached = 900u;
    std::vector<IRSystem::detail::CollisionSolid> solids =
        descendingSolids(kCachedCandidates - 1u, 2u);
    solids.push_back(unitSolid(vec3(2.0f, 0.25f, 0.0f), kLastCached));
    solids.push_back(unitSolid(vec3(2.0f, -0.25f, 0.0f), kFirstUncached));
    for (const IRSystem::detail::CollisionSolid &solid : descendingSolids(8u, 70u)) {
        solids.push_back(solid);
    }

    const Outcome outcome = resolve(solids, freshScratch(solids.size()));
    EXPECT_EQ(outcome.allocations_, 0u);
    EXPECT_EQ(outcome.translation_, vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(outcome.velocity_, vec3(-130.0f, 0.0f, 0.0f));
    ASSERT_EQ(outcome.contacts_.size(), 2u);
    expectContact(outcome.contacts_[0], kLastCached, 0, -1);
    expectContact(outcome.contacts_[1], kFirstUncached, 0, -1);
}

TEST_F(CollisionResponseDenseSweepTest, EnclosingSolidPastTheCacheIsReportedAndIgnored) {
    constexpr EntityId kEnclosing = 900u;
    std::vector<IRSystem::detail::CollisionSolid> solids = descendingSolids(kCachedCandidates + 2u);
    const Outcome without = resolve(solids, freshScratch(solids.size()));
    solids.push_back(unitSolid(vec3(0.25f, 0.0f, 0.0f), kEnclosing));
    const Outcome with = resolve(solids, freshScratch(solids.size()));

    EXPECT_FALSE(without.startsInside_);
    EXPECT_TRUE(with.startsInside_);
    EXPECT_EQ(with.allocations_, 0u);
    EXPECT_EQ(with.translation_, without.translation_);
    EXPECT_EQ(with.velocity_, without.velocity_);
    ASSERT_EQ(with.contacts_.size(), 1u);
    expectContact(with.contacts_.front(), 1u, 0, -1);
}

TEST_F(CollisionResponseDenseSweepTest, StationaryBodyReportsAnEnclosingSolidPastTheCache) {
    std::vector<IRSystem::detail::CollisionSolid> solids;
    for (std::size_t i = 0; i <= kCachedCandidates; ++i) {
        solids.push_back(unitSolid(vec3(1.0f, 0.0f, 0.0f), i + 1u));
    }
    solids.push_back(unitSolid(vec3(0.25f, 0.0f, 0.0f), 900u));
    const Outcome outcome = resolve(solids, freshScratch(solids.size()), vec3(0.0f));
    EXPECT_EQ(outcome.allocations_, 0u);
    EXPECT_TRUE(outcome.startsInside_);
    EXPECT_EQ(outcome.translation_, vec3(0.0f));
    EXPECT_TRUE(outcome.contacts_.empty());
}

TEST_F(CollisionResponseDenseSweepTest, AwakeContactPastTheCacheIsSeenAndOmittedOnRequest) {
    std::vector<IRSystem::detail::CollisionSolid> solids =
        descendingSolids(kCachedCandidates + 1u, 2u);
    solids.push_back(unitSolid(vec3(2.0f, 0.0f, 0.0f), 1u, IRPrefab::ColliderIndex::kAwake));
    for (const bool omit : {false, true}) {
        SCOPED_TRACE(omit);
        const Outcome outcome =
            resolve(solids, freshScratch(solids.size()), vec3(260.0f, 0.0f, 0.0f), omit);
        EXPECT_EQ(outcome.allocations_, 0u);
        EXPECT_TRUE(outcome.hasAwakeContact_);
        EXPECT_EQ(outcome.translation_, vec3(1.0f, 0.0f, 0.0f));
        EXPECT_EQ(outcome.contacts_.size(), omit ? 0u : 1u);
    }
}

// A diagonal sweep that stops on a different solid per axis, with the scratch
// holding none, some and all of the candidates.
TEST_F(CollisionResponseDenseSweepTest, OutcomeDoesNotDependOnScratchCapacity) {
    std::vector<IRSystem::detail::CollisionSolid> solids;
    for (std::size_t i = 100u; i > 0u; --i) {
        const float away = static_cast<float>(i);
        const auto entity = static_cast<EntityId>(3u * i);
        solids.push_back(unitSolid(vec3(0.0f, 0.0f, 2.0f + away), entity));
        solids.push_back(unitSolid(vec3(3.0f + away, 0.0f, 2.0f), entity + 1u));
        solids.push_back(unitSolid(vec3(3.0f, -4.0f - away, 2.0f), entity + 2u));
    }
    const vec3 initialVelocity(200.0f, -200.0f, 200.0f);

    std::vector<IRSystem::detail::CollisionCandidate> full;
    full.reserve(solids.size());
    const Outcome expected = resolve(solids, full, initialVelocity);
    EXPECT_EQ(expected.translation_, vec3(3.0f, -4.0f, 2.0f));
    ASSERT_EQ(expected.contacts_.size(), 3u);

    for (const std::size_t capacity : {std::size_t{0}, std::size_t{1}, kCachedCandidates}) {
        SCOPED_TRACE(capacity);
        std::vector<IRSystem::detail::CollisionCandidate> scratch;
        scratch.reserve(capacity);
        const Outcome outcome = resolve(solids, scratch, initialVelocity);
        EXPECT_EQ(outcome.allocations_, 0u);
        EXPECT_EQ(outcome.translation_, expected.translation_);
        EXPECT_EQ(outcome.velocity_, expected.velocity_);
        ASSERT_EQ(outcome.contacts_.size(), expected.contacts_.size());
        for (std::size_t i = 0; i < expected.contacts_.size(); ++i) {
            SCOPED_TRACE(i);
            const auto &contact = expected.contacts_[i];
            expectContact(outcome.contacts_[i], contact.solid_, contact.axis_, contact.sign_);
        }
    }
}

// ---- Swept -------------------------------------------------------------------

class CollisionResponseSweptTest : public CollisionResponseTest {
  protected:
    const vec3 m_box_at{0.0f, 0.0f, 1.0f};
    const vec3 m_box_half{5.0f, 5.0f, 0.5f};

    // A body falling at 600 blocks/s from its bottom 0.5 above a 1-thick
    // box: one tick moves it 10 blocks, clear through the box.
    EntityId dropFast(bool responds) {
        makeBox(m_box_at, m_box_half);
        BodySpec spec;
        spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
        spec.responds_ = responds;
        spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(m_box_at, m_box_half), spec) - 0.5f);
        spec.velocity_ = vec3(0.0f, 0.0f, 600.0f);
        return makeBody(spec);
    }
};

TEST_F(CollisionResponseSweptTest, FastBodyLandsOnAThinBoxInsteadOfTunneling) {
    const EntityId body = dropFast(true);
    tick();
    EXPECT_EQ(z(body), flushZ(boxTop(m_box_at, m_box_half), BodySpec{}));
}

TEST_F(CollisionResponseSweptTest, FastBodyWithoutAResponseTunnels) {
    const EntityId body = dropFast(false);
    tick();
    EXPECT_GT(topOf(BodySpec{}, body), boxBottom(m_box_at, m_box_half));
}

TEST_F(CollisionResponseSweptTest, BodyLandsOnADeclaredStaticBox) {
    IREntity::createEntity(
        C_LocalTransform{m_box_at},
        C_ColliderIso3DAABB{m_box_half},
        C_CollisionLayer{kBoxLayer, 0u, true},
        IRComponents::C_Static{}
    );
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(m_box_at, m_box_half), spec) - 0.5f);
    spec.velocity_ = vec3(0.0f, 0.0f, 600.0f);
    const EntityId body = makeBody(spec);

    tick();

    EXPECT_EQ(z(body), flushZ(boxTop(m_box_at, m_box_half), spec));
}

TEST_F(CollisionResponseSweptTest, GridForcedBodyLandsOnADeclaredStaticBox) {
    setDirectSolidLimit(0u);
    IREntity::createEntity(
        C_LocalTransform{m_box_at},
        C_ColliderIso3DAABB{m_box_half},
        C_CollisionLayer{kBoxLayer, 0u, true},
        IRComponents::C_Static{}
    );
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(m_box_at, m_box_half), spec) - 0.5f);
    spec.velocity_ = vec3(0.0f, 0.0f, 600.0f);
    const EntityId body = makeBody(spec);

    tick();

    EXPECT_EQ(z(body), flushZ(boxTop(m_box_at, m_box_half), spec));
}

class CollisionResponseIndexedSolidModesTest
    : public CollisionResponseTest,
      public testing::WithParamInterface<std::tuple<bool, bool>> {
  protected:
    struct SeamOutcome {
        int crossed_ = 0;
        int stoppedAtSeam_ = 0;
    };

    struct RestOutcome {
        int stayedFlush_ = 0;
        int fellThrough_ = 0;
    };

    void configurePath() {
        if (std::get<1>(GetParam())) {
            setDirectSolidLimit(0u);
        }
    }

    EntityId makeIndexedBox(vec3 translation, vec3 halfExtents, vec3 centerOffset = vec3(0.0f)) {
        if (!std::get<0>(GetParam())) {
            return makeBox(translation, halfExtents, centerOffset);
        }
        return IREntity::createEntity(
            C_LocalTransform{translation},
            C_ColliderIso3DAABB{halfExtents, centerOffset},
            C_CollisionLayer{kBoxLayer, 0u, true},
            IRComponents::C_Static{}
        );
    }

    SeamOutcome slideOverIndexedSeams() {
        SeamOutcome outcome;
        for (int i = 0; i < 64; ++i) {
            m_entity_manager.destroyAllEntities();
            const float topA = 8.3f + 0.0371f * static_cast<float>(i);
            const vec3 boxHalfA(2.0f, 2.0f, 0.3f);
            const vec3 boxHalfB(4.0f, 2.0f, 0.3f);
            const vec3 boxA(0.0f, 0.0f, topA + 0.3f);
            const float builtTopA = boxTop(boxA, boxHalfA);

            BodySpec spec;
            spec.halfExtents_ = vec3(0.3f);
            spec.centerOffset_ = vec3(0.0f, 0.0f, 0.07f);
            spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
            spec.velocity_ = vec3(6.0f, 0.0f, 0.0f);
            spec.position_ = vec3(0.0f, 0.0f, flushZ(builtTopA, spec));

            const vec3 boxBGuess(6.0f, 0.0f, builtTopA + 0.3f);
            const float tol = tolAt(spec.position_, spec, boxBGuess, boxHalfB, vec3(0.0f));
            const vec3 boxB(6.0f, 0.0f, (builtTopA - 0.5f * tol) + 0.3f);
            EXPECT_LT(boxTop(boxB, boxHalfB), builtTopA) << "fixture " << i;
            EXPECT_GT(boxTop(boxB, boxHalfB), builtTopA - tol) << "fixture " << i;
            const float seamStopX =
                (boxB - boxHalfB).x - (spec.centerOffset_ + spec.halfExtents_).x;

            makeIndexedBox(boxA, boxHalfA);
            makeIndexedBox(boxB, boxHalfB);
            const EntityId body = makeBody(spec);
            bool keptSpeed = true;
            for (int k = 0; k < 60; ++k) {
                tick();
                keptSpeed = keptSpeed && velocity(body).x == 6.0f;
            }
            if (keptSpeed && translation(body).x - 0.3f > 2.0f) {
                ++outcome.crossed_;
            }
            if (velocity(body).x == 0.0f && translation(body).x == seamStopX) {
                ++outcome.stoppedAtSeam_;
            }
        }
        return outcome;
    }

    RestOutcome restOnIndexedTops(float insideFraction) {
        RestOutcome outcome;
        for (int i = 0; i < 64; ++i) {
            m_entity_manager.destroyAllEntities();
            const float top = 8.3f + 0.0371f * static_cast<float>(i);
            const vec3 boxHalf(2.0f, 2.0f, 0.3f);
            const vec3 boxOffset(0.0f, 0.0f, 0.13f);
            const vec3 boxAt(0.0f, 0.0f, top + 0.3f - 0.13f);
            const float builtTop = boxTop(boxAt, boxHalf, boxOffset);

            BodySpec spec;
            spec.halfExtents_ = vec3(0.3f);
            spec.centerOffset_ = vec3(0.0f, 0.0f, 0.07f);
            const float flush = flushZ(builtTop, spec);
            const float tol = tolAt(vec3(0.0f, 0.0f, flush), spec, boxAt, boxHalf, boxOffset);
            spec.position_ = vec3(0.0f, 0.0f, flush + insideFraction * tol);

            makeIndexedBox(boxAt, boxHalf, boxOffset);
            const EntityId body = makeBody(spec);
            bool flushEveryTick = true;
            for (int k = 0; k < 600; ++k) {
                tick();
                flushEveryTick = flushEveryTick && z(body) == flush && resting(body);
            }
            const double bottom = static_cast<double>(z(body)) +
                                  static_cast<double>(spec.centerOffset_.z) +
                                  static_cast<double>(spec.halfExtents_.z);
            if (flushEveryTick && IRMath::abs(bottom - static_cast<double>(builtTop)) <= tol) {
                ++outcome.stayedFlush_;
            }
            if (topOf(spec, body) > boxBottom(boxAt, boxHalf, boxOffset)) {
                ++outcome.fellThrough_;
            }
        }
        return outcome;
    }
};

TEST_P(CollisionResponseIndexedSolidModesTest, BounceRetainsExistingBehavior) {
    configurePath();
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(5.0f, 5.0f, 0.5f);
    makeIndexedBox(boxAt, boxHalf);
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -8.0f);
    spec.response_ = C_CollisionResponse{0.5f, 0.0f, true};
    const EntityId body = makeBody(spec);

    expectBounceToRest(body, flushZ(boxTop(boxAt, boxHalf), spec));
}

TEST_P(CollisionResponseIndexedSolidModesTest, FrictionRetainsExistingBehavior) {
    configurePath();
    makeIndexedBox(vec3(0.0f, 0.0f, 1.0f), vec3(100.0f, 100.0f, 0.5f));
    BodySpec spec;
    spec.position_ = vec3(0.0f);
    spec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    spec.response_ = C_CollisionResponse{0.0f, 0.25f, true};

    expectSlideDecaysThenStops(makeBody(spec));
}

TEST_P(CollisionResponseIndexedSolidModesTest, FrictionlessSlideRetainsExistingBehavior) {
    configurePath();
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(50.0f, 5.0f, 0.5f);
    makeIndexedBox(boxAt, boxHalf);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const float flush = flushZ(boxTop(boxAt, boxHalf), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush);
    spec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    const EntityId body = makeBody(spec);

    for (int k = 0; k < 60; ++k) {
        tick();
        EXPECT_EQ(velocity(body).x, 16.0f) << "tick " << k;
        EXPECT_EQ(z(body), flush) << "tick " << k;
    }
}

TEST_P(CollisionResponseIndexedSolidModesTest, LayerMaskRetainsExistingBehavior) {
    configurePath();
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(5.0f, 5.0f, 0.5f);
    makeIndexedBox(boxAt, boxHalf);

    BodySpec included;
    included.position_ = vec3(-1.0f, 0.0f, flushZ(boxTop(boxAt, boxHalf), included) - 2.0f);
    const EntityId landingBody = makeBody(included);
    BodySpec excluded = included;
    excluded.position_.x = 1.0f;
    excluded.mask_ = 0u;
    const EntityId fallingBody = makeBody(excluded);

    for (int k = 0; k < 120; ++k) {
        tick();
    }
    EXPECT_TRUE(resting(landingBody));
    EXPECT_EQ(z(landingBody), boxTop(boxAt, boxHalf) - 0.5f);
    EXPECT_GT(topOf(excluded, fallingBody), boxBottom(boxAt, boxHalf));
}

TEST_P(CollisionResponseIndexedSolidModesTest, FlushSeamRetainsExistingBehavior) {
    configurePath();
    const vec3 boxHalfA(2.0f, 2.0f, 0.5f);
    const vec3 boxHalfB(4.0f, 2.0f, 0.5f);
    makeIndexedBox(vec3(0.0f, 0.0f, 1.0f), boxHalfA);
    makeIndexedBox(vec3(6.0f, 0.0f, 1.0f), boxHalfB);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const float flush = flushZ(boxTop(vec3(0.0f, 0.0f, 1.0f), boxHalfA), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush);
    spec.velocity_ = vec3(6.0f, 0.0f, 0.0f);
    const EntityId body = makeBody(spec);

    for (int k = 0; k < 60; ++k) {
        tick();
        EXPECT_EQ(velocity(body).x, 6.0f) << "tick " << k;
        EXPECT_EQ(z(body), flush) << "tick " << k;
    }
    EXPECT_GT(translation(body).x - 0.5f, 2.0f);
}

TEST_P(CollisionResponseIndexedSolidModesTest, RestingBodyStaysBitIdentical) {
    configurePath();
    const vec3 boxHalf(2.0f, 2.0f, 0.3f);
    const vec3 boxOffset(0.0f, 0.0f, 0.13f);
    const vec3 boxAt(0.0f, 0.0f, 8.47f);
    makeIndexedBox(boxAt, boxHalf, boxOffset);
    BodySpec spec;
    spec.halfExtents_ = vec3(0.3f);
    spec.centerOffset_ = vec3(0.0f, 0.0f, 0.07f);
    const float flush = flushZ(boxTop(boxAt, boxHalf, boxOffset), spec);
    spec.position_ = vec3(0.0f, 0.0f, flush);
    const EntityId body = makeBody(spec);

    for (int k = 0; k < 600; ++k) {
        tick();
        EXPECT_TRUE(resting(body)) << "tick " << k;
        EXPECT_EQ(z(body), flush) << "tick " << k;
    }
}

TEST_P(CollisionResponseIndexedSolidModesTest, FloorLiftRetainsExistingBehavior) {
    configurePath();
    makeIndexedBox(vec3(100.0f, 100.0f, 1.0f), vec3(1.0f));
    BodySpec spec;
    spec.halfExtents_ = vec3(0.3f, 0.3f, 0.45f);
    spec.centerOffset_ = vec3(0.0f, 0.0f, 0.11f);
    constexpr float kFloorZ = 4.7f;
    spec.response_ = C_CollisionResponse{0.5f, 0.0f, true, kFloorZ};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(kFloorZ, spec) + 3.0f);
    const EntityId body = makeBody(spec);

    tick();

    EXPECT_EQ(z(body), kFloorZ - (spec.centerOffset_.z + spec.halfExtents_.z));
}

TEST_P(CollisionResponseIndexedSolidModesTest, ThinBoxSweepRetainsExistingBehavior) {
    configurePath();
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const vec3 boxHalf(5.0f, 5.0f, 0.5f);
    makeIndexedBox(boxAt, boxHalf);
    BodySpec spec;
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    spec.position_ = vec3(0.0f, 0.0f, flushZ(boxTop(boxAt, boxHalf), spec) - 0.5f);
    spec.velocity_ = vec3(0.0f, 0.0f, 600.0f);
    const EntityId body = makeBody(spec);

    tick();

    EXPECT_EQ(z(body), flushZ(boxTop(boxAt, boxHalf), spec));
}

TEST_P(CollisionResponseIndexedSolidModesTest, NonDyadicSeamsRetainExistingBehavior) {
    configurePath();
    const SeamOutcome outcome = slideOverIndexedSeams();
    EXPECT_EQ(outcome.crossed_, 64);
    EXPECT_EQ(outcome.stoppedAtSeam_, 0);
}

TEST_P(CollisionResponseIndexedSolidModesTest, NonDyadicRestRetainsBitIdenticalBehavior) {
    configurePath();
    const RestOutcome outcome = restOnIndexedTops(0.0f);
    EXPECT_EQ(outcome.stayedFlush_, 64);
    EXPECT_EQ(outcome.fellThrough_, 0);
}

TEST_P(CollisionResponseIndexedSolidModesTest, RoundedSupportRetainsFlushBehavior) {
    configurePath();
    const RestOutcome outcome = restOnIndexedTops(0.5f);
    EXPECT_EQ(outcome.stayedFlush_, 64);
    EXPECT_EQ(outcome.fellThrough_, 0);
}

INSTANTIATE_TEST_SUITE_P(
    IndexedSolidModes,
    CollisionResponseIndexedSolidModesTest,
    testing::Combine(testing::Bool(), testing::Bool())
);

TEST_F(CollisionResponseTest, DirectLimitAndGridPathCountEveryTestedPair) {
    const vec3 boxHalf(1.0f, 1.0f, 0.5f);
    for (std::size_t i = 0; i < 64u; ++i) {
        makeBox(vec3(10.0f * static_cast<float>(i), 0.0f, 1.0f), boxHalf);
    }
    makeBody(BodySpec{});

    tick();

    EXPECT_EQ(responseSystem().pairs_, 64u);
    EXPECT_EQ(responseSystem().rows_, 65u);

    makeBox(vec3(1000.0f, 0.0f, 1.0f), boxHalf);
    tick();

    EXPECT_LT(responseSystem().pairs_, 65u);
    EXPECT_EQ(responseSystem().rows_, 1u);
}

TEST_F(CollisionResponseTest, IndexQueryMatchesAllOfTwoHundredFiftySixSolidsBitForBit) {
    std::vector<IRSystem::detail::CollisionSolid> allSolids;
    allSolids.reserve(256);
    const vec3 boxHalf(1.0f, 1.0f, 0.5f);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const vec3 position(
                3.0f * static_cast<float>(x - 8),
                3.0f * static_cast<float>(y - 8),
                1.0f
            );
            makeBox(position, boxHalf);
            allSolids.push_back(
                IRSystem::detail::makeCollisionSolid(
                    position,
                    C_ColliderIso3DAABB{boxHalf},
                    kBoxLayer
                )
            );
        }
    }

    const C_ColliderIso3DAABB collider{vec3(0.5f)};
    const C_CollisionLayer layer{kBodyLayer, kBoxLayer, true};
    const vec3 start(0.0f, 0.0f, -2.0f);
    const vec3 initialVelocity(0.0f, 0.0f, 180.0f);
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{start},
        C_Velocity3D{initialVelocity},
        collider,
        layer,
        C_CollisionResponse{0.0f, 0.0f, true}
    );

    vec3 expectedVelocity = initialVelocity;
    vec3 expectedTranslation = start + initialVelocity * vec3(m_dt);
    C_CollisionResponse expectedResponse{0.0f, 0.0f, true};
    std::vector<IRSystem::detail::CollisionCandidate> scratch;
    IRSystem::detail::resolveCollisionBody(
        expectedTranslation,
        expectedVelocity,
        expectedResponse,
        collider,
        layer,
        allSolids,
        m_dt,
        IRSystem::kCollisionContactTolUlps,
        scratch
    );

    tick();

    EXPECT_EQ(translation(body), expectedTranslation);
    EXPECT_EQ(velocity(body), expectedVelocity);
    EXPECT_EQ(resting(body), expectedResponse.resting_);
}

TEST_F(CollisionResponseTest, GridQueryWithOffsetSolidsMatchesAllSolidsBitForBit) {
    setDirectSolidLimit(0u);
    std::vector<IRSystem::detail::CollisionSolid> allSolids;
    allSolids.reserve(256);
    const vec3 boxHalf(1.0f, 1.0f, 0.5f);
    const vec3 boxOffset(0.17f, -0.11f, 0.13f);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const vec3 position(
                3.0f * static_cast<float>(x - 8),
                3.0f * static_cast<float>(y - 8),
                1.0f
            );
            makeBox(position, boxHalf, boxOffset);
            allSolids.push_back(
                IRSystem::detail::makeCollisionSolid(
                    position,
                    C_ColliderIso3DAABB{boxHalf, boxOffset},
                    kBoxLayer
                )
            );
        }
    }

    const C_ColliderIso3DAABB collider{vec3(0.5f)};
    const C_CollisionLayer layer{kBodyLayer, kBoxLayer, true};
    const vec3 start(0.0f, 0.0f, -2.0f);
    const vec3 initialVelocity(0.0f, 0.0f, 180.0f);
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{start},
        C_Velocity3D{initialVelocity},
        collider,
        layer,
        C_CollisionResponse{0.0f, 0.0f, true}
    );

    vec3 expectedVelocity = initialVelocity;
    vec3 expectedTranslation = start + initialVelocity * vec3(m_dt);
    C_CollisionResponse expectedResponse{0.0f, 0.0f, true};
    std::vector<IRSystem::detail::CollisionCandidate> scratch;
    IRSystem::detail::resolveCollisionBody(
        expectedTranslation,
        expectedVelocity,
        expectedResponse,
        collider,
        layer,
        allSolids,
        m_dt,
        IRSystem::kCollisionContactTolUlps,
        scratch
    );

    tick();

    EXPECT_EQ(translation(body), expectedTranslation);
    EXPECT_EQ(velocity(body), expectedVelocity);
    EXPECT_EQ(resting(body), expectedResponse.resting_);
    EXPECT_LT(responseSystem().pairs_, 256u);
}

TEST(CollisionResponsePathsTest, DirectAndGridPathsMatchIncludingAppendedContacts) {
    struct Outcome {
        vec3 translation_;
        vec3 velocity_;
        bool resting_;
        std::vector<IRComponents::ContactRecord> contacts_;
    };
    const auto run = [](std::size_t directLimit) {
        IRTime::TimeManager time;
        IREntity::EntityManager entities;
        IRSystem::SystemManager systems;
        const IRSystem::SystemId response = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>();
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(response)
            ->directSolidLimit_ = directLimit;
        systems.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             response}
        );
        IREntity::singleton<C_ContactBuffer>();
        const EntityId support = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
            C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f), vec3(0.13f, 0.0f, 0.0f)},
            C_CollisionLayer{kBoxLayer, 0u, true}
        );
        const EntityId body = IREntity::createEntity(
            C_LocalTransform{vec3(0.13f, 0.0f, -0.01f)},
            C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{0.0f, 0.0f, true},
            C_ContactEvent{}
        );

        systems.executePipeline(IRTime::Events::UPDATE);

        Outcome outcome{
            IREntity::getComponent<C_WorldTransform>(body).translation_,
            IREntity::getComponent<C_Velocity3D>(body).velocity_,
            IREntity::getComponent<C_CollisionResponse>(body).resting_,
            IREntity::singleton<C_ContactBuffer>().responsePending_
        };
        EXPECT_FALSE(outcome.contacts_.empty());
        if (!outcome.contacts_.empty()) {
            EXPECT_EQ(outcome.contacts_.front().other_, support);
        }
        return outcome;
    };

    const Outcome direct =
        run(IRSystem::System<IRSystem::COLLISION_RESPONSE>::kMaxDirectSolidLimit);
    const Outcome grid = run(0u);

    EXPECT_EQ(direct.translation_, grid.translation_);
    EXPECT_EQ(direct.velocity_, grid.velocity_);
    EXPECT_EQ(direct.resting_, grid.resting_);
    ASSERT_EQ(direct.contacts_.size(), grid.contacts_.size());
    for (std::size_t i = 0; i < direct.contacts_.size(); ++i) {
        EXPECT_EQ(direct.contacts_[i].self_, grid.contacts_[i].self_);
        EXPECT_EQ(direct.contacts_[i].other_, grid.contacts_[i].other_);
        EXPECT_EQ(direct.contacts_[i].time_, grid.contacts_[i].time_);
        EXPECT_EQ(direct.contacts_[i].axis_, grid.contacts_[i].axis_);
        EXPECT_EQ(direct.contacts_[i].sign_, grid.contacts_[i].sign_);
        EXPECT_EQ(direct.contacts_[i].selfLayer_, grid.contacts_[i].selfLayer_);
        EXPECT_EQ(direct.contacts_[i].otherLayer_, grid.contacts_[i].otherLayer_);
    }
}

TEST(CollisionResponsePathsTest, ContactRecordsAppearOnlyForListeningSides) {
    const auto run = [](bool supportListens, bool bodyListens) {
        IRTime::TimeManager time;
        IREntity::EntityManager entities;
        IRSystem::SystemManager systems;
        systems.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()}
        );
        IREntity::singleton<C_ContactBuffer>();
        const EntityId support = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
            C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f)},
            C_CollisionLayer{kBoxLayer, 0u, true}
        );
        if (supportListens) {
            IREntity::setComponent(support, C_ContactEvent{});
        }
        const EntityId body = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, -0.01f)},
            C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{0.0f, 0.0f, true}
        );
        if (bodyListens) {
            IREntity::setComponent(body, C_ContactEvent{});
        }

        systems.executePipeline(IRTime::Events::UPDATE);

        EXPECT_TRUE(IREntity::getComponent<C_CollisionResponse>(body).resting_);
        std::vector<std::tuple<EntityId, EntityId, float, int, int, std::uint32_t, std::uint32_t>>
            records;
        for (const IRComponents::ContactRecord &record :
             IREntity::singleton<C_ContactBuffer>().responsePending_) {
            records.emplace_back(
                record.self_,
                record.other_,
                record.time_,
                record.axis_,
                record.sign_,
                record.selfLayer_,
                record.otherLayer_
            );
        }
        return std::pair{std::pair{support, body}, records};
    };

    EXPECT_TRUE(run(false, false).second.empty());

    const auto [solidIds, solidListens] = run(true, false);
    ASSERT_EQ(solidListens.size(), 1u);
    EXPECT_EQ(
        solidListens.front(),
        std::tuple(solidIds.first, solidIds.second, -1.0f, 2, 1, kBoxLayer, kBodyLayer)
    );

    const auto [bothIds, bothListen] = run(true, true);
    ASSERT_EQ(bothListen.size(), 2u);
    EXPECT_EQ(
        bothListen[0],
        std::tuple(bothIds.second, bothIds.first, -1.0f, 2, -1, kBodyLayer, kBoxLayer)
    );
    EXPECT_EQ(
        bothListen[1],
        std::tuple(bothIds.first, bothIds.second, -1.0f, 2, 1, kBoxLayer, kBodyLayer)
    );
}

TEST(CollisionResponsePathsTest, GridQueryIncludesWallsReachedAfterFloorClamp) {
    const auto run = [](std::size_t directLimit) {
        IRTime::TimeManager time;
        IREntity::EntityManager entities;
        IRSystem::SystemManager systems;
        const IRSystem::SystemId response = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>();
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(response)
            ->directSolidLimit_ = directLimit;
        systems.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             response}
        );
        IREntity::createEntity(
            C_LocalTransform{vec3(1.25f, 0.0f, -0.5f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBoxLayer, 0u, true}
        );
        const EntityId body = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 3.0f)},
            C_Velocity3D{vec3(60.0f, 0.0f, 0.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{0.0f, 0.0f, false, 0.0f}
        );

        systems.executePipeline(IRTime::Events::UPDATE);
        return IREntity::getComponent<C_WorldTransform>(body).translation_;
    };

    const vec3 direct = run(IRSystem::System<IRSystem::COLLISION_RESPONSE>::kMaxDirectSolidLimit);
    const vec3 grid = run(0u);

    EXPECT_EQ(direct, vec3(0.25f, 0.0f, -0.5f));
    EXPECT_EQ(grid, direct);
}

class CollisionResponseContactTest : public testing::Test {
  protected:
    CollisionResponseContactTest() {
        m_system_manager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
             IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()}
        );
    }

    void tick() {
        m_system_manager.executePipeline(IRTime::Events::UPDATE);
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
};

TEST_F(CollisionResponseContactTest, RestContactWithFaceReachesListenerOnFollowingUpdate) {
    const EntityId support = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        C_ContactEvent{}
    );
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -0.01f)},
        C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kBoxLayer, true},
        C_CollisionResponse{0.0f, 0.0f, true},
        C_ContactEvent{}
    );

    tick();
    EXPECT_TRUE(IREntity::getComponent<C_CollisionResponse>(body).resting_);
    EXPECT_EQ(IREntity::getComponent<C_ContactEvent>(body).count_, 1u);

    tick();

    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
    EXPECT_EQ(event.otherEntity_, support);
    EXPECT_EQ(event.count_, 1u);
    EXPECT_EQ(event.normal_, vec3(0.0f, 0.0f, -1.0f));
    const C_ContactBuffer &buffer = IREntity::singleton<C_ContactBuffer>();
    ASSERT_LT(event.first_, buffer.records_.size());
    EXPECT_EQ(buffer.records_[event.first_].other_, support);
}

TEST_F(CollisionResponseContactTest, DestroyedListenerDropsItsPendingResponseContact) {
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f)},
        C_CollisionLayer{kBoxLayer, 0u, true}
    );
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -0.01f)},
        C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kBoxLayer, true},
        C_CollisionResponse{0.0f, 0.0f, true},
        C_ContactEvent{}
    );
    tick();
    ASSERT_FALSE(IREntity::singleton<C_ContactBuffer>().responsePending_.empty());

    IREntity::getEntityManager().destroyEntity(body);

    EXPECT_NO_THROW(tick());
    EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
}

TEST_F(CollisionResponseContactTest, DestroyedOtherDropsItsPendingResponseContact) {
    const EntityId support = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f)},
        C_CollisionLayer{kBoxLayer, 0u, true}
    );
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f, 0.0f, -0.01f)},
        C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kBoxLayer, true},
        C_CollisionResponse{0.0f, 0.0f, true},
        C_ContactEvent{}
    );
    tick();
    ASSERT_FALSE(IREntity::singleton<C_ContactBuffer>().responsePending_.empty());

    IREntity::getEntityManager().destroyEntity(support);
    tick();

    EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).touching_);
}

// Entity ids are never reused, so a long session hands out ever higher ones;
// the body lookup is sized by the live bodies, and still finds each of them.
TEST_F(CollisionResponseTest, BodyLookupIsBoundedByLiveBodiesAtHighEntityIds) {
    IREntity::singleton<C_ContactBuffer>();
    constexpr int kRounds = 4;
    constexpr int kBodies = 20;
    constexpr EntityId kIdsPerRound = 100'000u;
    for (int round = 0; round < kRounds; ++round) {
        m_entity_manager.advanceEntityIdWatermark(kIdsPerRound * static_cast<EntityId>(round + 1));
        std::vector<EntityId> scene;
        std::vector<EntityId> bodies;
        scene.push_back(makeBox(vec3(0.0f, 0.0f, 1.0f), vec3(100.0f, 5.0f, 0.5f)));
        for (int i = 0; i < kBodies; ++i) {
            BodySpec spec;
            spec.position_ = vec3(2.0f * static_cast<float>(i), 0.0f, -0.01f);
            spec.velocity_ = vec3(0.0f, 0.0f, 1.0f);
            spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
            bodies.push_back(makeBody(spec));
            IREntity::setComponent(bodies.back(), C_ContactEvent{});
        }
        ASSERT_GE(bodies.front(), kIdsPerRound);
        tick();

        std::vector<EntityId> listeners;
        for (const IRComponents::ContactRecord &record :
             IREntity::singleton<C_ContactBuffer>().responsePending_) {
            listeners.push_back(record.self_);
        }
        std::sort(listeners.begin(), listeners.end());
        EXPECT_EQ(listeners, bodies);
        EXPECT_LE(responseSystem().bodyRecords_.size(), 4u * static_cast<std::size_t>(kBodies));

        scene.insert(scene.end(), bodies.begin(), bodies.end());
        for (const EntityId entity : scene) {
            m_entity_manager.destroyEntity(entity);
        }
    }
}

TEST_F(CollisionResponseTest, TwoFrameRatesLandOnTheSameFace) {
    const vec3 boxAt(0.0f, 0.0f, 1.0f);
    const C_ColliderIso3DAABB box{vec3(5.0f, 5.0f, 0.5f)};
    const IRSystem::detail::CollisionSolid solid =
        IRSystem::detail::makeCollisionSolid(boxAt, box, kBoxLayer);
    const C_ColliderIso3DAABB collider{vec3(0.5f)};
    const C_CollisionLayer layer{kBodyLayer, kBoxLayer, true};
    const float flush = solid.min_.z - (collider.centerOffset_ + collider.halfExtents_).z;
    const vec3 start(0.0f, 0.0f, flush - 0.5f);
    std::vector<IRSystem::detail::CollisionCandidate> scratch;
    std::vector<float> landed;
    for (const float step : {m_dt, 0.5f * m_dt}) {
        vec3 velocity(0.0f, 0.0f, 600.0f);
        vec3 translation = start + velocity * vec3(step);
        ASSERT_GT(translation.z - 0.5f, solid.max_.z) << "the step must cross the box";
        C_CollisionResponse response{0.0f, 0.0f, true};
        IRSystem::detail::resolveCollisionBody(
            translation,
            velocity,
            response,
            collider,
            layer,
            std::span<const IRSystem::detail::CollisionSolid>(&solid, 1),
            step,
            IRSystem::kCollisionContactTolUlps,
            scratch
        );
        landed.push_back(translation.z);
    }
    EXPECT_EQ(landed[0], flush);
    EXPECT_EQ(landed[1], flush);
}

class CollisionSleepTest : public CollisionResponseTest, public testing::WithParamInterface<bool> {
  protected:
    explicit CollisionSleepTest(
        ResponseFactory createResponse = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>
    )
        : CollisionResponseTest(GetParam(), createResponse) {}

    void registerStaticRoundProbe() {
        m_system_manager.registerPipeline(
            IRTime::Events::RENDER,
            {IRSystem::createSystem<C_SleepRoundProbe>("SleepRoundProbe", [](C_SleepRoundProbe &) {
            })}
        );
    }

    void settleStatics() {
        for (int frame = 0; frame < 12; ++frame) {
            tick();
            IRPrefab::Static::drain();
            m_system_manager.executePipeline(IRTime::Events::RENDER);
            IRPrefab::Static::drain();
        }
    }

    static EntityId makeStaticSupport(float x) {
        return IREntity::createEntity(
            C_LocalTransform{vec3(x, 0.0f, 0.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBoxLayer, 0u, true},
            IRComponents::C_Static{}
        );
    }

    std::array<std::vector<EntityId>, 3> settleTiedSupports() {
        std::array<std::vector<EntityId>, 3> expected;
        for (std::size_t row = 0; row < expected.size(); ++row) {
            for (int tie = 0; tie < 4; ++tie) {
                expected[row].push_back(makeStaticSupport(4.0f * row));
            }
        }
        settleStatics();
        return expected;
    }

    EntityId makeSleepingBodyOnSupport(float x) {
        BodySpec spec;
        spec.position_ = vec3(x, 0.0f, -1.0f);
        spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
        const EntityId body = makeBody(spec);
        for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
             ++result) {
            tick();
        }
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
        return body;
    }
};

class CollisionSleepContactHoldTest : public testing::TestWithParam<std::tuple<int, bool>> {
  protected:
    CollisionSleepContactHoldTest()
        : m_jobs{
              std::get<0>(GetParam()) == 0
                  ? nullptr
                  : std::make_unique<IRJob::JobManager>(std::get<0>(GetParam()))
          }
        , m_detection{IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()} {
        std::list<IRSystem::SystemId> pipeline{
            IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
            IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()
        };
        if (std::get<1>(GetParam())) {
            pipeline.push_back(IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>());
        }
        pipeline.push_back(m_detection);
        pipeline.push_back(IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>());
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, std::move(pipeline));
        m_systemManager.registerPipeline(
            IRTime::Events::RENDER,
            {IRSystem::createSystem<C_SleepRoundProbe>("SleepRoundProbe", [](C_SleepRoundProbe &) {
            })}
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    void settleStatics() {
        for (int frame = 0; frame < 12; ++frame) {
            tick();
            IRPrefab::Static::drain();
            m_systemManager.executePipeline(IRTime::Events::RENDER);
            IRPrefab::Static::drain();
        }
    }

    static EntityId makeListeningSupport() {
        return IREntity::createEntity(
            C_LocalTransform{vec3(0.0f, 0.0f, 1.0f)},
            C_ColliderIso3DAABB{vec3(5.0f, 5.0f, 0.5f)},
            C_CollisionLayer{kBoxLayer, kBodyLayer, true},
            C_ContactEvent{},
            IRComponents::C_Static{}
        );
    }

    static EntityId makeListeningBody(float x = 0.0f, std::uint32_t mask = kBoxLayer) {
        return IREntity::createEntity(
            C_LocalTransform{vec3(x, 0.0f, -0.01f)},
            C_Velocity3D{vec3(0.0f, 0.0f, 1.0f)},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, mask, true},
            C_CollisionResponse{0.0f, 0.0f, true},
            C_ContactEvent{}
        );
    }

    static EntityId makeListeningFloorBody(float x, std::uint32_t mask) {
        return IREntity::createEntity(
            C_LocalTransform{vec3(x, 0.0f, -0.5f)},
            C_Velocity3D{vec3(0.0f)},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, mask, true},
            C_CollisionResponse{0.0f, 0.0f, true, 0.0f},
            C_ContactEvent{}
        );
    }

    static bool holds(EntityId a, EntityId b) {
        const EntityId lower = IRMath::min(a, b);
        const EntityId upper = IRMath::max(a, b);
        const auto &held = IREntity::singleton<C_ContactBuffer>().heldPairs_;
        return std::any_of(held.begin(), held.end(), [lower, upper](const auto &pair) {
            return pair.a_ == lower && pair.b_ == upper;
        });
    }

    void sleep(EntityId body) {
        for (std::uint32_t result = 0;
             result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u &&
             !IRPrefab::Collision::isSleeping(body);
             ++result) {
            tick();
        }
        const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
        const auto evidence = index.sleepEvidence_.find(body);
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(body))
            << " resting=" << IREntity::getComponent<C_CollisionResponse>(body).resting_
            << " evidence=" << (evidence != index.sleepEvidence_.end())
            << " count=" << (evidence == index.sleepEvidence_.end() ? 0u : evidence->second.count_);
    }

    void waitForHold(EntityId a, EntityId b) {
        for (int transition = 0; transition < 3 && !holds(a, b); ++transition) {
            tick();
        }
        ASSERT_TRUE(holds(a, b));
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    std::unique_ptr<IRJob::JobManager> m_jobs;
    IRSystem::SystemId m_detection;
};

TEST_P(CollisionSleepTest, DeferredSleepWorkTracksOnlyEligibleRowsAndClearsStaleEvidence) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);

    tick();
    EXPECT_EQ(responseSystem().rows_, 1u);
    EXPECT_EQ(deferredSleepResultCount(), 1u);
    ASSERT_TRUE(IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_.contains(body));

    IREntity::getComponent<C_Velocity3D>(body).velocity_ = vec3(60.0f, 0.0f, 0.0f);
    tick();

    EXPECT_EQ(responseSystem().rows_, 1u);
    EXPECT_EQ(deferredSleepResultCount(), 0u);
    EXPECT_FALSE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_.contains(body)
    );
}

TEST_P(CollisionSleepTest, AwakeSupportSkipsDeferredSleepWorkUntilDeclaredAndSettled) {
    registerStaticRoundProbe();
    const EntityId support = makeBox(vec3(0.0f), vec3(0.5f));
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -1.0f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const EntityId body = makeBody(spec);

    tick();
    EXPECT_EQ(responseSystem().rows_, 2u);
    EXPECT_EQ(deferredSleepResultCount(), 0u);
    EXPECT_FALSE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_.contains(body)
    );

    IREntity::setComponent(support, IRComponents::C_Static{});
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(support));
    EXPECT_EQ(deferredSleepResultCount(), 1u);

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 2u &&
                                   !IRPrefab::Collision::isSleeping(body);
         ++result) {
        tick();
    }
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
}

TEST_P(CollisionSleepTest, SupportRangesDoNotGrowInRowsAtANewPeak) {
    auto jobs = GetParam() ? std::make_unique<IRJob::JobManager>(2) : nullptr;
    registerStaticRoundProbe();
    const auto expected = settleTiedSupports();
    std::array<EntityId, 3> bodies;
    for (std::size_t row = 0; row < bodies.size(); ++row) {
        bodies[row] = IREntity::createEntity(
            C_LocalTransform{vec3(4.0f * row, 0.0f, -0.75f)},
            C_Velocity3D{vec3(0.0f)},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{}
        );
    }
    tick();

    for (bool indexed : {false, true}) {
        IRSystem::System<IRSystem::COLLISION_RESPONSE> system;
        const int worker = jobs ? (indexed ? 2 : 1) : 0;
        if (indexed) {
            system.directSolidLimit_ = 0;
        }
        for (std::size_t ties : {1u, 4u}) {
            if (indexed && ties == 1u) {
                continue;
            }
            system.beginTick();
            ASSERT_EQ(system.useDirectSolids_, !indexed);
            if (ties == 1u) {
                std::erase_if(system.directSolids_, [&](const auto &solid) {
                    return std::ranges::none_of(expected, [&](const auto &ids) {
                        return ids.front() == solid.entity_;
                    });
                });
            }
            system.deltaTime_ = 1.0f;
            auto &results = system.sleepResultsByWorker_[worker];
            auto &supports = system.sleepSupportsByWorker_[worker];
            results.reserve(bodies.size());
            system.contactsByWorker_[worker].reserve(4);
            const auto measure = [&](EntityId entity, std::size_t row) {
                C_LocalTransform local{vec3(4.0f * row, 0.0f, -0.75f)};
                C_WorldTransform world;
                world.translation_ = local.translation_;
                C_Velocity3D speed{0.0f, 0.0f, 0.5f};
                C_CollisionResponse response;
                const C_ColliderIso3DAABB collider{vec3(0.5f)};
                const C_CollisionLayer layer{kBodyLayer, kBoxLayer, true};
                const auto capacity = supports.capacity();
                IRTest::AllocationCounter counter;
                system.tick(entity, local, world, speed, collider, layer, response);
                const auto allocations = counter.allocations();
                EXPECT_EQ(allocations, 0u);
                EXPECT_EQ(supports.capacity(), capacity);
            };
            const auto sweep = [&](EntityId entity, std::size_t row) {
                if (jobs) {
                    IRJob::pinTo(worker, [&] { measure(entity, row); });
                } else {
                    measure(entity, row);
                }
            };
            ASSERT_GE(supports.capacity(), bodies.size());
            if (ties == 4u) {
                ASSERT_LT(supports.capacity(), ties * bodies.size());
            }
            for (std::size_t row = 0; row < bodies.size(); ++row) {
                sweep(bodies[row], row);
            }
            ASSERT_EQ(results.size(), bodies.size());
#ifndef IR_RELEASE
            auto lastSweep = results.back();
#endif
            const auto queried = system.countsByWorker_[worker].queriedCandidates_;
            system.finishSleepSupports();
            EXPECT_EQ(system.countsByWorker_[worker].queriedCandidates_, queried);
            ASSERT_EQ(supports.size(), ties * bodies.size());
            for (std::size_t row = 0; row < bodies.size(); ++row) {
                EXPECT_EQ(results[row].entity_, bodies[row]);
                EXPECT_EQ(results[row].velocity_.velocity_, vec3(0.0f));
                EXPECT_EQ(results[row].world_.translation_.z, -1.0f);
                EXPECT_EQ(results[row].supportOffset_, row * ties);
                EXPECT_EQ(results[row].supportCount_, ties);
                for (std::size_t tie = 0; tie < ties; ++tie) {
                    EXPECT_EQ(supports[row * ties + tie], expected[row][tie]);
                }
            }
#ifndef IR_RELEASE
            if (ties == 4u) {
                ++lastSweep.supportCount_;
                results.back() = lastSweep;
                system.countsByWorker_[worker].deferredSweeps_ = 1;
                EXPECT_THROW(system.finishSleepSupports(), std::runtime_error);
            }
#endif
        }
    }
}

class CollisionSleepDispatchTest : public CollisionSleepTest {
  protected:
    CollisionSleepDispatchTest()
        : CollisionSleepTest(createMeasuredResponse) {}

    // Three rows fit in one scheduler grain. Pin by class to make slot ownership deterministic.
    static IRSystem::SystemId createMeasuredResponse() {
        auto owner = std::make_unique<IRSystem::System<IRSystem::COLLISION_RESPONSE>>();
        auto *system = owner.get();
        const auto id = IRSystem::createSystem<
            C_LocalTransform,
            C_WorldTransform,
            C_Velocity3D,
            C_ColliderIso3DAABB,
            C_CollisionLayer,
            C_CollisionResponse>(
            "MeasuredCollisionResponse",
            [system](
                EntityId entity,
                C_LocalTransform &local,
                C_WorldTransform &world,
                C_Velocity3D &speed,
                C_ColliderIso3DAABB &collider,
                C_CollisionLayer &layer,
                C_CollisionResponse &response
            ) {
                if (system->class_ == 1) {
                    for (const auto &supports : system->sleepSupportsByWorker_) {
                        EXPECT_GT(supports.capacity(), supports.size());
                    }
                }
                const auto sweep = [&] {
                    const auto &supports = system->sleepSupportsByWorker_[IRJob::workerId()];
                    const auto capacity = supports.capacity();
                    system->tick(entity, local, world, speed, collider, layer, response);
                    EXPECT_EQ(supports.capacity(), capacity);
                };
                if (IRJob::workerCount() > 0) {
                    IRJob::pinTo(1 + system->class_, sweep);
                } else {
                    sweep();
                }
            },
            [system] { system->beginTick(); },
            [system] { system->endTick(); }
        );
        IRSystem::getSystemManager().recordEngineSystemId(IRSystem::COLLISION_RESPONSE, id);
        IRSystem::getSystemManager().setSystemCadenceClassed(id, true);
        IRSystem::setSystemParams(id, std::move(owner));
        IRPrefab::Collision::applyClassCollides(id);
        return id;
    }

    void checkTiedSupports(bool workers);
};

void CollisionSleepDispatchTest::checkTiedSupports(bool workers) {
    auto jobs = workers ? std::make_unique<IRJob::JobManager>(2) : nullptr;
    registerStaticRoundProbe();
    IRSystem::setCadenceClass(1, 2u);
    setDirectSolidLimit(0);
    const auto supports = settleTiedSupports();
    tick();
    // Settling the supports can leave spare capacity that masks a missed class reservation.
    auto *response =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response);
    for (auto &ids : response->sleepSupportsByWorker_) {
        std::vector<EntityId>{}.swap(ids);
    }
    std::array<EntityId, 3> bodies;
    for (std::size_t row = 0; row < bodies.size(); ++row) {
        BodySpec spec;
        spec.position_ = vec3(4.0f * row, 0.0f, -1.0f);
        spec.response_.restSpeed_ = 5.0f;
        bodies[row] = makeBody(spec);
    }
    IREntity::setComponent(bodies[1], IRComponents::C_CadenceClass<1>{});
    IREntity::setComponent(bodies[2], IRComponents::C_BodyContactResponse{});
    do {
        tick();
    } while (!IRSystem::cadenceClassDue(IRTime::Events::UPDATE, 1));
    const auto &system = responseSystem();
    ASSERT_EQ(system.bodyRows_.size(), 1u);
    ASSERT_EQ(deferredSleepResultCount(), bodies.size());
    if (workers) {
        ASSERT_EQ(system.sleepResultsByWorker_.size(), 3u);
        const std::array bySlot{bodies[2], bodies[0], bodies[1]};
        for (std::size_t slot = 0; slot < bySlot.size(); ++slot) {
            const auto &results = system.sleepResultsByWorker_[slot];
            ASSERT_EQ(results.size(), 1u);
            EXPECT_EQ(results.front().entity_, bySlot[slot]);
        }
    }
    const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    for (std::size_t row = 0; row < bodies.size(); ++row) {
        ASSERT_TRUE(index.sleepEvidence_.contains(bodies[row]));
        const auto &evidence = index.sleepEvidence_.at(bodies[row]);
        EXPECT_EQ(evidence.supports_, supports[row]);
        EXPECT_EQ(evidence.interval_, row == 1 ? 2u : 1u);
    }
    for (unsigned update = 0; update < 2 * IRPrefab::Collision::kCollisionSleepRestTicks;
         ++update) {
        tick();
    }
    for (EntityId body : bodies) {
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    }
    m_entity_manager.destroyEntity(supports[1].back());
    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(bodies[1]));
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(bodies[0]));
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(bodies[2]));
}

TEST_P(CollisionSleepDispatchTest, TiedSupportsSurviveLaterClassesAndBatchAppendsInline) {
    checkTiedSupports(false);
}

TEST_P(CollisionSleepDispatchTest, TiedSupportsSurviveLaterClassesAndBatchAppendsOnWorkers) {
    checkTiedSupports(true);
}

INSTANTIATE_TEST_SUITE_P(RegisteredAndLazyBuild, CollisionSleepDispatchTest, testing::Bool());

class CollisionSleepResponseWorkersTest : public testing::TestWithParam<int> {
  protected:
    CollisionSleepResponseWorkersTest()
        : m_jobs{GetParam() == 0 ? nullptr : std::make_unique<IRJob::JobManager>(GetParam())}
        , m_response{IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
             IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             m_response}
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    static EntityId makeFloorBody(float x, std::uint32_t mask, bool rests) {
        return IREntity::createEntity(
            C_LocalTransform{vec3(x, 0.0f, -0.5f)},
            C_Velocity3D{vec3(0.0f)},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, mask, true},
            C_CollisionResponse{0.0f, 0.0f, rests, 0.0f}
        );
    }

    void sleep(EntityId body) {
        for (std::uint32_t result = 0;
             result < IRPrefab::Collision::kCollisionSleepRestTicks + 2u &&
             !IRPrefab::Collision::isSleeping(body);
             ++result) {
            tick();
        }
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    }

    const IRSystem::System<IRSystem::COLLISION_RESPONSE> &responseSystem() const {
        return *IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
            m_response
        );
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    std::unique_ptr<IRJob::JobManager> m_jobs;
    IRSystem::SystemId m_response;
};

TEST_P(CollisionSleepResponseWorkersTest, MaskDisjointSleeperUsesDirectPathAndAcceptedSweepWakes) {
#ifdef IR_RELEASE
    GTEST_SKIP() << "Raw grid candidate instrumentation is available only in assert builds";
#endif
    const EntityId sleeper = makeFloorBody(0.0f, kBodyLayer, true);
    sleep(sleeper);
    const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    EXPECT_EQ(index.sleeperLayerMask_ & kBodyLayer, kBodyLayer);
    EXPECT_EQ(index.sleeperLayerCounts_[3], 1u);
    const EntityId mover = makeFloorBody(10.0f, kBoxLayer, false);

    tick();
    const auto &direct = responseSystem();
    EXPECT_TRUE(direct.useDirectSolids_);
    EXPECT_EQ(direct.queriedCandidates_, 0u);
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    IREntity::setComponent(mover, C_LocalTransform{vec3(-2.0f, 0.0f, -0.5f)});
    IREntity::setComponent(mover, C_Velocity3D{vec3(120.0f, 0.0f, 0.0f)});
    IREntity::setComponent(mover, C_CollisionLayer{kBodyLayer, kBodyLayer, true});
    tick();

    const auto &sleeperAware = responseSystem();
    EXPECT_GT(sleeperAware.queriedCandidates_, 0u);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
    EXPECT_EQ(index.sleeperLayerMask_ & kBodyLayer, 0u);
    EXPECT_EQ(index.sleeperLayerCounts_[3], 0u);
}

// 2,000 bodies dropped on 40 undeclared boxes, the layout of
// `IRCollisionOverlapDemo --response-stress`.
TEST_P(CollisionSleepResponseWorkersTest, AwakeRowsOfASettledStressSceneStillFillTwoChunks) {
    for (int bx = 0; bx < 8; ++bx) {
        for (int by = 0; by < 5; ++by) {
            IREntity::createEntity(
                C_LocalTransform{vec3(-28.0f + 8.0f * bx, -16.0f + 8.0f * by, -1.0f)},
                C_ColliderIso3DAABB{vec3(2.0f, 2.0f, 1.0f)},
                C_CollisionLayer{kBoxLayer, 0u, true}
            );
        }
    }
    for (int n = 0; n < 2000; ++n) {
        IREntity::createEntity(
            C_LocalTransform{vec3(
                -30.6f + 1.25f * static_cast<float>(n / 40),
                -24.4f + 1.25f * static_cast<float>(n % 40),
                -6.0f - 0.5f * static_cast<float>(n % 8)
            )},
            C_Velocity3D{0.5f * static_cast<float>((n % 5) - 2), 0.0f, 0.0f},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBoxLayer, true},
            C_CollisionResponse{
                0.2f + 0.1f * static_cast<float>(n % 4),
                0.1f + 0.1f * static_cast<float>(n % 3),
                true,
                0.0f
            }
        );
    }
    for (int update = 0; update < 150; ++update) {
        tick();
    }

    const std::uint64_t awakeRows = responseSystem().rows_ - responseSystem().solidCount();
    constexpr int kGrain =
        IRSystem::detail::grainSizeOf<IRSystem::System<IRSystem::COLLISION_RESPONSE>>();
    EXPECT_LT(awakeRows, 1000u);
    EXPECT_GE(awakeRows, 2u * static_cast<std::uint64_t>(kGrain));
}

INSTANTIATE_TEST_SUITE_P(
    InlineAndTwoWorkers, CollisionSleepResponseWorkersTest, testing::Values(0, 2)
);

TEST_P(CollisionSleepContactHoldTest, PromotionAndWakeHoldContactWithoutEdges) {
    const EntityId support = makeListeningSupport();
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(support));
    const EntityId body = makeListeningBody();
    int enters = 0;
    int exits = 0;

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u &&
                                   !IRPrefab::Collision::isSleeping(body);
         ++result) {
        tick();
        const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
        enters += event.entered_ ? 1 : 0;
        exits += event.exited_ ? 1 : 0;
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));

    for (int transition = 0;
         transition < 3 && IREntity::singleton<C_ContactBuffer>().heldPairs_.empty();
         ++transition) {
        tick();
        const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
        enters += event.entered_ ? 1 : 0;
        exits += event.exited_ ? 1 : 0;
    }
    const C_ContactEvent &held = IREntity::getComponent<C_ContactEvent>(body);
    EXPECT_TRUE(held.touching_);
    EXPECT_TRUE(held.stayed_);
    EXPECT_FALSE(held.entered_);
    EXPECT_FALSE(held.exited_);
    EXPECT_EQ(held.otherEntity_, support);
    EXPECT_EQ(held.count_, 0u);
    EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
    ASSERT_EQ(IREntity::singleton<C_ContactBuffer>().heldPairs_.size(), 1u);

    for (int quiet = 0; quiet < 120; ++quiet) {
        EXPECT_TRUE(IREntity::singleton<IRComponents::C_ColliderIndex>().contactChanged_.empty())
            << quiet;
        tick();
        EXPECT_EQ(IREntity::singleton<C_ContactBuffer>().heldPairs_.size(), 1u) << quiet;
        const C_ContactEvent &unchanged = IREntity::getComponent<C_ContactEvent>(body);
        EXPECT_TRUE(unchanged.touching_);
        EXPECT_FALSE(unchanged.entered_);
        EXPECT_FALSE(unchanged.exited_);
        EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
        EXPECT_EQ(
            IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>>(
                m_detection
            )
                ->rows_,
            0u
        );
    }

    IRPrefab::Collision::wake(body);
    IREntity::flushStructuralChanges();
    tick();
    const C_ContactEvent &woken = IREntity::getComponent<C_ContactEvent>(body);
    EXPECT_TRUE(woken.touching_);
    EXPECT_TRUE(woken.stayed_);
    EXPECT_FALSE(woken.entered_);
    EXPECT_FALSE(woken.exited_);
    enters += woken.entered_ ? 1 : 0;
    exits += woken.exited_ ? 1 : 0;

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u &&
                                   !IRPrefab::Collision::isSleeping(body);
         ++result) {
        tick();
        const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
        enters += event.entered_ ? 1 : 0;
        exits += event.exited_ ? 1 : 0;
    }
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
    EXPECT_EQ(enters, 1);
    EXPECT_EQ(exits, 0);
}

TEST_P(CollisionSleepContactHoldTest, DestroyingHeldSupportReportsOneExitAndWakesBody) {
    const EntityId support = makeListeningSupport();
    settleStatics();
    const EntityId body = makeListeningBody();
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u &&
                                   !IRPrefab::Collision::isSleeping(body);
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    for (int transition = 0;
         transition < 3 && IREntity::singleton<C_ContactBuffer>().heldPairs_.empty();
         ++transition) {
        tick();
    }
    ASSERT_FALSE(IREntity::singleton<C_ContactBuffer>().heldPairs_.empty());

    m_entityManager.destroyEntity(support);
    tick();

    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_TRUE(event.exited_);
    EXPECT_FALSE(event.entered_);
    EXPECT_FALSE(event.touching_);
    tick();
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).exited_);
}

TEST_P(CollisionSleepContactHoldTest, AwakeOrSettlingSupportRefusesPromotion) {
    const EntityId support = makeListeningSupport();
    const EntityId body = makeListeningBody();
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u;
         ++result) {
        tick();
    }
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));

    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(support));
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
}

TEST_P(CollisionSleepContactHoldTest, StaticZoneContactSurvivesSleepWakeAndRepromotion) {
    makeListeningSupport();
    const EntityId zone = IREntity::createEntity(
        C_LocalTransform{vec3(1.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        IRComponents::C_Static{}
    );
    settleStatics();
    const EntityId body = makeListeningBody();

    tick();
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(body).entered_);
    sleep(body);
    waitForHold(body, zone);
    for (int quiet = 0; quiet < 120; ++quiet) {
        tick();
        const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
        EXPECT_TRUE(event.touching_);
        EXPECT_FALSE(event.entered_);
        EXPECT_FALSE(event.exited_);
        EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
    }

    IRPrefab::Collision::wake(body);
    IREntity::flushStructuralChanges();
    tick();
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).entered_);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).exited_);
    sleep(body);
    waitForHold(body, zone);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).entered_);
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).exited_);
}

TEST_P(CollisionSleepContactHoldTest, DestroyedSleepingNeighbourExitsWithoutWakingSurvivor) {
    const EntityId left = makeListeningFloorBody(-0.5f, kBodyLayer);
    const EntityId right = makeListeningFloorBody(0.5f, kBodyLayer);
    tick();
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(left).entered_);
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(right).entered_);
    sleep(left);
    sleep(right);
    waitForHold(left, right);
    for (int quiet = 0; quiet < 120; ++quiet) {
        tick();
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(left));
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(right));
        EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty());
    }

    m_entityManager.destroyEntity(right);
    tick();
    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(left);
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(left));
    EXPECT_TRUE(event.exited_);
    EXPECT_FALSE(event.entered_);
    tick();
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(left).exited_);
}

TEST_P(CollisionSleepContactHoldTest, TypedPoseMoveEndsHeldContactOnce) {
    makeListeningSupport();
    const EntityId zone = IREntity::createEntity(
        C_LocalTransform{vec3(1.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        IRComponents::C_Static{}
    );
    settleStatics();
    const EntityId body = makeListeningBody();
    sleep(body);
    waitForHold(body, zone);

    IREntity::setComponent(body, C_LocalTransform{vec3(10.0f, 0.0f, 0.0f)});
    tick();
    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(body);
    EXPECT_TRUE(event.exited_);
    EXPECT_FALSE(event.entered_);
    tick();
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(body).exited_);
}

TEST_P(CollisionSleepContactHoldTest, EvaluatedExitLeavesHeldContactAsPrimary) {
    const EntityId zone = IREntity::createEntity(
        C_LocalTransform{vec3(-1.0f, 0.0f, -0.5f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        IRComponents::C_Static{}
    );
    settleStatics();
    const EntityId sleeper = makeListeningFloorBody(0.0f, kBoxLayer | kBodyLayer);
    sleep(sleeper);
    waitForHold(sleeper, zone);
    const EntityId awake = makeListeningFloorBody(1.0f, kBoxLayer | kBodyLayer);
    tick();
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    IREntity::setComponent(awake, C_LocalTransform{vec3(4.0f, 0.0f, -0.5f)});
    tick();
    tick();
    const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(sleeper);
    EXPECT_TRUE(event.touching_);
    EXPECT_FALSE(event.exited_);
    EXPECT_EQ(event.otherEntity_, zone);
}

TEST_P(CollisionSleepContactHoldTest, HeldPairDoesNotPreserveAnotherListenersExit) {
    const EntityId support = makeListeningSupport();
    const EntityId zone = IREntity::createEntity(
        C_LocalTransform{vec3(10.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        C_ContactEvent{},
        IRComponents::C_Static{}
    );
    settleStatics();
    const EntityId sleeper = makeListeningBody();
    sleep(sleeper);
    waitForHold(sleeper, support);

    const EntityId mover = IREntity::createEntity(
        C_LocalTransform{vec3(10.5f, 0.0f, 0.0f)},
        C_Velocity3D{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kBoxLayer, true}
    );
    tick();
    ASSERT_TRUE(IREntity::getComponent<C_ContactEvent>(zone).touching_);

    IREntity::setComponent(mover, C_LocalTransform{vec3(20.0f, 0.0f, 0.0f)});
    for (int transition = 0;
         transition < 2 && !IREntity::getComponent<C_ContactEvent>(zone).exited_;
         ++transition) {
        tick();
    }
    ASSERT_TRUE(IREntity::getComponent<C_ContactEvent>(zone).exited_);
    ASSERT_TRUE(holds(sleeper, support));

    tick();
    EXPECT_FALSE(IREntity::getComponent<C_ContactEvent>(zone).exited_);
    EXPECT_TRUE(holds(sleeper, support));
}

INSTANTIATE_TEST_SUITE_P(
    InlineAndTwoWorkers,
    CollisionSleepContactHoldTest,
    testing::Combine(testing::Values(0, 2), testing::Bool())
);

TEST_P(CollisionSleepTest, FloorRestPromotesAtThirtyAndWakeReturnsFirstSeenMover) {
    C_CollisionResponse response{0.0f, 0.0f, true, 0.0f};
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = response;
    const EntityId body = makeBody(spec);

    for (std::uint32_t result = 1; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
        EXPECT_FALSE(IRPrefab::Collision::isSleeping(body)) << "result " << result;
    }
    const vec3 rested = translation(body);
    tick();

    EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));

    for (int quiet = 0; quiet < 120; ++quiet) {
        tick();
        EXPECT_EQ(translation(body), rested);
        EXPECT_EQ(velocity(body), vec3(0.0f));
    }
    EXPECT_EQ(responseSystem().rows_, 0u);

    int typedReads = 0;
    int typedWrites = 0;
    IRSystem::executeQuery<const C_Velocity3D>([&typedReads](const C_Velocity3D &) {
        ++typedReads;
    });
    IRSystem::executeQuery<C_Velocity3D>([&typedWrites](C_Velocity3D &) { ++typedWrites; });
    EXPECT_EQ(typedReads, 1);
    EXPECT_EQ(typedWrites, 0);

    const IREntity::Archetype velocityArchetype = IREntity::getArchetype<C_Velocity3D>();
    int dynamicReads = 0;
    int dynamicWrites = 0;
    IRSystem::executeQueryDynamic(
        velocityArchetype,
        {},
        [&dynamicReads](IREntity::ArchetypeNode *node) { dynamicReads += node->length_; },
        velocityArchetype
    );
    IRSystem::executeQueryDynamic(
        velocityArchetype,
        {},
        [&dynamicWrites](IREntity::ArchetypeNode *node) { dynamicWrites += node->length_; }
    );
    EXPECT_EQ(dynamicReads, 1);
    EXPECT_EQ(dynamicWrites, 0);

    IRPrefab::Collision::wake(body);
    IREntity::flushStructuralChanges();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    tick();
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
}

TEST_P(CollisionSleepTest, SweptResponseBodyWakesSleepingTarget) {
    BodySpec sleepingSpec;
    sleepingSpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    sleepingSpec.mask_ = kBodyLayer;
    sleepingSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId sleeper = makeBody(sleepingSpec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    BodySpec moverSpec;
    moverSpec.position_ = vec3(-2.0f, 0.0f, -0.5f);
    moverSpec.velocity_ = vec3(120.0f, 0.0f, 0.0f);
    moverSpec.mask_ = kBodyLayer;
    moverSpec.response_ = C_CollisionResponse{0.0f, 0.0f, false};
    makeBody(moverSpec);

    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
}

TEST_P(CollisionSleepTest, GridPathFiltersAwakeResponseNeighbours) {
#ifdef IR_RELEASE
    GTEST_SKIP() << "Raw grid candidate instrumentation is available only in assert builds";
#endif
    setDirectSolidLimit(0u);
    makeBox(vec3(1000.0f, 0.0f, 0.0f), vec3(0.5f));
    constexpr int kSide = 30;
    BodySpec body;
    body.mask_ = kBodyLayer;
    body.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    for (int y = 0; y < kSide; ++y) {
        for (int x = 0; x < kSide; ++x) {
            body.position_ = vec3(static_cast<float>(x), static_cast<float>(y), -0.5f);
            makeBody(body);
        }
    }

    tick();
    tick();

    EXPECT_EQ(responseSystem().pairs_, 0u);
    EXPECT_EQ(responseSystem().queriedCandidates_, 0u);
}

TEST_P(CollisionSleepTest, QuietFaceAndMaskRejectedMoverDoNotWakeSleeper) {
    BodySpec sleepingSpec;
    sleepingSpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    sleepingSpec.mask_ = kBodyLayer;
    sleepingSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId sleeper = makeBody(sleepingSpec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    BodySpec quietSpec;
    quietSpec.position_ = vec3(-1.0f, 0.0f, -0.5f);
    quietSpec.mask_ = kBodyLayer;
    quietSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId quiet = makeBody(quietSpec);
    tick();
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    IREntity::getComponent<C_Velocity3D>(quiet).velocity_ = vec3(0.0f, 60.0f, 0.0f);
    tick();
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    BodySpec rejectedSpec = quietSpec;
    rejectedSpec.position_ = vec3(0.0f, -2.0f, -0.5f);
    rejectedSpec.velocity_ = vec3(0.0f, 120.0f, 0.0f);
    rejectedSpec.mask_ = kBoxLayer;
    makeBody(rejectedSpec);
    tick();
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
}

TEST_P(CollisionSleepTest, TypedPoseOverwriteWakesAndClearsOldMembership) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));

    IREntity::setComponent(body, C_LocalTransform{vec3(4.0f, 0.0f, -0.5f)});
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    tick();
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
    const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    const auto &mover = IREntity::getComponent<IRComponents::C_ColliderMover>(body);
    ASSERT_LT(mover.record_, index.movers_.size());
    EXPECT_EQ(index.movers_[mover.record_].displacement_, vec3(0.0f));
}

TEST_P(CollisionSleepTest, TypedVelocityOverwriteWakesAndClearsOldMembership) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));

    IREntity::setComponent(body, C_Velocity3D{vec3(60.0f, 0.0f, 0.0f)});
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    tick();
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
}

TEST_P(CollisionSleepTest, DestroyingBodyMidCountClearsRestEvidence) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    tick();

    auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    ASSERT_TRUE(index.sleepEvidence_.contains(body));
    m_entity_manager.destroyEntity(body);

    EXPECT_FALSE(index.sleepEvidence_.contains(body));
    EXPECT_FALSE(index.queuedWakes_.contains(body));
}

TEST_P(CollisionSleepTest, DestroyingListeningSleeperClearsIndexAndWakeState) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    IREntity::setComponent(body, C_ContactEvent{});
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }

    auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    ASSERT_EQ(index.staticListenerCount_, 1u);
    ASSERT_GT(index.grid_.staticEntryCount(), 0u);
    IRPrefab::Collision::wake(body);
    m_entity_manager.destroyEntity(body);

    EXPECT_FALSE(index.queuedWakes_.contains(body));
    EXPECT_EQ(index.staticListenerCount_, 0u);
    EXPECT_EQ(index.grid_.staticEntryCount(), 0u);
}

TEST_P(CollisionSleepTest, GlobalGravityAndModifierChangesWakeAffectedSleepersOnce) {
    BodySpec gravitySpec;
    gravitySpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    gravitySpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId gravityBody = makeBody(gravitySpec);
    IREntity::setComponent(gravityBody, IRComponents::C_HasGravity{});

    BodySpec modifierSpec = gravitySpec;
    modifierSpec.position_.x = 4.0f;
    const EntityId modifierBody = makeBody(modifierSpec);
    IREntity::setComponent(modifierBody, IRComponents::C_Modifiers{});
    IREntity::setComponent(modifierBody, IRComponents::C_ResolvedFields{});

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(gravityBody));
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(modifierBody));

    IREntity::singleton<IRComponents::C_Gravity3D>().setMagnitude(2.0f);
    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(gravityBody));
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(modifierBody));

    auto &globals = IREntity::singleton<IRComponents::C_GlobalModifiers>();
    ++globals.revision_;
    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(modifierBody));
}

TEST_P(CollisionSleepTest, LambdaModifiersRefusePromotion) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    IREntity::setComponent(body, IRComponents::C_LambdaModifiers{});

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u;
         ++result) {
        tick();
    }

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_FALSE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_.contains(body)
    );
}

TEST_P(CollisionSleepTest, SlidingAndNonFiniteVelocityRefusePromotion) {
    BodySpec slidingSpec;
    slidingSpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    slidingSpec.velocity_ = vec3(16.0f, 0.0f, 0.0f);
    slidingSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId sliding = makeBody(slidingSpec);

    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks + 4u;
         ++result) {
        tick();
    }

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sliding));
    auto &evidence = IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_;
    EXPECT_FALSE(evidence.contains(sliding));

    BodySpec nonFiniteSpec;
    nonFiniteSpec.position_ = vec3(100.0f, 0.0f, -0.5f);
    nonFiniteSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId nonFinite = makeBody(nonFiniteSpec);
    const C_Velocity3D nonFiniteVelocity{vec3(std::numeric_limits<float>::infinity(), 0.0f, 0.0f)};
    IREntity::getComponent<C_CollisionResponse>(nonFinite).resting_ = true;
    std::array<EntityId, 0> supports;
    for (std::uint64_t result = 1; result <= IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        EXPECT_FALSE(
            IRPrefab::Collision::observeRested(
                nonFinite,
                IREntity::getComponent<C_LocalTransform>(nonFinite),
                IREntity::getComponent<C_WorldTransform>(nonFinite),
                nonFiniteVelocity,
                IREntity::getComponent<C_ColliderIso3DAABB>(nonFinite),
                IREntity::getComponent<C_CollisionLayer>(nonFinite),
                IREntity::getComponent<C_CollisionResponse>(nonFinite),
                supports,
                true,
                result
            )
        );
    }
    EXPECT_FALSE(evidence.contains(nonFinite));
}

TEST_P(CollisionSleepTest, ChangedResponseSettingsRestartPromotionRun) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    for (std::uint32_t result = 1; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_FALSE(IRPrefab::Collision::isSleeping(body));

    auto response = IREntity::getComponent<C_CollisionResponse>(body);
    response.friction_ = 0.25f;
    IREntity::setComponent(body, response);
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    const auto &evidence = IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_;
    ASSERT_TRUE(evidence.contains(body));
    EXPECT_EQ(evidence.at(body).count_, 1u);
}

TEST_P(CollisionSleepTest, WakeCancelsPendingPromotion) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    tick();

    auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    index.sleepEvidence_[body].count_ = IRPrefab::Collision::kCollisionSleepRestTicks;
    const std::array<EntityId, 1> rested{body};
    ASSERT_EQ(IRPrefab::Collision::sleepRested(rested), 0u);
    IRPrefab::Collision::wake(body);
    IREntity::flushStructuralChanges();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
}

TEST_P(CollisionSleepTest, SameFlushIneligibilityMakesSleepAttachReject) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    tick();
    auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    index.sleepEvidence_[body].count_ = IRPrefab::Collision::kCollisionSleepRestTicks;
    IREntity::setComponentDeferred(body, IRComponents::C_LambdaModifiers{});
    const std::array<EntityId, 1> rested{body};
    EXPECT_EQ(IRPrefab::Collision::sleepRested(rested), 0u);

    IREntity::flushStructuralChanges();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));
}

TEST_P(CollisionSleepTest, ParentChangeAndGenericRemovalWakeSleepers) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId reparented = makeBody(spec);
    spec.position_.x = 4.0f;
    const EntityId removed = makeBody(spec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(reparented));
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(removed));

    const EntityId parent = IREntity::createEntity();
    IREntity::setParent(reparented, parent);
    IREntity::removeComponent<IRComponents::C_Sleeping>(removed);
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(reparented));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(removed));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(reparented));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(removed));
}

TEST_P(CollisionSleepTest, LateTypedAndDynamicExclusionsKeepSleepingRowsExcluded) {
    int typedVisits = 0;
    int dynamicVisits = 0;
    const IRSystem::SystemId typed = IRSystem::createSystem<C_Velocity3D>(
        "LateTypedSleepExclusion",
        [&typedVisits](C_Velocity3D &) { ++typedVisits; }
    );
    const IREntity::Archetype velocityType = IREntity::getArchetype<C_Velocity3D>();
    const IRSystem::SystemId dynamic = IRSystem::createSystemDynamic(
        "LateDynamicSleepExclusion",
        velocityType,
        {},
        [&dynamicVisits](IREntity::ArchetypeNode *node) { dynamicVisits += node->length_; }
    );

    BodySpec sleepingSpec;
    sleepingSpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    sleepingSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId sleeping = makeBody(sleepingSpec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeping));

    BodySpec awakeSpec;
    awakeSpec.position_ = vec3(100.0f, 0.0f, 0.0f);
    awakeSpec.responds_ = false;
    makeBody(awakeSpec);
    awakeSpec.position_ = vec3(200.0f, 0.0f, 0.0f);
    const EntityId excludedAwake = makeBody(awakeSpec);
    IREntity::setComponent(excludedAwake, C_LateSleepExclude{});
    IRSystem::addSystemExcludeTag<C_LateSleepExclude>(typed);
    IRSystem::addSystemExcludeTag<C_LateSleepExclude>(dynamic);

    m_system_manager.executeSystem(typed);
    m_system_manager.executeSystem(dynamic);
    EXPECT_EQ(typedVisits, 1);
    EXPECT_EQ(dynamicVisits, 1);
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeping));
}

TEST_P(CollisionSleepTest, GizmoScreenSpaceSizeCannotMutateASleeper) {
    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId body = makeBody(spec);
    IRComponents::C_GizmoHandle handle;
    handle.isAnchor_ = false;
    handle.referenceLocalPos_ = vec3(20.0f, 0.0f, -0.5f);
    handle.referenceParams_ = IRMath::vec4(2.0f);
    handle.viewClearance_ = 5.0f;
    IREntity::setComponent(body, handle);
    IREntity::setComponent(body, IRComponents::C_ShapeDescriptor{});
    IREntity::setComponent(body, IRComponents::C_Modifiers{});
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    const vec3 asleep = IREntity::getComponent<C_LocalTransform>(body).translation_;
    const auto shape = IREntity::getComponent<IRComponents::C_ShapeDescriptor>(body);
    ASSERT_TRUE(IREntity::getComponent<IRComponents::C_Modifiers>(body).modifiersVec3_.empty());
    IRSystem::System<IRSystem::GIZMO_SCREEN_SPACE_SIZE> gizmo;
    const auto runGizmo = [&gizmo]() {
        gizmo.beginFrame(1.0f);
        IRSystem::executeQuery<
            IRComponents::C_GizmoHandle,
            IRComponents::C_ShapeDescriptor,
            C_LocalTransform>([&gizmo](auto &gizmoHandle, auto &gizmoShape, auto &local) {
            gizmo.tick(gizmoHandle, gizmoShape, local);
        });
    };

    runGizmo();
    EXPECT_EQ(IREntity::getComponent<C_LocalTransform>(body).translation_, asleep);
    EXPECT_TRUE(IREntity::getComponent<IRComponents::C_Modifiers>(body).modifiersVec3_.empty());
    EXPECT_EQ(IREntity::getComponent<IRComponents::C_ShapeDescriptor>(body).params_, shape.params_);
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));

    IRPrefab::Collision::wake(body);
    IREntity::flushStructuralChanges();
    runGizmo();
    EXPECT_EQ(
        IREntity::getComponent<C_LocalTransform>(body).translation_,
        handle.referenceLocalPos_
    );
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_ShapeDescriptor>(body).params_,
        handle.referenceParams_
    );
    EXPECT_FALSE(IREntity::getComponent<IRComponents::C_Modifiers>(body).modifiersVec3_.empty());
}

TEST_P(CollisionSleepTest, SleeperRoundTripRestoresAuthoredStateAwake) {
    BodySpec spec;
    spec.position_ = vec3(3.0f, 2.0f, -0.5f);
    spec.response_ = C_CollisionResponse{0.25f, 0.5f, true, 0.0f};
    const EntityId body = makeBody(spec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    const vec3 savedTranslation = translation(body);
    const IRTest::ScopedTempDir directory("collision-sleep");
    const std::string path = (directory / "round_trip.irws").string();
    ASSERT_TRUE(IRWorld::saveWorld(path).ok());

    m_entity_manager.destroyAllEntities();
    ASSERT_TRUE(IRWorld::loadWorld(path).ok());
    ASSERT_TRUE(IREntity::entityExists(body));
    EXPECT_EQ(translation(body), savedTranslation);
    const C_CollisionResponse &response = IREntity::getComponent<C_CollisionResponse>(body);
    EXPECT_EQ(response.restitution_, spec.response_.restitution_);
    EXPECT_EQ(response.friction_, spec.response_.friction_);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_ColliderIndexed>(body));

    tick();
    const auto &mover = IREntity::getComponent<IRComponents::C_ColliderMover>(body);
    const auto &restoredIndex = IREntity::singleton<IRComponents::C_ColliderIndex>();
    ASSERT_LT(mover.record_, restoredIndex.movers_.size());
    EXPECT_EQ(restoredIndex.movers_[mover.record_].displacement_, vec3(0.0f));
}

class CollisionSleepDetectionTest : public testing::TestWithParam<std::tuple<int, bool>> {
  protected:
    CollisionSleepDetectionTest()
        : m_jobs{
              std::get<0>(GetParam()) == 0
                  ? nullptr
                  : std::make_unique<IRJob::JobManager>(std::get<0>(GetParam()))
          }
        , m_response{IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()} {
        const IRSystem::SystemId wakeAfterBuild = IRSystem::createSystem<C_WakeAfterColliderBuild>(
            "WakeAfterColliderBuild",
            [](C_WakeAfterColliderBuild &trigger) {
                if (!trigger.armed_) {
                    return;
                }
                IRPrefab::Collision::wake(trigger.body_);
                trigger.armed_ = false;
            }
        );
        std::list<IRSystem::SystemId> pipeline{
            IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
            IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>()
        };
        if (std::get<1>(GetParam())) {
            pipeline.push_back(IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>());
        }
        pipeline.insert(
            pipeline.end(),
            {wakeAfterBuild,
             IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
             m_response}
        );
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, std::move(pipeline));
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    static EntityId makeFloorSleeper(float x) {
        return IREntity::createEntity(
            C_LocalTransform{vec3(x, 0.0f, -0.5f)},
            C_Velocity3D{vec3(0.0f)},
            C_Acceleration3D{0.0f, 0.0f, kGravity},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kBodyLayer, kBodyLayer, true},
            C_CollisionResponse{0.0f, 0.0f, true, 0.0f}
        );
    }

    static EntityId makeCollider(
        vec3 position,
        vec3 halfExtents,
        std::uint32_t layer,
        std::uint32_t mask,
        vec3 velocity = vec3(0.0f)
    ) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_Velocity3D{velocity},
            C_ColliderIso3DAABB{halfExtents},
            C_CollisionLayer{layer, mask, true}
        );
    }

    void expectSweepSurvivesRebuild(SleepRebuildTrigger trigger) {
        const EntityId sleeper = makeFloorSleeper(500.0f);
        if (trigger == SleepRebuildTrigger::GRAVITY) {
            IREntity::setComponent(sleeper, IRComponents::C_HasGravity{});
        } else if (trigger == SleepRebuildTrigger::GLOBAL_MODIFIER) {
            IREntity::setComponent(sleeper, IRComponents::C_Modifiers{});
            IREntity::setComponent(sleeper, IRComponents::C_ResolvedFields{});
        }
        const EntityId wakeTrigger =
            IREntity::createEntity(C_WakeAfterColliderBuild{sleeper, false});
        for (int result = 0; result < 40 && !IRPrefab::Collision::isSleeping(sleeper); ++result) {
            tick();
        }
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

        const EntityId wall = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f)},
            C_ColliderIso3DAABB{vec3(0.05f, 2.0f, 2.0f)},
            C_CollisionLayer{kBoxLayer, kBodyLayer, true},
            C_ContactEvent{}
        );
        const EntityId mover = makeCollider(
            vec3(-15.0f, 0.0f, 0.0f),
            vec3(0.5f),
            kBodyLayer,
            kBoxLayer,
            vec3(600.0f, 0.0f, 0.0f)
        );
        tick();
        ASSERT_FALSE(IREntity::getComponent<C_ContactEvent>(wall).touching_);

        if (trigger == SleepRebuildTrigger::GRAVITY) {
            auto &gravity = IREntity::singleton<IRComponents::C_Gravity3D>();
            gravity.setMagnitude(gravity.magnitude_.magnitude_ + 1.0f);
        } else if (trigger == SleepRebuildTrigger::GLOBAL_MODIFIER) {
            ++IREntity::singleton<IRComponents::C_GlobalModifiers>().revision_;
        } else {
            IREntity::getComponent<C_WakeAfterColliderBuild>(wakeTrigger).armed_ = true;
        }
        tick();

        const C_ContactEvent &event = IREntity::getComponent<C_ContactEvent>(wall);
        EXPECT_TRUE(event.entered_);
        const auto &records = IREntity::singleton<C_ContactBuffer>().records_;
        EXPECT_EQ(
            std::count_if(
                records.begin(),
                records.end(),
                [wall, mover](const auto &record) {
                    return record.self_ == wall && record.other_ == mover;
                }
            ),
            1
        );
        const auto &state = IREntity::getComponent<IRComponents::C_ColliderMover>(mover);
        const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
        ASSERT_LT(state.record_, index.movers_.size());
        EXPECT_NE(index.movers_[state.record_].displacement_, vec3(0.0f));
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    std::unique_ptr<IRJob::JobManager> m_jobs;
    IRSystem::SystemId m_response;
};

TEST_P(CollisionSleepDetectionTest, SleepRebuildKeepsUnrelatedFastMoverSweep) {
    const EntityId sleeper = makeFloorSleeper(500.0f);
    bool readyToSleep = false;
    for (int result = 0; result < 40; ++result) {
        tick();
        const auto &evidence = IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_;
        const auto found = evidence.find(sleeper);
        if (found != evidence.end() &&
            found->second.count_ + 1u == IRPrefab::Collision::kCollisionSleepRestTicks) {
            readyToSleep = true;
            break;
        }
    }
    ASSERT_TRUE(readyToSleep);
    ASSERT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
    const EntityId wall = IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(0.05f, 2.0f, 2.0f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        C_ContactEvent{}
    );
    makeCollider(
        vec3(-15.0f, 0.0f, 0.0f),
        vec3(0.5f),
        kBodyLayer,
        kBoxLayer,
        vec3(600.0f, 0.0f, 0.0f)
    );

    tick();
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    ASSERT_FALSE(IREntity::getComponent<C_ContactEvent>(wall).touching_);

    tick();
    EXPECT_TRUE(IREntity::getComponent<C_ContactEvent>(wall).entered_);
}

TEST_P(CollisionSleepDetectionTest, GravityWakeRebuildKeepsUnrelatedFastMoverSweep) {
    expectSweepSurvivesRebuild(SleepRebuildTrigger::GRAVITY);
}

TEST_P(CollisionSleepDetectionTest, ModifierWakeRebuildKeepsUnrelatedFastMoverSweep) {
    expectSweepSurvivesRebuild(SleepRebuildTrigger::GLOBAL_MODIFIER);
}

TEST_P(CollisionSleepDetectionTest, ExplicitWakeRebuildKeepsUnrelatedFastMoverSweep) {
    expectSweepSurvivesRebuild(SleepRebuildTrigger::EXPLICIT_WAKE);
}

TEST_P(CollisionSleepDetectionTest, DetectionWakeDoesNotReenterUnrelatedSteadyContact) {
    const EntityId sleeper = makeFloorSleeper(500.0f);
    const EntityId listener = IREntity::createEntity(
        C_LocalTransform{vec3(200.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, kBodyLayer, true},
        C_ContactEvent{}
    );
    makeCollider(vec3(200.5f, 0.0f, 0.0f), vec3(0.5f), kBodyLayer, kBoxLayer);

    for (int result = 0; result < 40 && !IRPrefab::Collision::isSleeping(sleeper); ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    ASSERT_TRUE(IREntity::getComponent<C_ContactEvent>(listener).stayed_);

    IREntity::createEntity(
        C_LocalTransform{vec3(498.0f, 0.0f, -0.5f)},
        C_Velocity3D{vec3(120.0f, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBodyLayer, kBodyLayer, true},
        C_CollisionResponse{0.0f, 0.0f, false}
    );
    tick();

    const C_ContactEvent &steady = IREntity::getComponent<C_ContactEvent>(listener);
    EXPECT_TRUE(steady.stayed_);
    EXPECT_FALSE(steady.entered_);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
}

INSTANTIATE_TEST_SUITE_P(
    InlineAndTwoWorkers,
    CollisionSleepDetectionTest,
    testing::Combine(testing::Values(0, 2), testing::Bool())
);

TEST_P(CollisionSleepTest, DestroyedSupportWakesInThatUpdate) {
    registerStaticRoundProbe();
    const EntityId support = makeStaticSupport(0.0f);
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(support));
    const EntityId body = makeSleepingBodyOnSupport(0.0f);

    m_entity_manager.destroyEntity(support);
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
}

TEST_P(CollisionSleepTest, ThawedSupportWakesInThatUpdate) {
    registerStaticRoundProbe();
    const EntityId support = makeStaticSupport(0.0f);
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(support));
    const EntityId body = makeSleepingBodyOnSupport(0.0f);

    IRPrefab::Static::thaw(support);
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_FALSE(IRPrefab::Static::isStatic(support));
}

TEST_P(CollisionSleepTest, ResettledAndRelayeredSupportsWakeInThatUpdate) {
    registerStaticRoundProbe();
    const EntityId resettledSupport = makeStaticSupport(0.0f);
    const EntityId relayeredSupport = makeStaticSupport(4.0f);
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(resettledSupport));
    ASSERT_TRUE(IRPrefab::Static::isSettled(relayeredSupport));
    const EntityId resettledBody = makeSleepingBodyOnSupport(0.0f);
    const EntityId relayeredBody = makeSleepingBodyOnSupport(4.0f);

    IRPrefab::Static::resettle(resettledSupport);
    IREntity::setComponent(relayeredSupport, C_CollisionLayer{kBodyLayer, 0u, true});
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(resettledBody));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(relayeredBody));
}

TEST_P(CollisionSleepTest, MovingAndDestroyingSettledSupportsWakeInThatUpdate) {
    registerStaticRoundProbe();
    const EntityId movedSupport = makeStaticSupport(0.0f);
    const EntityId destroyedSupport = makeStaticSupport(4.0f);
    settleStatics();
    ASSERT_TRUE(IRPrefab::Static::isSettled(movedSupport));
    ASSERT_TRUE(IRPrefab::Static::isSettled(destroyedSupport));

    BodySpec spec;
    spec.position_ = vec3(0.0f, 0.0f, -1.0f);
    spec.response_ = C_CollisionResponse{0.0f, 0.0f, true};
    const EntityId movedBody = makeBody(spec);
    spec.position_.x = 4.0f;
    const EntityId destroyedBody = makeBody(spec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(movedBody));
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(destroyedBody));
    ASSERT_TRUE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().supportSleepers_.contains(movedSupport)
    );
    ASSERT_TRUE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().supportSleepers_.contains(
            destroyedSupport
        )
    );

    IREntity::setComponent(movedSupport, C_LocalTransform{vec3(2.0f, 0.0f, 0.0f)});
    ASSERT_TRUE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().supportSleepers_.contains(
            destroyedSupport
        )
    );
    m_entity_manager.destroyEntity(destroyedSupport);
    ASSERT_TRUE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().queuedWakes_.contains(movedBody)
    );
    ASSERT_TRUE(
        IREntity::singleton<IRComponents::C_ColliderIndex>().queuedWakes_.contains(destroyedBody)
    );
    tick();
    for (EntityId body : {movedBody, destroyedBody}) {
        EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
        EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(body));
    }
}

TEST_P(CollisionSleepTest, EitherOfTwoSupportsWakesTheSleeper) {
    registerStaticRoundProbe();
    const EntityId left = makeStaticSupport(-0.25f);
    const EntityId right = makeStaticSupport(0.25f);
    settleStatics();
    const EntityId body = makeSleepingBodyOnSupport(0.0f);
    const auto &links =
        IREntity::singleton<IRComponents::C_ColliderIndex>().sleeperSupports_.at(body);
    EXPECT_NE(std::find(links.begin(), links.end(), left), links.end());
    EXPECT_NE(std::find(links.begin(), links.end(), right), links.end());

    IREntity::setComponent(left, C_LocalTransform{vec3(-4.0f, 0.0f, 0.0f)});
    tick();
    ASSERT_FALSE(IRPrefab::Collision::isSleeping(body));

    IREntity::setComponent(left, C_LocalTransform{vec3(-0.25f, 0.0f, 0.0f)});
    settleStatics();
    const EntityId secondBody = makeSleepingBodyOnSupport(0.25f);
    const auto &secondLinks =
        IREntity::singleton<IRComponents::C_ColliderIndex>().sleeperSupports_.at(secondBody);
    EXPECT_NE(std::find(secondLinks.begin(), secondLinks.end(), left), secondLinks.end());
    EXPECT_NE(std::find(secondLinks.begin(), secondLinks.end(), right), secondLinks.end());
    m_entity_manager.destroyEntity(right);
    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(secondBody));
}

TEST_P(CollisionSleepTest, SideAndCrossChunkSupportsWakeTheirSleepers) {
    registerStaticRoundProbe();
    const EntityId floor = makeStaticSupport(0.0f);
    const EntityId side = IREntity::createEntity(
        C_LocalTransform{vec3(1.0f, 0.0f, -1.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, 0u, true},
        IRComponents::C_Static{}
    );
    const EntityId crossChunkFloor = makeStaticSupport(31.5f);
    const EntityId crossChunkSupport = IREntity::createEntity(
        C_LocalTransform{vec3(32.5f, 0.0f, -1.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kBoxLayer, 0u, true},
        IRComponents::C_Static{}
    );
    settleStatics();
    const EntityId sideSleeper = makeSleepingBodyOnSupport(0.0f);
    const EntityId crossChunkSleeper = makeSleepingBodyOnSupport(31.5f);
    const auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    ASSERT_TRUE(index.supportSleepers_.contains(floor));
    ASSERT_TRUE(index.supportSleepers_.contains(side));
    ASSERT_TRUE(index.supportSleepers_.contains(crossChunkFloor));
    ASSERT_TRUE(index.supportSleepers_.contains(crossChunkSupport));

    IREntity::setComponent(side, C_LocalTransform{vec3(3.0f, 0.0f, -1.0f)});
    IREntity::setComponent(crossChunkSupport, C_LocalTransform{vec3(34.5f, 0.0f, -1.0f)});
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sideSleeper));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(crossChunkSleeper));
}

TEST_P(CollisionSleepTest, ReplacementSupportAndUnrelatedRemovalInheritNoLinks) {
    registerStaticRoundProbe();
    const EntityId support = makeStaticSupport(0.0f);
    const EntityId unrelated = makeStaticSupport(100.0f);
    settleStatics();
    const EntityId body = makeSleepingBodyOnSupport(0.0f);
    auto &index = IREntity::singleton<IRComponents::C_ColliderIndex>();
    ASSERT_TRUE(index.supportSleepers_.contains(support));

    m_entity_manager.destroyEntity(unrelated);
    tick();
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));

    m_entity_manager.destroyEntity(support);
    const EntityId replacement = makeStaticSupport(0.0f);
    settleStatics();
    EXPECT_FALSE(index.supportSleepers_.contains(replacement));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
}

TEST_P(CollisionSleepContactHoldTest, WakingOneFaceAdjacentSleeperDoesNotWakeTheOther) {
    const EntityId left = makeListeningFloorBody(-0.5f, kBodyLayer);
    const EntityId right = makeListeningFloorBody(0.5f, kBodyLayer);
    sleep(left);
    sleep(right);
    waitForHold(left, right);
    for (int quiet = 0; quiet < 120; ++quiet) {
        tick();
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(left));
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(right));
    }

    IRPrefab::Collision::wake(left);
    IREntity::flushStructuralChanges();
    tick();

    EXPECT_FALSE(IRPrefab::Collision::isSleeping(left));
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(right));
}

class CollisionSleepParallelTest : public CollisionSleepTest {
  protected:
    CollisionSleepParallelTest()
        : m_jobs{std::make_unique<IRJob::JobManager>(2)} {}

    std::unique_ptr<IRJob::JobManager> m_jobs;
};

TEST_P(CollisionSleepParallelTest, TwoWorkersDeduplicateHitsAndWakeOnce) {
    BodySpec sleepingSpec;
    sleepingSpec.position_ = vec3(0.0f, 0.0f, -0.5f);
    sleepingSpec.mask_ = kBodyLayer;
    sleepingSpec.response_ = C_CollisionResponse{0.0f, 0.0f, true, 0.0f};
    const EntityId sleeper = makeBody(sleepingSpec);
    for (std::uint32_t result = 0; result < IRPrefab::Collision::kCollisionSleepRestTicks;
         ++result) {
        tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    for (float side : {-1.0f, 1.0f}) {
        BodySpec moverSpec;
        moverSpec.position_ = vec3(2.0f * side, 0.0f, -0.5f);
        moverSpec.velocity_ = vec3(-120.0f * side, 0.0f, 0.0f);
        moverSpec.mask_ = kBodyLayer;
        moverSpec.response_ = C_CollisionResponse{0.0f, 0.0f, false};
        makeBody(moverSpec);
    }
    tick();
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_ColliderMover>(sleeper));
}

INSTANTIATE_TEST_SUITE_P(RegisteredAndLazyBuild, CollisionSleepTest, testing::Bool());
INSTANTIATE_TEST_SUITE_P(RegisteredAndLazyBuild, CollisionSleepParallelTest, testing::Bool());

} // namespace
