#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/time/time_manager.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/update/clip_component_table.hpp>
#include <irreden/update/components/component_action_animation.hpp>
#include <irreden/update/components/component_animation_clip.hpp>
#include <irreden/update/components/component_contact_event.hpp>
#include <irreden/update/components/component_rhythmic_launch.hpp>
#include <irreden/update/systems/system_action_animation.hpp>

#include <cstddef>
#include <unordered_map>
#include <vector>

namespace {

using IRComponents::ActionAnimationPhase;
using IRComponents::ANIM_TRIGGER_CONTACT_ENTER;
using IRComponents::ANIM_TRIGGER_TIMER_SYNC;
using IRComponents::AnimationBinding;
using IRComponents::C_ActionAnimation;
using IRComponents::C_AnimationClip;
using IRComponents::C_ContactEvent;
using IRComponents::C_LocalTransform;
using IRComponents::C_RhythmicLaunch;
using IREntity::EntityId;
using IRMath::vec3;

constexpr vec3 kOrigin = vec3(1.0f, 2.0f, 3.0f);
constexpr vec3 kDirection = vec3(0.0f, 0.0f, -1.0f);

// Puts a row in a second archetype.
struct C_ActionAnimationTestTag {
    int value_ = 0;
};

struct FrameAllocations {
    std::size_t beginTick_ = 0;
    std::size_t tick_ = 0;
};

class ActionAnimationTest : public testing::Test {
  protected:
    using ActionAnimationSystem = IRSystem::System<IRSystem::ACTION_ANIMATION>;

    ActionAnimationTest()
        : m_time_manager{}
        , m_entity_manager{}
        , m_system_manager{}
        , m_system_id{IRSystem::createSystem<IRSystem::ACTION_ANIMATION>()}
        , m_system{IRSystem::getSystemParams<ActionAnimationSystem>(m_system_id)}
        , m_dt{IRTime::deltaTime(IRTime::UPDATE)} {}

    // A clip of one linear phase from 0 to `endDisplacement`.
    EntityId makeClip(float endDisplacement, int frames = 10) const {
        C_AnimationClip clip;
        clip.addPhase(phase(0.0f, endDisplacement, frames));
        return IREntity::createEntity(clip);
    }

    ActionAnimationPhase phase(float start, float end, int frames) const {
        return ActionAnimationPhase{
            m_dt * frames,
            start,
            end,
            IRMath::IREasingFunctions::kLinearInterpolation
        };
    }

    static AnimationBinding onContact(EntityId clip, bool canInterrupt = false) {
        return AnimationBinding{ANIM_TRIGGER_CONTACT_ENTER, clip, 0.0, canInterrupt};
    }

    template <typename... Extra>
    static EntityId makeRow(const std::vector<AnimationBinding> &bindings, Extra... extra) {
        C_ActionAnimation anim;
        anim.direction_ = kDirection;
        for (const AnimationBinding &binding : bindings) {
            anim.addBinding(binding);
        }
        return IREntity::createEntity(anim, C_LocalTransform{kOrigin}, C_ContactEvent{}, extra...);
    }

    static C_ActionAnimation &anim(EntityId row) {
        return IREntity::getComponent<C_ActionAnimation>(row);
    }

    static void enterContact(EntityId row) {
        IREntity::getComponent<C_ContactEvent>(row).entered_ = true;
    }

    static void expectDisplacement(EntityId row, float displacement) {
        EXPECT_FLOAT_EQ(anim(row).currentDisplacement_, displacement);
        const vec3 expected = kOrigin + kDirection * displacement;
        const vec3 actual = IREntity::getComponent<C_LocalTransform>(row).translation_;
        EXPECT_FLOAT_EQ(actual.x, expected.x);
        EXPECT_FLOAT_EQ(actual.y, expected.y);
        EXPECT_FLOAT_EQ(actual.z, expected.z);
    }

