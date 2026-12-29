#include <gtest/gtest.h>

#include <irreden/ir_audio.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/audio/audio_manager.hpp>
#include <irreden/audio/midi_in.hpp>

#include "common/allocation_counter.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace IRAudio {

class DetachedMidiInBackend final : public detail::IMidiInBackend {
  public:
    unsigned int portCount() override {
        return 0;
    }
    std::string portName(unsigned int) override {
        return {};
    }
    void openPort(unsigned int) override {}
    void setCallback(detail::MidiCallback, void *) override {}
};

struct MidiInTestAccess {
    static std::vector<std::weak_ptr<MidiInPort>> observePorts(MidiIn &input) {
        return {input.m_ports.begin(), input.m_ports.end()};
    }

    static MidiInPort &attachPort(MidiIn &midiIn, int portIndex) {
        auto port = std::make_unique<MidiInPort>();
        port->logicalHandle_ = portIndex;
        port->backendIndex_ = portIndex;
        port->name_ = "detached test port";
        port->backend_ = std::make_unique<DetachedMidiInBackend>();
        midiIn.m_ports.push_back(std::move(port));
        return *midiIn.m_ports.back();
    }
};

} // namespace IRAudio

namespace {

using namespace IRAudio;

using namespace std::chrono_literals;
using MidiClockTime = std::chrono::steady_clock;

struct MidiProbe {
    std::atomic<bool> holdFactory_{false};
    std::atomic<bool> holdOpen_{false};
    std::atomic<bool> holdClose_{false};
    std::atomic<int> creates_{0};
    std::atomic<int> opens_{0};
    std::atomic<int> closes_{0};
    std::vector<std::thread::id> calls_;
    std::thread::id sender_;
    IRAudio::detail::MidiCallback callback_ = nullptr;
    void *rings_[2]{};

    void record() {
        calls_.push_back(std::this_thread::get_id());
    }

    static void release(std::atomic<bool> &hold) {
        hold = false;
        hold.notify_all();
    }
};

class ProbeBackend final : public IRAudio::detail::IMidiInBackend,
                           public IRAudio::detail::IMidiOutBackend {
  public:
    explicit ProbeBackend(std::shared_ptr<MidiProbe> probe)
        : m_probe(std::move(probe)) {
        m_probe->record();
        ++m_probe->creates_;
        m_probe->holdFactory_.wait(true);
    }
    ~ProbeBackend() override {
        m_probe->record();
        if (m_index >= 0) {
            m_probe->holdClose_.wait(true);
            ++m_probe->closes_;
        }
    }
    unsigned int portCount() override {
        m_probe->record();
        return 2;
    }
    std::string portName(unsigned int index) override {
        m_probe->record();
        return std::to_string(index);
    }
    void openPort(unsigned int index) override {
        m_probe->record();
        m_index = static_cast<int>(index);
        ++m_probe->opens_;
        m_probe->holdOpen_.wait(true);
    }
    void setCallback(IRAudio::detail::MidiCallback callback, void *ring) override {
        m_probe->record();
        m_probe->callback_ = callback;
        m_probe->rings_[m_index] = ring;
    }
    void sendMessage(const std::vector<unsigned char> &) override {
        m_probe->sender_ = std::this_thread::get_id();
    }

  private:
    std::shared_ptr<MidiProbe> m_probe;
    int m_index = -1;
};

class MidiDeadlineTest : public ::testing::Test {
  protected:
    std::shared_ptr<MidiProbe> probe = std::make_shared<MidiProbe>();
    std::shared_ptr<IRAudio::detail::MidiControl> control =
        std::make_shared<IRAudio::detail::MidiControl>();
    std::function<std::unique_ptr<ProbeBackend>()> factory = [state = probe] {
        return std::make_unique<ProbeBackend>(state);
    };

    void SetUp() override {
        control->startup_ = 200ms;
        control->teardown_ = 200ms;
    }

    void TearDown() override {
        MidiProbe::release(probe->holdFactory_);
        MidiProbe::release(probe->holdOpen_);
        MidiProbe::release(probe->holdClose_);
        awaitCleanup();
    }

