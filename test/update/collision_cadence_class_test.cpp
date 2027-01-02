#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"

#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/common/components/component_chunk_membership.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/system/components/component_static.hpp>
#include <irreden/update/collider_index.hpp>
#include <irreden/update/components/component_acceleration_3d.hpp>
#include <irreden/update/components/component_body_contact_response.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb.hpp>
#include <irreden/update/components/component_collider_mover.hpp>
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
#include <irreden/world/cadence_class.hpp>
#include <irreden/world/chunk_coord.hpp>
#include <irreden/world/systems/system_assign_cadence_class.hpp>
#include <irreden/world/systems/system_propagate_chunk_membership.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

// The collision pipeline with cadence classes taken from world chunks
// (docs/design/cadence-classes.md): the near chunk (0, 0, 0) stays in class 0
// and the far chunk (1, 0, 0) is in class 1.

namespace {

using IRComponents::C_Acceleration3D;
using IRComponents::C_CadenceClass;
using IRComponents::C_ChunkMembership;
using IRComponents::C_ColliderIndex;
using IRComponents::C_ColliderIso3DAABB;
using IRComponents::C_ColliderMover;
using IRComponents::C_CollisionLayer;
using IRComponents::C_CollisionResponse;
using IRComponents::C_ContactBuffer;
using IRComponents::C_ContactEvent;
using IRComponents::C_HasGravity;
using IRComponents::C_LocalTransform;
using IRComponents::C_Static;
using IRComponents::C_Velocity3D;
using IRComponents::C_WorldTransform;
using IRComponents::ContactRecord;
using IREntity::EntityId;
using IRMath::ivec3;
using IRMath::vec3;

constexpr std::uint32_t kLayer = IRComponents::COLLISION_LAYER_DEFAULT;
constexpr ivec3 kFarChunk{1, 0, 0};
constexpr IRSystem::CadenceClassId kFarClass = 1;
constexpr int kFarCadence = 4;
constexpr int kSlowestCadence = 16;

struct C_ChangeGravityAfterColliderBuild {
    bool armed_ = false;
};

struct C_WakeAfterColliderBuild {
    EntityId sleeper_ = IREntity::kNullEntity;
    EntityId staticToThaw_ = IREntity::kNullEntity;
    bool armed_ = false;
};

enum class ListenerChange : std::uint8_t {
    NONE,
    TO_CLASS_ZERO,
    TO_CLASS_ONE,
    TO_CLASS_TWO,
    STATIC,
    ASLEEP,
    DISABLE_CLASS,
    DESTROY,
    LISTEN_TOUCHING
};

struct C_ChangeListenerAfterColliderBuild {
    IREntity::EntityId listener_ = IREntity::kNullEntity;
    ListenerChange change_ = ListenerChange::NONE;
    bool armed_ = false;
};

// What the detection's row ticks of the classes above 0 did.
struct SlowRowCounts {
    std::size_t allocations_ = 0;
    int entered_ = 0;
    int exited_ = 0;
};

// The detection system with `counts` around each slow row's tick alone, so no
// hook's allocation is counted.
IRSystem::SystemId createCountedDetection(SlowRowCounts &counts) {
    using Detection = IRSystem::System<IRSystem::COLLISION_NOTE_PLATFORM>;
    IREntity::singletonEntity<C_ContactBuffer>();
    auto owner = std::make_unique<Detection>();
    Detection *detection = owner.get();
    const IRSystem::SystemId id = IRSystem::createSystem<
        const C_WorldTransform,
        const C_ColliderIso3DAABB,
        const C_CollisionLayer,
        const C_ColliderMover,
        C_ContactEvent,
        IRSystem::Exclude<C_Static>,
        IRSystem::Exclude<IRComponents::C_Sleeping>,
        IRSystem::MainThread>(
        "CollisionNotePlatform",
        [detection, &counts](
            const C_WorldTransform &transform,
            const C_ColliderIso3DAABB &collider,
            const C_CollisionLayer &layer,
            const C_ColliderMover &mover,
            C_ContactEvent &event
        ) {
            const bool slow = IRSystem::dispatchClass(IRSystem::COLLISION_NOTE_PLATFORM) !=
                              IRSystem::kDefaultCadenceClass;
            const IRTest::AllocationCounter counter;
            detection->tick(transform, collider, layer, mover, event);
            const std::size_t allocations = counter.allocations();
            if (slow) {
                counts.allocations_ += allocations;
                counts.entered_ += event.entered_ ? 1 : 0;
                counts.exited_ += event.exited_ ? 1 : 0;
            }
        },
        [detection]() { detection->beginTick(); },
        [detection]() { detection->endTick(); }
    );
    IRSystem::setSystemCadenceClassed(id, true);
    IRSystem::setSystemParams(id, std::move(owner));
    IRSystem::getSystemManager().recordEngineSystemId(IRSystem::COLLISION_NOTE_PLATFORM, id);
    IRPrefab::Collision::applyClassCollides(id);
    return id;
}

struct World {
    explicit World(
        int farCadence = kFarCadence,
        int workers = 0,
        bool registerColliderBuild = true,
        SlowRowCounts *slowRows = nullptr
    )
        : jobs_{workers == 0 ? nullptr : std::make_unique<IRJob::JobManager>(workers)} {
        detection_ = slowRows == nullptr
                         ? IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>()
                         : createCountedDetection(*slowRows);
        response_ = IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>();
        const IRSystem::SystemId wake = IRSystem::createSystem<C_WakeAfterColliderBuild>(
            "WakeAfterColliderBuild",
            [](C_WakeAfterColliderBuild &trigger) {
                if (!trigger.armed_) {
                    return;
                }
                if (trigger.staticToThaw_ != IREntity::kNullEntity) {
                    IREntity::removeComponentDeferred<C_Static>(trigger.staticToThaw_);
                }
                IRPrefab::Collision::wake(trigger.sleeper_);
                trigger.armed_ = false;
            }
        );
        const IRSystem::SystemId changeGravity =
            IRSystem::createSystem<C_ChangeGravityAfterColliderBuild>(
                "ChangeGravityAfterColliderBuild",
                [](C_ChangeGravityAfterColliderBuild &trigger) {
                    if (!trigger.armed_) {
                        return;
                    }
                    auto &gravity = IREntity::singleton<IRComponents::C_Gravity3D>();
                    gravity.setMagnitude(gravity.magnitude_.magnitude_ + 1.0f);
                    trigger.armed_ = false;
                }
            );
        const IRSystem::SystemId changeListener =
            IRSystem::createSystem<C_ChangeListenerAfterColliderBuild>(
                "ChangeListenerAfterColliderBuild",
                [](C_ChangeListenerAfterColliderBuild &trigger) {
                    if (!trigger.armed_) {
                        return;
                    }
                    trigger.armed_ = false;
                    switch (trigger.change_) {
                    case ListenerChange::NONE:
                        return;
                    case ListenerChange::TO_CLASS_ZERO:
                        IREntity::removeComponent<C_CadenceClass<1>>(trigger.listener_);
                        return;
                    case ListenerChange::TO_CLASS_ONE:
                        IREntity::setComponent(trigger.listener_, C_CadenceClass<1>{});
                        return;
                    case ListenerChange::TO_CLASS_TWO:
                        IREntity::removeComponent<C_CadenceClass<1>>(trigger.listener_);
                        IREntity::setComponent(trigger.listener_, C_CadenceClass<2>{});
                        return;
                    case ListenerChange::STATIC:
                        IREntity::setComponent(trigger.listener_, C_Static{});
                        return;
                    case ListenerChange::ASLEEP: {
                        const std::array<EntityId, 1> rested{trigger.listener_};
                        EXPECT_EQ(IRPrefab::Collision::sleepRested(rested), 0u);
                        return;
                    }
                    case ListenerChange::DISABLE_CLASS:
                        IRPrefab::Collision::setClassCollides(kFarClass, false);
                        return;
                    case ListenerChange::DESTROY:
                        IREntity::getEntityManager().destroyEntity(trigger.listener_);
                        return;
                    case ListenerChange::LISTEN_TOUCHING:
                        IREntity::setComponent(trigger.listener_, C_ContactEvent{true});
                        return;
                    }
                }
            );
        const std::list<IRSystem::SystemId> beforeIndex{
            IRSystem::createSystem<IRSystem::ACCELERATION_3D>(),
            IRSystem::createSystem<IRSystem::VELOCITY_3D>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_CHUNK_MEMBERSHIP>()
        };
        const IRSystem::SystemId beforeResponse =
            IRSystem::createFrameSystem("BeforeCollisionResponse", [this]() {
                if (beforeResponse_) {
                    beforeResponse_();
                }
            });
        std::list<IRSystem::SystemId> updatePipeline = beforeIndex;
        if (registerColliderBuild) {
            updatePipeline.push_back(IRSystem::createSystem<IRSystem::BUILD_COLLIDER_INDEX>());
        }
        updatePipeline.insert(
            updatePipeline.end(),
            {wake,
             changeGravity,
             changeListener,
             detection_,
             beforeResponse,
             response_,
             IRSystem::createSystem<IRSystem::ASSIGN_CADENCE_CLASS>()}
        );
        systems_.registerPipeline(IRTime::Events::UPDATE, std::move(updatePipeline));
        systems_.registerPipeline(
            IRTime::Events::RENDER,
            {IRSystem::createFrameSystem("CadenceTestRender", []() {})}
        );
        IRSystem::setCadenceClass(kFarClass, static_cast<std::uint32_t>(farCadence));
        IRSystem::setCadenceClass(2, static_cast<std::uint32_t>(kSlowestCadence));
        IRPrefab::CadenceClass::setChunkClass(kFarChunk, kFarClass);
    }

    void tick(int updates = 1) {
        for (int i = 0; i < updates; ++i) {
            systems_.executePipeline(IRTime::Events::UPDATE);
            systems_.executePipeline(IRTime::Events::RENDER);
            IRPrefab::Static::drain();
        }
    }

    // Runs to the end of an update the far class is due in, which is when a
    // new entity of the far chunk takes the class.
    void tickToFarDue() {
        do {
            tick();
        } while (!IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    }

    const C_ColliderIndex &index() const {
        return IREntity::singleton<C_ColliderIndex>();
    }
    const C_ContactBuffer &buffer() const {
        return IREntity::singleton<C_ContactBuffer>();
    }

    IRTime::TimeManager time_;
    IREntity::EntityManager entities_;
    IRSystem::SystemManager systems_;
    std::unique_ptr<IRJob::JobManager> jobs_;
    IRSystem::SystemId detection_ = IRSystem::kNullSystemId;
    IRSystem::SystemId response_ = IRSystem::kNullSystemId;
    // Runs in every update between the collision scan and the response.
    std::function<void()> beforeResponse_;
};

vec3 positionOf(EntityId entity) {
    return IREntity::getComponent<C_WorldTransform>(entity).translation_;
}
const C_ContactEvent &eventOf(EntityId entity) {
    return IREntity::getComponent<C_ContactEvent>(entity);
}
void setVelocity(EntityId entity, vec3 velocity) {
    IREntity::getComponent<C_Velocity3D>(entity).velocity_ = velocity;
}
bool isFar(EntityId entity) {
    return IREntity::getComponentOptional<C_CadenceClass<1>>(entity).has_value();
}

C_ChunkMembership chunkAt(vec3 position) {
    return C_ChunkMembership{IRWorld::Chunk::worldToChunk(ivec3(IRMath::floor(position)))};
}

// A listening mover that takes no class, whatever chunk it is in.
EntityId makeUnclassedMover(vec3 position, std::uint32_t mask = kLayer) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{vec3(0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kLayer, mask, true},
        C_ContactEvent{}
    );
}

EntityId makeMover(vec3 position, std::uint32_t mask = kLayer) {
    const EntityId entity = makeUnclassedMover(position, mask);
    IREntity::setComponent(entity, chunkAt(position));
    return entity;
}

EntityId makeBody(vec3 position, float gravity) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{vec3(0.0f)},
        C_Acceleration3D{0.0f, 0.0f, gravity},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kLayer, kLayer, true},
        C_CollisionResponse{0.0f, 0.0f, true},
        chunkAt(position),
        C_ContactEvent{}
    );
}

EntityId makeFloor(vec3 position, bool declareStatic = false) {
    const EntityId floor = IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(6.0f, 6.0f, 0.5f)},
        C_CollisionLayer{kLayer, kLayer, true},
        C_ContactEvent{}
    );
    if (declareStatic) {
        IREntity::setComponent(floor, C_Static{});
    }
    return floor;
}

EntityId makeStaticFloorWithoutListener(vec3 position) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_ColliderIso3DAABB{vec3(6.0f, 6.0f, 0.5f)},
        C_CollisionLayer{kLayer, kLayer, true},
        C_Static{}
    );
}

