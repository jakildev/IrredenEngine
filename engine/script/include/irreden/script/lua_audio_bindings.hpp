#ifndef LUA_AUDIO_BINDINGS_H
#define LUA_AUDIO_BINDINGS_H

#include <irreden/ir_audio.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/audio/components/component_midi_lua_handlers.hpp>
#include <irreden/audio/components/component_midi_note_spacing.hpp>
#include <irreden/audio/midi_note_spacing.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <array>
#include <optional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace IRScript::detail {

// IRAudio file-playback Lua bindings.
//
// Exposes the miniaudio-backed file playback substrate as the `IRAudio` Lua
// table: load + play `.wav`/`.ogg` one-shots and streamed music through
// per-category buses, with master / per-bus volume, looping, fades, and a
// transport with a position clock (prepare / start / pause / seek). Every
// binding is a thin forward to an `IRAudio::` free function — no playback
// logic lives here. Bound by `bindLuaDrivenEcs()` like the render glue / sim
// surfaces, so every Lua-first creation gets it without per-creation wiring.
//
// `IRAudio.Bus.{CREATURE,ENVIRONMENT,ABILITY,UI,MUSIC}` is the category enum
// as an integer table (the `cpp-lua-enums.md` convention) — pass the value,
// never a bus-name string.

// `sol::object` bus arg → `AudioBus`, validated. Rejects strings explicitly so
// `bus = "UI"` gets a message pointing at `IRAudio.Bus.UI` rather than a
// silent miscast (the cpp-lua-enums contract).
inline IRAudio::AudioBus audioBusFromLua(sol::object busObj) {
    const auto result = enumFromLua<IRAudio::AudioBus>(
        busObj,
        IRAudio::AudioBus::CREATURE,
        IRAudio::AudioBus::MUSIC
    );
    if (!result && result.error().kind_ == LuaEnumFailure::STRING) {
        throw std::runtime_error("IRAudio bus must be an IRAudio.Bus.* value, not a string");
    }
    if (!result && result.error().kind_ != LuaEnumFailure::OUT_OF_RANGE) {
        throw std::runtime_error("IRAudio bus must be an IRAudio.Bus.* integer");
    }
    if (!result) {
        throw std::runtime_error("IRAudio bus out of range — use IRAudio.Bus.*");
    }
    return *result;
}

inline int
midiIntegerFromLua(sol::object valueObject, int maximum, const char *argument, const char *caller) {
    if (valueObject.get_type() != sol::type::number) {
        throw sol::error{std::string(caller) + ": " + argument + " must be an integer"};
    }
    const lua_Number value = valueObject.as<lua_Number>();
    if (!IRMath::isFinite(value) || value < 0.0 || value > static_cast<lua_Number>(maximum)) {
        throw sol::error{
            std::string(caller) + ": " + argument + " must be in [0, " + std::to_string(maximum) +
            "]"
        };
    }
    const int integer = static_cast<int>(value);
    if (static_cast<lua_Number>(integer) != value) {
        throw sol::error{std::string(caller) + ": " + argument + " must be an integer"};
    }
    return integer;
}

inline int midiPortFromLua(sol::optional<sol::object> port, const char *caller) {
    if (!port) {
        return -1;
    }
    return midiIntegerFromLua(*port, std::numeric_limits<int>::max(), "portHandle", caller);
}

inline IRAudio::MidiChannel midiChannelFromLua(sol::object channel, const char *caller) {
    return IRAudio::normalizeMidiChannel(
        static_cast<IRAudio::MidiChannel>(midiIntegerFromLua(channel, 15, "channel", caller))
    );
}

inline void sendLuaMidiMessage(
    int status, int data1, int data2, sol::optional<sol::object> port, const char *caller
) {
    const std::vector<unsigned char> message{
        static_cast<unsigned char>(status),
        static_cast<unsigned char>(data1),
        static_cast<unsigned char>(data2)
    };
    const int portHandle = midiPortFromLua(port, caller);
    if (portHandle < 0) {
        IRAudio::sendMidiMessage(message);
    } else {
        IRAudio::sendMidiMessage(portHandle, message);
    }
}