    // One dispatch of the system's own hooks, with the allocations of each
    // hook counted apart. Contact enters last one frame.
    FrameAllocations frame() {
        struct Row {
            C_ActionAnimation *anim_;
            C_LocalTransform *transform_;
            C_ContactEvent *contact_;
        };
        std::vector<Row> rows;
        for (IREntity::ArchetypeNode *node : IREntity::queryArchetypeNodesSimple(
                 IREntity::getArchetype<C_ActionAnimation, C_LocalTransform, C_ContactEvent>()
             )) {
            auto &anims = IREntity::getComponentData<C_ActionAnimation>(node);
            auto &transforms = IREntity::getComponentData<C_LocalTransform>(node);
            auto &contacts = IREntity::getComponentData<C_ContactEvent>(node);
            for (int i = 0; i < node->length_; ++i) {
                rows.push_back(Row{&anims[i], &transforms[i], &contacts[i]});
            }
        }

        FrameAllocations result;
        {
            const IRTest::AllocationCounter counter;
            m_system->beginTick();
            result.beginTick_ = counter.allocations();
        }
        {
            const IRTest::AllocationCounter counter;
            for (const Row &row : rows) {
                m_system->tick(*row.anim_, *row.transform_, *row.contact_);
            }
            result.tick_ = counter.allocations();
        }
        for (const Row &row : rows) {
            row.contact_->entered_ = false;
        }
        return result;
    }

    // A clip ending at 10 with, behind it in the same column, a clip ending at
    // 1000. Taking the first out of the column moves the second into its slot,
    // so a pointer kept from the previous frame reads a live clip with a visibly
    // different phase.
    EntityId makeClipWithOneBehind() const {
        const EntityId target = makeClip(10.0f);
        const EntityId behind = makeClip(1000.0f);
        EXPECT_EQ(
            &IREntity::getComponent<C_AnimationClip>(target) + 1,
            &IREntity::getComponent<C_AnimationClip>(behind)
        );
        return target;
    }

    IRTime::TimeManager m_time_manager;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRSystem::SystemId m_system_id;
    ActionAnimationSystem *m_system;
    double m_dt;
};

TEST_F(ActionAnimationTest, WarmDispatchAllocatesNothingForClipLookups) {
    constexpr int kRowsPerArchetype = 32;
    constexpr int kClips = 16;
    constexpr int kLongClipFrames = 1000;

    std::vector<EntityId> clips;
    for (int i = 0; i < kClips; ++i) {
        clips.push_back(makeClip(1000.0f, kLongClipFrames));
    }
    std::vector<EntityId> playing;
    std::vector<EntityId> idle;
    for (int i = 0; i < kRowsPerArchetype; ++i) {
        playing.push_back(makeRow({onContact(clips[0])}));
        idle.push_back(makeRow({onContact(clips[0])}, C_ActionAnimationTestTag{}));
        enterContact(playing.back());
    }
    frame();

    const auto spread = [&](std::vector<EntityId> &rows, int firstClip, int clipCount) {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const EntityId clip = clips[firstClip + static_cast<int>(i) % clipCount];
            anim(rows[i]).bindings_[0].clipEntity_ = clip;
            if (anim(rows[i]).isPlaying()) {
                anim(rows[i]).activeClip_ = clip;
            }
        }
    };
    const auto expectNoAllocations = [&](const char *label) {
        const FrameAllocations counts = frame();
        EXPECT_EQ(counts.beginTick_, 0u) << label;
        EXPECT_EQ(counts.tick_, 0u) << label;
    };

    expectNoAllocations("32 active, one clip");
    spread(playing, 0, 4);
    expectNoAllocations("32 active, 4 clips");
    spread(playing, 0, 8);
    expectNoAllocations("32 active, 8 clips");
    expectNoAllocations("32 active, the same 8 clips");

    spread(playing, 0, 1);
    for (int i = 0; i < kRowsPerArchetype / 2; ++i) {
        enterContact(idle[i]);
    }
    expectNoAllocations("32 active and 16 triggered sharing one clip");

    spread(playing, 0, 8);
    spread(idle, 8, 8);
    for (int i = kRowsPerArchetype / 2; i < kRowsPerArchetype; ++i) {
        enterContact(idle[i]);
    }
    expectNoAllocations("48 active and 16 triggered, 16 clips");

    for (const EntityId row : playing) {
        EXPECT_TRUE(anim(row).isPlaying());
        expectDisplacement(row, 7.0f);
    }
    for (int i = 0; i < kRowsPerArchetype; ++i) {
        EXPECT_TRUE(anim(idle[i]).isPlaying());
        expectDisplacement(idle[i], i < kRowsPerArchetype / 2 ? 2.0f : 1.0f);
    }
}