EntityId makeSleepingBody(World &world, bool affectedByGravity = false) {
    const EntityId sleeper = makeBody(vec3(500.0f, 4.0f, 19.0f), 20.0f);
    if (affectedByGravity) {
        IREntity::setComponent(sleeper, C_HasGravity{});
    }
    makeFloor(vec3(500.0f, 4.0f, 20.0f), true);
    for (int update = 0; update < 40 && !IRPrefab::Collision::isSleeping(sleeper); ++update) {
        world.tick();
    }
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    return sleeper;
}

// A body resting on its own floor plane that meets no collider.
EntityId makeFloorSleeper(vec3 position) {
    return IREntity::createEntity(
        C_LocalTransform{position},
        C_Velocity3D{vec3(0.0f)},
        C_Acceleration3D{0.0f, 0.0f, 20.0f},
        C_ColliderIso3DAABB{vec3(0.25f)},
        C_CollisionLayer{kLayer, 0u, true},
        C_CollisionResponse{0.0f, 0.0f, true, position.z + 0.25f}
    );
}

// A body that sweeps two blocks along x, centered on `site`, in the next update
// its class is due in.
EntityId makeSweepingBody(vec3 site, IRSystem::CadenceClassId cls) {
    const int updates = cls == kFarClass ? kFarCadence : 1;
    const float interval =
        static_cast<float>(updates) * static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{site - vec3(1.0f, 0.0f, 0.0f)},
        C_Velocity3D{vec3(2.0f / interval, 0.0f, 0.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{IRComponents::COLLISION_LAYER_PARTICLE, kLayer, true},
        C_CollisionResponse{0.0f, 0.0f, false}
    );
    if (cls == kFarClass) {
        IREntity::setComponent(body, C_CadenceClass<1>{});
    }
    return body;
}

struct WakeOutcome {
    std::vector<vec3> positions_;
    std::vector<vec3> velocities_;
    // Woken by both classes, by class 0 alone, by the slow class alone, by none.
    std::array<bool, 4> asleep_{};
    std::size_t admitted_ = 0;
    // By site, the sleepers the executors list once the update has ended.
    std::set<std::size_t> listed_;
    std::size_t listedNextUpdate_ = 0;
    bool strangerSleepsOn_ = false;

    bool operator==(const WakeOutcome &) const = default;
};

WakeOutcome wakeFromBothClasses(int workers) {
    World world(kFarCadence, workers);
    const std::array<vec3, 4> sites{
        vec3(8.0f, 4.0f, 8.0f),
        vec3(8.0f, 12.0f, 8.0f),
        vec3(8.0f, 20.0f, 8.0f),
        vec3(8.0f, 28.0f, 8.0f)
    };
    std::array<EntityId, 4> sleepers{};
    for (std::size_t site = 0; site < sites.size(); ++site) {
        sleepers[site] = makeFloorSleeper(sites[site]);
    }
    for (int i = 0; i < 80; ++i) {
        IREntity::createEntity(
            C_LocalTransform{sites[0]},
            C_ColliderIso3DAABB{vec3(0.25f)},
            C_CollisionLayer{kLayer, 0u, true},
            C_Static{}
        );
    }
    world.tick(40);
    for (EntityId sleeper : sleepers) {
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    }
    // One update short of the next one both classes are due in.
    world.tickToFarDue();
    world.tick(kFarCadence - 1);

    std::vector<EntityId> bodies;
    for (int i = 0; i < 600; ++i) {
        bodies.push_back(makeSweepingBody(sites[0], IRSystem::kDefaultCadenceClass));
        bodies.push_back(makeSweepingBody(sites[0], kFarClass));
    }
    bodies.push_back(makeSweepingBody(sites[1], IRSystem::kDefaultCadenceClass));
    bodies.push_back(makeSweepingBody(sites[2], kFarClass));
    world.tick();
    EXPECT_TRUE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));

    const auto *response =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(world.response_);
    WakeOutcome outcome;
    for (std::size_t site = 0; site < sites.size(); ++site) {
        outcome.asleep_[site] = IRPrefab::Collision::isSleeping(sleepers[site]);
    }
    outcome.admitted_ = response->sleeperWakes_.sleeperCount();
    for (const std::vector<EntityId> &ids : response->wakeIdsByWorker_) {
        for (EntityId id : ids) {
            outcome.listed_.insert(
                static_cast<std::size_t>(
                    std::find(sleepers.begin(), sleepers.end(), id) - sleepers.begin()
                )
            );
        }
    }
    for (EntityId body : bodies) {
        outcome.positions_.push_back(positionOf(body));
        outcome.velocities_.push_back(IREntity::getComponent<C_Velocity3D>(body).velocity_);
    }
    world.tick();
    for (const std::vector<EntityId> &ids : response->wakeIdsByWorker_) {
        outcome.listedNextUpdate_ += ids.size();
    }
    outcome.strangerSleepsOn_ = IRPrefab::Collision::isSleeping(sleepers[3]);
    return outcome;
}

TEST(CollisionCadenceClassWakeTest, WakesOfEveryDueClassLandOnceInThatUpdate) {
    const WakeOutcome serial = wakeFromBothClasses(0);
    EXPECT_EQ(serial.asleep_, (std::array<bool, 4>{false, false, false, true}));
    EXPECT_EQ(serial.admitted_, 3u);
    EXPECT_EQ(serial.listed_, (std::set<std::size_t>{0u, 1u, 2u}));
    EXPECT_EQ(serial.listedNextUpdate_, 0u);
    EXPECT_TRUE(serial.strangerSleepsOn_);
    // The bodies of the solid site stop on its face, whatever their class.
    EXPECT_FLOAT_EQ(serial.positions_[0].x, 7.25f);
    EXPECT_FLOAT_EQ(serial.positions_[1].x, 7.25f);

    EXPECT_EQ(wakeFromBothClasses(2), serial);
}

std::optional<ContactRecord> contactOf(const C_ContactBuffer &buffer, EntityId a, EntityId b) {
    for (const ContactRecord &record : buffer.records_) {
        if (record.self_ == a && record.other_ == b) {
            return record;
        }
    }
    return std::nullopt;
}

bool stands(const C_ContactBuffer &buffer, EntityId a, EntityId b) {
    return contactOf(buffer, a, b).has_value() || contactOf(buffer, b, a).has_value() ||
           std::any_of(buffer.heldPairs_.begin(), buffer.heldPairs_.end(), [&](const auto &held) {
               return held.a_ == IRMath::min(a, b) && held.b_ == IRMath::max(a, b);
           });
}

struct Edges {
    int entered_ = 0;
    int exited_ = 0;

    void count(const C_ContactEvent &event) {
        entered_ += event.entered_ ? 1 : 0;
        exited_ += event.exited_ ? 1 : 0;
    }
};

class CollisionCadenceClassTest : public testing::TestWithParam<int> {};

struct Landing {
    vec3 position_;
    bool resting_ = false;
    int moves_ = 0;
};

// A body falls on a solid in the far chunk.
Landing land(int cadence, int workers) {
    World world(cadence, workers);
    makeFloor(vec3(48.0f, 16.0f, 20.0f));
    const EntityId body = makeBody(vec3(48.0f, 16.0f, 16.0f), 0.0f);
    world.tickToFarDue();
    EXPECT_TRUE(isFar(body));
    IREntity::getComponent<C_Acceleration3D>(body) = C_Acceleration3D{0.0f, 0.0f, 20.0f};
    Landing landing;
    for (int update = 0; update < 240; ++update) {
        const vec3 before = positionOf(body);
        world.tick();
        landing.moves_ += positionOf(body) != before ? 1 : 0;
    }
    landing.position_ = positionOf(body);
    landing.resting_ = IREntity::getComponent<C_CollisionResponse>(body).resting_;
    return landing;
}

TEST_P(CollisionCadenceClassTest, BodyLandsOnTheFaceItLandsOnAtCadenceOne) {
    const Landing every = land(1, GetParam());
    const Landing fourth = land(kFarCadence, GetParam());

    EXPECT_TRUE(every.resting_);
    EXPECT_TRUE(fourth.resting_);
    EXPECT_EQ(every.position_, fourth.position_);
    EXPECT_FLOAT_EQ(fourth.position_.z, 19.0f);
    EXPECT_GT(every.moves_, 3 * fourth.moves_);
    EXPECT_GT(fourth.moves_, 2);
}

struct Meeting {
    float contactX_ = 0.0f;
    int update_ = 0;
};

constexpr float kSlowSpeed = 0.5f;

// A fast mover of the near chunk runs into a slow one of the far chunk.
// Returns where the fast one's centre was at the contact, and in which update.
Meeting meet(int cadence, int workers) {
    World world(cadence, workers);
    const EntityId fast = makeMover(vec3(28.0f, 16.0f, 16.0f));
    const EntityId slow = makeMover(vec3(32.9f, 16.0f, 16.0f));
    world.tickToFarDue();
    EXPECT_FALSE(isFar(fast));
    EXPECT_TRUE(isFar(slow));
    constexpr float kFastSpeed = 12.0f;
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    setVelocity(fast, vec3(kFastSpeed, 0.0f, 0.0f));
    setVelocity(slow, vec3(-kSlowSpeed, 0.0f, 0.0f));
    for (int update = 1; update <= 40; ++update) {
        world.tick();
        const auto fastContact = contactOf(world.buffer(), fast, slow);
        const auto slowContact = contactOf(world.buffer(), slow, fast);
        EXPECT_EQ(fastContact.has_value(), slowContact.has_value());
        if (!fastContact) {
            continue;
        }
        EXPECT_EQ(fastContact->time_, slowContact->time_);
        EXPECT_GE(fastContact->time_, -1.0f);
        EXPECT_LE(fastContact->time_, 0.0f);
        EXPECT_EQ(fastContact->axis_, 0);
        EXPECT_EQ(fastContact->sign_, -slowContact->sign_);
        EXPECT_TRUE(eventOf(fast).entered_);
        EXPECT_TRUE(eventOf(slow).entered_);
        EXPECT_EQ(eventOf(slow).otherEntity_, fast);
        return {positionOf(fast).x + fastContact->time_ * kFastSpeed * dt, update};
    }
    ADD_FAILURE() << "the movers never met at cadence " << cadence;
    return {};
}

TEST_P(CollisionCadenceClassTest, FastMoverMeetsASlowOneWithinItsTravelOverOneInterval) {
    const Meeting every = meet(1, GetParam());
    const Meeting fourth = meet(kFarCadence, GetParam());
    const float bound =
        static_cast<float>(kFarCadence) * kSlowSpeed / static_cast<float>(IRConstants::kFPS);

    EXPECT_LE(IRMath::abs(every.contactX_ - fourth.contactX_), bound + 1.0e-4f);
    EXPECT_NE(every.contactX_, fourth.contactX_);
    EXPECT_LE(IRMath::abs(every.update_ - fourth.update_), 1);
}

// In one update a slow listener is swept into a wall over its four updates and
// met by a fast mover over one.
TEST_P(CollisionCadenceClassTest, ContactsOfTwoClassesCompareInUpdates) {
    World world(kFarCadence, GetParam());
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId slow = makeMover(vec3(48.0f, 16.0f, 16.0f));
    const EntityId wall = makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    const EntityId fast = makeUnclassedMover(vec3(48.0f, 14.5f, 20.0f));
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));

    // Four blocks an interval: the gap of one is crossed after one update.
    setVelocity(slow, vec3(0.0f, 0.0f, 1.0f / dt));
    world.tick(3);
    EXPECT_TRUE(world.buffer().records_.empty());
    setVelocity(fast, vec3(0.0f, 0.6f / dt, 0.0f));
    world.tick();

    const auto wallContact = contactOf(world.buffer(), slow, wall);
    const auto fastContact = contactOf(world.buffer(), slow, fast);
    ASSERT_TRUE(wallContact);
    ASSERT_TRUE(fastContact);
    EXPECT_NEAR(wallContact->time_, -3.0f, 1.0e-3f);
    EXPECT_NEAR(fastContact->time_, -1.0f / 6.0f, 1.0e-3f);
    const C_ContactEvent &event = eventOf(slow);
    EXPECT_EQ(event.count_, 2u);
    EXPECT_EQ(event.otherEntity_, wall);
    EXPECT_EQ(event.time_, wallContact->time_);
    EXPECT_EQ(eventOf(wall).otherEntity_, slow);
    EXPECT_EQ(eventOf(fast).otherEntity_, slow);
}

