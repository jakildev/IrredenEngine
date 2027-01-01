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
#include <cstdint>
#include <vector>

namespace {

using IRComponents::ActionAnimationPhase;
using IRComponents::AnimationBinding;
using IRComponents::AnimPhaseColor;
using IRComponents::C_ActionAnimation;
using IRComponents::C_AnimationClip;
using IRComponents::C_AnimClipColorTrack;
using IRComponents::C_AnimColorState;
using IRComponents::C_VoxelPool;
using IRComponents::C_VoxelSetNew;
using IREntity::EntityId;
using IRMath::Color;
using IRMath::ivec3;

using AnimationColorSystem = IRSystem::System<IRSystem::ANIMATION_COLOR>;

constexpr auto kLinear = IRMath::IREasingFunctions::kLinearInterpolation;

constexpr Color gray(int level) {
    const auto channel = static_cast<std::uint8_t>(level);
    return Color{channel, channel, channel, 255};
}

// Phase 0 fades 0 to 100 over one second, phase 1 fades 100 to 200 over two.
constexpr double kFirstSeconds = 1.0;
constexpr double kSecondSeconds = 2.0;
constexpr Color kBase{200, 100, 50, 255};

struct C_ClipMoveTag {
    int value_ = 0;
};

void expectColorEq(Color actual, Color expected) {
    EXPECT_EQ(actual.toPackedRGBA(), expected.toPackedRGBA());
}

C_AnimationClip twoPhaseClip(double secondSeconds = kSecondSeconds) {
    C_AnimationClip clip;
    clip.addPhase(ActionAnimationPhase{kFirstSeconds, 0.0f, 0.0f, kLinear});
    clip.addPhase(ActionAnimationPhase{secondSeconds, 0.0f, 0.0f, kLinear});
    return clip;
}

C_AnimClipColorTrack twoPhaseTrack() {
    C_AnimClipColorTrack track;
    track.addPhaseColor(AnimPhaseColor{gray(0), gray(100), kLinear});
    track.addPhaseColor(AnimPhaseColor{gray(100), gray(200), kLinear});
    return track;
}

class AnimationColorClipTest : public testing::Test {
  protected:
    AnimationColorClipTest()
        : m_entityManager{}
        , m_systemManager{}
        , m_systemId{IRSystem::createSystem<IRSystem::ANIMATION_COLOR>()}
        , m_canvas{IREntity::createEntity(C_VoxelPool{ivec3(8, 8, 8)})} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_systemId});
    }

    // Every clip entity keeps its track, so a track miss never hides a clip miss.
    static EntityId makeTrackedClip(double secondSeconds = kSecondSeconds) {
        return IREntity::createEntity(twoPhaseClip(secondSeconds), twoPhaseTrack());
    }

    EntityId makeActor(EntityId clip) {
        C_ActionAnimation animation;
        animation.addBinding(AnimationBinding{IRComponents::ANIM_TRIGGER_MANUAL, clip, 0.0, false});
        animation.startClip(0);
        return IREntity::createEntity(
            animation,
            C_AnimColorState{},
            C_VoxelSetNew{ivec3(1, 1, 1), kBase, false, m_canvas}
        );
    }

    static void setPhase(EntityId actor, int phase, double elapsed) {
        auto &animation = IREntity::getComponent<C_ActionAnimation>(actor);
        animation.currentPhase_ = phase;
        animation.phaseElapsed_ = elapsed;
    }

    void dispatch() {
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

TEST_F(AnimationColorClipTest, LookupNeverAllocatesInAnyDispatch) {
    constexpr std::size_t kActors = 8;
    const std::array<EntityId, 4>
        clips{makeTrackedClip(), makeTrackedClip(), makeTrackedClip(), makeTrackedClip()};
    const EntityId trackOnly = IREntity::createEntity(twoPhaseTrack());

    struct Frame {
        const char *label_;
        std::vector<EntityId> active_;
    };
    const std::array<Frame, 6> frames{
        Frame{"one shared clip", {clips[0]}},
        Frame{"the same shared clip", {clips[0]}},
        Frame{"four clips", {clips.begin(), clips.end()}},
        Frame{"the same four clips", {clips.begin(), clips.end()}},
        Frame{"no clip on the track", {trackOnly}},
        Frame{"clips and a miss", {clips[3], trackOnly}},
    };

    std::array<EntityId, kActors> actors{};
    for (EntityId &actor : actors) {
        actor = makeActor(clips[0]);
    }

    for (const Frame &frame : frames) {
        SCOPED_TRACE(frame.label_);
        std::size_t allocations = 0;

        system().beginTick();
        for (std::size_t i = 0; i < kActors; ++i) {
            const EntityId active = frame.active_[i % frame.active_.size()];
            auto &animation = IREntity::getComponent<C_ActionAnimation>(actors[i]);
            animation.activeClip_ = active;
            setPhase(actors[i], 1, kSecondSeconds * 0.5);

            const C_AnimationClip *expected =
                active == trackOnly ? nullptr : &IREntity::getComponent<C_AnimationClip>(active);
            const C_AnimationClip *resolved = nullptr;
            {
                const IRTest::AllocationCounter counter;
                resolved = system().fetchClip(active);
                allocations += counter.allocations();
            }
            EXPECT_EQ(resolved, expected);

            system().tick(
                animation,
                IREntity::getComponent<C_AnimColorState>(actors[i]),
                IREntity::getComponent<C_VoxelSetNew>(actors[i])
            );
            // A miss keeps the color the earlier frames left.
            expectActorColor(actors[i], gray(150));
        }
        EXPECT_EQ(system().fetchClip(IREntity::kNullEntity), nullptr);
        system().endTick();

        EXPECT_EQ(allocations, 0u);
    }
    EXPECT_EQ(system().fetchClip(clips[0]), nullptr) << "a borrowed clip outlived its dispatch";
}

TEST_F(AnimationColorClipTest, PreparationAllocationsDoNotGrowWithClipCount) {
    const auto warmBeginTickAllocations = [this] {
        system().beginTick();
        system().endTick();
        const IRTest::AllocationCounter counter;
        system().beginTick();
        const std::size_t allocations = counter.allocations();
        system().endTick();
        return allocations;
    };

    makeTrackedClip();
    const std::size_t oneClip = warmBeginTickAllocations();
    for (int i = 0; i < 63; ++i) {
        makeTrackedClip();
    }
    EXPECT_EQ(warmBeginTickAllocations(), oneClip);
}

TEST_F(AnimationColorClipTest, PhaseAndDurationSelectTheColor) {
    const EntityId actor = makeActor(makeTrackedClip());

    setPhase(actor, 0, kFirstSeconds * 0.5);
    dispatch();
    expectActorColor(actor, gray(50));

    setPhase(actor, 1, kSecondSeconds * 0.5);
    dispatch();
    expectActorColor(actor, gray(150));

    for (const int outOfRange : {-1, 2}) {
        SCOPED_TRACE(outOfRange);
        setPhase(actor, outOfRange, 0.0);
        dispatch();
        expectActorColor(actor, gray(150));
    }
}

TEST_F(AnimationColorClipTest, MovedRemovedAndRestoredClipReachesTheNextDispatch) {
    const EntityId clip = makeTrackedClip();
    // Moves into the slot `clip` leaves, so a pointer kept from the previous
    // dispatch reads a live clip with a different duration.
    const EntityId behind = makeTrackedClip(kSecondSeconds * 50.0);
    ASSERT_EQ(
        &IREntity::getComponent<C_AnimationClip>(clip) + 1,
        &IREntity::getComponent<C_AnimationClip>(behind)
    );
    const EntityId actor = makeActor(clip);
    setPhase(actor, 1, 1.0);
    dispatch();
    expectActorColor(actor, gray(150));

    IREntity::setComponent(clip, C_ClipMoveTag{});
    IREntity::getComponent<C_AnimationClip>(clip).phases_[1].durationSeconds_ = 4.0;
    dispatch();
    expectActorColor(actor, gray(125));

    IREntity::removeComponent<C_AnimationClip>(clip);
    setPhase(actor, 1, 2.0);
    dispatch();
    expectActorColor(actor, gray(125));

    IREntity::setComponent(clip, twoPhaseClip(2.5));
    dispatch();
    expectActorColor(actor, gray(180));
}

TEST_F(AnimationColorClipTest, MarkedClipIdResolvesUntilTheDrain) {
    const EntityId clip = makeTrackedClip();
    EntityId marked = clip;
    m_entityManager.markEntityForDeletion(marked);
    ASSERT_NE(marked, clip);

    const EntityId actor = makeActor(marked);
    setPhase(actor, 0, kFirstSeconds * 0.5);
    dispatch();
    expectActorColor(actor, gray(50));

    m_entityManager.destroyMarkedEntities();
    setPhase(actor, 1, kSecondSeconds * 0.5);
    dispatch();
    expectActorColor(actor, gray(50));
}

} // namespace