TEST_F(ActionAnimationTest, DispatchBeforeAnyClipExistsRegistersNothing) {
    const auto clipType = [&] { return m_entity_manager.findComponentType<C_AnimationClip>(); };
    ASSERT_EQ(clipType(), IREntity::kNullComponent);
    m_system->beginTick();
    EXPECT_EQ(frame().beginTick_, 0u);
    EXPECT_EQ(clipType(), IREntity::kNullComponent);

    const EntityId row = makeRow({onContact(IREntity::createEntity())});
    enterContact(row);
    frame();
    for (int i = 0; i < 4; ++i) {
        SCOPED_TRACE(i);
        enterContact(row);
        const FrameAllocations allocations = frame();
        EXPECT_EQ(allocations.beginTick_, 0u);
        EXPECT_EQ(allocations.tick_, 0u);
    }
    EXPECT_EQ(clipType(), IREntity::kNullComponent);
    EXPECT_FALSE(anim(row).isPlaying());

    anim(row).bindings_[0].clipEntity_ = makeClip(10.0f);
    enterContact(row);
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, ClipMovedToAnotherArchetypeKeepsPlayingWithItsEdits) {
    const EntityId clip = makeClipWithOneBehind();
    const EntityId row = makeRow({onContact(clip)});
    enterContact(row);
    frame();
    expectDisplacement(row, 1.0f);

    IREntity::setComponent(clip, C_ActionAnimationTestTag{});
    IREntity::getComponent<C_AnimationClip>(clip).phases_[0].endDisplacement_ = 20.0f;
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 4.0f);
}

TEST_F(ActionAnimationTest, DestroyedClipStopsPlayback) {
    const EntityId clip = makeClipWithOneBehind();
    const EntityId row = makeRow({onContact(clip)});
    enterContact(row);
    frame();

    IREntity::destroyEntity(clip);
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 2.0f);

    m_entity_manager.destroyMarkedEntities();
    frame();
    EXPECT_FALSE(anim(row).isPlaying());
    expectDisplacement(row, 2.0f);
}

TEST_F(ActionAnimationTest, ClipComponentRemovedFromALiveEntityStopsPlayback) {
    const EntityId clip = makeClipWithOneBehind();
    const EntityId row = makeRow({onContact(clip)});
    enterContact(row);
    frame();

    IREntity::removeComponent<C_AnimationClip>(clip);
    ASSERT_TRUE(m_entity_manager.entityExists(clip));
    frame();
    EXPECT_FALSE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, BindingHoldingAMarkedIdPlaysUntilTheDrain) {
    const EntityId clip = makeClipWithOneBehind();
    EntityId marked = clip;
    m_entity_manager.markEntityForDeletion(marked);
    ASSERT_NE(marked, clip);

    const EntityId row = makeRow({onContact(marked)});
    enterContact(row);
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);

    m_entity_manager.destroyMarkedEntities();
    frame();
    EXPECT_FALSE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, FirstEligibleBindingWins) {
    const EntityId row = makeRow({
        AnimationBinding{},
        onContact(makeClip(10.0f)),
        onContact(makeClip(20.0f)),
    });
    enterContact(row);
    frame();
    EXPECT_EQ(anim(row).activeBindingIndex_, 1);
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, BindingWithoutAPlayableClipFallsThrough) {
    EntityId dead = makeClip(10.0f);
    m_entity_manager.destroyEntity(dead);
    const EntityId playable = makeClip(20.0f);

    const EntityId missingAndDead = makeRow({
        onContact(IREntity::kNullEntity),
        onContact(dead),
        onContact(playable),
    });
    const EntityId noComponentAndNoPhases = makeRow({
        onContact(IREntity::createEntity()),
        onContact(IREntity::createEntity(C_AnimationClip{})),
        onContact(playable),
    });
    enterContact(missingAndDead);
    enterContact(noComponentAndNoPhases);
    frame();

    EXPECT_EQ(anim(missingAndDead).activeBindingIndex_, 2);
    EXPECT_EQ(anim(noComponentAndNoPhases).activeBindingIndex_, 2);
    expectDisplacement(missingAndDead, 2.0f);
    expectDisplacement(noComponentAndNoPhases, 2.0f);
}

TEST_F(ActionAnimationTest, PlayingRowYieldsOnlyToAnInterruptingBinding) {
    const EntityId slow = makeClip(10.0f);
    const EntityId fast = makeClip(103.0f);
    const EntityId keeps = makeRow({onContact(slow), onContact(fast, false)});
    const EntityId yields = makeRow({onContact(slow), onContact(fast, true)});
    for (const EntityId row : {keeps, yields}) {
        enterContact(row);
    }
    frame();
    frame();
    frame();
    for (const EntityId row : {keeps, yields}) {
        EXPECT_EQ(anim(row).activeBindingIndex_, 0);
        expectDisplacement(row, 3.0f);
        enterContact(row);
    }

    frame();
    EXPECT_EQ(anim(keeps).activeBindingIndex_, 0);
    expectDisplacement(keeps, 4.0f);
    EXPECT_EQ(anim(yields).activeBindingIndex_, 1);
    expectDisplacement(yields, 13.0f);
}