TEST_P(CollisionCadenceClassTest, SlowListenerReadsOneEnterAndTouchesForItsInterval) {
    World world(kFarCadence, GetParam());
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId slow = makeMover(vec3(48.0f, 16.0f, 16.0f));
    const EntityId wall = makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    world.tickToFarDue();
    setVelocity(slow, vec3(0.0f, 0.0f, 1.2f / (4.0f * dt)));
    Edges slowEdges;
    Edges wallEdges;

    world.tick(3);
    EXPECT_FALSE(eventOf(slow).touching_);
    for (int update = 0; update < 4; ++update) {
        world.tick();
        slowEdges.count(eventOf(slow));
        wallEdges.count(eventOf(wall));
        EXPECT_EQ(eventOf(slow).entered_, update == 0) << update;
        EXPECT_TRUE(eventOf(slow).touching_) << update;
        EXPECT_TRUE(eventOf(wall).touching_) << update;
        EXPECT_EQ(eventOf(slow).otherEntity_, wall) << update;
        EXPECT_FLOAT_EQ(eventOf(slow).normal_.z, 1.0f) << update;
        EXPECT_TRUE(stands(world.buffer(), slow, wall)) << update;
    }
    // Leaves in the interval that ends with the fourth update from here.
    setVelocity(slow, vec3(0.0f, 0.0f, -3.0f / (4.0f * dt)));
    for (int update = 0; update < 8; ++update) {
        world.tick();
        slowEdges.count(eventOf(slow));
        wallEdges.count(eventOf(wall));
    }
    EXPECT_EQ(slowEdges.entered_, 1);
    EXPECT_EQ(slowEdges.exited_, 1);
    EXPECT_EQ(wallEdges.entered_, 1);
    EXPECT_EQ(wallEdges.exited_, 1);
    EXPECT_FALSE(eventOf(slow).touching_);
    EXPECT_FALSE(stands(world.buffer(), slow, wall));
}

TEST_P(CollisionCadenceClassTest, RestingBodyKeepsOneContactAcrossItsIntervals) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 20.0f));
    const EntityId body = makeBody(vec3(48.0f, 16.0f, 18.5f), 0.0f);
    world.tickToFarDue();
    IREntity::getComponent<C_Acceleration3D>(body) = C_Acceleration3D{0.0f, 0.0f, 20.0f};
    Edges bodyEdges;
    Edges floorEdges;
    for (int update = 0; update < 80; ++update) {
        world.tick();
        bodyEdges.count(eventOf(body));
        floorEdges.count(eventOf(floor));
    }
    EXPECT_TRUE(eventOf(body).touching_);
    EXPECT_TRUE(eventOf(floor).touching_);
    EXPECT_EQ(bodyEdges.entered_, 1);
    EXPECT_EQ(bodyEdges.exited_, 0);
    EXPECT_EQ(floorEdges.entered_, 1);
    EXPECT_EQ(floorEdges.exited_, 0);
}

// The slow collider's last sample swept it past the point the fast one crosses
// an update later; between samples it is a box where it stopped.
TEST_P(CollisionCadenceClassTest, FastMoverMissesWhereASlowOneOnlyPassedBefore) {
    World world(kFarCadence, GetParam());
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId slow = makeMover(vec3(48.0f, 16.0f, 16.0f));
    const EntityId fast = makeUnclassedMover(vec3(50.0f, 16.0f, 10.0f));
    world.tickToFarDue();
    setVelocity(slow, vec3(1.0f / dt, 0.0f, 0.0f));
    world.tick(4);
    ASSERT_NEAR(positionOf(slow).x, 52.0f, 1.0e-3f);
    setVelocity(slow, vec3(0.0f));
    setVelocity(fast, vec3(0.0f, 0.0f, 12.0f / dt));
    world.tick();
    EXPECT_TRUE(world.buffer().records_.empty());
    EXPECT_FALSE(eventOf(slow).touching_);
    EXPECT_FALSE(eventOf(fast).touching_);
}

// The contact stands in the update the slow listener is sampled in and is gone
// in the next one, which no row of its class runs in.
TEST_P(CollisionCadenceClassTest, FastMoverReleasesASlowListenerRightAfterItsDueUpdate) {
    World world(kFarCadence, GetParam());
    const EntityId slow = makeMover(vec3(48.0f, 16.0f, 16.0f));
    const EntityId still = makeFloor(vec3(80.0f, 16.0f, 16.0f), true);
    const EntityId fast = makeUnclassedMover(vec3(48.0f, 8.0f, 16.0f));
    const EntityId other = makeUnclassedMover(vec3(80.0f, 8.0f, 16.0f));
    // Without a velocity neither is swept along the jumps below.
    IREntity::removeComponent<C_Velocity3D>(fast);
    IREntity::removeComponent<C_Velocity3D>(other);
    world.tickToFarDue();
    // Long enough for the floor to settle, so no collider changes below.
    world.tick(18);
    const auto moveTo = [](EntityId entity, vec3 position) {
        IREntity::getComponent<C_LocalTransform>(entity).translation_ = position;
    };
    moveTo(fast, vec3(48.0f, 15.5f, 16.0f));
    moveTo(other, vec3(80.0f, 12.0f, 16.0f));
    world.tick();
    EXPECT_TRUE(eventOf(slow).entered_);
    world.tick();
    EXPECT_TRUE(eventOf(slow).stayed_);
    EXPECT_TRUE(eventOf(still).stayed_);

    moveTo(fast, vec3(48.0f, 8.0f, 16.0f));
    moveTo(other, vec3(80.0f, 8.0f, 16.0f));
    world.tick();
    EXPECT_TRUE(eventOf(slow).exited_);
    EXPECT_TRUE(eventOf(still).exited_);
    world.tick();
    for (const EntityId listener : {slow, still, fast, other}) {
        EXPECT_FALSE(eventOf(listener).touching_) << listener;
        EXPECT_FALSE(eventOf(listener).entered_) << listener;
    }
    EXPECT_TRUE(world.buffer().records_.empty());
}

TEST_P(CollisionCadenceClassTest, FastMoverIsDeliveredToASlowListenerThatIsNotDue) {
    World world(kFarCadence, GetParam());
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId slow = makeMover(vec3(32.5f, 16.0f, 16.0f));
    const EntityId fast = makeMover(vec3(31.0f, 16.0f, 16.0f));
    world.tickToFarDue();
    setVelocity(fast, vec3(0.6f / dt, 0.0f, 0.0f));
    world.tick();
    ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    EXPECT_TRUE(eventOf(slow).entered_);
    EXPECT_EQ(eventOf(slow).otherEntity_, fast);
    EXPECT_EQ(eventOf(slow).tick_, world.buffer().tick_);

    setVelocity(fast, vec3(-3.0f / dt, 0.0f, 0.0f));
    world.tick();
    EXPECT_FALSE(eventOf(slow).entered_);
    EXPECT_TRUE(eventOf(slow).exited_ || eventOf(slow).touching_);
    world.tick();
    ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    EXPECT_FALSE(eventOf(slow).touching_);
    Edges after;
    for (int update = 0; update < 6; ++update) {
        world.tick();
        after.count(eventOf(slow));
    }
    EXPECT_EQ(after.entered_, 0);
    EXPECT_EQ(after.exited_, 0);
}

TEST_P(CollisionCadenceClassTest, AClassOutOfCollisionMeetsNothingAndKeepsItsEvents) {
    World world(kFarCadence, GetParam());
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId touching = makeMover(vec3(48.0f, 16.0f, 17.1f));
    const EntityId wall = makeFloor(vec3(48.0f, 16.0f, 18.0f));
    const EntityId alone = makeMover(vec3(32.5f, 16.0f, 16.0f));
    const EntityId fast = makeMover(vec3(31.0f, 16.0f, 16.0f));
    world.tickToFarDue();
    world.tick(4);
    ASSERT_TRUE(eventOf(touching).touching_);
    ASSERT_TRUE(eventOf(wall).touching_);

    IRPrefab::Collision::setClassCollides(kFarClass, false);
    setVelocity(fast, vec3(0.6f / dt, 0.0f, 0.0f));
    world.tick();
    EXPECT_FALSE(eventOf(wall).touching_);
    EXPECT_FALSE(stands(world.buffer(), touching, wall));
    setVelocity(fast, vec3(0.0f));
    for (int update = 0; update < 9; ++update) {
        world.tick();
        EXPECT_FALSE(eventOf(alone).touching_) << update;
        EXPECT_FALSE(eventOf(fast).touching_) << update;
        EXPECT_TRUE(eventOf(touching).touching_) << update;
        EXPECT_EQ(eventOf(touching).otherEntity_, wall) << update;
        EXPECT_FALSE(eventOf(touching).entered_) << update;
        EXPECT_FALSE(eventOf(touching).exited_) << update;
        EXPECT_TRUE(world.buffer().records_.empty()) << update;
    }

    IRPrefab::Collision::setClassCollides(kFarClass, true);
    world.tickToFarDue();
    EXPECT_TRUE(eventOf(alone).touching_);
    EXPECT_TRUE(eventOf(fast).touching_);
    EXPECT_TRUE(eventOf(touching).touching_);
}

TEST(CollisionCadenceClassSwitchTest, ClassTakenOutBeforeTheSystemsExistStaysOut) {
    IRTime::TimeManager time;
    IREntity::EntityManager entities;
    IRSystem::SystemManager systems;
    EXPECT_TRUE(IRPrefab::Collision::classCollides(2));
    IRPrefab::Collision::setClassCollides(2, false);
    EXPECT_FALSE(IRPrefab::Collision::classCollides(2));
    for (const IRSystem::SystemId system :
         {IRSystem::createSystem<IRSystem::COLLISION_NOTE_PLATFORM>(),
          IRSystem::createSystem<IRSystem::COLLISION_RESPONSE>()}) {
        EXPECT_TRUE(systems.isSystemClassEnabled(system, 1));
        EXPECT_FALSE(systems.isSystemClassEnabled(system, 2));
        EXPECT_TRUE(systems.isSystemClassEnabled(system, 3));
    }
    IRPrefab::Collision::setClassCollides(2, true);
    EXPECT_TRUE(
        systems.isSystemClassEnabled(IRSystem::findSystem(IRSystem::COLLISION_RESPONSE), 2)
    );
}

#ifndef IR_RELEASE
TEST(CollisionCadenceClassSwitchTest, ClassZeroAndUnknownClassesCannotBeSwitched) {
    IREntity::EntityManager entities;
    IRSystem::SystemManager systems;
    EXPECT_THROW(
        IRPrefab::Collision::setClassCollides(IRSystem::kDefaultCadenceClass, false),
        std::runtime_error
    );
    EXPECT_THROW(
        IRPrefab::Collision::setClassCollides(IRSystem::kCadenceClassCount, false),
        std::runtime_error
    );
    EXPECT_TRUE(IRPrefab::Collision::classCollides(IRSystem::kDefaultCadenceClass));
}
#endif

TEST_P(CollisionCadenceClassTest, EveryClassKeepsItsResponseContactsCountsAndSolids) {
    World world(kFarCadence, GetParam());
    const EntityId nearFloor = makeFloor(vec3(16.0f, 16.0f, 20.0f));
    const EntityId farFloor = makeFloor(vec3(48.0f, 16.0f, 20.0f));
    const EntityId nearBody = makeBody(vec3(16.0f, 16.0f, 19.0f), 20.0f);
    const EntityId farBody = makeBody(vec3(48.0f, 16.0f, 19.0f), 20.0f);
    // A solid of the far class that is no response body.
    const EntityId farSolid = makeMover(vec3(40.0f, 4.0f, 4.0f));
    world.tickToFarDue();
    ASSERT_TRUE(isFar(farBody));
    ASSERT_TRUE(isFar(farSolid));

    const auto *response =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(world.response_);
    const auto pendingFor = [&world](EntityId body, EntityId solid) {
        const auto &pending = world.buffer().responsePending_;
        return std::any_of(pending.begin(), pending.end(), [&](const ContactRecord &record) {
            return record.self_ == body && record.other_ == solid;
        });
    };
    world.tickToFarDue();
    EXPECT_TRUE(pendingFor(nearBody, nearFloor));
    EXPECT_TRUE(pendingFor(farBody, farFloor));
    // Three solids in the list, then one body of each class.
    EXPECT_EQ(response->rows_, 3u + 2u);

    for (int update = 0; update < 3; ++update) {
        world.tick();
        ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
        EXPECT_TRUE(pendingFor(nearBody, nearFloor)) << update;
        EXPECT_FALSE(pendingFor(farBody, farFloor)) << update;
        EXPECT_EQ(response->rows_, 3u + 1u) << update;
        EXPECT_EQ(world.index().solidCount_, 3u) << update;
        EXPECT_EQ(world.index().responseSolids_.size(), 3u) << update;
        EXPECT_EQ(world.index().listenerCount_, 5u) << update;
    }
}

TEST_P(CollisionCadenceClassTest, FastBodyStopsOnASlowSolidBetweenItsSamples) {
    World world(kFarCadence, GetParam());
    const EntityId solid = makeMover(vec3(32.6f, 16.0f, 20.0f));
    const EntityId body = makeBody(vec3(31.8f, 16.0f, 18.0f), 20.0f);
    world.tickToFarDue();
    ASSERT_TRUE(isFar(solid));
    world.tick(90);
    EXPECT_FLOAT_EQ(positionOf(body).z, 19.0f);
    EXPECT_TRUE(IREntity::getComponent<C_CollisionResponse>(body).resting_);
}

