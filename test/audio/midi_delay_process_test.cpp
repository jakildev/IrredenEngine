#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_time.hpp>

#include <irreden/audio/components/component_midi_delay.hpp>
#include <irreden/audio/components/component_midi_message.hpp>
#include <irreden/audio/systems/system_midi_delay_process.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/update/components/component_lifetime.hpp>

namespace {

class MidiDelayProcessTest : public testing::Test {
  protected:
    MidiDelayProcessTest()
        : m_entityManager{}
        , m_systemManager{}
        , m_system{IRSystem::createSystem<IRSystem::MIDI_DELAY_PROCESS>()} {
        m_systemManager.registerPipeline(IRTime::Events::UPDATE, {m_system});
    }

    void tick() {
        m_systemManager.executePipeline(IRTime::Events::UPDATE);
    }

    int outputCount() const {
        int count = 0;
        IRSystem::executeQuery<IRComponents::C_MidiOut, IRComponents::C_MidiMessage>(
            [&count](const IRComponents::C_MidiOut &, const IRComponents::C_MidiMessage &) {
                ++count;
            }
        );
        return count;
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRSystem::SystemId m_system;
};

TEST_F(MidiDelayProcessTest, EmitsOnceOnTheFrameTheDelayReachesZero) {
    const IRComponents::C_MidiMessage message{0x93, 60, 100};
    const IREntity::EntityId entity = IREntity::createEntity(message, IRComponents::C_MidiDelay{2});

    tick();
    EXPECT_EQ(outputCount(), 0);
    EXPECT_EQ(IREntity::getComponent<IRComponents::C_MidiDelay>(entity).framesRemaining_, 1);

    tick();
    EXPECT_EQ(outputCount(), 1);
    EXPECT_EQ(IREntity::getComponent<IRComponents::C_MidiDelay>(entity).framesRemaining_, -1);

    tick();
    EXPECT_EQ(outputCount(), 1);
}

} // namespace
