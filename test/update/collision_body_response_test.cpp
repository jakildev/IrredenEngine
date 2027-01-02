#include "common/allocation_counter.hpp"
#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/update/body_contact_solver.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collision_layer.hpp>
#include <irreden/update/components/component_collision_response.hpp>
#include <irreden/update/components/component_contact_buffer.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_velocity_3d.hpp>
#include <irreden/update/systems/system_acceleration.hpp>
#include <irreden/update/systems/system_collision_note_platform.hpp>
#include <irreden/update/systems/system_collision_response.hpp>
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/update/systems/system_velocity.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

// Body-against-body response: the solver on plain scenes, whose one step is
// the whole displacement, then COLLISION_RESPONSE end to end. +z is down.

namespace {

using IRComponents::C_Acceleration3D;
using IRComponents::C_BodyContactResponse;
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
using IRPrefab::Collision::BodyContactKind;
using IRPrefab::Collision::BodyContactSolver;
using IRPrefab::Collision::BodyPair;
using IRPrefab::Collision::ContactBody;

constexpr std::uint32_t kLayer = IRComponents::COLLISION_LAYER_PARTICLE;
constexpr std::uint32_t kSolidLayer = IRComponents::COLLISION_LAYER_DEFAULT;

// ---- The solver --------------------------------------------------------

struct Solid {
    vec3 center_;
    vec3 halfExtents_;
};

// A floor plane and fixed boxes, searched linearly.
struct TestObstacles {
    std::vector<Solid> solids_;
    bool hasFloor_ = false;
    float floorZ_ = 0.0f;

    void resolveHeldAt(ContactBody &body, float z) {
        IRPrefab::Collision::NoBodyObstacles{}.resolveHeldAt(body, z);
    }

    float clearZ(const ContactBody &body, float z) const {
        const float nearZ = (body.centerOffset_ + body.halfExtents_).z;
        if (hasFloor_) {
            z = IRMath::min(z, floorZ_ - nearZ);
        }
        for (bool climbed = true; climbed;) {
            climbed = false;
            for (const Solid &solid : solids_) {
                const vec3 reach = solid.halfExtents_ + body.halfExtents_;
                const vec3 apart = IRMath::abs(
                    vec3(body.position_.x, body.position_.y, z) + body.centerOffset_ - solid.center_
                );
                const float tol = IRSystem::detail::collisionContactTolerance(
                    IRSystem::detail::maxAbsComponent(solid.center_) +
                        IRSystem::detail::maxAbsComponent(reach),
                    IRSystem::kCollisionContactTolUlps
                );
                if (apart.x < reach.x - tol && apart.y < reach.y - tol && apart.z < reach.z - tol) {
                    z = (solid.center_ - solid.halfExtents_).z - nearZ;
                    climbed = true;
                }
            }
        }
        return z;
    }
};

ContactBody makeContactBody(vec3 start, vec3 end, vec3 halfExtents = vec3(0.5f)) {
    static constexpr float kRestSpeed = 0.01f;
    ContactBody body;
    body.start_ = start;
    body.integrated_ = end;
    body.end_ = end;
    body.integratedVelocity_ = end - start;
    body.velocity_ = end - start;
    body.halfExtents_ = halfExtents;
    body.layer_ = kLayer;
    body.mask_ = kLayer;
    body.restSpeed_ = kRestSpeed;
    return body;
}

class CollisionBodyResponseSolverTest : public testing::Test {
  protected:
    // Solves the scene and returns the bodies in the order they were given.
    template <typename Obstacles>
    std::vector<ContactBody> solve(std::vector<ContactBody> bodies, Obstacles obstacles) {
        for (std::uint32_t row = 0; row < bodies.size(); ++row) {
            bodies[row].row_ = row;
            bodies[row].entity_ = row + 1u;
        }
        m_solver.solve(bodies, obstacles);
        m_rows.clear();
        for (const ContactBody &body : bodies) {
            m_rows.push_back(body.row_);
        }
        std::vector<ContactBody> ordered(bodies.size());
        for (const ContactBody &body : bodies) {
            ordered[body.row_] = body;
        }
        return ordered;
    }

    std::vector<ContactBody> solve(std::vector<ContactBody> bodies) {
        return solve(std::move(bodies), IRPrefab::Collision::NoBodyObstacles{});
    }

    std::vector<BodyPair> pairsOf(BodyContactKind kind) const {
        std::vector<BodyPair> found;
        for (const BodyPair &pair : m_solver.pairs()) {
            if (pair.kind_ == kind) {
                found.push_back(pair);
            }
        }
        return found;
    }

    int openOverlaps(const std::vector<ContactBody> &bodies) const {
        int open = 0;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            for (std::size_t j = i + 1; j < bodies.size(); ++j) {
                open += m_solver.overlapAtEnd(bodies[i], bodies[j]) ? 1 : 0;
            }
        }
        return open;
    }

    BodyContactSolver m_solver;
    std::vector<std::uint32_t> m_rows;
};