// The steps a body at a constant velocity has travelled 16 updates after its
// chunk was asked to change class, in an update neither class was due in
// together.
void expectNoUpdateLost(IRSystem::CadenceClassId from, IRSystem::CadenceClassId to) {
    World world;
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, from);
    const EntityId body = makeMover(vec3(40.0f, 16.0f, 16.0f), 0u);
    world.tick(8);
    ASSERT_EQ(isFar(body), from == kFarClass);
    const float start = positionOf(body).x;
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const float step = 0.125f;
    setVelocity(body, vec3(step / dt, 0.0f, 0.0f));
    world.tick(2);
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, to);
    world.tick();
    EXPECT_EQ(isFar(body), from == kFarClass) << "changed while the far class was not due";
    world.tick(13);
    EXPECT_EQ(isFar(body), to == kFarClass);
    EXPECT_NEAR(positionOf(body).x - start, 16.0f * step, 1.0e-4f);
}

TEST(CollisionCadenceClassChangeTest, IntoTheSlowClassLosesNoUpdate) {
    expectNoUpdateLost(IRSystem::kDefaultCadenceClass, kFarClass);
}

TEST(CollisionCadenceClassChangeTest, OutOfTheSlowClassLosesNoUpdate) {
    expectNoUpdateLost(kFarClass, IRSystem::kDefaultCadenceClass);
}

TEST_P(CollisionCadenceClassTest, ARowThatChangedClassIsACandidateInTheNextUpdate) {
    World world(kFarCadence, GetParam());
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, IRSystem::kDefaultCadenceClass);
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId target = makeMover(vec3(32.5f, 16.0f, 16.0f));
    const EntityId fast = makeMover(vec3(31.0f, 16.0f, 16.0f));
    world.tick(6);
    ASSERT_FALSE(isFar(target));
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, kFarClass);
    world.tick(2);
    ASSERT_TRUE(isFar(target));

    setVelocity(fast, vec3(0.6f / dt, 0.0f, 0.0f));
    world.tick();
    ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    EXPECT_TRUE(contactOf(world.buffer(), fast, target));
    EXPECT_TRUE(contactOf(world.buffer(), target, fast));
}

// A contact that stood through the update a collider changed class in has no
// edge, whichever way the collider went.
TEST_P(CollisionCadenceClassTest, AClassChangeMakesNoEdge) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    const EntityId mover = makeMover(vec3(48.0f, 16.0f, 17.1f));
    world.tickToFarDue();
    world.tickToFarDue();
    ASSERT_TRUE(eventOf(mover).touching_);
    world.tick();
    for (const IRSystem::CadenceClassId cls : {IRSystem::kDefaultCadenceClass, kFarClass}) {
        IRPrefab::CadenceClass::setChunkClass(kFarChunk, cls);
        for (int update = 0; update < 10; ++update) {
            world.tick();
            EXPECT_TRUE(eventOf(mover).touching_) << int{cls} << " " << update;
            EXPECT_FALSE(eventOf(mover).entered_) << int{cls} << " " << update;
            EXPECT_TRUE(eventOf(floor).touching_) << int{cls} << " " << update;
            EXPECT_FALSE(eventOf(floor).entered_) << int{cls} << " " << update;
        }
        ASSERT_EQ(isFar(mover), cls == kFarClass);
    }
}

// The edge a class 0 row tick wrote is cleared although the row's new class is
// not due.
TEST_P(CollisionCadenceClassTest, AnEnterInTheUpdateOfAClassChangeStandsForOneUpdate) {
    World world(kFarCadence, GetParam());
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, IRSystem::kDefaultCadenceClass);
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    const EntityId mover = makeMover(vec3(48.0f, 16.0f, 16.4f));
    world.tick(6);
    IRPrefab::CadenceClass::setChunkClass(kFarChunk, kFarClass);
    world.tick();
    setVelocity(mover, vec3(0.0f, 0.0f, 0.65f / dt));
    world.tick();
    ASSERT_TRUE(isFar(mover));
    ASSERT_TRUE(eventOf(mover).entered_);
    setVelocity(mover, vec3(0.0f));
    for (int update = 0; update < 5; ++update) {
        world.tick();
        EXPECT_FALSE(eventOf(mover).entered_) << update;
        EXPECT_TRUE(eventOf(mover).touching_) << update;
    }
}

TEST_P(CollisionCadenceClassTest, DestroyingASlowColliderEndsItsContactInTheNextUpdate) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    const EntityId mover = makeMover(vec3(48.0f, 16.0f, 17.1f));
    world.tickToFarDue();
    world.tickToFarDue();
    world.tick(2);
    ASSERT_TRUE(eventOf(floor).touching_);
    ASSERT_EQ(world.index().partitions_[0].movers_.size(), 1u);

    world.entities_.destroyEntity(mover);
    world.tick();
    EXPECT_TRUE(eventOf(floor).exited_);
    EXPECT_FALSE(eventOf(floor).touching_);
    EXPECT_TRUE(world.index().partitions_[0].movers_.empty());
    EXPECT_TRUE(world.buffer().heldPairs_.empty());
    world.tick();
    EXPECT_FALSE(eventOf(floor).exited_);
}

TEST_P(CollisionCadenceClassTest, ANewColliderOfAnUnsampledClassIsFiledWhereItStands) {
    World world(kFarCadence, GetParam());
    const EntityId first = makeMover(vec3(40.0f, 4.0f, 4.0f));
    world.tickToFarDue();
    world.tick();
    const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
    const EntityId second = makeMover(vec3(48.0f, 4.0f, 4.0f));
    IREntity::setComponent(second, C_CadenceClass<1>{});
    setVelocity(second, vec3(1.0f / dt, 0.0f, 0.0f));
    world.tick();
    const auto &held = world.index().partitions_[0].movers_;
    ASSERT_EQ(held.size(), 2u);
    const auto filed = std::find_if(held.begin(), held.end(), [second](const auto &hit) {
        return hit.record_.id_ == second;
    });
    ASSERT_NE(filed, held.end());
    EXPECT_EQ(filed->displacement_, vec3(0.0f));
    EXPECT_TRUE(world.index().movers_.empty());
    EXPECT_FALSE(eventOf(first).touching_);

    world.tickToFarDue();
    const std::uint32_t record =
        IREntity::getComponent<IRComponents::C_ColliderMover>(second).record_;
    EXPECT_EQ(world.index().movers_[record].displacement_.x, positionOf(second).x - 48.0f);
}

TEST_P(CollisionCadenceClassTest, SameUpdateRebuildKeepsDueSlowClassSweep) {
    World world(kFarCadence, GetParam());
    const EntityId mover = makeMover(vec3(48.0f, 4.0f, 4.0f));
    world.tickToFarDue();
    setVelocity(mover, vec3(60.0f, 0.0f, 0.0f));
    world.tickToFarDue();

    const auto &before = world.index().partitions_[0].movers_;
    const auto prior = std::find_if(before.begin(), before.end(), [mover](const auto &hit) {
        return hit.record_.id_ == mover;
    });
    ASSERT_NE(prior, before.end());
    ASSERT_NE(prior->displacement_, vec3(0.0f));
    const vec3 expected = prior->displacement_;

    auto &index = IREntity::singleton<C_ColliderIndex>();
    index.rebuildRequired_ = true;
    ASSERT_TRUE(IRPrefab::ColliderIndex::build().built_);
    const auto &after = index.partitions_[0].movers_;
    const auto rebuilt = std::find_if(after.begin(), after.end(), [mover](const auto &hit) {
        return hit.record_.id_ == mover;
    });
    ASSERT_NE(rebuilt, after.end());
    EXPECT_EQ(rebuilt->displacement_, expected);
}

TEST_P(CollisionCadenceClassTest, GravityWakeRebuildKeepsDueSlowClassSweepAndFirstSeenRowsUnswept) {
    World world(kFarCadence, GetParam());
    const EntityId sleeper = makeBody(vec3(4.0f, 4.0f, 19.0f), 20.0f);
    IREntity::setComponent(sleeper, C_HasGravity{});
    makeFloor(vec3(4.0f, 4.0f, 20.0f), true);
    for (int update = 0; update < 40 && !IRPrefab::Collision::isSleeping(sleeper); ++update) {
        world.tick();
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));

    const EntityId wall = IREntity::createEntity(
        C_LocalTransform{vec3(48.0f, 4.0f, 4.0f)},
        C_ColliderIso3DAABB{vec3(0.05f, 2.0f, 2.0f)},
        C_CollisionLayer{kLayer, kLayer, true},
        C_ContactEvent{},
        C_Static{}
    );
    const EntityId mover = makeMover(vec3(43.0f, 4.0f, 4.0f));
    const EntityId gravityChange = IREntity::createEntity(C_ChangeGravityAfterColliderBuild{false});

    world.tickToFarDue();
    ASSERT_TRUE(isFar(mover));
    setVelocity(mover, vec3(600.0f, 0.0f, 0.0f));
    world.tick(kFarCadence - 1);
    IREntity::getComponent<C_ChangeGravityAfterColliderBuild>(gravityChange).armed_ = true;
    world.tick();
    ASSERT_TRUE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));

    EXPECT_TRUE(eventOf(wall).entered_);
    const auto &moverState = IREntity::getComponent<IRComponents::C_ColliderMover>(mover);
    const auto &sleeperState = IREntity::getComponent<IRComponents::C_ColliderMover>(sleeper);
    const auto &index = world.index();
    ASSERT_LT(moverState.record_, index.movers_.size());
    ASSERT_LT(sleeperState.record_, index.movers_.size());
    EXPECT_NE(index.movers_[moverState.record_].displacement_, vec3(0.0f));
    EXPECT_EQ(index.movers_[sleeperState.record_].displacement_, vec3(0.0f));
}

TEST_P(CollisionCadenceClassTest, WakeRebuildSettlesANewEmptyStaticListener) {
    World world(kFarCadence, GetParam());
    const EntityId sleeper = makeSleepingBody(world);
    const EntityId wake = IREntity::createEntity(C_WakeAfterColliderBuild{sleeper});
    const EntityId platform = makeFloor(vec3(4.0f, 4.0f, 20.0f), true);
    IREntity::setComponent(platform, C_ContactEvent{true});

    IREntity::getComponent<C_WakeAfterColliderBuild>(wake).armed_ = true;
    world.tick();
    EXPECT_FALSE(eventOf(platform).touching_);

    makeBody(vec3(4.0f, 4.0f, 16.0f), 20.0f);
    Edges edges;
    for (int update = 0; update < 120; ++update) {
        world.tick();
        edges.count(eventOf(platform));
    }
    EXPECT_TRUE(eventOf(platform).touching_);
    EXPECT_EQ(edges.entered_, 1);
    EXPECT_EQ(edges.exited_, 0);
}

TEST_P(CollisionCadenceClassTest, GravityWakeRebuildSettlesANewEmptyStaticListener) {
    World world(kFarCadence, GetParam());
    makeSleepingBody(world, true);
    const EntityId gravityChange = IREntity::createEntity(C_ChangeGravityAfterColliderBuild{false});
    const EntityId platform = makeFloor(vec3(4.0f, 4.0f, 20.0f), true);
    IREntity::setComponent(platform, C_ContactEvent{true});

    IREntity::getComponent<C_ChangeGravityAfterColliderBuild>(gravityChange).armed_ = true;
    world.tick();
    EXPECT_FALSE(eventOf(platform).touching_);
}

TEST_P(CollisionCadenceClassTest, WakeRebuildKeepsANewListenerBuiltTouching) {
    World world(kFarCadence, GetParam());
    const EntityId sleeper = makeSleepingBody(world);
    const EntityId wake = IREntity::createEntity(C_WakeAfterColliderBuild{sleeper});
    const EntityId block = makeUnclassedMover(vec3(4.0f, 4.0f, 17.1f));
    IREntity::setComponent(block, C_ContactEvent{true});
    const EntityId platform = makeFloor(vec3(4.0f, 4.0f, 18.0f), true);
    IREntity::setComponent(platform, C_ContactEvent{true});

    IREntity::getComponent<C_WakeAfterColliderBuild>(wake).armed_ = true;
    world.tick();
    EXPECT_TRUE(eventOf(platform).touching_);
    EXPECT_FALSE(eventOf(platform).entered_);
    EXPECT_FALSE(eventOf(platform).exited_);
}

TEST_P(CollisionCadenceClassTest, AStaticThawedBeforeARebuildCanBeDestroyed) {
    World world(kFarCadence, GetParam());
    const EntityId sleeper = makeSleepingBody(world);
    const EntityId floor = makeFloor(vec3(4.0f, 4.0f, 20.0f), true);
    const EntityId wake = IREntity::createEntity(C_WakeAfterColliderBuild{sleeper, floor});

    IREntity::getComponent<C_WakeAfterColliderBuild>(wake).armed_ = true;
    world.tick();
    world.entities_.destroyEntity(floor);
}

