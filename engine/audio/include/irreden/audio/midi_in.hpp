#ifndef MIDI_IN_H
#define MIDI_IN_H

#include <irreden/ir_profile.hpp>

#include <irreden/audio/ir_audio_types.hpp>
#include <irreden/audio/midi_backend.hpp>
#include <irreden/audio/midi_input_frame_buffer.hpp>
#include <irreden/audio/midi_message_ring.hpp>
#include <irreden/audio/components/component_midi_message.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

using IRComponents::C_MidiMessage;

namespace IRAudio {

// One simultaneously-open MIDI input port. Each port owns its own RtMidiIn and
// a single-producer (its RtMidi callback thread) / single-consumer (the main
// thread, in processMidiMessageQueue) message ring, so two devices can feed
// the engine at once without one openPort replacing another.
//
// backend_ is declared last so it destructs first: closing the port stops the
// callback thread before ring_ (its write target) is torn down.
struct MidiInPort {
    MidiMessageRing ring_;
    int logicalHandle_;
    int backendIndex_;
    unsigned int occurrence_;
    std::string name_;
    bool overflowing_{false};
    std::unique_ptr<detail::IMidiInBackend> backend_;
};

class MidiIn {
  public:
    MidiIn();
    explicit MidiIn(detail::MidiInBackendFactory backendFactory);
    MidiIn(
        detail::MidiInBackendFactory backendFactory,
        std::shared_ptr<detail::MidiControl> control,
        std::optional<detail::MidiDeadline> deadline = std::nullopt
    );
    ~MidiIn();
    MidiIn(const MidiIn &) = delete;
    MidiIn &operator=(const MidiIn &) = delete;

    void tick();

    // Opens an input port by device-name substring. Returns a session-local
    // logical handle / source-port id or -1 if no port matches. Opening an
    // already-open port is a no-op that returns the existing handle.
    int openPort(const std::string &deviceName);

    const std::vector<std::string> &getPortNames() const;
    // Logical handles of every currently-open input port (one per device),
    // in open order — lets a per-port consumer enumerate its lanes.
    std::vector<int> getOpenPortIndices() const;
    void releasePorts();
    std::vector<std::string> restorePorts();

    void processMidiMessageQueue();

    // Merged queries (all open ports folded together) — the back-compat
    // surface for consumers that don't disambiguate by port.
    CCData checkCCMessageThisFrame(MidiChannel channel, CCMessage ccNumber) const;
    const std::vector<C_MidiMessage> &getMidiNotesOnThisFrame(MidiChannel channel) const;
    const std::vector<C_MidiMessage> &getMidiNotesOffThisFrame(MidiChannel channel) const;

    // Per-port queries — one device's traffic in isolation.
    CCData checkCCMessageThisFrame(int portIndex, MidiChannel channel, CCMessage ccNumber) const;
    const std::vector<C_MidiMessage> &
    getMidiNotesOnThisFrame(int portIndex, MidiChannel channel) const;
    const std::vector<C_MidiMessage> &
    getMidiNotesOffThisFrame(int portIndex, MidiChannel channel) const;
    const std::vector<MidiInputEvent> &getMidiInputEventsThisFrame() const;

    // Merged-view inserts (no port identity) — retained for the legacy API.
    void insertNoteOffMessage(MidiChannel channel, const C_MidiMessage &midiMessage);
    void insertNoteOnMessage(MidiChannel channel, const C_MidiMessage &midiMessage);
    void insertCCMessage(MidiChannel channel, const C_MidiMessage &midiMessage);

    // Port-aware inserts — fold into both the merged view and the port view.
    void insertNoteOffMessage(int portIndex, MidiChannel channel, const C_MidiMessage &midiMessage);
    void insertNoteOnMessage(int portIndex, MidiChannel channel, const C_MidiMessage &midiMessage);
    void insertCCMessage(int portIndex, MidiChannel channel, const C_MidiMessage &midiMessage);

  private:
    friend struct MidiInTestAccess;

    friend class AudioManager;
    void releaseBy(detail::MidiDeadline deadline);
    std::vector<std::string> restoreBy(detail::MidiDeadline deadline);
    std::shared_ptr<detail::MidiControl> m_control;
    detail::MidiInBackendFactory m_backendFactory;
    std::vector<std::string> m_portNames;
    std::vector<std::shared_ptr<MidiInPort>> m_ports;
    MidiInputFrameBuffer m_frameBuffer;

    void clearPreviousMessages();
};

void onRtMidiMessage(
    double deltaTime, std::vector<unsigned char> *message, void *userData
) noexcept;

} // namespace IRAudio

#endif /* MIDI_IN_H */
