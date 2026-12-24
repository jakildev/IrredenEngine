#include <gtest/gtest.h>

#include "midi_output_count.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/audio/components/component_midi_message.hpp>
#include <irreden/audio/components/component_midi_sequence.hpp>
#include <irreden/audio/systems/system_midi_sequence_out.hpp>
#include <irreden/common/components/component_tags_all.hpp>

namespace {

using IRComponents::C_MidiSequence;

class MidiSequenceOutTest : public testing::Test {
  protected:
    MidiSequenceOutTest()
        : m_entityManager{}
        , m_systemManager{}
        , m_system{IRSystem::createSystem<IRSystem::MIDI_SEQUENCE_OUT>()} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_system});
    }

    void tick(int count = 1) {
        for (int i = 0; i < count; ++i) {
            m_systemManager.executePipeline(IRTime::Events::UPDATE);
        }
    }

    static C_MidiSequence &sequenceOf(IREntity::EntityId entity) {
        return IREntity::getComponent<C_MidiSequence>(entity);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_system;
};

TEST_F(MidiSequenceOutTest, TempoWrittenAfterConstructionChangesTheNextAdvance) {
    const IREntity::EntityId entity = IREntity::createEntity(C_MidiSequence{120.0f, 4, 4, 1, true});

    tick();
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 16.0);

    sequenceOf(entity).bpm_ = 60.0f;
    tick();
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 24.0);
}

TEST_F(MidiSequenceOutTest, TempoChangeLeavesAuthoredMessageTicksInPlace) {
    C_MidiSequence sequence{120.0f, 4, 4, 1, true};
    sequence.insertNote(0.5, 0.25, 60, 100);
    const IREntity::EntityId entity = IREntity::createEntity(sequence);

    sequenceOf(entity).bpm_ = 60.0f;
    tick();

    const C_MidiSequence &played = sequenceOf(entity);
    ASSERT_EQ(played.messageSequence_.size(), 2u);
    EXPECT_EQ(played.messageSequence_[0].first, 960);
    EXPECT_EQ(played.messageSequence_[1].first, 1200);
}

TEST_F(MidiSequenceOutTest, LoopingSequenceRewindsByOneLengthAndReplays) {
    C_MidiSequence sequence{120.0f, 4, 4, 1, true};
    sequence.insertNote(0.0, 0.25, 60, 100);
    const IREntity::EntityId entity = IREntity::createEntity(sequence);

    tick(119);
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 1904.0);
    EXPECT_EQ(IRTest::midiOutputCount(), 2);

    tick();
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 0.0);
    EXPECT_EQ(sequenceOf(entity).nextMessageIndex_, 0);

    tick();
    EXPECT_EQ(IRTest::midiOutputCount(), 3);
}

TEST_F(MidiSequenceOutTest, LengthWrittenAfterConstructionMovesTheLoopBoundary) {
    const IREntity::EntityId entity = IREntity::createEntity(C_MidiSequence{120.0f, 4, 4, 2, true});

    tick(60);
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 960.0);

    sequenceOf(entity).lengthMeasures_ = 1;
    tick(59);
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 1904.0);

    tick();
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 0.0);
}

TEST_F(MidiSequenceOutTest, TimeSignatureWrittenAfterConstructionMovesTheLoopBoundary) {
    const IREntity::EntityId entity = IREntity::createEntity(C_MidiSequence{120.0f, 4, 4, 1, true});

    tick(60);
    sequenceOf(entity).timeSignature_ = {2, 4};
    tick();
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 16.0);
}

TEST_F(MidiSequenceOutTest, NonLoopingSequenceStopsAtItsBoundary) {
    const IREntity::EntityId entity =
        IREntity::createEntity(C_MidiSequence{120.0f, 4, 4, 1, false});

    tick(125);
    EXPECT_DOUBLE_EQ(sequenceOf(entity).tickCount_, 1920.0);
}

TEST(MidiSequenceTest, SecondsHelpersFollowTheLiveTempo) {
    C_MidiSequence sequence{120.0f, 4, 4, 2, true};
    EXPECT_FLOAT_EQ(sequence.getMeasureLengthSeconds(), 2.0f);
    EXPECT_FLOAT_EQ(sequence.getSequenceLengthSeconds(), 4.0f);

    sequence.bpm_ = 60.0f;
    EXPECT_FLOAT_EQ(sequence.getMeasureLengthSeconds(), 4.0f);
    EXPECT_FLOAT_EQ(sequence.getSequenceLengthSeconds(), 8.0f);
}

TEST(MidiSequenceTest, DeprecatedTickResolutionNameMatchesItsReplacement) {
    static_assert(kTicksPerWholeNote == IRAudio::kMidiTicksPerWholeNote);
}

TEST(MidiSequenceTest, NoteHoldIsConvertedAtTheTempoWhenInserted) {
    C_MidiSequence sequence{120.0f, 4, 4, 1, true};
    sequence.bpm_ = 60.0f;
    sequence.insertNote(0.0, 0.5, 60, 100);
    ASSERT_EQ(sequence.messageSequence_.size(), 2u);
    EXPECT_EQ(sequence.messageSequence_[1].first, 240);
}

} // namespace