TEST_P(CollisionCadenceClassTest, RefiledStaticListenerSettlesWithoutARebuild) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeStaticFloorWithoutListener(vec3(4.0f, 4.0f, 20.0f));
    world.tick();

    IREntity::setComponent(floor, C_ContactEvent{true});
    world.tick();
    EXPECT_FALSE(eventOf(floor).touching_);
}

TEST_P(CollisionCadenceClassTest, RefiledStaticListenerSettlesAcrossAWakeRebuild) {
    World world(kFarCadence, GetParam());
    const EntityId sleeper = makeSleepingBody(world);
    const EntityId floor = makeStaticFloorWithoutListener(vec3(4.0f, 4.0f, 20.0f));
    world.tick();
    const EntityId wake = IREntity::createEntity(C_WakeAfterColliderBuild{sleeper});

    IREntity::setComponent(floor, C_ContactEvent{true});
    IREntity::getComponent<C_WakeAfterColliderBuild>(wake).armed_ = true;
    world.tick();
    EXPECT_FALSE(eventOf(floor).touching_);
}

TEST_P(CollisionCadenceClassTest, SlowBodySleepsAfterThirtyOfItsOwnDispatches) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 20.0f), true);
    const EntityId body = makeBody(vec3(48.0f, 16.0f, 19.0f), 20.0f);
    Edges edges;
    int updates = 0;
    while (!IRPrefab::Collision::isSleeping(body) && updates < 240) {
        world.tick();
        edges.count(eventOf(body));
        ++updates;
    }
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(body));
    EXPECT_GE(updates, 30 * kFarCadence);
    for (int update = 0; update < 20; ++update) {
        world.tick();
        edges.count(eventOf(body));
        EXPECT_TRUE(eventOf(body).touching_) << update;
        EXPECT_TRUE(stands(world.buffer(), body, floor)) << update;
    }
    EXPECT_TRUE(world.buffer().records_.empty());

    IRPrefab::Collision::wake(body);
    for (int update = 0; update < 20; ++update) {
        world.tick();
        edges.count(eventOf(body));
        EXPECT_TRUE(eventOf(body).touching_) << update;
    }
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(body));
    EXPECT_EQ(edges.entered_, 1);
    EXPECT_EQ(edges.exited_, 0);
}

TEST_P(CollisionCadenceClassTest, PlatformBuiltTouchingWaitsForTheSlowBlockOnIt) {
    World world(kFarCadence, GetParam());
    world.tickToFarDue();
    const EntityId block = makeMover(vec3(48.0f, 16.0f, 17.1f));
    IREntity::setComponent(block, C_CadenceClass<1>{});
    IREntity::setComponent(block, C_ContactEvent{true});
    const EntityId platform = makeFloor(vec3(48.0f, 16.0f, 18.0f), true);
    IREntity::setComponent(platform, C_ContactEvent{true});
    Edges edges;
    for (int update = 0; update < 8; ++update) {
        world.tick();
        edges.count(eventOf(block));
        edges.count(eventOf(platform));
    }
    EXPECT_TRUE(eventOf(block).touching_);
    EXPECT_TRUE(eventOf(platform).touching_);
    EXPECT_EQ(edges.entered_, 0);
    EXPECT_EQ(edges.exited_, 0);
}

// ---- Bodies that respond to each other across classes -------------------

struct ContactBodySpec {
    vec3 position_;
    float gravity_ = 0.0f;
    // Takes the class of its chunk; otherwise it stays in class 0.
    bool classed_ = false;
    bool listens_ = false;
    C_CollisionResponse response_{1.0f, 0.0f, true};
    vec3 halfExtents_ = vec3(0.5f);
};

EntityId spawnContactBody(const ContactBodySpec &spec) {
    const EntityId body = IREntity::createEntity(
        C_LocalTransform{spec.position_},
        C_Velocity3D{vec3(0.0f)},
        C_Acceleration3D{0.0f, 0.0f, spec.gravity_},
        C_ColliderIso3DAABB{spec.halfExtents_},
        C_CollisionLayer{kLayer, kLayer, true},
        spec.response_,
        IRComponents::C_BodyContactResponse{}
    );
    if (spec.classed_) {
        IREntity::setComponent(body, chunkAt(spec.position_));
    }
    if (spec.listens_) {
        IREntity::setComponent(body, C_ContactEvent{});
    }
    return body;
}

vec3 velocityOf(EntityId entity) {
    return IREntity::getComponent<C_Velocity3D>(entity).velocity_;
}

float gapBetween(EntityId a, EntityId b) {
    const vec3 reach = IREntity::getComponent<C_ColliderIso3DAABB>(a).halfExtents_ +
                       IREntity::getComponent<C_ColliderIso3DAABB>(b).halfExtents_;
    const vec3 apart = IRMath::abs(positionOf(a) - positionOf(b)) - reach;
    return IRMath::max(apart.x, IRMath::max(apart.y, apart.z));
}

constexpr float kFaceTolerance = 1.0e-4f;

const IRSystem::System<IRSystem::COLLISION_RESPONSE> &responseOf(const World &world) {
    return *IRSystem::getSystemParams<IRSystem::System<IRSystem::COLLISION_RESPONSE>>(
        world.response_
    );
}

IRPrefab::Collision::BodyContactCounts bodyCounts(const World &world) {
    return responseOf(world).bodyContacts();
}

// The hit lands in an update the slow body is not due in. It takes the
// velocity at once and moves when it is due, over its whole interval.
TEST_P(CollisionCadenceClassTest, FastBodyHandsItsVelocityToASlowOneBetweenItsSamples) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody({.position_ = vec3(48, 16, 16), .classed_ = true});
    const EntityId fast = spawnContactBody({.position_ = vec3(46.85f, 16, 16)});
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));
    setVelocity(fast, vec3(6, 0, 0));
    world.tick(2);
    ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    EXPECT_NEAR(positionOf(fast).x, 47.0f, kFaceTolerance);
    EXPECT_EQ(positionOf(slow), vec3(48, 16, 16));
    EXPECT_EQ(velocityOf(fast), vec3(0.0f));
    EXPECT_EQ(velocityOf(slow), vec3(6, 0, 0));
    world.tick();
    EXPECT_EQ(positionOf(slow), vec3(48, 16, 16));
    world.tick();
    EXPECT_NEAR(positionOf(slow).x, 48.0f + 6.0f * 4.0f / 60.0f, kFaceTolerance);
    EXPECT_NEAR(positionOf(fast).x, 47.0f, kFaceTolerance);
}

// What one executor does with a body's row in a response system no update has
// run, so nothing but its `beginTick` has sized the executor's scratch.
struct FreshGather {
    std::size_t hitCapacityBefore_ = 0;
    std::size_t hitCapacityAfter_ = 0;
    std::vector<EntityId> reached_;
};

// One entry per executor, each on its own system. Called between the scan and
// the response; the row runs on copies of its components, so the update itself
// sees none of it.
std::vector<FreshGather> gatherOnFreshExecutors(EntityId body) {
    std::vector<FreshGather> gathers(static_cast<std::size_t>(IRJob::workerCount()) + 1u);
    for (std::size_t worker = 0; worker < gathers.size(); ++worker) {
        const auto system = std::make_unique<IRSystem::System<IRSystem::COLLISION_RESPONSE>>();
        system->beginTick();
        auto local = IREntity::getComponent<C_LocalTransform>(body);
        auto world = IREntity::getComponent<C_WorldTransform>(body);
        auto velocity = IREntity::getComponent<C_Velocity3D>(body);
        auto response = IREntity::getComponent<C_CollisionResponse>(body);
        const auto collider = IREntity::getComponent<C_ColliderIso3DAABB>(body);
        const auto layer = IREntity::getComponent<C_CollisionLayer>(body);
        FreshGather &gather = gathers[worker];
        const auto runRow = [&]() {
            gather.hitCapacityBefore_ = system->hitsByWorker_[worker].capacity();
            system->tick(body, local, world, velocity, collider, layer, response);
            gather.hitCapacityAfter_ = system->hitsByWorker_[worker].capacity();
        };
        if (worker == 0u) {
            runRow();
        } else {
            IRJob::pinTo(static_cast<int>(worker), runRow);
        }
        for (const auto &neighbor : system->bodyNeighborsByWorker_[worker]) {
            gather.reached_.push_back(neighbor.entity_);
        }
        std::sort(gather.reached_.begin(), gather.reached_.end());
    }
    return gathers;
}

TEST_P(CollisionCadenceClassTest, FirstStandingBodyReachedGrowsNoHitScratch) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody({.position_ = vec3(48, 16, 16), .classed_ = true});
    const EntityId fast = spawnContactBody({.position_ = vec3(46.85f, 16, 16)});
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));
    world.tick();
    setVelocity(fast, vec3(12, 0, 0));
    std::vector<FreshGather> gathers;
    world.beforeResponse_ = [&]() { gathers = gatherOnFreshExecutors(fast); };
    world.tick();
    ASSERT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    ASSERT_EQ(gathers.size(), static_cast<std::size_t>(GetParam()) + 1u);
    for (const FreshGather &gather : gathers) {
        EXPECT_EQ(gather.reached_, std::vector<EntityId>{slow});
        EXPECT_EQ(gather.hitCapacityAfter_, gather.hitCapacityBefore_);
    }
    EXPECT_EQ(velocityOf(fast), vec3(0.0f));
    EXPECT_EQ(velocityOf(slow), vec3(12, 0, 0));
}

constexpr vec3 kDenseHalfExtents{0.2f};
constexpr int kDenseFront = 30;
constexpr int kDenseBack = 10;
constexpr int kDenseStanding = 30;

// Position `i` of a layer of small bodies in the plane at `x`, none of them
// touching.
vec3 densePosition(float x, int i) {
    return vec3(
        x,
        13.6f + 0.9f * static_cast<float>(i % 6),
        13.8f + 0.9f * static_cast<float>(i / 6)
    );
}

EntityId spawnDenseSleeper(vec3 position) {
    return spawnContactBody(
        {.position_ = position,
         .gravity_ = 20.0f,
         .response_ = C_CollisionResponse{0.0f, 0.0f, true, position.z + kDenseHalfExtents.z},
         .halfExtents_ = kDenseHalfExtents}
    );
}

// Statics that are not solid, all at one place.
void spawnBystanders(int count, vec3 position) {
    for (int i = 0; i < count; ++i) {
        IREntity::createEntity(
            C_LocalTransform{position},
            C_ColliderIso3DAABB{vec3(0.5f)},
            C_CollisionLayer{kLayer, kLayer, false},
            C_Static{}
        );
    }
}

struct DenseSweep {
    std::vector<FreshGather> gathers_;
    std::vector<EntityId> eligible_;
    // Front sleepers, back sleepers, standing bodies, then the sweeping body.
    std::vector<bool> asleep_;
    std::vector<vec3> states_;
};

// A wide body sweeps four blocks in one update through a layer of sleepers,
// which stops it, a second one and a layer of standing bodies. `bystanders`
// statics that are not solid lie in the sweep as well.
DenseSweep sweepDenseSite(int workers, int bystanders) {
    World world(kFarCadence, workers);
    std::vector<EntityId> bodies;
    for (int i = 0; i < kDenseFront; ++i) {
        bodies.push_back(spawnDenseSleeper(densePosition(42.0f, i)));
    }
    for (int i = 0; i < kDenseBack; ++i) {
        bodies.push_back(spawnDenseSleeper(densePosition(43.2f, i)));
    }
    spawnBystanders(bystanders, vec3(43.0f, 16.0f, 16.0f));
    world.tick(60);
    for (const EntityId sleeper : bodies) {
        EXPECT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    }
    for (int i = 0; i < kDenseStanding; ++i) {
        bodies.push_back(spawnContactBody(
            {.position_ = densePosition(44.0f, i),
             .classed_ = true,
             .halfExtents_ = kDenseHalfExtents}
        ));
    }
    DenseSweep sweep;
    sweep.eligible_ = bodies;
    std::sort(sweep.eligible_.begin(), sweep.eligible_.end());
    const EntityId sweeper = spawnContactBody(
        {.position_ = vec3(40.0f, 16.0f, 16.0f), .halfExtents_ = vec3(0.5f, 3.0f, 3.0f)}
    );
    bodies.push_back(sweeper);
    world.tickToFarDue();
    EXPECT_TRUE(isFar(bodies[kDenseFront + kDenseBack]));
    setVelocity(sweeper, vec3(240.0f, 0.0f, 0.0f));
    world.beforeResponse_ = [&]() { sweep.gathers_ = gatherOnFreshExecutors(sweeper); };
    world.tick();
    EXPECT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass));
    for (const EntityId body : bodies) {
        sweep.asleep_.push_back(IRPrefab::Collision::isSleeping(body));
        sweep.states_.push_back(positionOf(body));
        sweep.states_.push_back(velocityOf(body));
    }
    return sweep;
}

