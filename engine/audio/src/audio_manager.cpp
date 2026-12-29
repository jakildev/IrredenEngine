#include <irreden/ir_audio.hpp>

#include <irreden/audio/audio_manager.hpp>

namespace IRAudio {

// RtMidi shares an unguarded process-wide CoreMIDI client. Its creator
// must stay alive for device notifications, including between Worlds.
std::shared_ptr<detail::MidiControl> detail::rtMidiControl() {
    static const auto control = std::make_shared<MidiControl>();
    return control;
}

namespace {

// The clock's port writer. The pulses reach it on the clock thread, so it
// touches the port and nothing else.
MidiClock::RealtimeSend midiClockWrite(AudioManager &manager) {
    return [&manager](int portIndex, unsigned char status) {
        manager.getMidiOut().sendMessage(portIndex, std::vector<unsigned char>{status});
    };
}

// START and STOP reach the outbound observer ahead of the port, the order
// IRAudio::sendMidiMessage gives every other outbound message.
MidiClock::RealtimeSend midiClockObserveTransport(AudioManager &manager) {
    return [&manager](int portIndex, unsigned char status) {
        manager.fireOutboundMidiObserver(IRComponents::C_MidiMessage{status, 0, 0}, portIndex);
    };
}

} // namespace

AudioManager::AudioManager()
    : m_audio{}
    , m_midiIn{detail::rtMidiInBackendFactory(), m_midiControl, m_midiStartupDeadline}
    , m_midiOut{detail::rtMidiOutBackendFactory(), m_midiControl, m_midiStartupDeadline}
    , m_midiClock{midiClockWrite(*this), midiClockObserveTransport(*this)}
    , m_audioPlayback{} {
    g_audioManager = this;
    IRE_LOG_INFO("Created AudioManager");
}

AudioManager::AudioManager(
    std::unique_ptr<detail::IAudioInputBackend> inputBackend,
    std::unique_ptr<detail::IAudioInputBackend> outputBackend,
    detail::AudioInputDeadlines deadlines
)
    : m_audio{std::move(inputBackend), std::move(outputBackend), deadlines}
    , m_midiIn{detail::rtMidiInBackendFactory(), m_midiControl, m_midiStartupDeadline}
    , m_midiOut{detail::rtMidiOutBackendFactory(), m_midiControl, m_midiStartupDeadline}
    , m_midiClock{midiClockWrite(*this), midiClockObserveTransport(*this)}
    , m_audioPlayback{} {
    g_audioManager = this;
    IRE_LOG_INFO("Created AudioManager");
}

AudioManager::AudioManager(
    detail::MidiInBackendFactory midiInBackendFactory,
    detail::MidiOutBackendFactory midiOutBackendFactory
)
    : m_audio{}
    , m_midiControl{std::make_shared<detail::MidiControl>()}
    , m_midiIn{std::move(midiInBackendFactory), m_midiControl, m_midiStartupDeadline}
    , m_midiOut{std::move(midiOutBackendFactory), m_midiControl, m_midiStartupDeadline}
    , m_midiClock{midiClockWrite(*this), midiClockObserveTransport(*this)}
    , m_audioPlayback{} {
    g_audioManager = this;
    IRE_LOG_INFO("Created AudioManager");
}

AudioManager::~AudioManager() {
    releaseMidiPorts();
    if (g_audioManager == this) {
        g_audioManager = nullptr;
    }
    IRE_LOG_DEBUG("Destroyed AudioManager");
}

void AudioManager::releaseMidiPorts() {
    m_midiClock.stop();
    m_midiOut.sendAllNotesOff();
    const auto deadline = detail::AudioControl::Clock::now() + m_midiControl->teardown_;
    m_midiIn.releaseBy(deadline);
    m_midiOut.releaseBy(deadline);
}

std::vector<std::string> AudioManager::restoreMidiPorts() {
    const auto deadline = detail::AudioControl::Clock::now() + m_midiControl->startup_;
    std::vector<std::string> lost = m_midiIn.restoreBy(deadline);
    std::vector<std::string> outputLost = m_midiOut.restoreBy(deadline);
    lost.insert(lost.end(), outputLost.begin(), outputLost.end());
    return lost;
}

} // namespace IRAudio
