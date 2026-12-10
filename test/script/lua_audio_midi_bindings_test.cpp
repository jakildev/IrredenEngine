#include <gtest/gtest.h>

#include <irreden/ir_audio.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/audio/audio_manager.hpp>
#include <irreden/audio/systems/system_midi_lua_dispatch.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

namespace {

class LuaAudioMidiBindings : public ::testing::Test {
  protected:
    LuaAudioMidiBindings()
        : m_lua{}
        , m_entityManager{}
        , m_systemManager{}
        , m_audioManager{} {
        m_lua.bindLuaDrivenEcs();
        const IRSystem::SystemId dispatch =
            m_lua.registerPrefabSystem<IRSystem::MIDI_LUA_DISPATCH>();
        m_systemManager.registerPipeline(IRTime::INPUT, {dispatch});
    }

    ~LuaAudioMidiBindings() override {
        IRAudio::clearOutboundMidiObserver();
    }

    void runInput() {
        m_systemManager.executePipeline(IRTime::INPUT);
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    IRAudio::AudioManager m_audioManager;
};

TEST_F(LuaAudioMidiBindings, DispatchesInboundMessagesInArrivalOrderAndFiltersChannel) {
    EXPECT_EQ(
        m_lua.lua()["IRSystem"]["SystemName"]["MIDI_LUA_DISPATCH"].get<int>(),
        IRSystem::MIDI_LUA_DISPATCH
    );
    ASSERT_TRUE(m_lua.lua()
                    .safe_script(
                        R"lua(
                            received = {}
                            local function record(status, channel, data1, data2, port)
                                table.insert(received, {status, channel, data1, data2, port})
                            end
                            IRAudio.onMidiNoteOn(3, record)
                            IRAudio.onMidiCC(3, record)
                            IRAudio.onMidiNoteOff(3, record)
                        )lua",
                        sol::script_pass_on_error
                    )
                    .valid());

    IRAudio::insertNoteOnMessage(
        7,
        3,
        {IRAudio::buildMidiStatus(IRAudio::kMidiStatus_NOTE_ON, 3), 60, 100}
    );
    IRAudio::insertCCMessage(
        7,
        3,
        {IRAudio::buildMidiStatus(IRAudio::kMidiStatus_CONTROL_CHANGE, 3), 11, 20}
    );
    IRAudio::insertCCMessage(
        7,
        3,
        {IRAudio::buildMidiStatus(IRAudio::kMidiStatus_CONTROL_CHANGE, 3), 11, 21}
    );
    IRAudio::insertNoteOffMessage(
        9,
        3,
        {IRAudio::buildMidiStatus(IRAudio::kMidiStatus_NOTE_OFF, 3), 60, 0}
    );
    IRAudio::insertNoteOnMessage(
        7,
        4,
        {IRAudio::buildMidiStatus(IRAudio::kMidiStatus_NOTE_ON, 4), 61, 99}
    );
    runInput();

    sol::table received = m_lua.lua()["received"];
    ASSERT_EQ(received.size(), 4);
    const int expected[][5] = {
        {IRAudio::kMidiStatus_NOTE_ON, 3, 60, 100, 7},
        {IRAudio::kMidiStatus_CONTROL_CHANGE, 3, 11, 20, 7},
        {IRAudio::kMidiStatus_CONTROL_CHANGE, 3, 11, 21, 7},
        {IRAudio::kMidiStatus_NOTE_OFF, 3, 60, 0, 9},
    };
    for (int i = 0; i < 4; ++i) {
        sol::table event = received[i + 1];
        for (int field = 0; field < 5; ++field) {
            EXPECT_EQ(event[field + 1].get<int>(), expected[i][field]);
        }
    }
    EXPECT_EQ(m_audioManager.getMidiIn().checkCCMessageThisFrame(3, 11), 21);
}

TEST_F(LuaAudioMidiBindings, RemovalMutationAndErrorsDoNotBreakDispatch) {
    ASSERT_TRUE(m_lua.lua()
                    .safe_script(
                        R"lua(
                            calls = {}
                            local selfId
                            selfId = IRAudio.onMidiNoteOn(2, function()
                                table.insert(calls, "self")
                                IRAudio.removeMidiHandler(selfId)
                                IRAudio.onMidiNoteOn(2, function()
                                    table.insert(calls, "late")
                                end)
                            end)
                            removedId = IRAudio.onMidiNoteOn(2, function()
                                table.insert(calls, "removed")
                            end)
                            IRAudio.removeMidiHandler(removedId)
                            IRAudio.onMidiNoteOn(2, function() error("expected MIDI failure") end)
                            IRAudio.onMidiNoteOn(2, function() table.insert(calls, "after") end)
                        )lua",
                        sol::script_pass_on_error
                    )
                    .valid());