void expectDenseSweepIsSized(int workers, int bystanders) {
    const DenseSweep sweep = sweepDenseSite(workers, bystanders);
    ASSERT_EQ(sweep.gathers_.size(), static_cast<std::size_t>(workers) + 1u);
    for (const FreshGather &gather : sweep.gathers_) {
        EXPECT_EQ(gather.reached_, sweep.eligible_);
        EXPECT_EQ(gather.hitCapacityAfter_, gather.hitCapacityBefore_);
    }
    for (int body = 0; body < kDenseFront + kDenseBack + kDenseStanding; ++body) {
        const bool staysAsleep = body >= kDenseFront && body < kDenseFront + kDenseBack;
        EXPECT_EQ(sweep.asleep_[static_cast<std::size_t>(body)], staysAsleep) << body;
    }
    const vec3 sweeperPosition = sweep.states_[sweep.states_.size() - 2u];
    EXPECT_NEAR(sweeperPosition.x, 41.3f, kFaceTolerance);

    const DenseSweep inlineSweep = sweepDenseSite(0, 0);
    EXPECT_EQ(sweep.asleep_, inlineSweep.asleep_);
    EXPECT_EQ(sweep.states_, inlineSweep.states_);
}

TEST_P(CollisionCadenceClassTest, DenseSleepersAndStandingBodiesGrowNoHitScratch) {
    static_assert(kDenseFront + kDenseBack + kDenseStanding > 64);
    expectDenseSweepIsSized(GetParam(), 0);
}

// The sleeper query holds every static it overlaps before it drops the ones
// that are not sleepers, so its peak is above what the body can reach.
TEST_P(CollisionCadenceClassTest, StaticsTheSleeperQueryDropsGrowNoHitScratch) {
    expectDenseSweepIsSized(GetParam(), 120);
}

// The body's mask selects no sleeper and the scene has no solid, so it runs no
// query for solids whose sizing could cover the one for sleepers.
TEST_P(CollisionCadenceClassTest, StaticsNearABodyThatMeetsNoSleeperGrowNoHitScratch) {
    constexpr int kBystanders = 80;
    World world(kFarCadence, GetParam());
    const EntityId sleeper = spawnDenseSleeper(vec3(20.0f, 16.0f, 16.0f));
    IREntity::setComponent(
        sleeper,
        C_CollisionLayer{IRComponents::COLLISION_LAYER_PARTICLE, kLayer, true}
    );
    spawnBystanders(kBystanders, vec3(43.0f, 16.0f, 16.0f));
    const EntityId body = spawnContactBody({.position_ = vec3(43.0f, 16.0f, 16.0f)});
    world.tick(60);
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(sleeper));
    std::vector<FreshGather> gathers;
    world.beforeResponse_ = [&]() { gathers = gatherOnFreshExecutors(body); };
    world.tick();
    ASSERT_EQ(gathers.size(), static_cast<std::size_t>(GetParam()) + 1u);
    for (const FreshGather &gather : gathers) {
        EXPECT_TRUE(gather.reached_.empty());
        EXPECT_GE(gather.hitCapacityAfter_, static_cast<std::size_t>(kBystanders));
        EXPECT_EQ(gather.hitCapacityAfter_, gather.hitCapacityBefore_);
    }
}

// Such a row never joins the bodies, and its swept box has no cells to read.
TEST_P(CollisionCadenceClassTest, NonFiniteBodyIsLeftOutOfTheHitSizing) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody({.position_ = vec3(48, 16, 16), .classed_ = true});
    const EntityId fast = spawnContactBody({.position_ = vec3(46.9f, 16, 16)});
    const EntityId broken = spawnContactBody({.position_ = vec3(20, 16, 16)});
    world.tickToFarDue();
    std::vector<FreshGather> gathers;
    world.beforeResponse_ = [&]() {
        setVelocity(broken, vec3(std::numeric_limits<float>::infinity(), 0, 0));
        gathers = gatherOnFreshExecutors(fast);
        setVelocity(broken, vec3(0.0f));
    };
    world.tick();
    ASSERT_FALSE(gathers.empty());
    for (const FreshGather &gather : gathers) {
        EXPECT_TRUE(gather.reached_.empty());
        EXPECT_EQ(gather.hitCapacityAfter_, gather.hitCapacityBefore_);
    }
    EXPECT_EQ(positionOf(slow), vec3(48, 16, 16));
}

TEST_P(CollisionCadenceClassTest, SlowBodyHandsItsVelocityToAFastOne) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody({.position_ = vec3(44, 16, 16), .classed_ = true});
    const EntityId fast = spawnContactBody({.position_ = vec3(45.5f, 16, 16)});
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));
    setVelocity(slow, vec3(6, 0, 0));
    for (int update = 0; update < 12; ++update) {
        world.tick();
        ASSERT_GE(gapBetween(slow, fast), -kFaceTolerance) << update;
    }
    EXPECT_NEAR(positionOf(slow).x, 44.5f, kFaceTolerance);
    EXPECT_EQ(velocityOf(slow), vec3(0.0f));
    EXPECT_EQ(velocityOf(fast), vec3(6, 0, 0));
}

TEST_P(CollisionCadenceClassTest, SlowBodiesMeetOnlyInTheirOwnUpdates) {
    World world(kFarCadence, GetParam());
    const EntityId left = spawnContactBody({.position_ = vec3(44, 16, 16), .classed_ = true});
    const EntityId right = spawnContactBody({.position_ = vec3(48, 16, 16), .classed_ = true});
    world.tickToFarDue();
    ASSERT_TRUE(isFar(left) && isFar(right));
    setVelocity(left, vec3(6, 0, 0));
    setVelocity(right, vec3(-6, 0, 0));
    std::uint64_t hits = 0;
    for (int update = 0; update < 40; ++update) {
        world.tick();
        const bool due = IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass);
        ASSERT_EQ(bodyCounts(world).bodies_, due ? 2u : 0u) << update;
        ASSERT_GE(gapBetween(left, right), -kFaceTolerance) << update;
        hits += bodyCounts(world).hits_;
    }
    EXPECT_EQ(hits, 1u);
    EXPECT_EQ(velocityOf(left), vec3(-6, 0, 0));
    EXPECT_EQ(velocityOf(right), vec3(6, 0, 0));
}

// Two fast bodies each reach both slow ones in every update. The slow ones come
// in as neighbors until their own dispatch makes them rows, with their own
// interval.
TEST_P(CollisionCadenceClassTest, StandingBodiesJoinTheBatchOnceAndBecomeRowsWhenDue) {
    World world(kFarCadence, GetParam());
    const auto spawnAt = [](vec3 position, float halfWidth, bool classed) {
        return spawnContactBody(
            {.position_ = position,
             .classed_ = classed,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true},
             .halfExtents_ = vec3(0.5f, halfWidth, 0.5f)}
        );
    };
    const std::array<EntityId, 2> slow{
        spawnAt(vec3(48, 15, 16), 0.5f, true),
        spawnAt(vec3(48, 17, 16), 0.5f, true)
    };
    const std::array<EntityId, 2> fast{
        spawnAt(vec3(47, 16, 16), 2.0f, false),
        spawnAt(vec3(49, 16, 16), 2.0f, false)
    };
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow[0]) && isFar(slow[1]));
    std::vector<EntityId> everyBody{slow[0], slow[1], fast[0], fast[1]};
    std::sort(everyBody.begin(), everyBody.end());

    constexpr float kUpdate = 1.0f / 60.0f;
    int dueUpdates = 0;
    for (int update = 0; update < 3 * kFarCadence; ++update) {
        world.tick();
        const bool due = IRSystem::cadenceClassDue(IRTime::Events::UPDATE, kFarClass);
        dueUpdates += due ? 1 : 0;
        std::vector<EntityId> batch;
        for (const auto &row : responseOf(world).bodyRows_) {
            batch.push_back(row.entity_);
            const bool isSlow = row.entity_ == slow[0] || row.entity_ == slow[1];
            EXPECT_EQ(row.body_.fixed_, isSlow && !due) << update;
            const float slowInterval = due ? static_cast<float>(kFarCadence) * kUpdate : 0.0f;
            EXPECT_FLOAT_EQ(row.deltaTime_, isSlow ? slowInterval : kUpdate) << update;
        }
        std::sort(batch.begin(), batch.end());
        EXPECT_EQ(batch, everyBody) << update;
        EXPECT_EQ(bodyCounts(world).bodies_, everyBody.size()) << update;
    }
    EXPECT_EQ(dueUpdates, 3);
}

// The index files a slow body where it was integrated to. The response then
// stopped it on a wall two blocks short of that.
TEST_P(CollisionCadenceClassTest, FastBodyMeetsASlowOneWhereTheResponseLeftIt) {
    World world(kFarCadence, GetParam());
    IREntity::createEntity(
        C_LocalTransform{vec3(51, 16, 16)},
        C_ColliderIso3DAABB{vec3(0.5f, 2.0f, 2.0f)},
        C_CollisionLayer{kLayer, kLayer, true}
    );
    const EntityId slow = spawnContactBody(
        {.position_ = vec3(49.5f, 16, 16),
         .classed_ = true,
         .response_ = C_CollisionResponse{0.0f, 0.0f, true}}
    );
    const EntityId fast = spawnContactBody(
        {.position_ = vec3(48.4f, 16, 16), .response_ = C_CollisionResponse{0.0f, 0.0f, true}}
    );
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));
    setVelocity(slow, vec3(60, 0, 0));
    world.tickToFarDue();
    ASSERT_EQ(positionOf(slow).x, 50.0f);
    setVelocity(fast, vec3(45, 0, 0));
    for (int update = 0; update < 3; ++update) {
        world.tick();
        ASSERT_GE(gapBetween(slow, fast), -kFaceTolerance) << update;
    }
    EXPECT_NEAR(positionOf(fast).x, 49.0f, kFaceTolerance);
}

// A pile whose levels alternate between the classes rests, bit for bit, on
// both sides of the slow class's updates, and then sleeps.
TEST_P(CollisionCadenceClassTest, PileOfBothClassesRestsStillAndSleeps) {
    for (const bool slowIsLowest : {true, false}) {
        World world(kFarCadence, GetParam());
        std::vector<EntityId> pile;
        for (int level = 0; level < 3; ++level) {
            C_CollisionResponse response{0.0f, 0.5f, true, 17.0f};
            response.hasFloor_ = level == 0;
            pile.push_back(spawnContactBody(
                {.position_ = vec3(48, 16, 16.5f - static_cast<float>(level)),
                 .classed_ = (level % 2 == 0) == slowIsLowest,
                 .response_ = response}
            ));
        }
        world.tickToFarDue();
        for (const EntityId body : pile) {
            IREntity::getComponent<C_Acceleration3D>(body) = C_Acceleration3D{0.0f, 0.0f, 20.0f};
        }
        world.tickToFarDue();
        for (int update = 0; update < 60; ++update) {
            world.tick();
            for (std::size_t level = 0; level < pile.size(); ++level) {
                ASSERT_EQ(positionOf(pile[level]), vec3(48, 16, 16.5f - static_cast<float>(level)))
                    << update << " level " << level << " slow lowest " << slowIsLowest;
                ASSERT_TRUE(IREntity::getComponent<C_CollisionResponse>(pile[level]).resting_)
                    << update << " level " << level << " slow lowest " << slowIsLowest;
            }
        }
        world.tick(400);
        for (const EntityId body : pile) {
            EXPECT_TRUE(IRPrefab::Collision::isSleeping(body));
        }
    }
}

TEST_P(CollisionCadenceClassTest, BodiesOfTwoClassesEnterAndExitOnce) {
    for (const bool slowListens : {true, false}) {
        World world(kFarCadence, GetParam());
        const EntityId slow = spawnContactBody(
            {.position_ = vec3(48, 16, 16.5f),
             .classed_ = true,
             .listens_ = slowListens,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true, 17.0f}}
        );
        const EntityId fast = spawnContactBody(
            {.position_ = vec3(48, 16, 14.0f),
             .gravity_ = 20.0f,
             .listens_ = !slowListens,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true}}
        );
        const EntityId listener = slowListens ? slow : fast;
        Edges edges;
        for (int update = 0; update < 90; ++update) {
            world.tick();
            edges.count(eventOf(listener));
        }
        EXPECT_EQ(edges.entered_, 1) << slowListens;
        EXPECT_EQ(edges.exited_, 0) << slowListens;
        EXPECT_TRUE(eventOf(listener).touching_);
        EXPECT_EQ(positionOf(fast).z, 15.5f);
        IRPrefab::Collision::wake(fast);
        IREntity::getComponent<C_Acceleration3D>(fast) = C_Acceleration3D{0.0f, 0.0f, 0.0f};
        world.tick();
        setVelocity(fast, vec3(0, 0, -20));
        for (int update = 0; update < 12; ++update) {
            world.tick();
            edges.count(eventOf(listener));
        }
        EXPECT_EQ(edges.entered_, 1) << slowListens;
        EXPECT_EQ(edges.exited_, 1) << slowListens;
    }
}

