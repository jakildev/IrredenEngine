#include <irreden/audio/midi_out.hpp>

#include <irreden/ir_profile.hpp>

#include <RtMidi.h>

namespace IRAudio {

namespace {

class RtMidiOutBackend final : public detail::IMidiOutBackend {
  public:
    unsigned int portCount() override {
        return m_midi.getPortCount();
    }
    std::string portName(unsigned int index) override {
        return m_midi.getPortName(index);
    }
    void openPort(unsigned int index) override {
        m_midi.openPort(index);
    }
    void sendMessage(const std::vector<unsigned char> &message) override {
        m_midi.sendMessage(&message);
    }

  private:
    RtMidiOut m_midi;
};

constexpr const char *kDirection = "Out";

void attachNothing(detail::IMidiOutBackend &, MidiOutPort &) {}

} // namespace

namespace detail {

MidiOutBackendFactory rtMidiOutBackendFactory() {
    return []() { return std::make_unique<RtMidiOutBackend>(); };
}

} // namespace detail

MidiOut::MidiOut()
    : MidiOut(detail::rtMidiOutBackendFactory()) {}

MidiOut::MidiOut(detail::MidiOutBackendFactory backendFactory)
    : m_backendFactory(std::move(backendFactory)) {
    detail::refreshMidiPortNames(m_backendFactory, m_portNames, kDirection);
    IRE_LOG_INFO("Created MidiOut");
}

MidiOut::~MidiOut() {
    sendAllNotesOff();
}

int MidiOut::openPort(MidiOutInterfaces interface) {
    return openPort(kMidiOutInterfaceNames[midiOutInterfaceIndex(interface)]);
}

int MidiOut::openPort(const std::string &portNameSubstring) {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    const int handle = detail::openMidiPort(
        m_backendFactory,
        m_portNames,
        m_ports,
        portNameSubstring,
        attachNothing,
        kDirection
    );
    // A handle while no default is set is always a fresh slot: the default is
    // taken by the first open and never cleared.
    if (handle >= 0 && m_defaultHandle < 0) {
        m_defaultHandle = handle;
    }
    return handle;
}

const std::vector<std::string> &MidiOut::getPortNames() const {
    return m_portNames;
}

std::vector<int> MidiOut::getOpenPortIndices() const {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    return detail::openMidiHandles(m_ports);
}

bool MidiOut::isPortOpen(int portIndex) const {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    for (const auto &port : m_ports) {
        if (port->logicalHandle_ == portIndex) {
            return port->backend_ != nullptr;
        }
    }
    return false;
}

void MidiOut::sendMessage(const std::vector<unsigned char> &message) {
    sendMessage(m_defaultHandle, message);
}

void MidiOut::sendMessage(int portIndex, const std::vector<unsigned char> &message) {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    for (auto &port : m_ports) {
        if (port->logicalHandle_ == portIndex && port->backend_) {
            port->backend_->sendMessage(message);
            return;
        }
    }
    IRE_LOG_WARN("sendMessage targeted unopened MIDI output port {}", portIndex);
}

void MidiOut::sendAllNotesOff() {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    for (auto &port : m_ports) {
        if (!port->backend_) {
            continue;
        }
        for (unsigned char channel = 0; channel < kNumMidiChannels; ++channel) {
            port->backend_->sendMessage(
                {buildMidiStatus(kMidiStatus_CONTROL_CHANGE, channel), kMidiCC_ALL_NOTES_OFF, 0}
            );
        }
    }
}

void MidiOut::releasePorts() {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    for (auto &port : m_ports) {
        if (port->backend_) {
            IRE_LOG_INFO("Closed MIDI Out port {}: {}", port->logicalHandle_, port->name_);
            port->backend_.reset();
            port->backendIndex_ = -1;
        }
    }
}

std::vector<std::string> MidiOut::restorePorts() {
    std::lock_guard<std::mutex> lock(m_portsMutex);
    return detail::restoreMidiPorts(
        m_backendFactory,
        m_portNames,
        m_ports,
        attachNothing,
        kDirection
    );
}

} // namespace IRAudio
