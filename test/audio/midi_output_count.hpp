#ifndef MIDI_OUTPUT_COUNT_H
#define MIDI_OUTPUT_COUNT_H

#include <irreden/ir_system.hpp>

#include <irreden/audio/components/component_midi_message.hpp>
#include <irreden/common/components/component_tags_all.hpp>

namespace IRTest {

/// Outbound MIDI message entities alive in the current world.
inline int midiOutputCount() {
    int count = 0;
    IRSystem::executeQuery<IRComponents::C_MidiOut, IRComponents::C_MidiMessage>(
        [&count](const IRComponents::C_MidiOut &, const IRComponents::C_MidiMessage &) { ++count; }
    );
    return count;
}

} // namespace IRTest

#endif /* MIDI_OUTPUT_COUNT_H */