// The faster of the two classes ends the contact, whatever part of the slower
// one's interval the bodies part in.
TEST_P(CollisionCadenceClassTest, FastBodyLeavingASlowOneExitsWithoutWaitingForIt) {
    for (int phase = 0; phase < kFarCadence; ++phase) {
        World world(kFarCadence, GetParam());
        const EntityId slow = spawnContactBody(
            {.position_ = vec3(48, 16, 16.5f),
             .classed_ = true,
             .listens_ = true,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true, 17.0f}}
        );
        const EntityId fast = spawnContactBody(
            {.position_ = vec3(48, 16, 15.4f),
             .gravity_ = 20.0f,
             .listens_ = true,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true}}
        );
        world.tickToFarDue();
        ASSERT_TRUE(isFar(slow));
        world.tick(4 * kFarCadence + phase);
        ASSERT_TRUE(eventOf(slow).touching_ && eventOf(fast).touching_) << phase;
        setVelocity(fast, vec3(0, 0, -20));
        world.tick(2);
        EXPECT_FALSE(eventOf(slow).touching_) << phase;
        EXPECT_FALSE(eventOf(fast).touching_) << phase;
    }
}

// Gravity is added to a slow body in every update, and only its own dispatch
// stops it on its floor. What lands on it in between bounces off a body at
// rest, and the slow body keeps what gravity added.
TEST_P(CollisionCadenceClassTest, FallOfASupportedSlowBodyReachesNothingOnIt) {
    constexpr float kGravity = 20.0f;
    for (int phase = 0; phase < kFarCadence; ++phase) {
        World world(kFarCadence, GetParam());
        const EntityId slow = spawnContactBody(
            {.position_ = vec3(48, 16, 16.5f),
             .gravity_ = kGravity,
             .classed_ = true,
             .response_ = C_CollisionResponse{0.0f, 0.0f, true, 17.0f}}
        );
        world.tickToFarDue();
        world.tickToFarDue();
        world.tick(phase);
        const EntityId fast = spawnContactBody({.position_ = vec3(48, 16, 15.45f)});
        setVelocity(fast, vec3(0, 0, 6));
        for (int update = 1; update <= 2; ++update) {
            world.tick();
            const int sinceDue = (phase + update) % kFarCadence;
            EXPECT_NEAR(
                velocityOf(slow).z,
                static_cast<float>(sinceDue) * kGravity / 60.0f,
                1.0e-5f
            ) << phase
              << " update " << update;
        }
        EXPECT_EQ(velocityOf(fast), vec3(0, 0, -6)) << phase;
        EXPECT_EQ(positionOf(slow), vec3(48, 16, 16.5f)) << phase;
    }
}

TEST_P(CollisionCadenceClassTest, FastBodyWakesASlowSleeper) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody(
        {.position_ = vec3(48, 16, 16.5f),
         .gravity_ = 10.0f,
         .classed_ = true,
         .response_ = C_CollisionResponse{1.0f, 0.0f, true, 17.0f}}
    );
    world.tick(300);
    ASSERT_TRUE(IRPrefab::Collision::isSleeping(slow));
    const EntityId fast = spawnContactBody({.position_ = vec3(46.5f, 16, 16.5f)});
    world.tick();
    setVelocity(fast, vec3(12, 0, 0));
    world.tick(4);
    EXPECT_FALSE(IRPrefab::Collision::isSleeping(slow));
    EXPECT_EQ(velocityOf(fast).x, 0.0f);
    EXPECT_EQ(velocityOf(slow).x, 12.0f);
    world.tick(8);
    EXPECT_GT(positionOf(slow).x, 48.5f);
    EXPECT_GE(gapBetween(slow, fast), -kFaceTolerance);
}

TEST_P(CollisionCadenceClassTest, BodyOfAClassOutOfCollisionIsPassedThrough) {
    World world(kFarCadence, GetParam());
    const EntityId slow = spawnContactBody({.position_ = vec3(48, 16, 16), .classed_ = true});
    const EntityId fast = spawnContactBody({.position_ = vec3(46.5f, 16, 16)});
    world.tickToFarDue();
    ASSERT_TRUE(isFar(slow));
    IRPrefab::Collision::setClassCollides(kFarClass, false);
    setVelocity(fast, vec3(12, 0, 0));
    world.tick(20);
    EXPECT_EQ(velocityOf(fast), vec3(12, 0, 0));
    EXPECT_EQ(velocityOf(slow), vec3(0.0f));
    EXPECT_NEAR(positionOf(fast).x, 50.5f, kFaceTolerance);
    EXPECT_EQ(bodyCounts(world).hits_, 0u);
}

// Bodies of both classes raining into one box: no update ends with two of them
// overlapping, and neither the creation order nor the workers change a bit.
std::vector<vec3> rainOfBothClasses(int workers, bool reversed) {
    constexpr int kBodies = 40;
    World world(kFarCadence, workers);
    for (const float side : {-1.0f, 1.0f}) {
        for (const bool alongX : {true, false}) {
            IREntity::createEntity(
                C_LocalTransform{
                    vec3(48, 16, 0) + (alongX ? vec3(side * 4, 0, 0) : vec3(0, side * 4, 0))
                },
                C_ColliderIso3DAABB{alongX ? vec3(1, 5, 60) : vec3(5, 1, 60)},
                C_CollisionLayer{kLayer, kLayer, true}
            );
        }
    }
    std::vector<EntityId> bodies(kBodies);
    for (int n = 0; n < kBodies; ++n) {
        const int i = reversed ? kBodies - 1 - n : n;
        const float f = static_cast<float>(i);
        bodies[static_cast<std::size_t>(i)] = spawnContactBody(
            {.position_ = vec3(
                 46.0f + 1.3f * static_cast<float>(i % 4) + 0.01f * f,
                 14.0f + 1.3f * static_cast<float>((i / 4) % 4) - 0.01f * f,
                 30.0f - 0.45f * f
             ),
             .gravity_ = 20.0f,
             .classed_ = i % 3 != 0,
             .response_ = C_CollisionResponse{0.1f * static_cast<float>(i % 6), 0.2f, true, 31.0f},
             .halfExtents_ = vec3(0.3f + 0.05f * static_cast<float>(i % 5))}
        );
    }
    std::vector<vec3> states;
    for (int update = 0; update < 600; ++update) {
        world.tick();
        for (int a = 0; a < kBodies; ++a) {
            for (int b = a + 1; b < kBodies; ++b) {
                const float gap = gapBetween(
                    bodies[static_cast<std::size_t>(a)],
                    bodies[static_cast<std::size_t>(b)]
                );
                if (gap < -kFaceTolerance) {
                    ADD_FAILURE() << "update " << update << ": " << a << " and " << b
                                  << " overlap by " << -gap;
                    return states;
                }
            }
        }
        if (update % 50 == 49) {
            for (const EntityId body : bodies) {
                states.push_back(positionOf(body));
                states.push_back(velocityOf(body));
            }
        }
    }
    return states;
}

TEST(CollisionCadenceClassCrowdTest, BodiesOfBothClassesEndClearInAnyOrder) {
    const std::vector<vec3> expected = rainOfBothClasses(0, false);
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(rainOfBothClasses(0, true), expected);
    EXPECT_EQ(rainOfBothClasses(4, false), expected);
    EXPECT_EQ(rainOfBothClasses(4, true), expected);
}

TEST_P(CollisionCadenceClassTest, ListenerChangesAfterTheIndexBuildKeepOneEventWrite) {
    for (const ListenerChange change :
         {ListenerChange::TO_CLASS_ZERO,
          ListenerChange::TO_CLASS_ONE,
          ListenerChange::TO_CLASS_TWO,
          ListenerChange::STATIC,
          ListenerChange::DISABLE_CLASS,
          ListenerChange::DESTROY}) {
        SCOPED_TRACE(static_cast<int>(change));
        World world(kFarCadence, GetParam());
        const bool startsInClassZero = change == ListenerChange::TO_CLASS_ONE;
        const bool becomesStatic = change == ListenerChange::STATIC;
        const vec3 listenerPosition = vec3(becomesStatic ? 48.0f : 32.5f, 16.0f, 16.0f);
        const EntityId listener =
            startsInClassZero ? makeUnclassedMover(listenerPosition) : makeMover(listenerPosition);
        const EntityId other = becomesStatic ? IREntity::createEntity(
                                                   C_LocalTransform{vec3(50.5f, 16.0f, 16.0f)},
                                                   C_ColliderIso3DAABB{vec3(0.5f)},
                                                   C_CollisionLayer{kLayer, kLayer, true},
                                                   C_Static{},
                                                   C_ContactEvent{}
                                               )
                                             : makeUnclassedMover(vec3(30.0f, 16.0f, 16.0f));
        const EntityId trigger =
            IREntity::createEntity(C_ChangeListenerAfterColliderBuild{listener, change, false});
        world.tickToFarDue();
        ASSERT_EQ(isFar(listener), !startsInClassZero);
        const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
        setVelocity(becomesStatic ? listener : other, vec3(0.4f / dt, 0.0f, 0.0f));
        world.tick(3);
        ASSERT_FALSE(eventOf(other).touching_);
        IREntity::getComponent<C_ChangeListenerAfterColliderBuild>(trigger).armed_ = true;
        world.tick();

        if (change == ListenerChange::TO_CLASS_TWO) {
            EXPECT_FALSE(IRSystem::cadenceClassDue(IRTime::Events::UPDATE, 2));
        }
        if (change == ListenerChange::DESTROY) {
            EXPECT_FALSE(IREntity::entityExists(listener));
            EXPECT_TRUE(eventOf(other).entered_);
            EXPECT_TRUE(eventOf(other).touching_);
            world.tick();
            EXPECT_TRUE(eventOf(other).exited_);
            EXPECT_FALSE(eventOf(other).touching_);
        } else {
            EXPECT_TRUE(eventOf(listener).entered_);
            EXPECT_TRUE(eventOf(listener).touching_);
            EXPECT_TRUE(eventOf(other).entered_);
            EXPECT_TRUE(eventOf(other).touching_);
            world.tick();
            EXPECT_FALSE(eventOf(listener).entered_);
            EXPECT_FALSE(eventOf(other).entered_);
            EXPECT_EQ(eventOf(listener).exited_, becomesStatic);
            EXPECT_EQ(eventOf(listener).touching_, !becomesStatic);
            const bool counterpartExits = becomesStatic || change == ListenerChange::DISABLE_CLASS;
            EXPECT_EQ(eventOf(other).exited_, counterpartExits);
            EXPECT_EQ(eventOf(other).touching_, !counterpartExits);
        }
        if (change == ListenerChange::DISABLE_CLASS) {
            IRPrefab::Collision::setClassCollides(kFarClass, true);
        }
    }
}

TEST_P(CollisionCadenceClassTest, RestingListenerDeclaredStaticAfterTheIndexBuildExitsOnce) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 20.0f), true);
    const EntityId listener = makeBody(vec3(48.0f, 16.0f, 19.0f), 20.0f);
    const EntityId trigger = IREntity::createEntity(
        C_ChangeListenerAfterColliderBuild{listener, ListenerChange::STATIC, false}
    );
    for (int update = 0;
         update < 16 && !IREntity::getComponent<C_CollisionResponse>(listener).resting_;
         ++update) {
        world.tick();
    }
    ASSERT_TRUE(IREntity::getComponent<C_CollisionResponse>(listener).resting_);
    ASSERT_TRUE(eventOf(listener).touching_);
    ASSERT_TRUE(eventOf(floor).touching_);

    world.tickToFarDue();
    world.tick(3);
    IREntity::getComponent<C_ChangeListenerAfterColliderBuild>(trigger).armed_ = true;
    world.tick();
    EXPECT_EQ(eventOf(listener).tick_, world.buffer().tick_);
    EXPECT_TRUE(eventOf(listener).stayed_);
    EXPECT_TRUE(eventOf(floor).stayed_);
    world.tick();
    EXPECT_TRUE(eventOf(listener).exited_);
    EXPECT_TRUE(eventOf(floor).exited_);
    EXPECT_FALSE(eventOf(listener).touching_);
    EXPECT_FALSE(eventOf(floor).touching_);
}

