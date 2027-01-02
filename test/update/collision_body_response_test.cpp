#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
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
#include <atomic>
#include <cstdint>
#include <list>
#include <memory>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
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
        registerUpdate(m_response);
    }

    // The UPDATE pipeline with `response` in COLLISION_RESPONSE's place.
    void registerUpdate(IRSystem::SystemId response) {
        std::list<IRSystem::SystemId> pipeline = m_beforeResponse;
        pipeline.push_back(response);
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, std::move(pipeline));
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
        return responseSystem().bodyContacts();
    }

    IRSystem::System<IRSystem::COLLISION_RESPONSE> &responseSystem() const {
        return *IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
            m_response
        );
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
    std::list<IRSystem::SystemId> m_beforeResponse{
        IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
        IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
        IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
        IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()
    };
};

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
    for (const auto &rows : responseSystem().bodyRowsByWorker_) {
        EXPECT_EQ(rows.capacity(), 0u);
    }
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

// ---- The batch's storage -----------------------------------------------

using Response = IRSystem::System<IRSystem::COLLISION_RESPONSE>;

// A creation can take a snapshot of the system it reaches by its params.
static_assert(std::is_copy_constructible_v<Response>);
static_assert(std::is_copy_assignable_v<Response>);
static_assert(std::is_nothrow_move_constructible_v<Response>);
static_assert(std::is_nothrow_move_assignable_v<Response>);

// True when an aggregate initializer takes values of these members' types in
// this order.
template <auto... Members>
concept ResponseInitializesInOrder = requires {
    Response{std::declval<std::remove_cvref_t<decltype(std::declval<Response &>().*Members)>>()...};
};

// A creation can also build the system from its members by position, so a new
// member goes after these.
static_assert(ResponseInitializesInOrder<
              &Response::contactTolUlps_,
              &Response::deltaTime_,
              &Response::class_,
              &Response::rows_,
              &Response::pairs_,
              &Response::queriedCandidates_,
              &Response::index_,
              &Response::contactBuffer_,
              &Response::deliverContacts_,
              &Response::solidCount_,
              &Response::directSolidLimit_,
              &Response::directSolids_,
              &Response::candidatesByWorker_,
              &Response::hitsByWorker_,
              &Response::solidsByWorker_,
              &Response::contactsByWorker_,
              &Response::contactRecordsByWorker_,
              &Response::sleepResultsByWorker_,
              &Response::sleepSupportsByWorker_,
              &Response::wakeIdsByWorker_,
              &Response::reachableSleepersByWorker_,
              &Response::sleeperWakes_,
              &Response::countsByWorker_,
              &Response::queryNodes_,
              &Response::queryNodeLengths_,
              &Response::queryChunks_,
              &Response::queryTuning_,
              &Response::bodyRecords_,
              &Response::useDirectSolids_,
              &Response::resolveBodies_,
              &Response::bodyRowsByWorker_,
              &Response::bodySolidContactsByWorker_,
              &Response::bodyNeighborsByWorker_,
              &Response::bodyRows_,
              &Response::bodyNeighbors_,
              &Response::standingBodies_,
              &Response::bodies_,
              &Response::bodySupports_,
              &Response::bodyWakes_,
              &Response::bodySolver_>);

// One collection's storage, summed over the executors.
struct StorageView {
    std::size_t capacity_ = 0;
    std::size_t written_ = 0;
};

template <typename Entry> StorageView storageOf(const std::vector<std::vector<Entry>> &byWorker) {
    StorageView view;
    for (const std::vector<Entry> &entries : byWorker) {
        view.capacity_ += entries.capacity();
        view.written_ += entries.size();
    }
    return view;
}