TEST_F(CollisionBodyResponseSolverTest, HeadOnPairStopsAtFirstContactAndExchanges) {
    const auto bodies = solve(
        {makeContactBody(vec3(-2, 0, 0), vec3(2, 0, 0)),
         makeContactBody(vec3(2, 0, 0), vec3(-2, 0, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(-0.5f, 0, 0));
    EXPECT_EQ(bodies[1].position_, vec3(0.5f, 0, 0));
    // No restitution: the equal bodies share their momentum, which is zero.
    EXPECT_EQ(bodies[0].velocity_, vec3(0.0f));
    EXPECT_EQ(bodies[1].velocity_, vec3(0.0f));
    ASSERT_EQ(pairsOf(BodyContactKind::HIT).size(), 1u);
    EXPECT_EQ(pairsOf(BodyContactKind::HIT)[0].axis_, 0);
}

TEST_F(CollisionBodyResponseSolverTest, SizeDoesNotChangeTheExchange) {
    auto small = makeContactBody(vec3(-4, 0, 0), vec3(0, 0, 0));
    auto large = makeContactBody(vec3(0, 0, 0), vec3(0, 0, 0), vec3(2.0f));
    small.restitution_ = 1.0f;
    const auto bodies = solve({small, large});
    EXPECT_EQ(bodies[0].position_, vec3(-2.5f, 0, 0));
    EXPECT_EQ(bodies[0].velocity_, vec3(0.0f));
    EXPECT_EQ(bodies[1].velocity_, vec3(4, 0, 0));
}

TEST_F(CollisionBodyResponseSolverTest, MaterialsCombineAsTheLargerBounceAndTheMeanFriction) {
    auto a = makeContactBody(vec3(-4, 0, 0), vec3(0, 0, 4));
    auto b = makeContactBody(vec3(0, 0, 1.5f), vec3(0, 0, 1.5f), vec3(0.5f, 0.5f, 4.0f));
    a.restitution_ = 0.5f;
    a.friction_ = 0.25f;
    b.friction_ = 1.0f;
    const auto bodies = solve({a, b});
    // Normal: (1 + 0.5) * 4 / 2 = 3 changes hands. Friction sqrt(0.25 * 1)
    // removes half of the slip of 4, a quarter from each body.
    EXPECT_EQ(bodies[0].velocity_, vec3(1, 0, 3));
    EXPECT_EQ(bodies[1].velocity_, vec3(3, 0, 1));
}

TEST_F(CollisionBodyResponseSolverTest, PathsThatCrossAtDifferentTimesDoNotTouch) {
    const auto bodies = solve(
        {makeContactBody(vec3(-2, 0, 0), vec3(2, 0, 0)),
         makeContactBody(vec3(0, -10, 0), vec3(0, 1, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(2, 0, 0));
    EXPECT_EQ(bodies[1].position_, vec3(0, 1, 0));
    EXPECT_EQ(bodies[0].velocity_, vec3(4, 0, 0));
    EXPECT_EQ(bodies[1].velocity_, vec3(0, 11, 0));
    EXPECT_EQ(m_solver.counts().pairs_, 1u);
    EXPECT_EQ(pairsOf(BodyContactKind::NONE).size(), 1u);
}

TEST_F(CollisionBodyResponseSolverTest, DiagonalCrossingHasOneNormalAndDoesNotTunnel) {
    auto a = makeContactBody(vec3(-2, -2, 0), vec3(2, 2, 0));
    auto b = makeContactBody(vec3(2, 2, 0), vec3(-2, -2, 0));
    a.restitution_ = 1.0f;
    const auto bodies = solve({a, b});
    EXPECT_EQ(bodies[0].position_, vec3(-0.5f, -0.5f, 0));
    EXPECT_EQ(bodies[1].position_, vec3(0.5f, 0.5f, 0));
    EXPECT_EQ(bodies[0].velocity_, vec3(-4, 4, 0));
    EXPECT_EQ(bodies[1].velocity_, vec3(4, -4, 0));
    ASSERT_EQ(pairsOf(BodyContactKind::HIT).size(), 1u);
    EXPECT_EQ(pairsOf(BodyContactKind::HIT)[0].axis_, 0);
}

TEST_F(CollisionBodyResponseSolverTest, TouchingPairClosingExchangesWithoutMoving) {
    auto a = makeContactBody(vec3(-0.5f, 0, 0), vec3(1.5f, 0, 0));
    a.restitution_ = 1.0f;
    const auto bodies = solve({a, makeContactBody(vec3(0.5f, 0, 0), vec3(0.5f, 0, 0))});
    EXPECT_EQ(bodies[0].position_, vec3(-0.5f, 0, 0));
    EXPECT_EQ(bodies[1].position_, vec3(0.5f, 0, 0));
    EXPECT_EQ(bodies[0].velocity_, vec3(0.0f));
    EXPECT_EQ(bodies[1].velocity_, vec3(2, 0, 0));
    EXPECT_EQ(pairsOf(BodyContactKind::HIT).size(), 1u);
}

TEST_F(CollisionBodyResponseSolverTest, TouchingPairSeparatingReachesBothEnds) {
    const auto bodies = solve(
        {makeContactBody(vec3(-0.5f, 0, 0), vec3(-1.5f, 0, 0)),
         makeContactBody(vec3(0.5f, 0, 0), vec3(1.5f, 0, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(-1.5f, 0, 0));
    EXPECT_EQ(bodies[1].position_, vec3(1.5f, 0, 0));
    EXPECT_EQ(bodies[0].velocity_, vec3(-1, 0, 0));
    EXPECT_TRUE(pairsOf(BodyContactKind::HIT).empty());
    EXPECT_TRUE(pairsOf(BodyContactKind::HELD).empty());
}

TEST_F(CollisionBodyResponseSolverTest, TouchingPairThatSlidesApartIsReleased) {
    const auto bodies = solve(
        {makeContactBody(vec3(-0.5f, 0, 0), vec3(-0.5f, 3, 0)),
         makeContactBody(vec3(0.5f, 0, 0), vec3(0.5f, 0, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(-0.5f, 3, 0));
    EXPECT_TRUE(pairsOf(BodyContactKind::HELD).empty());
    EXPECT_TRUE(pairsOf(BodyContactKind::HIT).empty());
}

TEST_F(CollisionBodyResponseSolverTest, TouchingPairTravellingTogetherIsHeldAndMoves) {
    const auto bodies = solve(
        {makeContactBody(vec3(-0.5f, 0, 0), vec3(-0.5f, 3, 0)),
         makeContactBody(vec3(0.5f, 0, 0), vec3(0.5f, 3, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(-0.5f, 3, 0));
    EXPECT_EQ(bodies[1].position_, vec3(0.5f, 3, 0));
    EXPECT_EQ(pairsOf(BodyContactKind::HELD).size(), 1u);
}

// Two faces that round apart from each other every tick stay one contact:
// neither the repair nor a hit ever sees them overlap.
TEST_F(CollisionBodyResponseSolverTest, RowTravellingTogetherNeverDriftsIntoAnOverlap) {
    constexpr int kBodies = 6;
    const vec3 velocity(7.3f, 3.1f, 0.0f);
    constexpr float kDt = 1.0f / 60.0f;
    std::vector<vec3> at;
    for (int i = 0; i < kBodies; ++i) {
        at.push_back(vec3(0.6f * static_cast<float>(i) + 0.1f, 0.0f, 0.0f));
    }
    for (int tick = 0; tick < 3000; ++tick) {
        std::vector<ContactBody> row;
        for (const vec3 &position : at) {
            const vec3 end = position + velocity * kDt;
            ContactBody body = makeContactBody(end - velocity * kDt, end, vec3(0.3f));
            body.velocity_ = velocity;
            body.integratedVelocity_ = velocity;
            row.push_back(body);
        }
        const auto bodies = solve(row);
        ASSERT_EQ(m_solver.counts().repairs_, 0u) << tick;
        ASSERT_EQ(m_solver.counts().hits_, 0u) << tick;
        ASSERT_EQ(pairsOf(BodyContactKind::HELD).size(), static_cast<std::size_t>(kBodies - 1))
            << tick;
        for (int i = 0; i < kBodies; ++i) {
            at[static_cast<std::size_t>(i)] = bodies[static_cast<std::size_t>(i)].position_;
        }
    }
}

TEST_F(CollisionBodyResponseSolverTest, OneSidedMaskPassesThrough) {
    auto a = makeContactBody(vec3(-2, 0, 0), vec3(2, 0, 0));
    auto b = makeContactBody(vec3(2, 0, 0), vec3(-2, 0, 0));
    b.mask_ = kSolidLayer;
    const auto bodies = solve({a, b});
    EXPECT_EQ(bodies[0].position_, vec3(2, 0, 0));
    EXPECT_EQ(bodies[1].position_, vec3(-2, 0, 0));
    EXPECT_EQ(m_solver.counts().pairs_, 0u);
}

// A still body between two movers joins neither to the other: the second one
// is not slowed by a hit it has no part in.
TEST_F(CollisionBodyResponseSolverTest, StillBodyDoesNotCarryAStopToItsOtherNeighbour) {
    const auto bodies = solve(
        {makeContactBody(vec3(-2.5f, 0, 0), vec3(-0.5f, 0, 0)),
         makeContactBody(vec3(0, 0, 0), vec3(0, 0, 0), vec3(1, 0.5f, 0.5f)),
         makeContactBody(vec3(1.5f, 0, 0), vec3(1.5f, 3, 0))}
    );
    EXPECT_EQ(bodies[0].position_, vec3(-1.5f, 0, 0));
    EXPECT_EQ(bodies[2].position_, vec3(1.5f, 3, 0));
}

TEST_F(CollisionBodyResponseSolverTest, SharedFacesNeverAddEnergy) {
    // One bouncy body lands flat across four supported ones.
    std::vector<ContactBody> scene;
    for (const float x : {-0.5f, 0.5f}) {
        for (const float y : {-0.5f, 0.5f}) {
            auto tile = makeContactBody(vec3(x, y, 0), vec3(x, y, 0));
            tile.supported_ = true;
            tile.restitution_ = 1.0f;
            scene.push_back(tile);
        }
    }
    scene.push_back(makeContactBody(vec3(0, 0, -3), vec3(0, 0, 1), vec3(1, 1, 0.5f)));
    const auto bodies = solve(scene);
    EXPECT_EQ(bodies[4].position_, vec3(0, 0, -1));
    EXPECT_EQ(bodies[4].velocity_, vec3(0, 0, -4));

    std::mt19937 random(17u);
    const auto uniform = [&random](float low, float high) {
        return low + (high - low) * static_cast<float>(random() / 4294967296.0);
    };
    const auto energy = [](const std::vector<ContactBody> &of) {
        double sum = 0.0;
        for (const ContactBody &body : of) {
            sum += IRMath::dot(body.velocity_, body.velocity_);
        }
        return sum;
    };
    for (int seed = 0; seed < 200; ++seed) {
        std::vector<ContactBody> cluster;
        for (int x = 0; x < 3; ++x) {
            for (int y = 0; y < 3; ++y) {
                for (int z = 0; z < 3; ++z) {
                    const vec3 start(
                        static_cast<float>(x),
                        static_cast<float>(y),
                        static_cast<float>(z)
                    );
                    auto body = makeContactBody(
                        start,
                        start + vec3(uniform(-1, 1), uniform(-1, 1), uniform(-1, 1))
                    );
                    body.restitution_ = 1.0f;
                    body.friction_ = uniform(0, 1);
                    cluster.push_back(body);
                }
            }
        }
        const double before = energy(cluster);
        EXPECT_LE(energy(solve(cluster)), before * (1.0 + 1e-5)) << seed;
    }
}

// The scenes of the position-solve probe: a start overlap is placed once.
struct RepairScene {
    std::vector<ContactBody> bodies_;
    TestObstacles obstacles_;
};

RepairScene makeRepairScene(const std::string &kind, int count, unsigned seed) {
    std::mt19937 random(seed * 7919u + static_cast<unsigned>(count));
    const auto uniform = [&random](float low, float high) {
        return low + (high - low) * static_cast<float>(random() / 4294967296.0);
    };
    RepairScene scene;
    const auto add = [&scene](vec3 at, vec3 half) {
        scene.bodies_.push_back(makeContactBody(at, at, half));
        scene.bodies_.back().checkObstacles_ = true;
    };
    const float edge = 0.5f * IRMath::cbrt(static_cast<float>(count));
    for (int i = 0; i < count; ++i) {
        const float n = static_cast<float>(i);
        if (kind == "chain") {
            add(vec3(n * 0.7f, 0, 0), vec3(uniform(0.4f, 0.6f), 2, 2));
        } else if (kind == "stack") {
            const float h = uniform(0.4f, 0.6f);
            const float x = uniform(-0.1f, 0.1f);
            const float y = uniform(-0.1f, 0.1f);
            add(vec3(x, y, -h - n * 0.8f), vec3(2, 2, h));
        } else if (kind == "coincident") {
            add(vec3(0.0f), vec3(0.5f));
        } else if (kind == "enclosure") {
            add(vec3(0.0f), vec3(0.5f));
        } else if (kind == "pit") {
            const float x = uniform(-0.4f, 0.4f);
            const float y = uniform(-0.4f, 0.4f);
            const float z = uniform(-1.5f, -0.6f);
            const float hx = uniform(0.3f, 0.6f);
            const float hy = uniform(0.3f, 0.6f);
            add(vec3(x, y, z), vec3(hx, hy, uniform(0.3f, 0.6f)));
        } else {
            const float x = uniform(-edge, edge);
            const float y = uniform(-edge, edge);
            const float z = uniform(-2.0f * edge, 0.0f);
            const float hx = uniform(0.2f, 1.0f);
            const float hy = uniform(0.2f, 1.0f);
            add(vec3(x, y, z), vec3(hx, hy, uniform(0.2f, 1.0f)));
        }
    }
    scene.obstacles_.hasFloor_ = kind == "stack" || kind == "pit" || kind == "dense-floor";
    if (kind == "pit") {
        for (const float side : {-1.0f, 1.0f}) {
            scene.obstacles_.solids_.push_back(Solid{vec3(side * 3, 0, -50), vec3(2, 4, 50)});
            scene.obstacles_.solids_.push_back(Solid{vec3(0, side * 3, -50), vec3(4, 2, 50)});
        }
    }
    if (kind == "enclosure") {
        scene.obstacles_.solids_.push_back(Solid{vec3(0.0f), vec3(3.0f)});
    }
    return scene;
}

struct RepairCase {
    const char *kind_;
    int count_;
    unsigned firstSeed_;
    unsigned seeds_;
};

class CollisionBodyResponseRepairTest : public CollisionBodyResponseSolverTest,
                                        public testing::WithParamInterface<RepairCase> {};

TEST_P(CollisionBodyResponseRepairTest, PlacesEachBodyOnceClearOfEverything) {
    const RepairCase &param = GetParam();
    const auto count = static_cast<std::uint64_t>(param.count_);
    for (unsigned seed = param.firstSeed_; seed < param.firstSeed_ + param.seeds_; ++seed) {
        const RepairScene scene = makeRepairScene(param.kind_, param.count_, seed);
        const auto bodies = solve(scene.bodies_, scene.obstacles_);
        ASSERT_EQ(openOverlaps(bodies), 0) << param.kind_ << " seed " << seed;
        EXPECT_GT(m_solver.counts().repairs_, 0u) << seed;
        EXPECT_LE(m_solver.counts().repairs_, count) << seed;
        EXPECT_LE(m_solver.counts().repairTests_, count * (count - 1u) / 2u) << seed;
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            EXPECT_EQ(bodies[i].position_.x, scene.bodies_[i].start_.x);
            EXPECT_EQ(bodies[i].position_.y, scene.bodies_[i].start_.y);
            EXPECT_LE(bodies[i].position_.z, scene.bodies_[i].start_.z);
            EXPECT_EQ(
                scene.obstacles_.clearZ(bodies[i], bodies[i].position_.z),
                bodies[i].position_.z
            );
        }
    }
}

INSTANTIATE_TEST_SUITE_P(
    Scenes,
    CollisionBodyResponseRepairTest,
    testing::Values(
        RepairCase{"pit", 8, 997u, 1u},
        RepairCase{"pit", 8, 0u, 200u},
        RepairCase{"chain", 16, 0u, 20u},
        RepairCase{"chain", 128, 0u, 5u},
        RepairCase{"stack", 128, 0u, 5u},
        RepairCase{"dense", 128, 0u, 10u},
        RepairCase{"dense-floor", 128, 0u, 10u},
        RepairCase{"coincident", 128, 0u, 1u},
        RepairCase{"enclosure", 1, 0u, 1u}
    ),
    [](const testing::TestParamInfo<RepairCase> &info) {
        std::string name = std::string(info.param.kind_) + std::to_string(info.param.count_) +
                           "From" + std::to_string(info.param.firstSeed_);
        std::erase(name, '-');
        return name;
    }
);

struct SweptOutcome {
    std::vector<vec3> positions_;
    std::vector<vec3> velocities_;
    std::vector<std::array<int, 5>> contacts_;

    bool operator==(const SweptOutcome &) const = default;
};

class CollisionBodyResponseSweptTest : public CollisionBodyResponseSolverTest,
                                       public testing::WithParamInterface<int> {
  protected:
    static std::vector<ContactBody> makeScene(int count, unsigned seed) {
        std::mt19937 random(seed * 104729u + static_cast<unsigned>(count));
        const auto uniform = [&random](float low, float high) {
            return low + (high - low) * static_cast<float>(random() / 4294967296.0);
        };
        const float edge = 0.9f * IRMath::cbrt(static_cast<float>(count));
        std::vector<ContactBody> scene;
        for (int i = 0; i < count; ++i) {
            const float x = uniform(-edge, edge);
            const float y = uniform(-edge, edge);
            const vec3 start(x, y, uniform(-edge, edge));
            const float dx = uniform(-2, 2);
            const float dy = uniform(-2, 2);
            const vec3 travel(dx, dy, uniform(-2, 2));
            const float hx = uniform(0.2f, 0.6f);
            const float hy = uniform(0.2f, 0.6f);
            auto body = makeContactBody(start, start + travel, vec3(hx, hy, uniform(0.2f, 0.6f)));
            body.restitution_ = uniform(0, 1);
            body.friction_ = uniform(0, 1);
            scene.push_back(body);
        }
        return scene;
    }

    // Solves the scene with its bodies handed over in `order`, and reports
    // the result in the scene's own order.
    SweptOutcome
    outcomeOf(const std::vector<ContactBody> &scene, const std::vector<std::size_t> &order) {
        std::vector<ContactBody> handed;
        for (const std::size_t body : order) {
            handed.push_back(scene[body]);
        }
        const auto solved = solve(handed);
        SweptOutcome outcome;
        outcome.positions_.resize(scene.size());
        outcome.velocities_.resize(scene.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            outcome.positions_[order[i]] = solved[i].position_;
            outcome.velocities_[order[i]] = solved[i].velocity_;
        }
        for (const BodyPair &pair : m_solver.pairs()) {
            const int a = static_cast<int>(order[m_rows[pair.a_]]);
            const int b = static_cast<int>(order[m_rows[pair.b_]]);
            outcome.contacts_.push_back(
                {a, b, static_cast<int>(pair.kind_), pair.axis_, pair.side_}
            );
        }
        return outcome;
    }
};

TEST_P(CollisionBodyResponseSweptTest, EndsClearAndIgnoresOrderAndWorkers) {
    const int count = GetParam();
    const unsigned seeds = count >= 64 ? 40u : 200u;
    const auto allPairs =
        static_cast<std::uint64_t>(count) * static_cast<std::uint64_t>(count - 1) / 2u;
    std::vector<std::size_t> forward(static_cast<std::size_t>(count));
    std::iota(forward.begin(), forward.end(), std::size_t{0});
    const std::vector<std::size_t> reversed(forward.rbegin(), forward.rend());
    m_solver.tuning_ =
        IRJob::ParallelTuning{.minItemsToParallelize_ = 2, .minChunk_ = 1, .tasksPerWorker_ = 4};

    std::vector<SweptOutcome> inlineOutcomes;
    std::uint64_t hits = 0;
    for (unsigned seed = 0; seed < seeds; ++seed) {
        const auto scene = makeScene(count, seed);
        inlineOutcomes.push_back(outcomeOf(scene, forward));
        hits += m_solver.counts().hits_;
        ASSERT_LE(m_solver.counts().pairs_, allPairs) << seed;
        ASSERT_EQ(openOverlaps(solve(scene)), 0) << seed;
        ASSERT_EQ(outcomeOf(scene, reversed), inlineOutcomes.back()) << "reversed, seed " << seed;
    }
    EXPECT_GT(hits, 0u);

    const IRJob::JobManager jobs{4};
    for (unsigned seed = 0; seed < seeds; ++seed) {
        ASSERT_EQ(outcomeOf(makeScene(count, seed), reversed), inlineOutcomes[seed])
            << "four workers, seed " << seed;
    }
}

INSTANTIATE_TEST_SUITE_P(Sizes, CollisionBodyResponseSweptTest, testing::Values(3, 8, 16, 64, 128));

// ---- COLLISION_RESPONSE ------------------------------------------------

constexpr float kGravity = 60.0f;

struct Body {
    vec3 position_ = vec3(0.0f);
    vec3 velocity_ = vec3(0.0f);
    vec3 halfExtents_ = vec3(0.5f);
    C_CollisionResponse response_{0.0f, 0.0f, true, 0.0f};
    float gravity_ = kGravity;
    std::uint32_t mask_ = kLayer | kSolidLayer;
    bool optsIn_ = true;
    bool listens_ = false;
};

class CollisionBodyResponseTest : public testing::TestWithParam<int> {
  protected:
    explicit CollisionBodyResponseTest(int workers = 0)
        : m_jobs{workers == 0 ? nullptr : std::make_unique<IRJob::JobManager>(workers)}
        , m_response{IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()} {
        m_systemManager.registerPipeline(
            IRTime::Events::UPDATE,
            {IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
             IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
             IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
             IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
             m_response}
        );
    }

    void tick(int count = 1) {
        for (int i = 0; i < count; ++i) {
            m_systemManager.executePipeline(IRTime::Events::UPDATE);
        }
    }

    static EntityId spawn(const Body &spec) {
        const EntityId body = IREntity::createEntity(
            C_LocalTransform{spec.position_},
            C_Velocity3D{spec.velocity_},
            C_Acceleration3D{0.0f, 0.0f, spec.gravity_},
            C_ColliderIso3DAABB{spec.halfExtents_},
            C_CollisionLayer{kLayer, spec.mask_, true},
            spec.response_
        );
        if (spec.optsIn_) {
            IREntity::setComponent(body, C_BodyContactResponse{});
        }
        if (spec.listens_) {
            IREntity::setComponent(body, C_ContactEvent{});
        }
        return body;
    }

    void destroy(EntityId entity) {
        IREntity::destroyEntity(entity);
        m_entityManager.destroyMarkedEntities();
    }

    // Unit bodies standing on each other. Only the lowest has a floor, at
    // z = 0, unless `allHaveFloor`.
    static std::vector<EntityId> spawnPile(int height, bool allHaveFloor = false) {
        std::vector<EntityId> pile;
        for (int level = 0; level < height; ++level) {
            Body body;
            body.position_ = vec3(0.1f, 0.2f, -0.5f - static_cast<float>(level));
            body.response_ = C_CollisionResponse{0.0f, 0.5f, true};
            body.response_.hasFloor_ = allHaveFloor || level == 0;
            pile.push_back(spawn(body));
        }
        return pile;
    }

    bool sleepAll(const std::vector<EntityId> &bodies, int limit = 400) {
        const auto asleep = [](EntityId body) { return IRPrefab::Collision::isSleeping(body); };
        for (int i = 0; i < limit && !std::all_of(bodies.begin(), bodies.end(), asleep); ++i) {
            tick();
        }
        return std::all_of(bodies.begin(), bodies.end(), asleep);
    }

    static vec3 local(EntityId body) {
        return IREntity::getComponent<C_LocalTransform>(body).translation_;
    }
    static vec3 world(EntityId body) {
        return IREntity::getComponent<C_WorldTransform>(body).translation_;
    }
    static vec3 velocity(EntityId body) {
        return IREntity::getComponent<C_Velocity3D>(body).velocity_;
    }
    static bool resting(EntityId body) {
        return IREntity::getComponent<C_CollisionResponse>(body).resting_;
    }

    IRPrefab::Collision::BodyContactCounts counts() const {
        return IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(m_response)
            ->bodyContacts();
    }

    static std::size_t recordsBetween(EntityId self, EntityId other) {
        const auto &records = IREntity::singleton<C_ContactBuffer>().records_;
        return static_cast<std::size_t>(
            std::count_if(records.begin(), records.end(), [&](const auto &record) {
                return record.self_ == self && record.other_ == other;
            })
        );
    }

    IRTime::TimeManager m_timeManager;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    std::unique_ptr<IRJob::JobManager> m_jobs;
    IRSystem::SystemId m_response;
};

using ResponseSystem = IRSystem::System<IRSystem::COLLISION_RESPONSE>;

void checkContactStorage(bool control, bool indexed, int distant) {
    IRTime::TimeManager time;
    IREntity::EntityManager entities;
    IRSystem::SystemManager systems;
    ResponseSystem system;
    if (indexed)
        system.directSolidLimit_ = 0;
    std::array<std::size_t, 2> allocations{};
    const auto id = IRSystem::createSystem<
        C_LocalTransform,
        C_WorldTransform,
        C_Velocity3D,
        C_ColliderIso3DAABB,
        C_CollisionLayer,
        C_CollisionResponse>(
        "CollisionResponse",
        [&](EntityId entity,
            C_LocalTransform &local,
            C_WorldTransform &world,
            C_Velocity3D &velocity,
            const C_ColliderIso3DAABB &box,
            const C_CollisionLayer &layer,
            C_CollisionResponse &response) {
            const IRTest::AllocationCounter counter;
            system.tick(entity, local, world, velocity, box, layer, response);
            allocations[system.class_] += counter.allocations();
        },
        [&] {
            system.beginTick();
            system.bodyRowsByWorker_[0].reserve(6);
            if (!indexed)
                system.contactsByWorker_[0].reserve(8);
            if (control)
                system.bodySolidContactsByWorker_[0].reserve(32);
        },
        [&] { system.endTick(); }
    );
    systems.recordEngineSystemId(IRSystem::COLLISION_RESPONSE, id);
    IRSystem::setSystemCadenceClassed(id, true);
    IRSystem::setCadenceClass(1, 1);
    systems.registerPipeline(
        IRTime::UPDATE,
        {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(), id}
    );
    IREntity::singletonEntity<C_ContactBuffer>();
    const auto solid = [](vec3 position) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kSolidLayer, kLayer, true},
            C_ContactEvent{}
        );
    };
    for (int i = 0; i < distant; ++i)
        solid(vec3(100 + 4 * i, 0, 1));
    std::vector<EntityId> bodies, supports;
    for (int i = 0; i < 6; ++i) {
        const float x = 4.0f * i;
        const auto body = IREntity::createEntity(
            C_LocalTransform{vec3(x, 0, 0)},
            C_Velocity3D{0, 0, 1},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kLayer, kSolidLayer, true},
            C_CollisionResponse{0, 0, true},
            C_BodyContactResponse{},
            C_ContactEvent{}
        );
        if (i >= 3)
            IREntity::setComponent(body, IRComponents::C_CadenceClass<1>{});
        bodies.push_back(body);
        supports.push_back(solid(vec3(x, 0, 1)));
    }
    systems.executePipeline(IRTime::UPDATE);
    EXPECT_EQ(allocations[0], 0u);
    EXPECT_EQ(allocations[1], 0u);
    ASSERT_EQ(system.bodyRows_.size(), 6u);
    ASSERT_EQ(system.sleepResultsByWorker_[0].size(), 6u);
    EXPECT_EQ(system.sleepSupportsByWorker_[0], supports);
    const auto &pending = IREntity::singleton<C_ContactBuffer>().responsePending_;
    ASSERT_EQ(pending.size(), 12u);
    if (!control) {
        EXPECT_LE(system.bodySolidContactsByWorker_[0].capacity(), 6u);
        EXPECT_LE(system.bodyRecords_.size(), 12u);
        EXPECT_LE(system.contactsByWorker_[0].capacity(), indexed ? 1u : 64u);
    }
    for (std::size_t i = 0; i < 6; ++i) {
        const auto &row = system.bodyRows_[i];
        EXPECT_EQ(row.entity_, bodies[i]);
        ASSERT_EQ(row.contacts_.count_, 1u);
        const auto &hit =
            system.bodySolidContactsByWorker_[row.contacts_.worker_].at(row.contacts_.offset_);
        EXPECT_EQ(hit.solid_, supports[i]);
        EXPECT_EQ(hit.solidLayer_, kSolidLayer);
        EXPECT_EQ(
            hit.solidFlags_,
            IRPrefab::ColliderIndex::kSolid | IRPrefab::ColliderIndex::kAwake |
                IRPrefab::ColliderIndex::kListener
        );
        EXPECT_EQ(hit.axis_, 2);
        EXPECT_EQ(hit.sign_, -1);
        const auto &result = system.sleepResultsByWorker_[0][i];
        EXPECT_EQ(result.entity_, bodies[i]);
        EXPECT_EQ(result.supportOffset_, i);
        EXPECT_EQ(result.supportCount_, 1u);
        EXPECT_EQ(result.class_, i / 3);
        for (int side = 0; side < 2; ++side) {
            const auto &record = pending[2 * i + side];
            EXPECT_EQ(record.self_, side ? supports[i] : bodies[i]);
            EXPECT_EQ(record.other_, side ? bodies[i] : supports[i]);
            EXPECT_EQ(record.axis_, 2);
            EXPECT_EQ(record.sign_, side ? 1 : -1);
            EXPECT_EQ(record.time_, -1.0f);
            EXPECT_EQ(record.clock_, i / 3);
            EXPECT_EQ(record.selfLayer_, side ? kSolidLayer : kLayer);
            EXPECT_EQ(record.otherLayer_, side ? kLayer : kSolidLayer);
        }
        EXPECT_EQ(row.local_->translation_, vec3(4.0f * i, 0, 0));
        EXPECT_EQ(row.world_->translation_, row.local_->translation_);
        EXPECT_TRUE(row.response_->resting_);
        EXPECT_EQ(row.velocity_->velocity_, vec3(0));
    }
    if (indexed) {
        for (int i = 0; i < 7; ++i)
            solid(vec3(20, 0, 1));
        for (auto body : bodies)
            IREntity::getComponent<C_Velocity3D>(body).velocity_ = vec3(0, 0, 1);
        systems.executePipeline(IRTime::UPDATE);
        EXPECT_EQ(allocations[0], 0u);
        EXPECT_EQ(allocations[1], 0u);
        ASSERT_EQ(system.bodyRows_.size(), 6u);
        EXPECT_EQ(system.bodyRows_.back().contacts_.count_, 8u);
        EXPECT_EQ(system.sleepSupportsByWorker_[0].size(), 13u);
        EXPECT_EQ(pending.size(), 26u);
    }
    for (auto body : bodies)
        IREntity::destroyEntity(body);
    entities.destroyMarkedEntities();
    systems.executePipeline(IRTime::UPDATE);
    EXPECT_TRUE(system.bodyRows_.empty());
    EXPECT_TRUE(system.bodySolidContactsByWorker_[0].empty());
    EXPECT_TRUE(pending.empty());
}

TEST(CollisionBodyResponseScratch, RetainsBothClassesWithoutRowGrowth) {
    checkContactStorage(true, false, 0);
    checkContactStorage(false, false, 0);
}

TEST(CollisionBodyResponseScratch, OnlyLocalSolidsContributeToRetainedCapacity) {
    checkContactStorage(false, false, 5);
    checkContactStorage(false, false, 50);
    checkContactStorage(false, true, 80);
    checkContactStorage(false, true, 800);
}

TEST_F(CollisionBodyResponseTest, HeldSweepCanReplaceOneSupportWithEightSideContacts) {
    auto &system = *IRSystem::getSystemParams<ResponseSystem>(m_response);
    system.directSolidLimit_ = 0;
    Body spec;
    spec.gravity_ = 0;
    spec.response_ = C_CollisionResponse{0, 0, true};
    spec.position_ = vec3(-1, -1, -1) * static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    spec.velocity_ = vec3(1);
    spawn(spec);
    const auto solid = [](vec3 position) {
        return IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kSolidLayer, kLayer, true}
        );
    };
    solid(vec3(0, 0, 1));
    std::vector<EntityId> walls;
    for (int i = 0; i < 8; ++i)
        walls.push_back(solid(vec3(1, 0, -4)));
    tick();
    ASSERT_EQ(system.bodyRows_.size(), 1u);
    const auto &range = system.bodyRows_[0].contacts_;
    ASSERT_EQ(range.count_, 1u);
    ResponseSystem::BodyObstacles{system}.resolveHeldAt(system.bodies_[0], -4.0f);
    ASSERT_EQ(range.count_, walls.size());
    for (std::size_t i = 0; i < walls.size(); ++i) {
        const auto &hit = system.bodySolidContactsByWorker_[range.worker_].at(range.offset_ + i);
        EXPECT_EQ(hit.solid_, walls[i]);
        EXPECT_EQ(hit.axis_, 0);
        EXPECT_EQ(hit.sign_, -1);
    }
}

TEST(CollisionBodyResponseScratch, ParallelRowsKeepTheirOwnTies) {
    for (int workers : {0, 2}) {
        IRTime::TimeManager time;
        IREntity::EntityManager entities;
        IRSystem::SystemManager systems;
        IRJob::JobManager jobs(workers);
        const auto id = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>();
        systems.registerPipeline(
            IRTime::UPDATE,
            {IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(), id}
        );
        std::vector<EntityId> bodies, supports;
        for (int i = 0; i < 600; ++i) {
            const float x = 4.0f * i;
            bodies.push_back(
                IREntity::createEntity(
                    C_LocalTransform{vec3(x, 0, 0)},
                    C_Velocity3D{0, 0, 1},
                    C_ColliderIso3DAABB{vec3(0.5f)},
                    C_CollisionLayer{kLayer, kSolidLayer, true},
                    C_CollisionResponse{0, 0, true},
                    C_BodyContactResponse{}
                )
            );
            for (int j = 0; j < 2; ++j)
                supports.push_back(
                    IREntity::createEntity(
                        C_LocalTransform{vec3(x, 0, 1)},
                        C_ColliderIso3DAABB{vec3(0.5f)},
                        C_CollisionLayer{kSolidLayer, kLayer, true}
                    )
                );
        }
        systems.executePipeline(IRTime::UPDATE);
        const auto &system = *IRSystem::getSystemParams<ResponseSystem>(id);
        ASSERT_EQ(system.bodyRows_.size(), 600u);
        std::size_t retained = 0;
        for (const auto &slot : system.bodySolidContactsByWorker_)
            retained += slot.capacity();
        EXPECT_LE(retained, 1200u);
        for (const auto &slot : system.contactsByWorker_)
            EXPECT_EQ(slot.capacity(), 2u);
        for (const auto &row : system.bodyRows_) {
            const auto i = static_cast<std::size_t>(row.world_->translation_.x / 4);
            ASSERT_LT(i, bodies.size());
            EXPECT_EQ(row.entity_, bodies[i]);
            EXPECT_TRUE(row.response_->resting_);
            EXPECT_EQ(row.velocity_->velocity_, vec3(0));
            EXPECT_EQ(row.local_->translation_, vec3(4 * i, 0, 0));
            ASSERT_EQ(row.contacts_.count_, 2u);
            for (int j = 0; j < 2; ++j)
                EXPECT_EQ(
                    system.bodySolidContactsByWorker_[row.contacts_.worker_]
                        .at(row.contacts_.offset_ + j)
                        .solid_,
                    supports[2 * i + j]
                );
        }
    }
}

TEST_F(CollisionBodyResponseTest, EqualBodiesMeetingHeadOnBounceApart) {
    Body left;
    left.position_ = vec3(-2, 0, 0);
    left.velocity_ = vec3(6, 0, 0);
    left.gravity_ = 0.0f;
    left.response_ = C_CollisionResponse{1.0f, 0.0f, true};
    Body right = left;
    right.position_ = vec3(2, 0, 0);
    right.velocity_ = vec3(-6, 0, 0);
    const EntityId a = spawn(left);
    const EntityId b = spawn(right);
    for (int i = 0; i < 60; ++i) {
        tick();
        ASSERT_GE(world(b).x - world(a).x, 1.0f - 1e-5f) << i;
    }
    EXPECT_EQ(velocity(a), vec3(-6, 0, 0));
    EXPECT_EQ(velocity(b), vec3(6, 0, 0));
    EXPECT_NEAR(world(a).x, -world(b).x, 1e-5f);
}

TEST_F(CollisionBodyResponseTest, MovingBodyHandsItsVelocityToARestingOne) {
    Body resting;
    resting.position_ = vec3(0, 0, -0.5f);
    resting.response_ = C_CollisionResponse{1.0f, 0.0f, true, 0.0f};
    Body mover = resting;
    mover.position_ = vec3(-3, 0, -0.5f);
    mover.velocity_ = vec3(12, 0, 0);
    const EntityId hit = spawn(resting);
    const EntityId hitter = spawn(mover);
    tick(30);
    EXPECT_EQ(velocity(hitter).x, 0.0f);
    EXPECT_EQ(velocity(hit).x, 12.0f);
    EXPECT_GT(world(hit).x, 1.0f);
    EXPECT_EQ(world(hit).z, -0.5f);
}

// Opt-in is per pair: with no opt-in, one opt-in, or one mask, both bodies
// end bit for bit where each would alone.
TEST_F(CollisionBodyResponseTest, PairThatDidNotBothOptInPassesThrough) {
    const auto run = [this](bool left, bool right, std::uint32_t rightMask) {
        Body a;
        a.position_ = vec3(-2.1f, 0, -0.5f);
        a.velocity_ = vec3(7, 0, 0);
        a.optsIn_ = left;
        Body b = a;
        b.position_ = vec3(2.3f, 0, -0.5f);
        b.velocity_ = vec3(-9, 0, 0);
        b.optsIn_ = right;
        b.mask_ = rightMask;
        const EntityId first = spawn(a);
        const EntityId second = spawn(b);
        tick(40);
        const std::array<vec3, 4>
            result{world(first), world(second), velocity(first), velocity(second)};
        destroy(first);
        destroy(second);
        tick();
        return result;
    };
    const auto none = run(false, false, kLayer | kSolidLayer);
    EXPECT_EQ(counts().bodies_, 0u);
    EXPECT_GT(none[0].x, 2.0f);
    EXPECT_EQ(run(true, false, kLayer | kSolidLayer), none);
    EXPECT_EQ(run(true, true, kSolidLayer), none);
    EXPECT_NE(run(true, true, kLayer | kSolidLayer), none);
}

// The swept paths cross, but never at the same moment.
TEST_F(CollisionBodyResponseTest, PathsCrossingAtDifferentTimesLeaveNoRecord) {
    constexpr float kTicksPerSecond = 60.0f;
    Body across;
    across.position_ = vec3(-2, 0, 0);
    across.gravity_ = 0.0f;
    across.response_ = C_CollisionResponse{1.0f, 0.0f, false};
    across.listens_ = true;
    Body along = across;
    along.position_ = vec3(0, -10, 0);
    const EntityId a = spawn(across);
    const EntityId b = spawn(along);
    tick();
    IREntity::getComponent<C_Velocity3D>(a).velocity_ = vec3(4.0f * kTicksPerSecond, 0, 0);
    IREntity::getComponent<C_Velocity3D>(b).velocity_ = vec3(0, 11.0f * kTicksPerSecond, 0);
    for (int i = 0; i < 2; ++i) {
        tick();
        EXPECT_TRUE(IREntity::singleton<C_ContactBuffer>().records_.empty()) << i;
        EXPECT_EQ(counts().hits_, 0u) << i;
        if (i == 0) {
            EXPECT_EQ(counts().pairs_, 1u);
            // Exactly where integration alone puts them.
            const vec3 dt(IRTime::deltaTime(IRTime::Events::UPDATE));
            EXPECT_EQ(world(a), across.position_ + velocity(a) * dt);
            EXPECT_EQ(world(b), along.position_ + velocity(b) * dt);
        }
    }
    EXPECT_EQ(velocity(a), vec3(4.0f * kTicksPerSecond, 0, 0));
    EXPECT_EQ(velocity(b), vec3(0, 11.0f * kTicksPerSecond, 0));
}

TEST_F(CollisionBodyResponseTest, BodiesWithoutTheTagDoNoBatchWork) {
    for (int i = 0; i < 8; ++i) {
        Body body;
        body.position_ = vec3(0.3f * static_cast<float>(i), 0, -0.5f);
        body.optsIn_ = false;
        spawn(body);
    }
    tick(5);
    EXPECT_EQ(counts().bodies_, 0u);
    EXPECT_EQ(counts().pairs_, 0u);
}

TEST_F(CollisionBodyResponseTest, ThreeHighStackIsBitIdenticalWhileAwakeAndAsleep) {
    const std::vector<EntityId> pile = spawnPile(3);
    tick();
    std::vector<std::array<vec3, 2>> rested;
    for (const EntityId body : pile) {
        EXPECT_TRUE(resting(body));
        rested.push_back({local(body), world(body)});
    }
    EXPECT_EQ(world(pile[2]).z, -2.5f);
    for (int i = 0; i < 600; ++i) {
        // A wake keeps the first half of the run awake.
        if (i < 300 && i % 20 == 0) {
            IRPrefab::Collision::wake(pile[0]);
            for (const EntityId body : pile) {
                IREntity::singleton<IRComponents::C_ColliderIndex>().sleepEvidence_.erase(body);
            }
        }
        tick();
        for (std::size_t level = 0; level < pile.size(); ++level) {
            ASSERT_EQ(local(pile[level]), rested[level][0]) << "tick " << i << " level " << level;
            ASSERT_EQ(world(pile[level]), rested[level][1]) << "tick " << i << " level " << level;
            ASSERT_EQ(velocity(pile[level]), vec3(0.0f)) << "tick " << i << " level " << level;
        }
        if (i < 300) {
            ASSERT_FALSE(IRPrefab::Collision::isSleeping(pile[0])) << i;
        }
    }
    for (const EntityId body : pile) {
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
    }
    EXPECT_EQ(counts().bodies_, 0u);
}

TEST_F(CollisionBodyResponseTest, DroppedPileComesToRestAndSleeps) {
    std::vector<EntityId> bodies;
    for (int i = 0; i < 12; ++i) {
        Body body;
        body.position_ = vec3(
            0.37f * static_cast<float>(i % 3),
            0.29f * static_cast<float>(i % 4),
            -1.0f - 1.4f * static_cast<float>(i)
        );
        body.halfExtents_ = vec3(0.4f + 0.05f * static_cast<float>(i % 3));
        body.response_ = C_CollisionResponse{0.3f, 0.5f, true, 0.0f};
        bodies.push_back(spawn(body));
    }
    EXPECT_TRUE(sleepAll(bodies, 3000));
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        for (std::size_t j = i + 1; j < bodies.size(); ++j) {
            const auto &a = IREntity::getComponent<C_ColliderIso3DAABB>(bodies[i]).halfExtents_;
            const auto &b = IREntity::getComponent<C_ColliderIso3DAABB>(bodies[j]).halfExtents_;
            const vec3 apart = IRMath::abs(world(bodies[i]) - world(bodies[j])) - (a + b);
            EXPECT_GE(IRMath::max(apart.x, IRMath::max(apart.y, apart.z)), -1e-5f) << i << " " << j;
        }
    }
}

TEST_F(CollisionBodyResponseTest, HitWakesTheSleeperAndItsPileWhichSleepsAgain) {
    const std::vector<EntityId> pile = spawnPile(3, true);
    ASSERT_TRUE(sleepAll(pile));
    Body mover;
    mover.position_ = vec3(-1.4f, 0.2f, -1.5f);
    mover.velocity_ = vec3(60, 0, 0);
    mover.gravity_ = 0.0f;
    const EntityId hitter = spawn(mover);
    const vec3 before = world(pile[1]);
    tick();
    for (const EntityId body : pile) {
        EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    }
    EXPECT_EQ(world(pile[1]), before);
    EXPECT_GT(velocity(pile[1]).x, 0.0f);
    EXPECT_LT(velocity(hitter).x, 60.0f);
    destroy(hitter);
    EXPECT_TRUE(sleepAll(pile, 2000));
}

TEST_F(CollisionBodyResponseTest, BodyStandingOnASleeperLetsItSleep) {
    const std::vector<EntityId> pile = spawnPile(2);
    ASSERT_TRUE(sleepAll({pile[0]}));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(pile[1]));
    for (int i = 0; i < 40; ++i) {
        tick();
        ASSERT_TRUE(IRPrefab::Collision::isSleeping(pile[0])) << i;
    }
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(pile[1]));
}

TEST_F(CollisionBodyResponseTest, WakingASupportWakesWhatSleepsOnIt) {
    const std::vector<EntityId> pile = spawnPile(3);
    ASSERT_TRUE(sleepAll(pile));
    destroy(pile[0]);
    tick(2);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(pile[1]));
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(pile[2]));
    EXPECT_GT(world(pile[1]).z, -1.5f);
}

// The lift passes a sleeper that no body's own path reaches, so the batch never
// holds it.
TEST_F(CollisionBodyResponseTest, RepairLiftsOverASleeperBeyondEveryPath) {
    Body sleeper;
    sleeper.position_ = vec3(0, 0, -3.0f);
    sleeper.response_.floorZ_ = -2.5f;
    const EntityId high = spawn(sleeper);
    ASSERT_TRUE(sleepAll({high}));

    Body pillar;
    pillar.position_ = vec3(0, 0, -1.2f);
    pillar.halfExtents_ = vec3(0.5f, 0.5f, 1.2f);
    pillar.gravity_ = 0.0f;
    Body inside;
    inside.position_ = vec3(0, 0, -0.75f);
    inside.gravity_ = 0.0f;
    const EntityId low = spawn(pillar);
    const EntityId lifted = spawn(inside);
    tick();
    EXPECT_EQ(counts().bodies_, 2u);
    EXPECT_EQ(counts().repairs_, 1u);
    EXPECT_EQ(world(low), pillar.position_);
    EXPECT_EQ(world(high), sleeper.position_);
    EXPECT_EQ(world(lifted), vec3(0, 0, -4.0f));
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(high));
}

TEST_F(CollisionBodyResponseTest, RiderCrossesFromABodyOntoAFlushSolid) {
    Body platform;
    platform.position_ = vec3(0, 0, -0.5f);
    spawn(platform);
    IREntity::createEntity(
        C_LocalTransform{vec3(2, 0, -0.5f)},
        C_ColliderIso3DAABB{vec3(1.5f, 0.5f, 0.5f)},
        C_CollisionLayer{kSolidLayer, kLayer, true}
    );
    Body rider;
    rider.position_ = vec3(0, 0, -1.5f);
    rider.velocity_ = vec3(5, 0, 0);
    const EntityId body = spawn(rider);
    tick(20);
    EXPECT_GT(world(body).x, 1.5f);
    EXPECT_EQ(world(body).z, -1.5f);
    EXPECT_EQ(velocity(body).x, 5.0f);
}

TEST_F(CollisionBodyResponseTest, EachListeningSideGetsOneRecordThroughEnterStayAndExit) {
    for (const bool lowListens : {true, false}) {
        Body standing;
        standing.position_ = vec3(0, 0, -0.5f);
        standing.listens_ = lowListens;
        const EntityId low = spawn(standing);
        Body above = standing;
        above.position_ = vec3(0, 0, -1.5f);
        above.listens_ = !lowListens;
        const EntityId high = spawn(above);
        const EntityId listener = lowListens ? low : high;
        const EntityId other = lowListens ? high : low;
        int enters = 0;
        int exits = 0;
        const auto step = [&](std::size_t expected) {
            tick();
            const auto &event = IREntity::getComponent<C_ContactEvent>(listener);
            enters += event.entered_ ? 1 : 0;
            exits += event.exited_ ? 1 : 0;
            EXPECT_EQ(recordsBetween(listener, other), expected);
            EXPECT_EQ(recordsBetween(other, listener), 0u);
        };
        for (int i = 0; i < 20; ++i) {
            step(1u);
        }
        EXPECT_EQ(enters, 1);
        EXPECT_EQ(exits, 0);
        IREntity::getComponent<C_Velocity3D>(high).velocity_ = vec3(0, 0, -20);
        for (int i = 0; i < 10; ++i) {
            tick();
            const auto &event = IREntity::getComponent<C_ContactEvent>(listener);
            enters += event.entered_ ? 1 : 0;
            exits += event.exited_ ? 1 : 0;
        }
        EXPECT_EQ(enters, 1);
        EXPECT_EQ(exits, 1);
        destroy(low);
        destroy(high);
        tick(2);
    }
}

// One crowded scene: bodies raining into a walled box.
struct RainState {
    std::vector<vec3> world_;
    std::vector<vec3> velocity_;
    std::vector<int> resting_;
    std::vector<int> sleeping_;

    bool operator==(const RainState &) const = default;
};

class CollisionBodyResponseRain : public CollisionBodyResponseTest {
  public:
    explicit CollisionBodyResponseRain(int workers)
        : CollisionBodyResponseTest{workers} {
        for (const float side : {-1.0f, 1.0f}) {
            wall(vec3(side * 4.0f, 0, -50), vec3(1, 5, 50));
            wall(vec3(0, side * 4.0f, -50), vec3(5, 1, 50));
        }
    }
    void TestBody() override {}

    // Creates the bodies in the given order; `splitArchetypes` also gives
    // every third one a listener.
    std::vector<RainState> run(bool reversed, bool splitArchetypes, int ticks) {
        constexpr int kBodies = 60;
        std::vector<EntityId> bodies(kBodies);
        for (int n = 0; n < kBodies; ++n) {
            const int i = reversed ? kBodies - 1 - n : n;
            const float f = static_cast<float>(i);
            Body body;
            body.position_ = vec3(
                -2.0f + 1.3f * static_cast<float>(i % 4) + 0.01f * f,
                -2.0f + 1.3f * static_cast<float>((i / 4) % 4) - 0.01f * f,
                -1.0f - 0.45f * f
            );
            body.velocity_ =
                vec3(static_cast<float>(i % 5) - 2.0f, static_cast<float>(i % 7) - 3.0f, 0);
            body.halfExtents_ = vec3(0.3f + 0.05f * static_cast<float>(i % 5));
            body.response_ = C_CollisionResponse{
                0.1f * static_cast<float>(i % 6),
                0.1f * static_cast<float>(i % 4),
                true,
                0.0f
            };
            body.listens_ = splitArchetypes && i % 3 == 0;
            bodies[static_cast<std::size_t>(i)] = spawn(body);
        }
        std::vector<RainState> states;
        for (int t = 0; t < ticks; ++t) {
            tick();
            hits_ += counts().hits_;
            repairs_ += counts().repairs_;
            if (t % 50 != 49) {
                continue;
            }
            RainState state;
            for (const EntityId body : bodies) {
                state.world_.push_back(world(body));
                state.velocity_.push_back(velocity(body));
                state.resting_.push_back(resting(body) ? 1 : 0);
                state.sleeping_.push_back(IRPrefab::Collision::isSleeping(body) ? 1 : 0);
            }
            states.push_back(state);
        }
        return states;
    }

    std::uint64_t hits_ = 0;
    std::uint64_t repairs_ = 0;

  private:
    static void wall(vec3 at, vec3 half) {
        IREntity::createEntity(
            C_LocalTransform{at},
            C_ColliderIso3DAABB{half},
            C_CollisionLayer{kSolidLayer, kLayer, true}
        );
    }
};

TEST(CollisionBodyResponseOrderTest, CrowdIgnoresCreationOrderArchetypesAndWorkers) {
    constexpr int kTicks = 900;
    std::vector<RainState> expected;
    {
        CollisionBodyResponseRain rain{0};
        expected = rain.run(false, false, kTicks);
        EXPECT_GT(rain.hits_, 100u);
        // Nothing starts overlapped, so nothing is ever teleported apart.
        EXPECT_EQ(rain.repairs_, 0u);
    }
    for (const vec3 &position : expected.back().world_) {
        EXPECT_LE(position.z, 0.0f);
        EXPECT_LT(IRMath::abs(position.x), 3.0f);
        EXPECT_LT(IRMath::abs(position.y), 3.0f);
    }
    EXPECT_GT(std::count(expected.back().sleeping_.begin(), expected.back().sleeping_.end(), 1), 0);
    for (const int workers : {0, 2, 4}) {
        for (const bool reversed : {false, true}) {
            CollisionBodyResponseRain rain{workers};
            EXPECT_EQ(rain.run(reversed, true, kTicks), expected)
                << workers << " workers, reversed " << reversed;
        }
    }
}

} // namespace
