#include <irreden/ir_audio.hpp>

#include <irreden/audio/midi_in.hpp>

#include <RtMidi.h>

using namespace IRComponents;

namespace IRAudio {

namespace {

class RtMidiInBackend final : public detail::IMidiInBackend {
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
    void setCallback(detail::MidiCallback callback, void *userData) override {
        m_midi.setCallback(callback, userData);
    }

  private:
    RtMidiIn m_midi;
};

constexpr const char *kDirection = "In";

// Runs on every open path before the port takes the backend: the driver thread
// starts writing to the ring as soon as the callback is set.
void attachRing(detail::IMidiInBackend &backend, MidiInPort &port) {
    backend.setCallback(onRtMidiMessage, &port.ring_);
}

} // namespace

namespace detail {

MidiInBackendFactory rtMidiInBackendFactory() {
    return []() { return std::make_unique<RtMidiInBackend>(); };
}

} // namespace detail

MidiIn::MidiIn()
    : MidiIn(detail::rtMidiInBackendFactory(), detail::rtMidiControl()) {}

MidiIn::MidiIn(detail::MidiInBackendFactory backendFactory)
    : MidiIn(std::move(backendFactory), std::make_shared<detail::MidiControl>()) {}

MidiIn::MidiIn(
    detail::MidiInBackendFactory backendFactory,
    std::shared_ptr<detail::MidiControl> control,
    std::optional<detail::MidiDeadline> deadline
)
    : m_control(std::move(control))
    , m_backendFactory(std::move(backendFactory)) {
    detail::refreshMidiPortNames(
        *m_control,
        deadline.value_or(detail::AudioControl::Clock::now() + m_control->startup_),
        m_backendFactory,
        m_portNames,
        kDirection
    );
    IRE_LOG_INFO("Created MidiIn");
}

MidiIn::~MidiIn() {
    releasePorts();
}

void MidiIn::tick() {
    clearPreviousMessages();
    processMidiMessageQueue();
}

void MidiIn::clearPreviousMessages() {
    m_frameBuffer.clear();
}

int MidiIn::openPort(const std::string &portNameSubstring) {
    return detail::openMidiPort(
        *m_control,
        detail::AudioControl::Clock::now() + m_control->startup_,
        m_backendFactory,
        m_portNames,
        m_ports,
        portNameSubstring,
        attachRing,
        kDirection
    );
}

const std::vector<std::string> &MidiIn::getPortNames() const {
    return m_portNames;
}

std::vector<int> MidiIn::getOpenPortIndices() const {
    return detail::openMidiHandles(m_ports);
}

void MidiIn::releasePorts() {
    releaseBy(detail::AudioControl::Clock::now() + m_control->teardown_);
}

void MidiIn::releaseBy(detail::MidiDeadline deadline) {
    detail::releaseMidiPorts(*m_control, deadline, m_ports);
    m_frameBuffer.clear();
}

std::vector<std::string> MidiIn::restorePorts() {
    return restoreBy(detail::AudioControl::Clock::now() + m_control->startup_);
}

std::vector<std::string> MidiIn::restoreBy(detail::MidiDeadline deadline) {
    return detail::restoreMidiPorts(
        *m_control,
        deadline,
        m_backendFactory,
        m_portNames,
        m_ports,
        attachRing,
        kDirection
    );
}

void MidiIn::processMidiMessageQueue() {
    for (auto &port : m_ports) {
        if (!port->backend_) {
            continue;
        }
        port->ring_.drain([this, &port](const C_MidiMessage &message) {
            m_frameBuffer.insertMessage(port->logicalHandle_, message);
        });
        const std::uint32_t droppedCount = port->ring_.takeDroppedCount();
        if (droppedCount == 0) {
            port->overflowing_ = false;
        } else if (!port->overflowing_) {
            IRE_LOG_WARN(
                "MIDI In port {} ({}) overflowed its {}-message ring; dropped {} message(s)",
                port->logicalHandle_,
                port->name_,
                kMidiMessageRingCapacity,
                droppedCount
            );
            port->overflowing_ = true;
        }
    }
}

CCData MidiIn::checkCCMessageThisFrame(MidiChannel channel, CCMessage ccNumber) const {
    return m_frameBuffer.checkCC(channel, ccNumber);
}
CCData
MidiIn::checkCCMessageThisFrame(int portIndex, MidiChannel channel, CCMessage ccNumber) const {
    return m_frameBuffer.checkCC(portIndex, channel, ccNumber);
}
const std::vector<C_MidiMessage> &MidiIn::getMidiNotesOnThisFrame(MidiChannel channel) const {
    return m_frameBuffer.notesOn(channel);
}
const std::vector<C_MidiMessage> &MidiIn::getMidiNotesOffThisFrame(MidiChannel channel) const {
    return m_frameBuffer.notesOff(channel);
}
const std::vector<C_MidiMessage> &
MidiIn::getMidiNotesOnThisFrame(int portIndex, MidiChannel channel) const {
    return m_frameBuffer.notesOn(portIndex, channel);
}
const std::vector<C_MidiMessage> &
MidiIn::getMidiNotesOffThisFrame(int portIndex, MidiChannel channel) const {
    return m_frameBuffer.notesOff(portIndex, channel);
}
const std::vector<MidiInputEvent> &MidiIn::getMidiInputEventsThisFrame() const {
    return m_frameBuffer.events();
}
void MidiIn::insertNoteOffMessage(MidiChannel channel, const C_MidiMessage &message) {
    m_frameBuffer.insertNoteOff(channel, message);
}
void MidiIn::insertNoteOnMessage(MidiChannel channel, const C_MidiMessage &message) {
    m_frameBuffer.insertNoteOn(channel, message);
}
void MidiIn::insertCCMessage(MidiChannel channel, const C_MidiMessage &message) {
    m_frameBuffer.insertCC(channel, message);
}
void MidiIn::insertNoteOffMessage(
    int portIndex, MidiChannel channel, const C_MidiMessage &message
) {
    m_frameBuffer.insertNoteOff(portIndex, channel, message);
}
void MidiIn::insertNoteOnMessage(int portIndex, MidiChannel channel, const C_MidiMessage &message) {
    m_frameBuffer.insertNoteOn(portIndex, channel, message);
}
void MidiIn::insertCCMessage(int portIndex, MidiChannel channel, const C_MidiMessage &message) {
    m_frameBuffer.insertCC(portIndex, channel, message);
}

void onRtMidiMessage(double, std::vector<unsigned char> *message, void *userData) noexcept {
    if (message == nullptr || message->empty() || userData == nullptr) {
        return;
    }
    static_cast<MidiMessageRing *>(userData)->push(
        C_MidiMessage{
            (*message)[0],
            message->size() > 1 ? (*message)[1] : static_cast<unsigned char>(0),
            message->size() > 2 ? (*message)[2] : static_cast<unsigned char>(0)
        }
    );
}

} // namespace IRAudio