TEST_P(CollisionCadenceClassTest, RestingListenerFallsAsleepAfterTheIndexBuild) {
    World world(kFarCadence, GetParam());
    const EntityId floor = makeFloor(vec3(48.0f, 16.0f, 20.0f), true);
    const EntityId listener = makeBody(vec3(48.0f, 16.0f, 19.0f), 20.0f);
    const EntityId trigger = IREntity::createEntity(
        C_ChangeListenerAfterColliderBuild{listener, ListenerChange::ASLEEP, false}
    );
    for (int update = 0; update < 160; ++update) {
        world.tick();
        const auto evidence = world.index().sleepEvidence_.find(listener);
        if (evidence != world.index().sleepEvidence_.end() &&
            evidence->second.count_ + 1u == IRPrefab::Collision::kCollisionSleepRestTicks) {
            break;
        }
    }
    auto &index = IREntity::singleton<C_ColliderIndex>();
    auto evidence = index.sleepEvidence_.find(listener);
    ASSERT_NE(evidence, index.sleepEvidence_.end());
    ASSERT_EQ(evidence->second.count_ + 1u, IRPrefab::Collision::kCollisionSleepRestTicks);
    ASSERT_FALSE(IRPrefab::Collision::isSleeping(listener));
    ASSERT_TRUE(eventOf(listener).touching_);
    ASSERT_TRUE(eventOf(floor).touching_);

    evidence->second.count_ = IRPrefab::Collision::kCollisionSleepRestTicks;
    IREntity::getComponent<C_Acceleration3D>(listener) = C_Acceleration3D{};
    IREntity::getComponent<C_ChangeListenerAfterColliderBuild>(trigger).armed_ = true;
    world.tick();
    EXPECT_TRUE(IRPrefab::Collision::isSleeping(listener));
    EXPECT_TRUE(eventOf(listener).stayed_);
    EXPECT_TRUE(eventOf(floor).stayed_);
    world.tick();
    EXPECT_TRUE(eventOf(listener).stayed_);
    EXPECT_TRUE(eventOf(floor).stayed_);
}

TEST_P(CollisionCadenceClassTest, FirstSeenListenerWithoutAnIndexBuildGetsItsEvent) {
    World world(kFarCadence, GetParam(), false);
    world.tickToFarDue();
    world.tick(3);
    const EntityId listener = makeUnclassedMover(vec3(16.0f, 16.0f, 16.0f));
    IREntity::setComponent(listener, C_CadenceClass<1>{});
    const EntityId wall = IREntity::createEntity(
        C_LocalTransform{vec3(17.0f, 16.0f, 16.0f)},
        C_ColliderIso3DAABB{vec3(0.5f)},
        C_CollisionLayer{kLayer, kLayer, true},
        C_Static{},
        C_ContactEvent{}
    );

    world.tick();
    EXPECT_TRUE(eventOf(listener).entered_);
    EXPECT_TRUE(eventOf(listener).touching_);
    EXPECT_TRUE(eventOf(wall).entered_);
    EXPECT_TRUE(eventOf(wall).touching_);
    world.tick();
    EXPECT_TRUE(eventOf(listener).stayed_);
    EXPECT_TRUE(eventOf(wall).stayed_);
}

TEST_P(CollisionCadenceClassTest, HeldPairsStayInPairOrderWhenContactTimeOpposesIt) {
    for (const bool wallsListen : {false, true}) {
        SCOPED_TRACE(wallsListen);
        World world(kFarCadence, GetParam());
        const EntityId listener = makeMover(vec3(48.0f, 16.0f, 16.0f));
        const auto makeWall = [wallsListen](float x) {
            const EntityId wall = IREntity::createEntity(
                C_LocalTransform{vec3(x, 16.0f, 16.0f)},
                C_ColliderIso3DAABB{vec3(0.5f)},
                C_CollisionLayer{kLayer, kLayer, true},
                C_Static{}
            );
            if (wallsListen) {
                IREntity::setComponent(wall, C_ContactEvent{});
            }
            return wall;
        };
        const EntityId farWall = makeWall(52.0f);
        const EntityId nearWall = makeWall(50.0f);
        ASSERT_LT(listener, farWall);
        ASSERT_LT(farWall, nearWall);
        world.tickToFarDue();
        const float dt = static_cast<float>(IRTime::deltaTime(IRTime::UPDATE));
        setVelocity(listener, vec3(1.0f / dt, 0.0f, 0.0f));
        world.tick(4);

        const C_ContactEvent &event = eventOf(listener);
        ASSERT_EQ(event.count_, 2u);
        EXPECT_EQ(world.buffer().records_[event.first_].other_, nearWall);
        EXPECT_EQ(world.buffer().records_[event.first_ + 1].other_, farWall);
        world.tick();
        ASSERT_EQ(world.buffer().heldPairs_.size(), 2u);
        EXPECT_EQ(world.buffer().heldPairs_[0].a_, listener);
        EXPECT_EQ(world.buffer().heldPairs_[0].b_, farWall);
        EXPECT_EQ(world.buffer().heldPairs_[1].a_, listener);
        EXPECT_EQ(world.buffer().heldPairs_[1].b_, nearWall);
    }
}

// ---- The edges slow rows note -------------------------------------------

constexpr int kEdgeListeners = 64;

// Listeners that each meet a wall of their own. Every scene takes a new world:
// the edge list keeps its capacity, so an earlier burst would hide a growth.
struct EdgeScene {
    struct Listener {
        EntityId entity_ = IREntity::kNullEntity;
        vec3 apart_ = vec3(0.0f);
        bool touching_ = false;
        Edges edges_;
    };

    explicit EdgeScene(int workers)
        : world_{kFarCadence, workers, true, &slowRows_} {}

    // No velocity, so a listener is tested where it was put and not swept there.
    void add(int count, IRSystem::CadenceClassId cls, bool listens = true) {
        for (int i = 0; i < count; ++i) {
            const vec3 apart(4.0f * static_cast<float>(listeners_.size()), 0.0f, 0.0f);
            const EntityId entity = IREntity::createEntity(
                C_LocalTransform{apart},
                C_ColliderIso3DAABB{vec3(0.5f)},
                C_CollisionLayer{kLayer, kLayer, true}
            );
            if (listens) {
                IREntity::setComponent(entity, C_ContactEvent{});
            }
            if (cls == 1) {
                IREntity::setComponent(entity, C_CadenceClass<1>{});
            } else if (cls == 2) {
                IREntity::setComponent(entity, C_CadenceClass<2>{});
            }
            IREntity::createEntity(
                C_LocalTransform{apart + vec3(0.0f, 3.0f, 0.0f)},
                C_ColliderIso3DAABB{vec3(0.5f)},
                C_CollisionLayer{kLayer, kLayer, true},
                C_Static{}
            );
            listeners_.push_back({.entity_ = entity, .apart_ = apart});
        }
    }

    // Applies `change` to every listener in the next update, after its build.
    void changeAfterBuild(ListenerChange change) {
        for (const Listener &listener : listeners_) {
            IREntity::createEntity(
                C_ChangeListenerAfterColliderBuild{listener.entity_, change, true}
            );
        }
    }

    // To the end of an update every slow class is due in.
    void tickToAllDue() {
        do {
            world_.tick();
        } while (!IRSystem::cadenceClassDue(IRTime::Events::UPDATE, 1) ||
                 !IRSystem::cadenceClassDue(IRTime::Events::UPDATE, 2));
    }

    void place(int first, int count, bool touching) {
        for (int i = first; i < first + count; ++i) {
            const Listener &listener = listeners_[static_cast<std::size_t>(i)];
            IREntity::getComponent<C_LocalTransform>(listener.entity_).translation_ =
                listener.apart_ + vec3(0.0f, touching ? 2.5f : 0.0f, 0.0f);
        }
    }

    // Updates in which every listener keeps its contact or its lack of one.
    void hold(int updates) {
        for (int update = 0; update < updates; ++update) {
            world_.tick();
            for (Listener &listener : listeners_) {
                const C_ContactEvent &event = eventOf(listener.entity_);
                listener.edges_.count(event);
                EXPECT_EQ(event.touching_, listener.touching_) << listener.entity_;
                EXPECT_FALSE(event.entered_) << listener.entity_;
                EXPECT_FALSE(event.exited_) << listener.entity_;
            }
        }
    }

    // One update in which the slow rows of `count` listeners, and no other
    // listener, write an edge.
    void tickEdges(int first, int count, bool touching) {
        const SlowRowCounts before = slowRows_;
        world_.tick();
        EXPECT_EQ(slowRows_.entered_ - before.entered_, touching ? count : 0);
        EXPECT_EQ(slowRows_.exited_ - before.exited_, touching ? 0 : count);
        for (int i = 0; i < static_cast<int>(listeners_.size()); ++i) {
            Listener &listener = listeners_[static_cast<std::size_t>(i)];
            const bool crosses = i >= first && i < first + count;
            listener.touching_ = crosses ? touching : listener.touching_;
            const C_ContactEvent &event = eventOf(listener.entity_);
            listener.edges_.count(event);
            EXPECT_EQ(event.touching_, listener.touching_) << i;
            EXPECT_EQ(event.entered_, crosses && touching) << i;
            EXPECT_EQ(event.exited_, crosses && !touching) << i;
        }
    }

    // From the end of a due update: moves the listeners in the last interval
    // of class 1 before the due update `updates` later, which writes the edges.
    void cross(int first, int count, bool touching, int updates = kFarCadence) {
        hold(updates - kFarCadence);
        place(first, count, touching);
        hold(kFarCadence - 1);
        tickEdges(first, count, touching);
    }

    void expectOneEnterAndOneExitEach() const {
        for (const Listener &listener : listeners_) {
            EXPECT_EQ(listener.edges_.entered_, 1) << listener.entity_;
            EXPECT_EQ(listener.edges_.exited_, 1) << listener.entity_;
        }
    }

    SlowRowCounts slowRows_;
    World world_;
    std::vector<Listener> listeners_;
};

TEST_P(CollisionCadenceClassTest, SlowRowsNoteABurstOfEdgesWithoutAllocating) {
    EdgeScene scene(GetParam());
    scene.add(kEdgeListeners, 1);
    scene.tickToAllDue();
    scene.hold(2 * kFarCadence);
    scene.cross(0, kEdgeListeners, true);
    scene.hold(2 * kFarCadence);
    scene.cross(0, kEdgeListeners, false);
    scene.hold(kFarCadence);
    scene.expectOneEnterAndOneExitEach();
    EXPECT_EQ(scene.slowRows_.allocations_, 0u);
}

TEST_P(CollisionCadenceClassTest, SlowRowsNoteABurstAfterSmallerOnesWithoutAllocating) {
    constexpr int kStep = 8;
    EdgeScene scene(GetParam());
    scene.add(kEdgeListeners, 1);
    scene.tickToAllDue();
    for (int first = 0; first < kEdgeListeners; first += kStep) {
        scene.cross(first, kStep, true);
    }
    scene.hold(kFarCadence);
    scene.cross(0, kEdgeListeners, false);
    scene.hold(kFarCadence);
    scene.expectOneEnterAndOneExitEach();
    EXPECT_EQ(scene.slowRows_.allocations_, 0u);
}

// The dispatch of class 2 adds its edges to those class 1 listed in the same
// update.
TEST_P(CollisionCadenceClassTest, TwoSlowClassesNoteTheirEdgesWithoutAllocating) {
    constexpr int kClassOneListeners = 32;
    constexpr int kListeners = kClassOneListeners + kEdgeListeners;
    EdgeScene scene(GetParam());
    scene.add(kClassOneListeners, 1);
    scene.add(kEdgeListeners, 2);
    scene.tickToAllDue();
    scene.cross(0, kListeners, true, kSlowestCadence);
    scene.cross(0, kListeners, false, kSlowestCadence);
    scene.hold(kSlowestCadence);
    scene.expectOneEnterAndOneExitEach();
    EXPECT_EQ(scene.slowRows_.allocations_, 0u);
}

// The index filed every listener in class 0, so class 1 has no record of it.
// The overlap starts in the update of the change: class 0 would take the enter
// in an earlier one.
TEST_P(CollisionCadenceClassTest, RowsThatJoinedASlowClassAfterTheBuildNoteEdgesWithoutAllocating) {
    EdgeScene scene(GetParam());
    scene.add(kEdgeListeners, IRSystem::kDefaultCadenceClass);
    scene.tickToAllDue();
    scene.hold(kFarCadence - 1);
    scene.place(0, kEdgeListeners, true);
    scene.changeAfterBuild(ListenerChange::TO_CLASS_ONE);
    scene.tickEdges(0, kEdgeListeners, true);
    scene.hold(kFarCadence);
    scene.cross(0, kEdgeListeners, false);
    scene.hold(kFarCadence);
    scene.expectOneEnterAndOneExitEach();
    EXPECT_EQ(scene.slowRows_.allocations_, 0u);
}

// The index counted no listener in the update these rows write their exit in.
TEST_P(CollisionCadenceClassTest, RowsThatListenSinceTheBuildNoteEdgesWithoutAllocating) {
    EdgeScene scene(GetParam());
    scene.add(kEdgeListeners, 1, false);
    scene.tickToAllDue();
    scene.world_.tick(kFarCadence - 1);
    scene.changeAfterBuild(ListenerChange::LISTEN_TOUCHING);
    scene.tickEdges(0, kEdgeListeners, false);
    scene.hold(kFarCadence);
    EXPECT_EQ(scene.slowRows_.allocations_, 0u);
}

INSTANTIATE_TEST_SUITE_P(InlineAndTwoWorkers, CollisionCadenceClassTest, testing::Values(0, 2));

} // namespace