template <typename Entry>
std::vector<EntityId> gathered(const std::vector<std::vector<Entry>> &byWorker) {
    std::vector<EntityId> ids;
    for (const std::vector<Entry> &entries : byWorker) {
        for (const Entry &entry : entries) {
            ids.push_back(entry.entity_);
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

// What one collection's writes did inside the per-body calls of one executor.
struct StorageUse {
    std::size_t writes_ = 0;
    std::size_t growths_ = 0;

    void add(const StorageView &before, const StorageView &after) {
        writes_ += after.written_ - before.written_;
        growths_ += after.capacity_ != before.capacity_ ? 1u : 0u;
    }
};

// Runs the response's own hooks in its place in the pipeline, one body at a
// time, and measures each collection around each body's call on the thread that
// makes it. With workers, every other body runs on worker 1.
class CollisionBodyResponseStorageTest : public CollisionBodyResponseTest {
  protected:
    explicit CollisionBodyResponseStorageTest(int workers = GetParam())
        : CollisionBodyResponseTest{workers} {
        registerUpdate(IRSystem::createFrameSystem("MeasuredBodyBatch", [this]() { respond(); }));
    }

    EntityId add(const Body &spec) {
        m_bodies.push_back(spawn(spec));
        return m_bodies.back();
    }

    void remove(EntityId body) {
        std::erase(m_bodies, body);
        destroy(body);
    }

    static Body floating(vec3 position, vec3 velocity = vec3(0.0f)) {
        Body body;
        body.position_ = position;
        body.velocity_ = velocity;
        body.gravity_ = 0.0f;
        body.response_ = C_CollisionResponse{0.0f, 0.0f, true};
        return body;
    }

    // The sum over the executors.
    StorageUse rows() const {
        return total(m_rows);
    }
    StorageUse neighbors() const {
        return total(m_neighbors);
    }

    std::vector<EntityId> m_bodies;
    std::array<StorageUse, 2> m_rows{};
    std::array<StorageUse, 2> m_neighbors{};
    // What the last update's rows gathered, before the solve.
    std::vector<EntityId> m_gatheredRows;
    std::vector<EntityId> m_gatheredNeighbors;

  private:
    static StorageUse total(const std::array<StorageUse, 2> &uses) {
        return {uses[0].writes_ + uses[1].writes_, uses[0].growths_ + uses[1].growths_};
    }

    void respond() {
        Response &response = responseSystem();
        m_rows = {};
        m_neighbors = {};
        response.beginTick();
        bool onWorker = false;
        for (const EntityId body : m_bodies) {
            if (IRPrefab::Collision::isSleeping(body)) {
                continue;
            }
            auto &local = IREntity::getComponent<C_LocalTransform>(body);
            auto &world = IREntity::getComponent<C_WorldTransform>(body);
            auto &velocity = IREntity::getComponent<C_Velocity3D>(body);
            const auto &collider = IREntity::getComponent<C_ColliderIso3DAABB>(body);
            const auto &layer = IREntity::getComponent<C_CollisionLayer>(body);
            auto &settings = IREntity::getComponent<C_CollisionResponse>(body);
            const auto measured = [&]() {
                const auto worker = static_cast<std::size_t>(IRJob::workerId());
                const StorageView rowsBefore = storageOf(response.bodyRowsByWorker_);
                const StorageView neighborsBefore = storageOf(response.bodyNeighborsByWorker_);
                response.tick(body, local, world, velocity, collider, layer, settings);
                m_rows[worker].add(rowsBefore, storageOf(response.bodyRowsByWorker_));
                m_neighbors[worker].add(
                    neighborsBefore,
                    storageOf(response.bodyNeighborsByWorker_)
                );
            };
            if (onWorker) {
                IRJob::pinTo(1, measured);
            } else {
                measured();
            }
            onWorker = m_jobs != nullptr && !onWorker;
        }
        m_gatheredRows = gathered(response.bodyRowsByWorker_);
        m_gatheredNeighbors = gathered(response.bodyNeighborsByWorker_);
        response.endTick();
        std::vector<EntityId> solved;
        for (const Response::BodyNeighbor &neighbor : response.bodyNeighbors_) {
            solved.push_back(neighbor.entity_);
        }
        EXPECT_EQ(solved, m_gatheredNeighbors);
    }
};

INSTANTIATE_TEST_SUITE_P(
    Workers,
    CollisionBodyResponseStorageTest,
    testing::Values(0, 2),
    testing::PrintToStringParamName()
);

TEST_P(CollisionBodyResponseStorageTest, NoBodysCallGrowsTheRowsOrTheNeighbors) {
    Body sleeper;
    sleeper.position_ = vec3(0.1f, 0.2f, -0.5f);
    const EntityId low = add(sleeper);
    tick();
    EXPECT_EQ(m_gatheredRows, std::vector<EntityId>{low});
    EXPECT_EQ(rows().writes_, 1u);
    EXPECT_EQ(rows().growths_, 0u) << "first batch";
    ASSERT_TRUE(sleepAll({low}));

    add(floating(vec3(-1.4f, 0.2f, -0.5f), vec3(60, 0, 0)));
    for (int i = 1; i < 5; ++i) {
        add(floating(vec3(-1.4f, 0.2f + 5.0f * static_cast<float>(i), -0.5f), vec3(1, 0, 0)));
    }
    const std::vector<EntityId> movers(m_bodies.begin() + 1, m_bodies.end());
    tick();
    EXPECT_EQ(m_gatheredRows, movers);
    EXPECT_EQ(m_gatheredNeighbors, std::vector<EntityId>{low});
    EXPECT_EQ(rows().writes_, 5u);
    EXPECT_EQ(rows().growths_, 0u) << "five bodies after one";
    EXPECT_EQ(neighbors().writes_, 1u);
    EXPECT_EQ(neighbors().growths_, 0u) << "first neighbor";
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(low));
    EXPECT_GT(velocity(low).x, 0.0f);

    for (std::size_t i = 1; i < movers.size(); ++i) {
        remove(movers[i]);
    }
    tick();
    EXPECT_EQ(m_gatheredRows, m_bodies);
    EXPECT_TRUE(m_gatheredNeighbors.empty());
    EXPECT_EQ(counts().bodies_, 2u);
    EXPECT_EQ(rows().growths_ + neighbors().growths_, 0u);
}

// An opted-in body that is not solid is counted for the batch and never joins
// it, not even through the row it wrote while it was solid.
TEST_P(CollisionBodyResponseStorageTest, BodyThatStopsBeingSolidLeavesNoRowBehind) {
    for (int i = 0; i < 3; ++i) {
        add(floating(vec3(0, 3.0f * static_cast<float>(i), 0)));
    }
    tick();
    EXPECT_EQ(m_gatheredRows, m_bodies);
    EXPECT_EQ(counts().bodies_, 3u);
    IREntity::getComponent<C_CollisionLayer>(m_bodies[1]).isSolid_ = false;
    tick();
    EXPECT_EQ(m_gatheredRows, (std::vector<EntityId>{m_bodies[0], m_bodies[2]}));
    EXPECT_EQ(counts().bodies_, 2u);
    EXPECT_EQ(rows().writes_, 2u);
}

// The solve reads every executor's storage, so what worker 1 gathered may not
// outlive the workers.
TEST_P(CollisionBodyResponseStorageTest, UpdateWithFewerExecutorsReadsNoEarlierBatch) {
    Body resting;
    resting.position_ = vec3(0, 0, -0.5f);
    const EntityId sleeper = add(resting);
    ASSERT_TRUE(sleepAll({sleeper}));
    const EntityId apart = add(floating(vec3(-10, 0, -0.5f)));
    const EntityId touching = add(floating(vec3(-1, 0, -0.5f)));
    tick();
    EXPECT_EQ(m_rows[1].writes_, m_jobs != nullptr ? 1u : 0u);
    EXPECT_EQ(m_gatheredNeighbors, std::vector<EntityId>{sleeper});

    m_jobs.reset();
    tick();
    EXPECT_EQ(m_gatheredRows, (std::vector<EntityId>{apart, touching}));
    EXPECT_EQ(m_gatheredNeighbors, std::vector<EntityId>{sleeper});
    EXPECT_EQ(responseSystem().bodyRows_.size(), 3u);
}

// Every worker notes every neighbor several times over, at ids far apart and
// next to each other. A later, smaller batch finds nothing of the earlier one.
TEST(CollisionBodyResponseNeighborSetTest, AdmitsEachNeighborOnceAndAllocatesOnlyInReset) {
    constexpr int kSightingsEach = 64;
    const IRJob::JobManager jobs{4};
    IRSystem::detail::BodyNeighborSet set;
    std::size_t capacity = 0;
    for (const int distinct : {1000, 3, 0, 700}) {
        const auto idOf = [distinct](int neighbor) {
            const auto id = static_cast<EntityId>(neighbor + 1);
            return neighbor % 2 == 0 ? id : id * 4096u + static_cast<EntityId>(distinct);
        };
        set.reset(static_cast<std::size_t>(distinct));
        EXPECT_EQ(set.size(), 0u) << distinct;
        capacity = IRMath::max(capacity, set.capacity());
        std::atomic<std::size_t> allocations{0};
        std::vector<std::atomic<int>> admitted(static_cast<std::size_t>(distinct));
        IRJob::parallelFor(0, distinct * kSightingsEach, 16, [&](int begin, int end) {
            const IRTest::AllocationCounter counter;
            for (int sighting = begin; sighting < end; ++sighting) {
                const int neighbor = sighting % distinct;
                if (set.note(idOf(neighbor))) {
                    ++admitted[static_cast<std::size_t>(neighbor)];
                }
            }
            allocations += counter.allocations();
        });
        EXPECT_EQ(allocations, 0u) << distinct;
        EXPECT_EQ(set.capacity(), capacity) << distinct;

        EXPECT_EQ(set.size(), static_cast<std::size_t>(distinct));
        for (int neighbor = 0; neighbor < distinct; ++neighbor) {
            EXPECT_EQ(admitted[static_cast<std::size_t>(neighbor)], 1)
                << distinct << " " << neighbor;
        }
    }
}

TEST(CollisionBodyResponseNeighborSetTest, CopiesAreIndependentAndAMovedFromSetIsEmpty) {
    IRSystem::detail::BodyNeighborSet set;
    set.reset(4u);
    EXPECT_TRUE(set.note(7u));
    EXPECT_TRUE(set.note(9u));

    IRSystem::detail::BodyNeighborSet copy = set;
    EXPECT_EQ(copy.size(), 2u);
    EXPECT_FALSE(copy.note(7u));
    EXPECT_TRUE(copy.note(11u));
    EXPECT_EQ(set.size(), 2u);
    EXPECT_TRUE(set.note(11u));
    copy.reset(4u);
    EXPECT_FALSE(set.note(9u));

    const IRSystem::detail::BodyNeighborSet moved = std::move(set);
    EXPECT_EQ(moved.size(), 3u);
    EXPECT_EQ(set.size(), 0u);
    set.reset(2u);
    EXPECT_TRUE(set.note(7u));
    EXPECT_EQ(set.size(), 1u);

    set = moved;
    EXPECT_EQ(set.size(), 3u);
    EXPECT_FALSE(set.note(7u));
}

#ifndef IR_RELEASE
TEST(CollisionBodyResponseNeighborSetTest, NotingPastTheRoomResetMadeAsserts) {
    IRSystem::detail::BodyNeighborSet set;
    EXPECT_THROW(set.note(1u), std::runtime_error);
    set.reset(1u);
    EXPECT_TRUE(set.note(1u));
    EXPECT_FALSE(set.note(1u));
    EXPECT_THROW(set.note(2u), std::runtime_error);
}
#endif

// Bodies are named by their place in the scene, which two worlds share.
struct StorageOutcome {
    std::vector<std::vector<std::size_t>> rows_;
    std::vector<std::vector<std::size_t>> neighbors_;
    std::vector<vec3> states_;

    bool operator==(const StorageOutcome &) const = default;
};

// Three sleepers in a line. A wide body sweeps into all of them while two
// small ones reach the middle one from the other side.
class SharedSleeperScene : public CollisionBodyResponseStorageTest {
  public:
    explicit SharedSleeperScene(int workers)
        : CollisionBodyResponseStorageTest{workers} {}
    void TestBody() override {}

    StorageOutcome run() {
        for (int i = 0; i < 3; ++i) {
            Body sleeper;
            sleeper.position_ = vec3(0, 1.5f * static_cast<float>(i - 1), -0.5f);
            sleeper.response_ = C_CollisionResponse{0.5f, 0.1f, true, 0.0f};
            add(sleeper);
        }
        const std::vector<EntityId> sleepers = m_bodies;
        EXPECT_TRUE(sleepAll(sleepers));
        Body wide = floating(vec3(-1.4f, 0, -0.5f), vec3(60, 0, 0));
        wide.halfExtents_ = vec3(0.5f, 2.5f, 0.4f);
        add(wide);
        for (const float side : {-1.0f, 1.0f}) {
            Body small = floating(vec3(1.2f, 0.3f * side, -0.5f), vec3(-45, 0, 0));
            small.halfExtents_ = vec3(0.25f);
            add(small);
        }
        StorageOutcome outcome;
        for (int update = 0; update < 30; ++update) {
            tick();
            EXPECT_EQ(rows().growths_ + neighbors().growths_, 0u) << update;
            EXPECT_EQ(rows().writes_, m_gatheredRows.size()) << update;
            workerRows_ += m_rows[1].writes_;
            outcome.rows_.push_back(places(m_gatheredRows));
            outcome.neighbors_.push_back(places(m_gatheredNeighbors));
            for (const EntityId body : m_bodies) {
                for (const vec3 &state : {local(body), world(body), velocity(body)}) {
                    outcome.states_.push_back(state);
                }
            }
            if (update == 0) {
                for (const EntityId sleeper : sleepers) {
                    EXPECT_FALSE(IRPrefab::Collision::isSleeping(sleeper));
                }
            }
        }
        return outcome;
    }

    std::size_t workerRows_ = 0;

  private:
    std::vector<std::size_t> places(const std::vector<EntityId> &ids) const {
        std::vector<std::size_t> found;
        for (const EntityId id : ids) {
            const auto place = std::find(m_bodies.begin(), m_bodies.end(), id);
            found.push_back(static_cast<std::size_t>(place - m_bodies.begin()));
        }
        return found;
    }
};

TEST(CollisionBodyResponseSharedNeighborTest, IsAdmittedOnceHoweverManyBodiesReachIt) {
    SharedSleeperScene alone{0};
    const StorageOutcome outcome = alone.run();
    EXPECT_EQ(outcome.rows_[0], (std::vector<std::size_t>{3, 4, 5}));
    EXPECT_EQ(outcome.neighbors_[0], (std::vector<std::size_t>{0, 1, 2}));
    EXPECT_EQ(outcome.rows_[1], (std::vector<std::size_t>{0, 1, 2, 3, 4, 5}));
    EXPECT_EQ(alone.workerRows_, 0u);
}

TEST(CollisionBodyResponseSharedNeighborTest, WorkersGatherTheSameBatchAndTransforms) {
    const StorageOutcome expected = SharedSleeperScene{0}.run();
    for (const int workers : {1, 2, 4}) {
        SharedSleeperScene shared{workers};
        EXPECT_EQ(shared.run(), expected) << workers;
        EXPECT_GT(shared.workerRows_, 0u) << workers;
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