    void awaitCleanup() {
        const auto end = MidiClockTime::now() + 5s;
        while (control->thread_.isQuarantined() && MidiClockTime::now() < end) {
            std::this_thread::sleep_for(1ms);
        }
        ASSERT_FALSE(control->thread_.isQuarantined());
    }
};

TEST_F(MidiDeadlineTest, HeldFactoryCostsOneDeadlineAndCanRecover) {
    probe->holdFactory_ = true;
    const auto start = MidiClockTime::now();
    const auto deadline = start + control->startup_;
    MidiIn input(factory, control, deadline);
    MidiOut output(factory, control, deadline);
    EXPECT_TRUE(input.getPortNames().empty());
    EXPECT_TRUE(output.getPortNames().empty());
    EXPECT_EQ(input.openPort("0"), -1);
    EXPECT_EQ(output.openPort("0"), -1);
    EXPECT_LT(MidiClockTime::now() - start, 350ms);
    EXPECT_EQ(probe->creates_, 1);
    MidiProbe::release(probe->holdFactory_);
    ASSERT_NO_FATAL_FAILURE(awaitCleanup());
    EXPECT_EQ(input.openPort("0"), 0);
}

TEST_F(MidiDeadlineTest, BothDirectionsShareOneThreadExceptSends) {
    MidiIn input(factory, control);
    MidiOut output(factory, control);
    EXPECT_EQ(input.openPort("0"), 0);
    EXPECT_EQ(output.openPort("1"), 1);
    output.sendMessage({0x90, 60, 90});
    EXPECT_EQ(probe->sender_, std::this_thread::get_id());
    input.releasePorts();
    output.releasePorts();
    EXPECT_EQ(probe->closes_, 2);
    ASSERT_FALSE(probe->calls_.empty());
    EXPECT_NE(probe->calls_.front(), std::this_thread::get_id());
    for (const auto id : probe->calls_) {
        EXPECT_EQ(id, probe->calls_.front());
    }
}

TEST_F(MidiDeadlineTest, LateOpenAndRestoreCloseWithoutPublishing) {
    MidiIn input(factory, control);
    probe->holdOpen_ = true;
    const auto start = MidiClockTime::now();
    EXPECT_EQ(input.openPort("0"), -1);
    EXPECT_LT(MidiClockTime::now() - start, 350ms);
    EXPECT_EQ(probe->opens_, 1);
    MidiProbe::release(probe->holdOpen_);
    ASSERT_NO_FATAL_FAILURE(awaitCleanup());
    EXPECT_TRUE(input.getOpenPortIndices().empty());
    EXPECT_EQ(probe->closes_, 1);
    EXPECT_EQ(input.openPort("0"), 0);
    input.releasePorts();
    probe->holdOpen_ = true;
    EXPECT_EQ(input.restorePorts(), (std::vector<std::string>{"0"}));
    MidiProbe::release(probe->holdOpen_);
    ASSERT_NO_FATAL_FAILURE(awaitCleanup());
    EXPECT_TRUE(input.getOpenPortIndices().empty());
    EXPECT_EQ(probe->closes_, 3);
}

TEST_F(MidiDeadlineTest, HeldCloseRetainsBothRingsAndQueuedOutput) {
    auto input = std::make_unique<MidiIn>(factory, control);
    MidiOut output(factory, control);
    ASSERT_EQ(input->openPort("0"), 0);
    ASSERT_EQ(input->openPort("1"), 1);
    ASSERT_EQ(output.openPort("0"), 0);
    const auto ports = MidiInTestAccess::observePorts(*input);
    probe->holdClose_ = true;
    const auto start = MidiClockTime::now();
    input.reset();
    output.releasePorts();
    EXPECT_LT(MidiClockTime::now() - start, 350ms);
    EXPECT_EQ(probe->closes_, 0);
    ASSERT_EQ(ports.size(), 2u);
    for (int i = 0; i < 2; ++i) {
        auto port = ports[i].lock();
        ASSERT_TRUE(port);
        ASSERT_EQ(probe->rings_[i], &port->ring_);
        std::vector<unsigned char> bytes{0x90, 60, 90};
        probe->callback_(0, &bytes, probe->rings_[i]);
        int received = 0;
        port->ring_.drain([&](const auto &) { ++received; });
        EXPECT_EQ(received, 1);
    }
    MidiProbe::release(probe->holdClose_);
    ASSERT_NO_FATAL_FAILURE(awaitCleanup());
    EXPECT_EQ(probe->closes_, 3);
    EXPECT_TRUE(ports[0].expired());
    EXPECT_TRUE(ports[1].expired());
}

constexpr int kPortIndex = 3;
constexpr MidiChannel kChannel = 4;
constexpr unsigned char kCCNumber = 7;
constexpr unsigned char kCCValue = 99;
constexpr unsigned char kNoteOn = 60;
constexpr unsigned char kNoteOff = 64;

class MidiInTickTest : public ::testing::Test {
  protected:
    MidiInTickTest()
        : m_entityManager{}
        , m_systemManager{}
        , m_audioManager{}
        , m_port{MidiInTestAccess::attachPort(m_audioManager.getMidiIn(), kPortIndex)} {}