TEST_F(ActionAnimationTest, TimerSyncFiresOnlyInsideItsLeadTime) {
    constexpr float kPeriodSeconds = 1.0f;
    constexpr double kLeadSeconds = 0.25;
    const EntityId launcher =
        IREntity::createEntity(C_RhythmicLaunch{kPeriodSeconds, vec3(0.0f), 0.0f, 0.5f});
    const EntityId row =
        makeRow({AnimationBinding{ANIM_TRIGGER_TIMER_SYNC, makeClip(10.0f), kLeadSeconds, false}});
    auto &contact = IREntity::getComponent<C_ContactEvent>(row);
    contact.touching_ = true;
    contact.otherEntity_ = launcher;

    frame();
    EXPECT_FALSE(anim(row).isPlaying());
    expectDisplacement(row, 0.0f);

    IREntity::getComponent<C_RhythmicLaunch>(launcher).elapsedSeconds_ = 0.875;
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, PhasesAdvanceFireTheActionAndHoldTheEnd) {
    C_AnimationClip clip;
    clip.addPhase(phase(0.0f, 4.0f, 2));
    clip.addPhase(phase(4.0f, 6.0f, 2));
    clip.actionPhaseIndex_ = 0;
    const EntityId row = makeRow({onContact(IREntity::createEntity(clip))});
    enterContact(row);

    frame();
    expectDisplacement(row, 2.0f);
    EXPECT_EQ(anim(row).currentPhase_, 0);
    EXPECT_FALSE(anim(row).actionFired_);

    frame();
    expectDisplacement(row, 4.0f);
    EXPECT_EQ(anim(row).currentPhase_, 1);
    EXPECT_TRUE(anim(row).actionFired_);

    frame();
    expectDisplacement(row, 5.0f);
    EXPECT_TRUE(anim(row).isPlaying());

    frame();
    expectDisplacement(row, 6.0f);
    EXPECT_FALSE(anim(row).isPlaying());

    frame();
    expectDisplacement(row, 6.0f);
    EXPECT_FALSE(anim(row).isPlaying());
}

TEST_F(ActionAnimationTest, RegisteredSystemPlaysThroughThePipeline) {
    m_system_manager.registerPipeline(IRTime::Events::UPDATE, {m_system_id});
    const EntityId row = makeRow({onContact(makeClip(10.0f))});
    enterContact(row);
    m_system_manager.executePipeline(IRTime::Events::UPDATE);
    EXPECT_TRUE(anim(row).isPlaying());
    expectDisplacement(row, 1.0f);
}

TEST_F(ActionAnimationTest, DeprecatedClipCacheKeepsItsTypeAndRecordsNoLookups) {
    const std::unordered_map<EntityId, const C_AnimationClip *> &cache = m_system->clipCache_;
    const EntityId row = makeRow({onContact(makeClip(10.0f))});
    enterContact(row);
    frame();
    EXPECT_TRUE(anim(row).isPlaying());
    EXPECT_TRUE(cache.empty());
}

TEST_F(ActionAnimationTest, ClipTableFindsLiveClipsInEveryArchetype) {
    const EntityId first = makeClip(1.0f);
    const EntityId tagged = IREntity::createEntity(C_AnimationClip{}, C_ActionAnimationTestTag{});
    const EntityId last = makeClip(2.0f);
    const EntityId withoutClip = IREntity::createEntity();
    const EntityId dead = makeClip(3.0f);
    m_entity_manager.destroyEntity(dead);
    const EntityId unplaced = m_entity_manager.createEntityDeferred();

    IRPrefab::Animation::ClipComponentTable<C_AnimationClip> table;
    EXPECT_EQ(table.find(first), nullptr);

    table.capture();
    for (const EntityId clip : {first, tagged, last}) {
        EXPECT_EQ(table.find(clip), &IREntity::getComponent<C_AnimationClip>(clip));
    }
    for (const EntityId missing : {IREntity::kNullEntity, withoutClip, dead, unplaced}) {
        EXPECT_EQ(table.find(missing), nullptr);
    }
}

} // namespace