    const IRComponents::C_MidiMessage message{
        IRAudio::buildMidiStatus(IRAudio::kMidiStatus_NOTE_ON, 2),
        62,
        90
    };
    IRAudio::insertNoteOnMessage(5, 2, message);
    IRAudio::insertNoteOnMessage(5, 2, message);
    runInput();
    sol::table calls = m_lua.lua()["calls"];
    ASSERT_EQ(calls.size(), 3);
    EXPECT_EQ(calls[1].get<std::string>(), "self");
    EXPECT_EQ(calls[2].get<std::string>(), "after");
    EXPECT_EQ(calls[3].get<std::string>(), "after");

    m_audioManager.getMidiIn().tick();
    IRAudio::insertNoteOnMessage(5, 2, message);
    runInput();
    calls = m_lua.lua()["calls"];
    ASSERT_EQ(calls.size(), 5);
    EXPECT_EQ(calls[4].get<std::string>(), "after");
    EXPECT_EQ(calls[5].get<std::string>(), "late");
}

TEST_F(LuaAudioMidiBindings, SendHelpersProduceExactBytesOnDefaultAndNamedPorts) {
    ASSERT_TRUE(m_lua.lua()
                    .safe_script(
                        R"lua(
                            sent = {}
                            IRAudio.onMidiSent(function(status, channel, data1, data2, port)
                                local statusByte = channel < 0 and status or status + channel
                                table.insert(sent, {statusByte, data1, data2, port})
                            end)
                            IRAudio.sendMidiMessage(0x93, 60, 100)
                            IRAudio.sendMidiMessage(0x83, 60, 1, 17)
                            IRAudio.sendNoteOn(4, 61, 101)
                            IRAudio.sendNoteOn(5, 62, 102, 18)
                            IRAudio.sendNoteOff(6, 63, 2)
                            IRAudio.sendNoteOff(7, 64, 3, 19)
                            IRAudio.sendCC(8, 20, 104)
                            IRAudio.sendCC(9, 21, 105, 20)
                        )lua",
                        sol::script_pass_on_error
                    )
                    .valid());

    const int expected[][4] = {
        {0x93, 60, 100, -1},
        {0x83, 60, 1, 17},
        {0x94, 61, 101, -1},
        {0x95, 62, 102, 18},
        {0x86, 63, 2, -1},
        {0x87, 64, 3, 19},
        {0xB8, 20, 104, -1},
        {0xB9, 21, 105, 20},
    };
    sol::table sent = m_lua.lua()["sent"];
    ASSERT_EQ(sent.size(), 8);
    for (int i = 0; i < 8; ++i) {
        sol::table message = sent[i + 1];
        for (int field = 0; field < 4; ++field) {
            EXPECT_EQ(message[field + 1].get<int>(), expected[i][field]);
        }
    }

    EXPECT_FALSE(m_lua.lua()
                     .safe_script("IRAudio.sendNoteOn(16, 60, 100)", sol::script_pass_on_error)
                     .valid());
    EXPECT_FALSE(
        m_lua.lua().safe_script("IRAudio.sendCC(1, 128, 0)", sol::script_pass_on_error).valid()
    );
    EXPECT_FALSE(m_lua.lua()
                     .safe_script("IRAudio.sendMidiMessage(256, 0, 0)", sol::script_pass_on_error)
                     .valid());
    EXPECT_FALSE(m_lua.lua()
                     .safe_script("IRAudio.sendNoteOff(1, 60, 0, 1.5)", sol::script_pass_on_error)
                     .valid());
    EXPECT_EQ(sent.size(), 8);
}

TEST_F(LuaAudioMidiBindings, ListsPortsAndFailedOpenReturnsNilAndReason) {
    sol::protected_function_result result = m_lua.lua().safe_script(
        R"lua(
            local ins = IRAudio.midiInPorts()
            local outs = IRAudio.midiOutPorts()
            local inPort, inReason = IRAudio.openMidiIn("__irreden_no_such_midi_input__")
            local outPort, outReason = IRAudio.openMidiOut("__irreden_no_such_midi_output__")
            return type(ins), type(outs), inPort, inReason, outPort, outReason
        )lua",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid());
    EXPECT_EQ(result.get<std::string>(0), "table");
    EXPECT_EQ(result.get<std::string>(1), "table");
    sol::object inPort = result.get<sol::object>(2);
    sol::object inReason = result.get<sol::object>(3);
    sol::object outPort = result.get<sol::object>(4);
    sol::object outReason = result.get<sol::object>(5);
    EXPECT_EQ(inPort.get_type(), sol::type::lua_nil);
    EXPECT_EQ(outPort.get_type(), sol::type::lua_nil);
    EXPECT_FALSE(inReason.as<std::string>().empty());
    EXPECT_FALSE(outReason.as<std::string>().empty());
}

} // namespace