// Clamped before narrowing: a finite double past `float` range narrows to
// infinity, which `setSoundPlaybackRate` ignores.
inline float soundPlaybackRateFromLua(double rate) {
    if (!IRMath::isFinite(rate) || rate <= 0.0) {
        throw sol::error{"IRAudio.setSoundPlaybackRate: rate must be a finite number above 0"};
    }
    return static_cast<float>(IRMath::clamp(
        rate,
        static_cast<double>(IRAudio::kMinSoundPlaybackRate),
        static_cast<double>(IRAudio::kMaxSoundPlaybackRate)
    ));
}

inline void bindAudioApi(LuaScript &script) {
    sol::state &lua = script.lua();

    // Extend (never replace) so a creation that adds its own IRAudio entries
    // keeps them.
    if (!lua["IRAudio"].valid()) {
        lua["IRAudio"] = lua.create_table();
    }
    sol::table audio = lua["IRAudio"];

    // Bus category enum as an integer table.
    sol::table bus = lua.create_table();
#define IR_BIND_AUDIO_BUS(name) bus[#name] = static_cast<lua_Integer>(IRAudio::AudioBus::name)
    IR_BIND_AUDIO_BUS(CREATURE);
    IR_BIND_AUDIO_BUS(ENVIRONMENT);
    IR_BIND_AUDIO_BUS(ABILITY);
    IR_BIND_AUDIO_BUS(UI);
    IR_BIND_AUDIO_BUS(MUSIC);
#undef IR_BIND_AUDIO_BUS
    audio["Bus"] = bus;

    // The note spacing policy (`docs/design/midi-note-spacing.md`): a partial
    // update that checks every key before any write; `enabled = true` needs
    // `MIDI_NOTE_SPACING` in the UPDATE pipeline, since only it flushes the
    // queue.
    audio["setNoteSpacing"] = [](sol::this_state state, sol::object optionsObject) {
        constexpr const char *kCaller = "IRAudio.setNoteSpacing";
        static constexpr std::array<std::string_view, 4>
            kKeys{"enabled", "staggerFrames", "maxVoices", "maxDelayFrames"};
        const sol::table options = optionsTable(state, optionsObject, kCaller);
        rejectUnknownKeys(options, kKeys, kCaller);
        IRComponents::C_MidiNoteSpacing &spacing = IRPrefab::MidiNotes::spacing();
        const sol::object enabledObject = options["enabled"];
        bool enabled = spacing.enabled_;
        if (enabledObject.valid() && enabledObject.get_type() != sol::type::lua_nil) {
            if (enabledObject.get_type() != sol::type::boolean) {
                throw sol::error{std::string(kCaller) + ": enabled must be true or false"};
            }
            enabled = enabledObject.as<bool>();
        }
        const int stagger =
            integerOption(options, "staggerFrames", spacing.staggerFrames_, 1, 600, kCaller);
        const int voices = integerOption(options, "maxVoices", spacing.maxVoices_, 0, 128, kCaller);
        const int maxDelay =
            integerOption(options, "maxDelayFrames", spacing.maxDelayFrames_, 0, 6000, kCaller);
        if (enabled && !IRPrefab::MidiNotes::spacingDrains()) {
            throw sol::error{
                std::string(kCaller) +
                ": enabling needs MIDI_NOTE_SPACING in the UPDATE pipeline, which flushes the queue"
            };
        }
        spacing.enabled_ = enabled;
        spacing.staggerFrames_ = stagger;
        spacing.maxVoices_ = voices;
        spacing.maxDelayFrames_ = maxDelay;
    };
    audio["noteSpacing"] = [](sol::this_state state) -> sol::table {
        const IRComponents::C_MidiNoteSpacing &spacing = IRPrefab::MidiNotes::spacing();
        sol::state_view view{state};
        sol::table out = view.create_table();
        out["enabled"] = spacing.enabled_;
        out["staggerFrames"] = spacing.staggerFrames_;
        out["maxVoices"] = spacing.maxVoices_;
        out["maxDelayFrames"] = spacing.maxDelayFrames_;
        out["droppedNotes"] = static_cast<lua_Integer>(spacing.droppedNotes_);
        return out;
    };

    audio["playSound"] = [](const std::string &path,
                            sol::object busObj,
                            sol::optional<float> volume,
                            sol::optional<bool> loop) -> lua_Integer {
        return static_cast<lua_Integer>(IRAudio::playSound(
            path,
            audioBusFromLua(busObj),
            volume.value_or(1.0f),
            loop.value_or(false)
        ));
    };
    audio["playMusic"] = [](const std::string &path,
                            sol::optional<float> volume,
                            sol::optional<bool> loop) -> lua_Integer {
        return static_cast<lua_Integer>(
            IRAudio::playMusic(path, volume.value_or(1.0f), loop.value_or(true))
        );
    };
    audio["playSoundAt"] = [](const std::string &path,
                              sol::object busObj,
                              sol::object position,
                              sol::optional<float> volume,
                              sol::optional<bool> loop) -> lua_Integer {
        return static_cast<lua_Integer>(IRAudio::playSoundAt(
            path,
            audioBusFromLua(busObj),
            vec3FromLua(position),
            volume.value_or(1.0f),
            loop.value_or(false)
        ));
    };

    // Transport and position clock. The queries return nil / false for an
    // unknown handle, so `IRAudio.soundPosition(0)` is nil.
    audio["prepareMusic"] = [](const std::string &path,
                               sol::optional<float> volume,
                               sol::optional<bool> loop) -> lua_Integer {
        return static_cast<lua_Integer>(
            IRAudio::prepareMusic(path, volume.value_or(1.0f), loop.value_or(true))
        );
    };
    audio["startSound"] = [](lua_Integer handle) {
        IRAudio::startSound(static_cast<IRAudio::SoundHandle>(handle));
    };
    audio["pauseSound"] = [](lua_Integer handle) {
        IRAudio::pauseSound(static_cast<IRAudio::SoundHandle>(handle));
    };
    audio["seekSound"] = [](lua_Integer handle, double seconds) {
        if (!IRMath::isFinite(seconds)) {
            throw sol::error{"IRAudio.seekSound: seconds must be a finite number"};
        }
        IRAudio::seekSound(static_cast<IRAudio::SoundHandle>(handle), seconds);
    };
    audio["setSoundPlaybackRate"] = [](lua_Integer handle, double rate) {
        IRAudio::setSoundPlaybackRate(
            static_cast<IRAudio::SoundHandle>(handle),
            soundPlaybackRateFromLua(rate)
        );
    };
    audio["soundPlaybackRate"] = [](lua_Integer handle) -> sol::optional<double> {
        const std::optional<float> rate =
            IRAudio::soundPlaybackRate(static_cast<IRAudio::SoundHandle>(handle));
        return rate ? sol::optional<double>(*rate) : sol::nullopt;
    };
    audio["soundPosition"] = [](lua_Integer handle) -> sol::optional<double> {
        const std::optional<double> seconds =
            IRAudio::soundPosition(static_cast<IRAudio::SoundHandle>(handle));
        return seconds ? sol::optional<double>(*seconds) : sol::nullopt;
    };
    audio["soundDuration"] = [](lua_Integer handle) -> sol::optional<double> {
        const std::optional<double> seconds =
            IRAudio::soundDuration(static_cast<IRAudio::SoundHandle>(handle));
        return seconds ? sol::optional<double>(*seconds) : sol::nullopt;
    };
    audio["isSoundPlaying"] = [](lua_Integer handle) {
        return IRAudio::isSoundPlaying(static_cast<IRAudio::SoundHandle>(handle));
    };

    audio["stop"] = [](lua_Integer handle) {
        IRAudio::stopSound(static_cast<IRAudio::SoundHandle>(handle));
    };
    audio["setSoundVolume"] = [](lua_Integer handle, float volume) {
        IRAudio::setSoundVolume(static_cast<IRAudio::SoundHandle>(handle), volume);
    };
    audio["fadeIn"] = [](lua_Integer handle, lua_Integer milliseconds) {
        IRAudio::fadeInSound(
            static_cast<IRAudio::SoundHandle>(handle),
            static_cast<unsigned int>(milliseconds)
        );
    };
    audio["fadeOut"] = [](lua_Integer handle, lua_Integer milliseconds) {
        IRAudio::fadeOutSound(
            static_cast<IRAudio::SoundHandle>(handle),
            static_cast<unsigned int>(milliseconds)
        );
    };

    audio["setBusVolume"] = [](sol::object busObj, float volume) {
        IRAudio::setBusVolume(audioBusFromLua(busObj), volume);
    };
    audio["setMasterVolume"] = [](float volume) { IRAudio::setMasterVolume(volume); };
    audio["setListenerPosition"] = [](sol::object position) {
        IRAudio::setListenerPosition(vec3FromLua(position));
    };
    audio["setInputMonitorEnabled"] = [](bool enabled) {
        IRAudio::setInputMonitorEnabled(enabled);
    };
    audio["isInputMonitorEnabled"] = []() { return IRAudio::isInputMonitorEnabled(); };

    // Input level metering (IRAudio::armAudioInput). armAudioInput(deviceName?,
    // sampleRate?) returns `true` or `false, reason`; deviceName defaults to
    // the default input and sampleRate to the recorder's default.
    // audioInputLevels() returns nil while no input is open, else
    // `{ {peakDbfs, rmsDbfs, clippedSamples}, ..., sampleRate, generation }`
    // with one entry per channel in device order.
    audio["armAudioInput"] =
        [](sol::optional<std::string> deviceName,
           sol::optional<int> sampleRate) -> std::tuple<bool, sol::optional<std::string>> {
        IRAudio::AudioInputArmResult result = IRAudio::armAudioInput(
            deviceName.value_or(""),
            sampleRate.value_or(IRAudio::AudioCaptureConfig{}.sample_rate_)
        );
        if (result.armed_) {
            return {true, sol::nullopt};
        }
        return {false, std::move(result.reason_)};
    };
    audio["disarmAudioInput"] = []() { IRAudio::disarmAudioInput(); };
    audio["audioInputLevels"] = [](sol::this_state state) -> sol::object {
        sol::state_view lua(state);
        const std::optional<IRAudio::AudioInputLevels> levels = IRAudio::audioInputLevels();
        if (!levels) {
            return sol::make_object(lua, sol::lua_nil);
        }
        sol::table out = lua.create_table(static_cast<int>(levels->channelCount_), 2);
        for (unsigned int channel = 0; channel < levels->channelCount_; ++channel) {
            const IRAudio::AudioChannelLevel &level = levels->channels_[channel];
            out[channel + 1] = lua.create_table_with(
                "peakDbfs",
                level.peakDbfs_,
                "rmsDbfs",
                level.rmsDbfs_,
                "clippedSamples",
                static_cast<lua_Integer>(level.clippedSamples_)
            );
        }
        out["sampleRate"] = static_cast<lua_Integer>(levels->sampleRate_);
        out["generation"] = static_cast<lua_Integer>(levels->generation_);
        return out;
    };

    // Outbound-MIDI observer. A Lua monitor sees EVERY outbound
    // message, including ones the C++ ECS audio path emits — not just what Lua
    // sent. `IRAudio.MidiStatus.*` is the message-type byte as an integer table
    // (the cpp-lua-enums.md convention) so a handler compares the status arg
    // against named values, not magic numbers.
    sol::table midiStatus = lua.create_table();
#define IR_BIND_MIDI_STATUS(name)                                                                  \
    midiStatus[#name] = static_cast<lua_Integer>(IRAudio::kMidiStatus_##name)
    IR_BIND_MIDI_STATUS(NOTE_OFF);
    IR_BIND_MIDI_STATUS(NOTE_ON);
    IR_BIND_MIDI_STATUS(POLYPHONIC_KEY_PRESSURE);
    IR_BIND_MIDI_STATUS(CONTROL_CHANGE);
    IR_BIND_MIDI_STATUS(PROGRAM_CHANGE);
    IR_BIND_MIDI_STATUS(CHANNEL_PRESSURE);
    IR_BIND_MIDI_STATUS(PITCH_BEND);
    IR_BIND_MIDI_STATUS(TIMING_CLOCK);
    IR_BIND_MIDI_STATUS(START);
    IR_BIND_MIDI_STATUS(CONTINUE);
    IR_BIND_MIDI_STATUS(STOP);
#undef IR_BIND_MIDI_STATUS
    audio["MidiStatus"] = midiStatus;

    audio["midiInPorts"] = [](sol::this_state state) {
        sol::state_view lua{state};
        const std::vector<std::string> ports = IRAudio::midiInPorts();
        sol::table result = lua.create_table(static_cast<int>(ports.size()), 0);
        for (std::size_t i = 0; i < ports.size(); ++i) {
            result[i + 1] = ports[i];
        }
        return result;
    };
    audio["midiOutPorts"] = [](sol::this_state state) {
        sol::state_view lua{state};
        const std::vector<std::string> ports = IRAudio::midiOutPorts();
        sol::table result = lua.create_table(static_cast<int>(ports.size()), 0);
        for (std::size_t i = 0; i < ports.size(); ++i) {
            result[i + 1] = ports[i];
        }
        return result;
    };
    audio["openMidiIn"] = [](const std::string &name, sol::this_state state) {
        sol::variadic_results result;
        const int port = IRAudio::openPortMidiIn(name);
        if (port < 0) {
            result.push_back({state, sol::in_place, sol::lua_nil});
            result.push_back({state, sol::in_place, "no MIDI input port matching: " + name});
        } else {
            result.push_back({state, sol::in_place, port});
        }
        return result;
    };
    audio["openMidiOut"] = [](const std::string &name, sol::this_state state) {
        sol::variadic_results result;
        const int port = IRAudio::openPortMidiOut(name);
        if (port < 0) {
            result.push_back({state, sol::in_place, sol::lua_nil});
            result.push_back({state, sol::in_place, "no MIDI output port matching: " + name});
        } else {
            result.push_back({state, sol::in_place, port});
        }
        return result;
    };

    audio["sendMidiMessage"] = [](sol::object status,
                                  sol::object data1,
                                  sol::object data2,
                                  sol::optional<sol::object> port) {
        constexpr const char *kCaller = "IRAudio.sendMidiMessage";
        sendLuaMidiMessage(
            midiIntegerFromLua(status, 255, "statusByte", kCaller),
            midiIntegerFromLua(data1, 127, "data1", kCaller),
            midiIntegerFromLua(data2, 127, "data2", kCaller),
            port,
            kCaller
        );
    };
    const auto bindTypedSend = [&audio](const char *name, IRAudio::MidiStatus status) {
        audio[name] = [name, status](
                          sol::object channel,
                          sol::object data1,
                          sol::object data2,
                          sol::optional<sol::object> port
                      ) {
            const std::string caller = std::string("IRAudio.") + name;
            sendLuaMidiMessage(
                IRAudio::buildMidiStatus(status, midiChannelFromLua(channel, caller.c_str())),
                midiIntegerFromLua(data1, 127, "data1", caller.c_str()),
                midiIntegerFromLua(data2, 127, "data2", caller.c_str()),
                port,
                caller.c_str()
            );
        };
    };
    bindTypedSend("sendNoteOn", IRAudio::kMidiStatus_NOTE_ON);
    bindTypedSend("sendNoteOff", IRAudio::kMidiStatus_NOTE_OFF);
    bindTypedSend("sendCC", IRAudio::kMidiStatus_CONTROL_CHANGE);

    audio["onMidiNoteOn"] = [](sol::object channel, sol::protected_function fn) {
        return IREntity::singleton<IRComponents::C_MidiLuaHandlers>().addNoteOn(
            midiChannelFromLua(channel, "IRAudio.onMidiNoteOn"),
            std::move(fn)
        );
    };
    audio["onMidiNoteOff"] = [](sol::object channel, sol::protected_function fn) {
        return IREntity::singleton<IRComponents::C_MidiLuaHandlers>().addNoteOff(
            midiChannelFromLua(channel, "IRAudio.onMidiNoteOff"),
            std::move(fn)
        );
    };
    audio["onMidiCC"] = [](sol::object channel, sol::protected_function fn) {
        return IREntity::singleton<IRComponents::C_MidiLuaHandlers>().addCC(
            midiChannelFromLua(channel, "IRAudio.onMidiCC"),
            std::move(fn)
        );
    };
    audio["removeMidiHandler"] = [](lua_Integer id) {
        if (id <= 0 || id > static_cast<lua_Integer>(std::numeric_limits<int>::max())) {
            return;
        }
        IREntity::singleton<IRComponents::C_MidiLuaHandlers>().remove(static_cast<int>(id));
    };

    // IRAudio.onMidiSent(fn): fn(status, channel, data1, data2, portIndex) — all
    // integers. `status` is the message-type byte (matches IRAudio.MidiStatus.*);
    // `channel` is 0-15; `portIndex` is -1 for the default-port send. A system
    // message (START, STOP, ...) carries no channel: `status` is its whole byte
    // and `channel` is -1. Last registration wins (single observer, like the
    // inbound AudioInputCallback); multiplex in Lua if you need fan-out. A
    // handler error is logged and swallowed so one bad Lua callback can't
    // abort the C++ send loop.
    audio["onMidiSent"] = [](sol::protected_function fn) {
        IRAudio::setOutboundMidiObserver(
            [fn = std::move(fn)](const IRComponents::C_MidiMessage &message, int portIndex) {
                const bool system = IRAudio::isMidiSystemStatus(message.status_);
                sol::protected_function_result result =
                    fn(static_cast<lua_Integer>(system ? message.status_ : message.getStatusBits()),
                       system ? static_cast<lua_Integer>(-1)
                              : static_cast<lua_Integer>(message.getChannelBits()),
                       static_cast<lua_Integer>(message.data1_),
                       static_cast<lua_Integer>(message.data2_),
                       static_cast<lua_Integer>(portIndex));
                if (!result.valid()) {
                    sol::error err = result;
                    IRE_LOG_ERROR("IRAudio.onMidiSent handler error: {}", err.what());
                }
            }
        );
    };
    audio["clearMidiObserver"] = []() { IRAudio::clearOutboundMidiObserver(); };

    // MIDI beat clock on one open output port (IRAudio::startMidiClock):
    // START, pulses from an engine thread, STOP.
    audio["startMidiClock"] = [](lua_Integer portIndex, double bpm) {
        return IRAudio::startMidiClock(static_cast<int>(portIndex), bpm);
    };
    audio["setMidiClockBpm"] = [](double bpm) { return IRAudio::setMidiClockBpm(bpm); };
    audio["stopMidiClock"] = []() { IRAudio::stopMidiClock(); };
    audio["isMidiClockRunning"] = []() { return IRAudio::isMidiClockRunning(); };
    audio["midiClockPulses"] = []() {
        return static_cast<lua_Integer>(IRAudio::midiClockPulses());
    };
}

} // namespace IRScript::detail

#endif /* LUA_AUDIO_BINDINGS_H */
