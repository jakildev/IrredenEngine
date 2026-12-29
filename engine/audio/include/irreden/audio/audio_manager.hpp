#ifndef AUDIO_MANAGER_H
#define AUDIO_MANAGER_H

#include <irreden/audio/ir_audio_types.hpp>
#include <irreden/audio/audio.hpp>
#include <irreden/audio/audio_playback.hpp>
#include <irreden/audio/midi_clock.hpp>
#include <irreden/audio/midi_in.hpp>
#include <irreden/audio/midi_out.hpp>
#include <irreden/audio/synthetic_capture_source.hpp>

#include <irreden/audio/components/component_midi_message.hpp>

#include <functional>
#include <utility>
#include <vector>

namespace IRAudio {

class AudioManager {
  public:
    // Storage type for the outbound-MIDI observer; mirrors the namespace-scoped
    // IRAudio::OutboundMidiCallback alias in ir_audio.hpp (same underlying
    // std::function), the same split the inbound Audio::AudioInputCallback uses.
    using OutboundMidiObserver = std::function<void(const IRComponents::C_MidiMessage &, int)>;

    AudioManager();
    AudioManager(
        std::unique_ptr<detail::IAudioInputBackend> inputBackend,
        std::unique_ptr<detail::IAudioInputBackend> outputBackend,
        detail::AudioInputDeadlines deadlines = {}
    );
    AudioManager(
        detail::MidiInBackendFactory midiInBackendFactory,
        detail::MidiOutBackendFactory midiOutBackendFactory
    );
    ~AudioManager();

    inline MidiIn &getMidiIn() {
        return m_midiIn;
    }
    inline MidiOut &getMidiOut() {
        return m_midiOut;
    }
    inline MidiClock &getMidiClock() {
        return m_midiClock;
    }
    inline Audio &getAudio() {
        return m_audio;
    }
    inline AudioPlayback &getAudioPlayback() {
        return m_audioPlayback;
    }
    inline SyntheticAudioCaptureSource &getSyntheticAudioCaptureSource() {
        return m_syntheticAudioCaptureSource;
    }

    inline void setOutboundMidiObserver(OutboundMidiObserver observer) {
        m_outboundMidiObserver = std::move(observer);
    }
    inline void clearOutboundMidiObserver() {
        m_outboundMidiObserver = nullptr;
    }

    void releaseMidiPorts();
    std::vector<std::string> restoreMidiPorts();
    // Fire the registered observer (no-op if none). AudioManager fires its own
    // observer rather than exposing the stored std::function, mirroring how
    // Audio fires m_inputCallback internally — keeps the callable encapsulated.
    inline void
    fireOutboundMidiObserver(const IRComponents::C_MidiMessage &message, int portIndex) const {
        if (m_outboundMidiObserver) {
            m_outboundMidiObserver(message, portIndex);
        }
    }

  private:
    Audio m_audio;
    SyntheticAudioCaptureSource m_syntheticAudioCaptureSource;
    std::shared_ptr<detail::MidiControl> m_midiControl = detail::rtMidiControl();
    const detail::MidiDeadline m_midiStartupDeadline =
        detail::AudioControl::Clock::now() + m_midiControl->startup_;
    MidiIn m_midiIn;
    MidiOut m_midiOut;
    // Declared after m_midiOut: its thread writes through m_midiOut and must
    // be joined (destroyed) first.
    MidiClock m_midiClock;
    AudioPlayback m_audioPlayback;
    // Single observer fired on every outbound sendMidiMessage. Lives for this
    // AudioManager's lifetime; a captured sol::function inside it must outlive
    // any send, so the owning World declares m_audioManager AFTER m_lua (it
    // then destructs first, dropping the function while the sol::state is still
    // alive). See ir_audio.cpp / engine/audio/CLAUDE.md.
    OutboundMidiObserver m_outboundMidiObserver;
};

} // namespace IRAudio

#endif /* AUDIO_MANAGER_H */
