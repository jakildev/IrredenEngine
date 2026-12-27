#include <gtest/gtest.h>

#include <irreden/ir_audio.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/audio/audio_manager.hpp>
#include <irreden/script/lua_audio_bindings.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <string>

// The Lua playback-transport surface: every function is on the IRAudio table,
// and with no sound behind the handle the queries read nil / false and the
// controls are no-ops, whether or not a playback device came up.

namespace {

class LuaAudioTransportTest : public ::testing::Test {
  protected:
    LuaAudioTransportTest()
        : m_lua{}
        , m_entity_manager{}
        , m_system_manager{}
        , m_audio_manager{} {
        m_lua.bindLuaDrivenEcs();
    }

    bool luaBool(const char *expr) {
        auto r = m_lua.lua().safe_script(std::string("return ") + expr, sol::script_pass_on_error);
        return r.valid() && r.get<bool>();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
    IRSystem::SystemManager m_system_manager;
    IRAudio::AudioManager m_audio_manager;
};

TEST_F(LuaAudioTransportTest, TransportFunctionsAreBound) {
    for (const char *name :
         {"prepareMusic",
          "startSound",
          "pauseSound",
          "seekSound",
          "setSoundPlaybackRate",
          "soundPlaybackRate",
          "soundPosition",
          "soundDuration",
          "isSoundPlaying"}) {
        EXPECT_TRUE(luaBool((std::string("type(IRAudio.") + name + ") == 'function'").c_str()))
            << name;
    }
}

TEST_F(LuaAudioTransportTest, InvalidHandleReadsNilAndFalse) {
    auto r = m_lua.lua().safe_script(
        R"(
            IRAudio.startSound(0)
            IRAudio.pauseSound(0)
            IRAudio.seekSound(0, 1.5)
            IRAudio.setSoundPlaybackRate(0, 2)
            rate = IRAudio.soundPlaybackRate(0)
            position = IRAudio.soundPosition(0)
            length = IRAudio.soundDuration(0)
            playing = IRAudio.isSoundPlaying(0)
            prepared = IRAudio.prepareMusic("/irreden_test_audio_nonexistent.ogg")
        )",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(r.valid());
    EXPECT_TRUE(luaBool("position == nil"));
    EXPECT_TRUE(luaBool("rate == nil"));
    EXPECT_TRUE(luaBool("length == nil"));
    EXPECT_TRUE(luaBool("playing == false"));
    EXPECT_TRUE(luaBool("prepared == 0"));
}

TEST_F(LuaAudioTransportTest, NonFiniteSeekRaises) {
    for (const char *seconds : {"0/0", "math.huge", "-math.huge"}) {
        auto r = m_lua.lua().safe_script(
            std::string("IRAudio.seekSound(0, ") + seconds + ")",
            sol::script_pass_on_error
        );
        ASSERT_FALSE(r.valid()) << seconds;
        const sol::error error = r;
        EXPECT_NE(
            std::string(error.what()).find("IRAudio.seekSound: seconds must be a finite number"),
            std::string::npos
        ) << seconds
          << ": " << error.what();
    }
    EXPECT_TRUE(
        m_lua.lua().safe_script("IRAudio.seekSound(0, 1e9)", sol::script_pass_on_error).valid()
    );
}

TEST_F(LuaAudioTransportTest, PlaybackRateRaisesUnlessFiniteAndPositive) {
    for (const char *rate : {"0/0", "math.huge", "-math.huge", "0", "-1"}) {
        auto r = m_lua.lua().safe_script(
            std::string("IRAudio.setSoundPlaybackRate(0, ") + rate + ")",
            sol::script_pass_on_error
        );
        ASSERT_FALSE(r.valid()) << rate;
        const sol::error error = r;
        EXPECT_NE(
            std::string(error.what())
                .find("IRAudio.setSoundPlaybackRate: rate must be a finite number above 0"),
            std::string::npos
        ) << rate
          << ": " << error.what();
    }
    EXPECT_TRUE(
        m_lua.lua()
            .safe_script("IRAudio.setSoundPlaybackRate(0, 1e100)", sol::script_pass_on_error)
            .valid()
    );
}

// The double range is wider than `float`: both ends still land on a bound.
TEST_F(LuaAudioTransportTest, PlaybackRateIsClampedBeforeNarrowing) {
    using IRScript::detail::soundPlaybackRateFromLua;
    EXPECT_EQ(soundPlaybackRateFromLua(1e100), IRAudio::kMaxSoundPlaybackRate);
    EXPECT_EQ(soundPlaybackRateFromLua(1e-100), IRAudio::kMinSoundPlaybackRate);
    EXPECT_EQ(soundPlaybackRateFromLua(1.5), 1.5f);
}

TEST_F(LuaAudioTransportTest, BusRejectsFractionalAndStringValues) {
    for (const char *bus : {"1.5", "'1'"}) {
        auto result = m_lua.lua().safe_script(
            std::string("IRAudio.setBusVolume(") + bus + ", 0.5)",
            sol::script_pass_on_error
        );
        EXPECT_FALSE(result.valid()) << bus;
    }

    EXPECT_TRUE(
        m_lua.lua()
            .safe_script("IRAudio.setBusVolume(IRAudio.Bus.UI, 0.5)", sol::script_pass_on_error)
            .valid()
    );
}

} // namespace
