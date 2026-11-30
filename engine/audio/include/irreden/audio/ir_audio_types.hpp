#ifndef IR_AUDIO_TYPES_H
#define IR_AUDIO_TYPES_H

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

#include <irreden/audio/music_theory.hpp>

namespace IRAudio {

class AudioManager;

/// MIDI channel number (0-based; channel 1 = value 0).
using MidiChannel = unsigned char;
/// Raw MIDI status byte (high nibble = message type, low nibble = channel).
using MidiStatus = unsigned char;
/// MIDI CC (control-change) value byte.
using CCData = unsigned char;
/// MIDI CC (control-change) message number byte.
using CCMessage = unsigned char;

/// One audio device the backend reported when the engine started, as
/// `IRAudio::audioDevices` lists it: what a capture or playback config can
/// name (`video_capture_audio_input_device_name` matches `name_`).
struct AudioDeviceSummary {
    std::string name_;
    unsigned int inputChannels_ = 0;
    unsigned int outputChannels_ = 0;
    bool defaultInput_ = false;
    bool defaultOutput_ = false;
    unsigned int preferredSampleRate_ = 0;
};

/// Sentinel value returned by @ref checkCCMessage when no CC was received this frame.
constexpr CCData kCCFalse = 0xFF;
/// Default RtAudio input buffer size in frames (samples per callback invocation).
constexpr unsigned int kAudioInputDefaultBufferFrames = 1024;
/// Longest the main thread waits on the audio-input backend for one arm
/// attempt (device lookup, open, start) or for one teardown (stop, close).
constexpr std::chrono::milliseconds kAudioInputBackendDeadline{2'000};

/// Most input channels an arm opens and the level meter reports.
constexpr unsigned int kAudioInputMaxChannels = 2;
/// Length of one level-meter window, counted in delivered frames at the
/// stream's actual rate.
constexpr std::chrono::milliseconds kAudioInputMeterWindow{100};
/// The level reported for digital silence.
constexpr float kAudioInputSilenceDbfs = -120.0f;

/// One input channel's levels over the last complete meter window.
struct AudioChannelLevel {
    float peakDbfs_ = kAudioInputSilenceDbfs;
    float rmsDbfs_ = kAudioInputSilenceDbfs;
    /// Samples with magnitude >= 1.0 in the window.
    std::uint32_t clippedSamples_ = 0;
};

/// The armed input's latest published meter window, as
/// `IRAudio::audioInputLevels` returns it. Every channel reads silent until
/// the stream completes its first window.
struct AudioInputLevels {
    /// Device-channel order; entries past `channelCount_` are unused.
    std::array<AudioChannelLevel, kAudioInputMaxChannels> channels_{};
    unsigned int channelCount_ = 0;
    /// The stream's actual rate.
    unsigned int sampleRate_ = 0;
    /// Windows completed since the stream opened; 0 until the first.
    std::uint64_t generation_ = 0;
};

/// Outcome of `IRAudio::armAudioInput`: `reason_` names what failed when
/// `armed_` is false and is empty otherwise.
struct AudioInputArmResult {
    bool armed_ = false;
    std::string reason_;
};

/// Opaque handle to a live playback sound, returned by `IRAudio::playSound` /
/// `playMusic` / `prepareMusic`. Pass back to `stop` / `setSoundVolume` /
/// `fade*` and the transport (`startSound` / `pauseSound` / `seekSound` /
/// `soundPosition`). Values are
/// monotonic per session; @ref kInvalidSoundHandle means "no sound" (the load
/// failed or playback is disabled).
using SoundHandle = unsigned int;
/// Sentinel handle: returned when a play call could not start a sound.
constexpr SoundHandle kInvalidSoundHandle = 0;

/// Category mixer buses for file playback, one `ma_sound_group` each under the
/// playback engine. A closed categorical set (creature / environment / ability
/// / UI sounds, plus the streamed-music `MUSIC` bus). The integer values double
/// as the C++ group-array index AND the `IRAudio.Bus` Lua table — keep them
/// contiguous from 0 and keep `COUNT` last.
enum class AudioBus : int { CREATURE, ENVIRONMENT, ABILITY, UI, MUSIC, COUNT };

/// Number of category buses (excludes the `COUNT` sentinel).
constexpr int kNumAudioBuses = static_cast<int>(AudioBus::COUNT);

/// Indices into the hardcoded MIDI-input device list.
/// Pass to `openPortMidiIn(MidiInInterfaces)` to open by index, or use
/// @ref kMidiInInterfaceNames to open by substring match.
enum MidiInInterfaces {
    MIDI_IN_UMC,
    MIDI_IN_FOCUSRITE,
    MIDI_IN_MPK,
    MIDI_IN_OP1,
    NUM_MIDI_IN_INTERFACES
};

/// Indices into the hardcoded MIDI-output device list.
enum MidiOutInterfaces {
    MIDI_OUT_UMC,
    MIDI_OUT_FOCUSRITE,
    MIDI_OUT_MPK,
    MIDI_OUT_OP1,
    NUM_MIDI_OUT_INTERFACES
};

/// Casts a @ref MidiInInterfaces value to its array index.
constexpr std::size_t midiInInterfaceIndex(MidiInInterfaces midiInInterface) {
    return static_cast<std::size_t>(midiInInterface);
}

/// Casts a @ref MidiOutInterfaces value to its array index.
constexpr std::size_t midiOutInterfaceIndex(MidiOutInterfaces midiOutInterface) {
    return static_cast<std::size_t>(midiOutInterface);
}

/// Discriminant for whether a MIDI device handle is input or output.
enum MidiDeviceType { MIDI_DEVICE_TYPE_IN, MIDI_DEVICE_TYPE_OUT };

/// Named MIDI channel aliases (0-indexed: `kMidiChannel1` = 0).
/// `kMidiChannelAll` = 16 is a convention used by the engine to mean
/// "broadcast to all channels".
enum MidiChannels {
    kMidiChannel1 = 0,
    kMidiChannel2 = 1,
    kMidiChannel3 = 2,
    kMidiChannel4 = 3,
    kMidiChannel5 = 4,
    kMidiChannel6 = 5,
    kMidiChannel7 = 6,
    kMidiChannel8 = 7,
    kMidiChannel9 = 8,
    kMidiChannel10 = 9,
    kMidiChannel11 = 10,
    kMidiChannel12 = 11,
    kMidiChannel13 = 12,
    kMidiChannel14 = 13,
    kMidiChannel15 = 14,
    kMidiChannel16 = 15,
    kMidiChannelAll = 16

};

/// @name Hardcoded MIDI device port name substrings (used for substring-match port opening)
/// @{
const char *const kMidiInInterfaceName_UMC = "UMC1820 MIDI In";
const char *const kMidiInInterfaceName_FOCUSRITE = "Focusrite USB MIDI";
const char *const kMidiInInterfaceName_MPK = "MPKmini2";
const char *const kMidiInInterfaceName_OP1 = "OP-1 Midi Device";

const char *const kMidiOutInterfaceName_UMC = "UMC1820 MIDI Out";
const char *const kMidiOutInterfaceName_FOCUSRITE = "Focusrite USB MIDI";
const char *const kMidiOutInterfaceName_MPK = "MPKmini2";
const char *const kMidiOutInterfaceName_OP1 = "OP-1 Midi Device";
/// @}

/// Maps @ref MidiInInterfaces index to its device name substring.
inline const std::array<const char *, NUM_MIDI_IN_INTERFACES> kMidiInInterfaceNames = {
    kMidiInInterfaceName_UMC,
    kMidiInInterfaceName_FOCUSRITE,
    kMidiInInterfaceName_MPK,
    kMidiInInterfaceName_OP1
};

/// Maps @ref MidiOutInterfaces index to its device name substring.
inline const std::array<const char *, NUM_MIDI_OUT_INTERFACES> kMidiOutInterfaceNames = {
    kMidiOutInterfaceName_UMC,
    kMidiOutInterfaceName_FOCUSRITE,
    kMidiOutInterfaceName_MPK,
    kMidiOutInterfaceName_OP1
};

/// High-nibble mask for the status byte (message type bits).
const unsigned char kMidiMessageBits_STATUS = 0xF0;
/// Low-nibble mask for the status byte (channel bits).
const unsigned char kMidiMessageBits_CHANNEL = 0x0F;

/// Strips the message-type bits from a combined status byte, leaving only the channel.
constexpr MidiChannel normalizeMidiChannel(MidiChannel channel) {
    return static_cast<MidiChannel>(channel & kMidiMessageBits_CHANNEL);
}

/// Strips the channel bits from a combined status byte, leaving only the message type.
constexpr MidiStatus normalizeMidiStatus(MidiStatus status) {
    return static_cast<MidiStatus>(status & kMidiMessageBits_STATUS);
}

/// Combines a message-type status nibble and a channel nibble into a single status byte.
constexpr MidiStatus buildMidiStatus(MidiStatus status, MidiChannel channel) {
    return static_cast<MidiStatus>(normalizeMidiStatus(status) | normalizeMidiChannel(channel));
}

/// Total number of MIDI channels per device (standard MIDI: 16).
constexpr MidiChannel kNumMidiChannels = 16;

/// @name MIDI message-type status bytes (high nibble of the status byte)
/// @{
constexpr MidiStatus kMidiStatus_NOTE_OFF = 0x80;
constexpr MidiStatus kMidiStatus_NOTE_ON = 0x90;
constexpr MidiStatus kMidiStatus_POLYPHONIC_KEY_PRESSURE = 0xA0;
constexpr MidiStatus kMidiStatus_CONTROL_CHANGE = 0xB0;
constexpr MidiStatus kMidiStatus_PROGRAM_CHANGE = 0xC0;
constexpr MidiStatus kMidiStatus_CHANNEL_PRESSURE = 0xD0;
constexpr MidiStatus kMidiStatus_PITCH_BEND = 0xE0;
/// @}

/// @name MIDI system real-time status bytes
/// The whole byte is the status: a system message carries no channel nibble,
/// so `normalizeMidiStatus` folds every one of these to kMidiStatus_SYSTEM.
/// @{
constexpr MidiStatus kMidiStatus_SYSTEM = 0xF0;
constexpr MidiStatus kMidiStatus_TIMING_CLOCK = 0xF8;
constexpr MidiStatus kMidiStatus_START = 0xFA;
constexpr MidiStatus kMidiStatus_CONTINUE = 0xFB;
constexpr MidiStatus kMidiStatus_STOP = 0xFC;
/// @}

/// True for a system message (0xF0..0xFF): the status byte is read whole.
constexpr bool isMidiSystemStatus(MidiStatus status) {
    return normalizeMidiStatus(status) == kMidiStatus_SYSTEM;
}

/// MIDI beat clock: TIMING_CLOCK pulses per quarter note (the MIDI standard).
constexpr int kMidiClockPulsesPerQuarterNote = 24;
/// The tempo range `MidiClock` accepts; a bpm outside it is refused.
constexpr double kMidiClockMinBpm = 20.0;
constexpr double kMidiClockMaxBpm = 999.0;
/// Seconds between TIMING_CLOCK pulses at @p bpm.
constexpr double midiClockPulseSeconds(double bpm) {
    return 60.0 / (bpm * kMidiClockPulsesPerQuarterNote);
}

/// MIDI note numbers for the 88-key piano range (A0=21 … C8=108).
/// Values follow the General MIDI standard (middle C = C4 = 60).
enum IRMidiNote {
    NOTE_A0 = 21,
    NOTE_A0_SHARP = 22,
    NOTE_B0 = 23,
    NOTE_C1 = 24,
    NOTE_C1_SHARP = 25,
    NOTE_D1 = 26,
    NOTE_D1_SHARP = 27,
    NOTE_E1 = 28,
    NOTE_F1 = 29,
    NOTE_F1_SHARP = 30,
    NOTE_G1 = 31,
    NOTE_G1_SHARP = 32,
    NOTE_A1 = 33,
    NOTE_A1_SHARP = 34,
    NOTE_B1 = 35,
    NOTE_C2 = 36,
    NOTE_C2_SHARP = 37,
    NOTE_D2 = 38,
    NOTE_D2_SHARP = 39,
    NOTE_E2 = 40,
    NOTE_F2 = 41,
    NOTE_F2_SHARP = 42,
    NOTE_G2 = 43,
    NOTE_G2_SHARP = 44,
    NOTE_A2 = 45,
    NOTE_A2_SHARP = 46,
    NOTE_B2 = 47,
    NOTE_C3 = 48,
    NOTE_C3_SHARP = 49,
    NOTE_D3 = 50,
    NOTE_D3_SHARP = 51,
    NOTE_E3 = 52,
    NOTE_F3 = 53,
    NOTE_F3_SHARP = 54,
    NOTE_G3 = 55,
    NOTE_G3_SHARP = 56,
    NOTE_A3 = 57,
    NOTE_A3_SHARP = 58,
    NOTE_B3 = 59,
    NOTE_C4 = 60,
    NOTE_C4_SHARP = 61,
    NOTE_D4 = 62,
    NOTE_D4_SHARP = 63,
    NOTE_E4 = 64,
    NOTE_F4 = 65,
    NOTE_F4_SHARP = 66,
    NOTE_G4 = 67,
    NOTE_G4_SHARP = 68,
    NOTE_A4 = 69,
    NOTE_A4_SHARP = 70,
    NOTE_B4 = 71,
    NOTE_C5 = 72,
    NOTE_C5_SHARP = 73,
    NOTE_D5 = 74,
    NOTE_D5_SHARP = 75,
    NOTE_E5 = 76,
    NOTE_F5 = 77,
    NOTE_F5_SHARP = 78,
    NOTE_G5 = 79,
    NOTE_G5_SHARP = 80,
    NOTE_A5 = 81,
    NOTE_A5_SHARP = 82,
    NOTE_B5 = 83,
    NOTE_C6 = 84,
    NOTE_C6_SHARP = 85,
    NOTE_D6 = 86,
    NOTE_D6_SHARP = 87,
    NOTE_E6 = 88,
    NOTE_F6 = 89,
    NOTE_F6_SHARP = 90,
    NOTE_G6 = 91,
    NOTE_G6_SHARP = 92,
    NOTE_A6 = 93,
    NOTE_A6_SHARP = 94,
    NOTE_B6 = 95,
    NOTE_C7 = 96,
    NOTE_C7_SHARP = 97,
    NOTE_D7 = 98,
    NOTE_D7_SHARP = 99,
    NOTE_E7 = 100,
    NOTE_F7 = 101,
    NOTE_F7_SHARP = 102,
    NOTE_G7 = 103,
    NOTE_G7_SHARP = 104,
    NOTE_A7 = 105,
    NOTE_A7_SHARP = 106,
    NOTE_B7 = 107,
    NOTE_C8 = 108
};

/// MIDI CC 120 — silences all sounding notes immediately (no release).
constexpr unsigned char kMidiCC_ALL_SOUND_OFF = 120;
/// MIDI CC 123 — releases all held notes (allows natural release/decay).
constexpr unsigned char kMidiCC_ALL_NOTES_OFF = 123;

} // namespace IRAudio

#endif /* IR_AUDIO_TYPES_H */
