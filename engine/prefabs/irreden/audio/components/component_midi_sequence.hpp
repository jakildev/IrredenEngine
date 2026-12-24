#ifndef COMPONENT_MIDI_SEQUENCE_H
#define COMPONENT_MIDI_SEQUENCE_H

// Perhaps this should be moved to a sample implementation
// (it shouldn't be a standard component)

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/audio/components/component_midi_message.hpp>

#include <algorithm>
#include <optional>

using namespace IRMath;

// DEPRECATED — use IRAudio::kMidiTicksPerWholeNote instead.
constexpr int kTicksPerWholeNote = IRAudio::kMidiTicksPerWholeNote;
// a beat should be considered a quarter note

// Note: A lot of stuff was shoved in here to get it working
// but can def use a refactor along with the midi sequence
// system.

namespace IRComponents {

struct C_MidiSequence {
    float bpm_;
    double tickCount_;
    std::pair<int, int> timeSignature_;
    std::vector<std::pair<int, C_MidiMessage>> messageSequence_;
    int nextMessageIndex_;
    int lengthMeasures_;
    /// Loop boundary, seeded from the time signature and measure count at
    /// construction; writing those fields afterwards does not move it.
    double lengthMidiTicks_;
    bool looping_;

    C_MidiSequence(
        float bpm,
        std::pair<int, int> timeSignature,
        int lengthMeasures,
        bool looping = true,
        std::vector<std::pair<int, C_MidiMessage>> messageSequence = {}
    )
        : bpm_{bpm}
        , timeSignature_{timeSignature}
        , lengthMeasures_{lengthMeasures}
        , messageSequence_{messageSequence}
        , nextMessageIndex_{0}
        , tickCount_{0}
        , looping_{looping}
        , lengthMidiTicks_{IRAudio::midiSequenceLengthTicks(
              timeSignature_.first,
              timeSignature_.second,
              lengthMeasures_
          )} {}

    C_MidiSequence(float bpm, int tsNum, int tsDen, int lengthMeasures, bool looping = true)
        : C_MidiSequence{bpm, std::pair<int, int>{tsNum, tsDen}, lengthMeasures, looping} {}

    // Default
    C_MidiSequence()
        : C_MidiSequence{
              120.0f,
              std::pair<int, int>{4, 4},
              1,
              true,
              std::vector<std::pair<int, C_MidiMessage>>{}
          } {}

    void tick() {}

    bool isFinished() const {
        return tickCount_ >= lengthMidiTicks_;
    }

    std::optional<C_MidiMessage> getNextMessage() {
        if (nextMessageIndex_ < messageSequence_.size() &&
            tickCount_ >= messageSequence_[nextMessageIndex_].first) {
            return messageSequence_[nextMessageIndex_++].second;
        }
        return std::nullopt;
    }

    double calcMidiTicksPerFrameTick() const {
        return IRAudio::midiTicksPerFixedUpdate(bpm_, timeSignature_.first, timeSignature_.second);
    }

    void reset() {
        nextMessageIndex_ = 0;
        tickCount_ -= lengthMidiTicks_;
    }

    // 0.0 is at start of first measure, 0.5 is middle, 1.0 is start
    // of second measure, etc
    void insertNote(
        double start, double holdDurationSeconds, unsigned char note, unsigned char velocity
    ) {
        int startTick =
            start * IRAudio::midiTicksPerMeasure(timeSignature_.first, timeSignature_.second);
        int holdDurationTicks =
            holdDurationSeconds *
            IRAudio::midiTicksPerSecond(bpm_, timeSignature_.first, timeSignature_.second);
        IR_ASSERT(
            startTick >= 0.0 && startTick + holdDurationTicks <= lengthMidiTicks_,
            "Attempted to insert note on outside of sequence"
        );

        messageSequence_.push_back(
            {startTick, C_MidiMessage{IRAudio::kMidiStatus_NOTE_ON, note, velocity}}
        );
        messageSequence_.push_back(
            {startTick + holdDurationTicks,
             C_MidiMessage{IRAudio::kMidiStatus_NOTE_OFF, note, velocity}}
        );
        sortSequence();
    }

    float getMeasureLengthSeconds() {
        return static_cast<float>(1.0 / measuresPerSecond());
    }

    float getSequenceLengthSeconds() {
        return static_cast<float>(lengthMeasures_ / measuresPerSecond());
    }

  private:
    double measuresPerSecond() const {
        return IRAudio::midiMeasuresPerSecond(bpm_, timeSignature_.first, timeSignature_.second);
    }

    void sortSequence() {
        std::sort(
            messageSequence_.begin(),
            messageSequence_.end(),
            [](const auto &a, const auto &b) { return a.first < b.first; }
        );
    }
};

} // namespace IRComponents

#endif /* COMPONENT_MIDI_SEQUENCE_H */