    void queueMessage(MidiStatus status, unsigned char data1, unsigned char data2) {
        std::vector<unsigned char> bytes{buildMidiStatus(status, kChannel), data1, data2};
        onRtMidiMessage(0.0, &bytes, &m_port.ring_);
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    AudioManager m_audioManager;
    MidiInPort &m_port;
};

TEST_F(MidiInTickTest, DrainsCallbackQueueIntoQueriesExactlyOnce) {
    const auto entityCount = m_entityManager.getLiveEntityCount();
    queueMessage(kMidiStatus_CONTROL_CHANGE, kCCNumber, kCCValue);
    queueMessage(kMidiStatus_NOTE_ON, kNoteOn, 100);
    queueMessage(kMidiStatus_NOTE_OFF, kNoteOff, 0);

    m_audioManager.getMidiIn().tick();

    EXPECT_EQ(checkCCMessage(kChannel, kCCNumber), kCCValue);
    EXPECT_EQ(checkCCMessage(kPortIndex, kChannel, kCCNumber), kCCValue);

    const auto &mergedNotesOn = getMidiNotesOnThisFrame(kChannel);
    ASSERT_EQ(mergedNotesOn.size(), 1u);
    EXPECT_EQ(mergedNotesOn.front().getMidiNoteNumber(), kNoteOn);
    const auto &portNotesOn = getMidiNotesOnThisFrame(kPortIndex, kChannel);
    ASSERT_EQ(portNotesOn.size(), 1u);
    EXPECT_EQ(portNotesOn.front().getMidiNoteNumber(), kNoteOn);

    const auto &mergedNotesOff = getMidiNotesOffThisFrame(kChannel);
    ASSERT_EQ(mergedNotesOff.size(), 1u);
    EXPECT_EQ(mergedNotesOff.front().getMidiNoteNumber(), kNoteOff);
    const auto &portNotesOff = getMidiNotesOffThisFrame(kPortIndex, kChannel);
    ASSERT_EQ(portNotesOff.size(), 1u);
    EXPECT_EQ(portNotesOff.front().getMidiNoteNumber(), kNoteOff);
    EXPECT_EQ(m_entityManager.getLiveEntityCount(), entityCount);

    m_audioManager.getMidiIn().tick();

    EXPECT_EQ(checkCCMessage(kChannel, kCCNumber), kCCFalse);
    EXPECT_EQ(checkCCMessage(kPortIndex, kChannel, kCCNumber), kCCFalse);
    EXPECT_TRUE(getMidiNotesOnThisFrame(kChannel).empty());
    EXPECT_TRUE(getMidiNotesOnThisFrame(kPortIndex, kChannel).empty());
    EXPECT_TRUE(getMidiNotesOffThisFrame(kChannel).empty());
    EXPECT_TRUE(getMidiNotesOffThisFrame(kPortIndex, kChannel).empty());
    EXPECT_EQ(m_entityManager.getLiveEntityCount(), entityCount);
}

TEST_F(MidiInTickTest, DropsUnsupportedStatus) {
    queueMessage(kMidiStatus_PROGRAM_CHANGE, 42, 0);

    m_audioManager.getMidiIn().tick();

    EXPECT_EQ(checkCCMessage(kChannel, kCCNumber), kCCFalse);
    EXPECT_EQ(checkCCMessage(kChannel, 42), kCCFalse);
    EXPECT_TRUE(getMidiNotesOnThisFrame(kChannel).empty());
    EXPECT_TRUE(getMidiNotesOffThisFrame(kChannel).empty());
}

TEST_F(MidiInTickTest, PreservesConcurrentCallbackMessagesInOrder) {
    constexpr std::size_t kConcurrentMessageCount = 1000;
    std::atomic<bool> producerFinished{false};
    std::vector<C_MidiMessage> received;
    received.reserve(kConcurrentMessageCount);

    std::thread producer([this, &producerFinished]() {
        std::vector<unsigned char> bytes{buildMidiStatus(kMidiStatus_NOTE_ON, kChannel), 0, 0};
        for (std::size_t sequence = 0; sequence < kConcurrentMessageCount; ++sequence) {
            bytes[1] = static_cast<unsigned char>(sequence & 0x7F);
            bytes[2] = static_cast<unsigned char>(sequence >> 7);
            onRtMidiMessage(0.0, &bytes, &m_port.ring_);
        }
        producerFinished.store(true, std::memory_order_release);
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (received.size() < kConcurrentMessageCount &&
           std::chrono::steady_clock::now() < deadline) {
        m_audioManager.getMidiIn().tick();
        const auto &notes = getMidiNotesOnThisFrame(kPortIndex, kChannel);
        received.insert(received.end(), notes.begin(), notes.end());
        if (!producerFinished.load(std::memory_order_acquire) ||
            received.size() < kConcurrentMessageCount) {
            std::this_thread::yield();
        }
    }
    producer.join();

    ASSERT_EQ(received.size(), kConcurrentMessageCount);
    for (std::size_t sequence = 0; sequence < received.size(); ++sequence) {
        EXPECT_EQ(received[sequence].data1_, static_cast<unsigned char>(sequence & 0x7F));
        EXPECT_EQ(received[sequence].data2_, static_cast<unsigned char>(sequence >> 7));
    }
}

TEST_F(MidiInTickTest, ReportsAndClearsOverflowEpisodes) {
    constexpr std::size_t kExtraMessages = 37;
    for (std::size_t sequence = 0; sequence < kMidiMessageRingCapacity + kExtraMessages;
         ++sequence) {
        queueMessage(
            kMidiStatus_NOTE_ON,
            static_cast<unsigned char>(sequence & 0x7F),
            static_cast<unsigned char>(sequence >> 7)
        );
    }

    m_audioManager.getMidiIn().tick();

    const auto &notes = getMidiNotesOnThisFrame(kPortIndex, kChannel);
    ASSERT_EQ(notes.size(), kMidiMessageRingCapacity);
    for (std::size_t sequence = 0; sequence < notes.size(); ++sequence) {
        EXPECT_EQ(notes[sequence].data1_, static_cast<unsigned char>(sequence & 0x7F));
        EXPECT_EQ(notes[sequence].data2_, static_cast<unsigned char>(sequence >> 7));
    }
    EXPECT_TRUE(m_port.overflowing_);

    m_audioManager.getMidiIn().tick();

    EXPECT_FALSE(m_port.overflowing_);
}

TEST_F(MidiInTickTest, CallbackDoesNotAllocate) {
    std::vector<unsigned char> bytes{buildMidiStatus(kMidiStatus_NOTE_ON, kChannel), 60, 100};
    IRTest::AllocationCounter allocationCounter;

    for (std::size_t index = 0; index < 1000; ++index) {
        onRtMidiMessage(0.0, &bytes, &m_port.ring_);
    }

    EXPECT_EQ(allocationCounter.allocations(), 0u);
}

TEST(MidiInTickRoutingTest, RoutesSupportedStatuses) {
    MidiInputFrameBuffer buffer;
    const IRComponents::C_MidiMessage cc{
        buildMidiStatus(kMidiStatus_CONTROL_CHANGE, kChannel),
        kCCNumber,
        kCCValue
    };
    const IRComponents::C_MidiMessage noteOn{
        buildMidiStatus(kMidiStatus_NOTE_ON, kChannel),
        kNoteOn,
        100
    };
    const IRComponents::C_MidiMessage noteOff{
        buildMidiStatus(kMidiStatus_NOTE_OFF, kChannel),
        kNoteOff,
        0
    };

    buffer.insertMessage(kPortIndex, cc);
    buffer.insertMessage(kPortIndex, noteOn);
    buffer.insertMessage(kPortIndex, noteOff);

    EXPECT_EQ(buffer.checkCC(kPortIndex, kChannel, kCCNumber), kCCValue);
    EXPECT_EQ(buffer.notesOn(kPortIndex, kChannel).size(), 1u);
    EXPECT_EQ(buffer.notesOff(kPortIndex, kChannel).size(), 1u);
}

} // namespace
