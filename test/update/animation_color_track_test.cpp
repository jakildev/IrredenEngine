#include <gtest/gtest.h>

#include "common/allocation_counter.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/update/components/component_action_animation.hpp>
#include <irreden/update/components/component_anim_clip_color_track.hpp>
#include <irreden/update/components/component_anim_color_state.hpp>
#include <irreden/update/components/component_animation_clip.hpp>
#include <irreden/update/systems/system_animation_color.hpp>
#include <irreden/voxel/components/component_voxel_pool.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <array>
#include <cstddef>
#include <stdexcept>

namespace {

using IRComponents::ActionAnimationPhase;
using IRComponents::AnimationBinding;
using IRComponents::AnimPhaseColor;
using IRComponents::AnimPhaseColorMod;
using IRComponents::C_ActionAnimation;
using IRComponents::C_AnimationClip;
using IRComponents::C_AnimClipColorTrack;
using IRComponents::C_AnimColorState;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IREntity::EntityId;
using IRMath::Color;
using IRMath::ColorHSV;
using IRMath::ivec3;

struct C_UnrelatedRow {
    int value_ = 0;
};

using AnimationColorSystem = IRSystem::System<IRSystem::ANIMATION_COLOR>;

constexpr Color kBase{200, 100, 50, 255};
constexpr Color kPhaseStart{10, 20, 30, 255};
constexpr Color kPhaseEnd{110, 120, 130, 255};
constexpr Color kPhaseMiddle{60, 70, 80, 255};
constexpr Color kIdle{7, 77, 177, 255};
constexpr double kPhaseSeconds = 1.0;
constexpr int kBindingIndex = 0;

enum class Playback { PLAYING, STOPPED };

void expectColorEq(Color actual, Color expected) {
    EXPECT_EQ(actual.toPackedRGBA(), expected.toPackedRGBA());
}

C_AnimClipColorTrack absoluteTrack() {
    C_AnimClipColorTrack track;
    track.addPhaseColor(
        AnimPhaseColor{kPhaseStart, kPhaseEnd, IRMath::IREasingFunctions::kLinearInterpolation}
    );
    track.idleColor_ = kIdle;
    return track;
}

class AnimationColorTrackTest : public testing::Test {
  protected:
    AnimationColorTrackTest()
        : m_entityManager{}
        , m_systemManager{}
        , m_systemId{IRSystem::createSystem<IRSystem::ANIMATION_COLOR>()}
        , m_canvas{IREntity::createEntity(C_VoxelPool{ivec3(8, 8, 8)})} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_systemId});
    }

    static EntityId makeClip() {
        C_AnimationClip clip;
        clip.addPhase(
            ActionAnimationPhase{
                kPhaseSeconds,
                0.0f,
                0.0f,
                IRMath::IREasingFunctions::kLinearInterpolation
            }
        );
        return IREntity::createEntity(clip);
    }

    static EntityId makeClip(const C_AnimClipColorTrack &track) {
        const EntityId clip = makeClip();
        IREntity::setComponent(clip, track);
        return clip;
    }

    EntityId makeActor(EntityId clip) {
        C_ActionAnimation animation;
        animation.addBinding(AnimationBinding{IRComponents::ANIM_TRIGGER_MANUAL, clip, 0.0, false});
        animation.startClip(kBindingIndex);
        animation.phaseElapsed_ = kPhaseSeconds * 0.5;
        return IREntity::createEntity(
            animation,
            C_AnimColorState{},
            C_VoxelSetNew{ivec3(1, 1, 1), kBase, false, m_canvas}
        );
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    static void expectActorColor(EntityId actor, Color expected) {
        expectColorEq(IREntity::getComponent<C_AnimColorState>(actor).currentColor_, expected);
        auto &voxelSet = IREntity::getComponent<C_VoxelSetNew>(actor);
        ASSERT_EQ(voxelSet.numVoxels_, 1);
        expectColorEq(voxelSet.voxels()[0].color_, expected);
    }

    AnimationColorSystem &system() {
        return *IRSystem::getSystemParams<AnimationColorSystem>(m_systemId);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_systemId;
    EntityId m_canvas;
};

class AnimationColorTrackLookupTest : public AnimationColorTrackTest,
                                      public testing::WithParamInterface<Playback> {
  protected:
    struct LookupCounts {
        std::size_t allocations_ = 0;
        int hits_ = 0;
        int misses_ = 0;
    };

    // The clip id each branch of the tick resolves its track by.
    static EntityId resolvedClip(EntityId actor) {
        return GetParam() == Playback::PLAYING
                   ? IREntity::getComponent<C_ActionAnimation>(actor).activeClip_
                   : IREntity::getComponent<C_AnimColorState>(actor).lastClipEntity_;
    }

    void measureLookup(EntityId clip, LookupCounts &counts) {
        const IRTest::AllocationCounter counter;
        const C_AnimClipColorTrack *track = system().fetchColorTrack(clip);
        counts.allocations_ += counter.allocations();
        ++(track != nullptr ? counts.hits_ : counts.misses_);
    }
};

TEST_P(AnimationColorTrackLookupTest, LookupNeverAllocatesAcrossTwoDispatches) {
    const std::array<EntityId, 4>
        clips{makeClip(absoluteTrack()), makeClip(), makeClip(absoluteTrack()), makeClip()};
    std::array<EntityId, clips.size()> actors{};
    for (std::size_t i = 0; i < clips.size(); ++i) {
        actors[i] = makeActor(clips[i]);
    }

    if (GetParam() == Playback::STOPPED) {
        tick();
        for (const EntityId actor : actors) {
            IREntity::getComponent<C_ActionAnimation>(actor).stopClip();
        }
    }

    const bool playing = GetParam() == Playback::PLAYING;
    const std::array<Color, clips.size()>
        expected{playing ? kPhaseMiddle : kIdle, kBase, playing ? kPhaseMiddle : kIdle, kBase};

    for (int dispatch = 0; dispatch < 2; ++dispatch) {
        SCOPED_TRACE(dispatch);
        LookupCounts first;
        LookupCounts repeated;

        system().beginTick();
        for (std::size_t i = 0; i < clips.size(); ++i) {
            const EntityId actor = actors[i];
            ASSERT_EQ(IREntity::getComponent<C_ActionAnimation>(actor).isPlaying(), playing);
            const EntityId clip = resolvedClip(actor);
            ASSERT_EQ(clip, clips[i]);
            measureLookup(clip, first);
            system().tick(
                IREntity::getComponent<C_ActionAnimation>(actor),
                IREntity::getComponent<C_AnimColorState>(actor),
                IREntity::getComponent<C_VoxelSetNew>(actor)
            );
            measureLookup(clip, repeated);
            expectActorColor(actor, expected[i]);
        }
        system().endTick();

        EXPECT_EQ(first.allocations_, 0u);
        EXPECT_EQ(repeated.allocations_, 0u);
        EXPECT_EQ(first.hits_, 2);
        EXPECT_EQ(first.misses_, 2);
        EXPECT_EQ(repeated.hits_, 2);
        EXPECT_EQ(repeated.misses_, 2);
    }
}

INSTANTIATE_TEST_SUITE_P(
    AnimationColorTrackBranches,
    AnimationColorTrackLookupTest,
    testing::Values(Playback::PLAYING, Playback::STOPPED),
    [](const testing::TestParamInfo<Playback> &info) {
        return info.param == Playback::PLAYING ? "Playing" : "Stopped";
    }
);

TEST_F(AnimationColorTrackTest, PreparationAllocationsDoNotGrowWithTrackCount) {
    const auto warmBeginTickAllocations = [this] {
        system().beginTick();
        system().endTick();
        const IRTest::AllocationCounter counter;
        system().beginTick();
        const std::size_t allocations = counter.allocations();
        system().endTick();
        return allocations;
    };

    makeClip(absoluteTrack());
    const std::size_t oneTrack = warmBeginTickAllocations();
    for (int i = 0; i < 63; ++i) {
        makeClip(absoluteTrack());
    }

    EXPECT_EQ(warmBeginTickAllocations(), oneTrack);
}

TEST_F(AnimationColorTrackTest, AbsoluteTrackPaintsPhaseThenIdleColor) {
    const EntityId actor = makeActor(makeClip(absoluteTrack()));

    tick();
    expectActorColor(actor, kPhaseMiddle);

    IREntity::getComponent<C_ActionAnimation>(actor).stopClip();
    tick();
    expectActorColor(actor, kIdle);
}

TEST_F(AnimationColorTrackTest, HsvTracksPaintPhaseThenEndColor) {
    const ColorHSV start{0.0f, 0.0f, 0.0f, 0.0f};
    const ColorHSV end{0.25f, -0.25f, -0.5f, 0.0f};
    const ColorHSV middle = IRMath::lerpHSV(start, end, 0.5f);
    const ColorHSV idle{0.5f, 0.0f, -0.25f, 0.0f};

    C_AnimClipColorTrack perPhase;
    perPhase.mode_ = IRComponents::ANIM_COLOR_TRACK_HSV_OFFSET;
    perPhase.addPhaseMod(
        AnimPhaseColorMod{start, end, IRMath::IREasingFunctions::kLinearInterpolation}
    );
    perPhase.idleMod_ = idle;

    C_AnimClipColorTrack stateBlend;
    stateBlend.mode_ = IRComponents::ANIM_COLOR_TRACK_HSV_OFFSET_STATE_BLEND;
    stateBlend.startMod_ = start;
    stateBlend.endMod_ = end;

    const EntityId perPhaseActor = makeActor(makeClip(perPhase));
    const EntityId stateBlendActor = makeActor(makeClip(stateBlend));
    const Color middleColor = IRMath::applyHSVOffset(kBase, middle);
    const Color endColor = IRMath::applyHSVOffset(kBase, end);
    const Color idleColor = IRMath::applyHSVOffset(kBase, idle);
    ASSERT_NE(middleColor.toPackedRGBA(), kBase.toPackedRGBA());
    ASSERT_NE(middleColor.toPackedRGBA(), endColor.toPackedRGBA());
    ASSERT_NE(endColor.toPackedRGBA(), idleColor.toPackedRGBA());

    tick();
    expectActorColor(perPhaseActor, middleColor);
    expectActorColor(stateBlendActor, middleColor);

    IREntity::getComponent<C_ActionAnimation>(perPhaseActor).stopClip();
    IREntity::getComponent<C_ActionAnimation>(stateBlendActor).stopClip();
    tick();
    expectActorColor(perPhaseActor, idleColor);
    expectActorColor(stateBlendActor, endColor);
}

TEST_F(AnimationColorTrackTest, TrackEditsBetweenDispatchesReachTheNextLookup) {
    const EntityId gainingClip = makeClip();
    const EntityId losingClip = makeClip(absoluteTrack());
    const EntityId gainingActor = makeActor(gainingClip);
    const EntityId losingActor = makeActor(losingClip);

    tick();
    expectActorColor(gainingActor, kBase);
    expectActorColor(losingActor, kPhaseMiddle);

    IREntity::setComponent(gainingClip, absoluteTrack());
    IREntity::removeComponent<C_AnimClipColorTrack>(losingClip);
    IREntity::getComponent<C_ActionAnimation>(losingActor).phaseElapsed_ = kPhaseSeconds;
    tick();
    expectActorColor(gainingActor, kPhaseMiddle);
    expectActorColor(losingActor, kPhaseMiddle);

    IREntity::getComponent<C_ActionAnimation>(gainingActor).stopClip();
    IREntity::getComponent<C_ActionAnimation>(losingActor).stopClip();
    tick();
    expectActorColor(gainingActor, kIdle);
    expectActorColor(losingActor, kPhaseMiddle);
}

TEST_F(AnimationColorTrackTest, StoppedRowAppliesTrackOfAnEntityWithoutAClip) {
    const EntityId trackOnly = IREntity::createEntity(absoluteTrack());
    const EntityId actor = makeActor(trackOnly);

    tick();
    expectActorColor(actor, kBase);

    IREntity::getComponent<C_ActionAnimation>(actor).stopClip();
    tick();
    expectActorColor(actor, kIdle);
}

TEST_F(AnimationColorTrackTest, MarkedClipIdKeepsItsTrackUntilTheDrain) {
    const EntityId clip = makeClip(absoluteTrack());
    EntityId marked = clip;
    m_entityManager.markEntityForDeletion(marked);
    ASSERT_NE(marked, clip);

    const EntityId markedIdActor = makeActor(marked);
    const EntityId plainIdActor = makeActor(clip);
    tick();
    expectActorColor(markedIdActor, kPhaseMiddle);
    expectActorColor(plainIdActor, kPhaseMiddle);

    m_entityManager.destroyMarkedEntities();
    IREntity::getComponent<C_ActionAnimation>(markedIdActor).stopClip();
    IREntity::getComponent<C_ActionAnimation>(plainIdActor).stopClip();
    tick();
    expectActorColor(markedIdActor, kPhaseMiddle);
    expectActorColor(plainIdActor, kPhaseMiddle);
}

// A dispatch that registered a type would grow the table other systems' row
// binders read. Group validation compiles out of Release builds, so this has
// to hold there without it.
TEST_F(AnimationColorTrackTest, ForeignTypesAreRegisteredBeforeTheFirstDispatch) {
    EXPECT_NE(m_entityManager.findComponentType<C_AnimClipColorTrack>(), IREntity::kNullComponent);
    EXPECT_NE(m_entityManager.findComponentType<C_AnimationClip>(), IREntity::kNullComponent);
}

// The sibling shares no component with the system, so only the declared
// main-thread access can keep the two out of one group.
TEST_F(AnimationColorTrackTest, SystemIsRejectedInAGroupWithADisjointSibling) {
    const IRSystem::SystemAccess access = m_systemManager.getSystemAccess(m_systemId);
    EXPECT_TRUE(access.mainThreadOnly_);
    EXPECT_EQ(m_systemManager.getConcurrency(m_systemId), IRSystem::Concurrency::SERIAL);

    const IRSystem::SystemId sibling =
        IRSystem::createSystem<C_UnrelatedRow>("TestAnimationColorSibling", [](C_UnrelatedRow &) {
        });
    const IRSystem::SystemAccess accesses[]{access, m_systemManager.getSystemAccess(sibling)};
    EXPECT_EQ(
        IRSystem::findPipelineGroupConflict(accesses, 2).kind_,
        IRSystem::GroupConflictKind::MAIN_THREAD_IN_GROUP
    );
#ifndef IR_RELEASE
    m_systemManager.registerPipelineGroups(IRTime::Events::UPDATE, {{m_systemId, sibling}});
    EXPECT_THROW(m_systemManager.validateAllPipelineGroups(), std::runtime_error);
#endif
}

} // namespace
