#ifndef IR_AUDIO_H
#define IR_AUDIO_H

#include <irreden/audio/ir_audio_types.hpp>
#include <irreden/audio/audio_capture_source.hpp>
#include <irreden/audio/midi_input_frame_buffer.hpp>

#include <irreden/audio/components/component_midi_message.hpp>

#include <irreden/math/ir_math_types.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>
#include <string>

namespace IRAudio {

class AudioManager;
/// Global pointer to the active `AudioManager`; managed by the engine runtime.
/// Prefer @ref getAudioManager() for safe access.
extern AudioManager *g_audioManager;
/// Returns a reference to the active `AudioManager`. Asserts if not initialised.
AudioManager &getAudioManager();

/// RtAudio input callback type: `void(samples, frameCount, streamTime, overflow)`.
/// Invoked on the RtAudio thread — **do not** access ECS or Lua state from inside it.
using AudioInputCallback = std::function<void(const float *, int, double, bool)>;

/// Returns the active `IAudioCaptureSource` (used by `VideoManager` for recording).
IAudioCaptureSource &getAudioCaptureSource();

/// Returns the names of all MIDI input ports discovered at startup.
std::vector<std::string> midiInPorts();
/// Returns the names of all MIDI output ports discovered at startup.
std::vector<std::string> midiOutPorts();
/// Returns the logical handles of every currently-open MIDI input port,
/// in open order — lets a per-port consumer enumerate its active lanes.
std::vector<int> midiInOpenPorts();
/// Returns the logical handles of every currently-open MIDI output port.
std::vector<int> midiOutOpenPorts();
/// Returns every audio device the backend reported at startup, by name: the
/// names a capture config (`video_capture_audio_input_device_name`) matches.
std::vector<AudioDeviceSummary> audioDevices();
/// Opens the first MIDI input port whose name contains @p deviceName (substring match).
/// Returns a session-local logical handle on success, or -1 if no port matches.
int openPortMidiIn(const std::string &deviceName);
/// Opens the first MIDI output port whose name contains @p deviceName (substring match).
/// Returns a session-local logical handle on success, or -1 if no port matches.
int openPortMidiOut(const std::string &deviceName);
/// Sends a raw MIDI message to the default output port (the first one opened).
void sendMidiMessage(const std::vector<unsigned char> &message);
/// Sends a raw MIDI message to a specific open output port by the logical
/// handle returned by @ref openPortMidiOut. Falls back to a warning
/// if the port isn't open.
void sendMidiMessage(int portIndex, const std::vector<unsigned char> &message);
/// Ordered NOTE_ON, NOTE_OFF, and CONTROL_CHANGE messages accepted during the
/// current input frame. The reference is invalidated by the next MIDI input tick.
const std::vector<MidiInputEvent> &midiInputEventsThisFrame();

/// Outbound-MIDI observer callback: `void(message, portIndex)`. Fired for every
/// message passed to either @ref sendMidiMessage overload — including ones the
/// C++ ECS audio path emits (`CONTACT_MIDI_TRIGGER` / `MIDI_SEQUENCE_OUT` /
/// `PERIODIC_IDLE_MIDI_TRIGGER`, and the `C_MidiNote::onDestroy` NOTE_OFF) — so
/// a monitor sees ALL outbound traffic, not just what it sent itself. It fires
/// synchronously on the main thread (the UPDATE pipeline; unlike the driver-
/// thread inbound `AudioInputCallback`) and **unconditionally of whether a
/// hardware output port is open**, for the headless-monitor case. `portIndex`
/// is -1 for the default-port overload.
using OutboundMidiCallback =
    std::function<void(const IRComponents::C_MidiMessage &message, int portIndex)>;
/// Registers @p callback as the single outbound-MIDI observer
/// (last-registration-wins). Pass a null callback or call @ref
/// clearOutboundMidiObserver to remove it.
void setOutboundMidiObserver(OutboundMidiCallback callback);
/// Removes the outbound-MIDI observer if one is set.
void clearOutboundMidiObserver();

/// Starts MIDI beat clock on an open output port: START now, then TIMING_CLOCK
/// at @ref kMidiClockPulsesPerQuarterNote from an engine thread until
/// @ref stopMidiClock. One clock per process: on the port already running it
/// retunes; on another port it stops there first. Returns false (one warning,
/// nothing sent) for a port that is not open or a bpm outside
/// [@ref kMidiClockMinBpm, @ref kMidiClockMaxBpm]. START and STOP reach the
/// outbound observer and then the port, as @ref sendMidiMessage does; the
/// pulses reach the port alone (they leave on the clock thread).
bool startMidiClock(int portIndex, double bpm);
/// Retunes the running clock, re-timing the pending pulse from the last one
/// sent; false (unchanged) when stopped or out of range.
bool setMidiClockBpm(double bpm);
/// Ends the pulses, then sends STOP. No-op when no clock runs. `World::end()`
/// calls it after the shutdown NOTE_OFFs (the pulse count is logged there)
/// and `~AudioManager` again as the backstop, so a creation need not stop the
/// clock at shutdown.
void stopMidiClock();
bool isMidiClockRunning();
/// TIMING_CLOCK pulses sent since the clock last started.
std::uint64_t midiClockPulses();

/// Returns the CC value for @p ccMessage on @p channel received this frame
/// across all open input ports, or @ref kCCFalse if no CC message arrived.
/// `MidiIn::tick()` fills this buffer before the INPUT pipeline; no prefab
/// system is required.
CCData checkCCMessage(int channel, CCMessage ccMessage);
/// Per-port variant: CC value for @p ccMessage on @p channel received on the
/// input port @p portIndex this frame. Use to disambiguate same-channel CC
/// traffic across simultaneously-open ports.
CCData checkCCMessage(int portIndex, MidiChannel channel, CCMessage ccMessage);
/// Returns the note-on messages received on @p channel this frame across all
/// open input ports. The list is cleared on the next `MidiIn::tick()` — read
/// during INPUT/UPDATE only. No prefab system is required.
const std::vector<IRComponents::C_MidiMessage> &getMidiNotesOnThisFrame(int channel);
/// Returns the note-off messages received on @p channel this frame (all ports).
/// `MidiIn::tick()` fills the buffer before INPUT; no prefab system is required.
const std::vector<IRComponents::C_MidiMessage> &getMidiNotesOffThisFrame(int channel);
/// Per-port variants: note-on / note-off messages received on @p portIndex /
/// @p channel this frame.
const std::vector<IRComponents::C_MidiMessage> &
getMidiNotesOnThisFrame(int portIndex, MidiChannel channel);
const std::vector<IRComponents::C_MidiMessage> &
getMidiNotesOffThisFrame(int portIndex, MidiChannel channel);

/// @name Low-level MIDI message insertion (used by prefab systems)
/// @{
void insertNoteOffMessage(MidiChannel channel, const IRComponents::C_MidiMessage &message);
void insertNoteOnMessage(MidiChannel channel, const IRComponents::C_MidiMessage &message);
void insertCCMessage(MidiChannel channel, const IRComponents::C_MidiMessage &message);
/// Port-aware variants — fold into both the merged and the per-port views.
void insertNoteOffMessage(
    int portIndex, MidiChannel channel, const IRComponents::C_MidiMessage &message
);
void insertNoteOnMessage(
    int portIndex, MidiChannel channel, const IRComponents::C_MidiMessage &message
);
void insertCCMessage(
    int portIndex, MidiChannel channel, const IRComponents::C_MidiMessage &message
);
/// @}

/// Opens and starts an RtAudio input capture stream.
/// @p callback is invoked on the RtAudio thread — copy data out before returning.
/// Returns `false` if the device could not be opened and started within
/// @ref kAudioInputBackendDeadline.
bool startAudioInputCapture(
    const std::string &deviceName, int sampleRate, int channels, AudioInputCallback callback
);
void setInputMonitorEnabled(bool enabled);
[[nodiscard]] bool isInputMonitorEnabled();
/// Stops the active RtAudio input stream; @p callback is not invoked once this
/// returns. Waits on the backend for at most @ref kAudioInputBackendDeadline.
void stopAudioInputCapture();

/// Opens the capture input for level metering without a recording. Matches
/// @p deviceName exactly against @ref audioDevices, as recording does (empty:
/// the default input), with up to two channels. Idempotent: a running input
/// on the same device at this requested or delivered rate is reused — the
/// recorder's included, so arming and then recording opens the device once.
/// Arming another device closes the current input and opens the new one,
/// carrying the recorder's callback; refused while a take is recording. Never
/// opens an output stream: audible monitoring is @ref setInputMonitorEnabled.
/// Waits on the backend for at most @ref kAudioInputBackendDeadline.
AudioInputArmResult armAudioInput(const std::string &deviceName, int sampleRate);
/// Releases @ref armAudioInput's hold; the input closes unless the recorder
/// still holds it. Idempotent.
void disarmAudioInput();
/// The open input's latest @ref kAudioInputMeterWindow of per-channel levels
/// (armed or recording), or nullopt when no input is open.
std::optional<AudioInputLevels> audioInputLevels();

/// @name File playback (miniaudio) — load + play `.wav`/`.ogg` through category buses
/// Forwards to `AudioManager::getAudioPlayback()`. When no playback device came
/// up these are silent no-ops (`play*` / `prepareMusic` return @ref kInvalidSoundHandle).
/// @{
/// Plays @p path once (or looped) through @p bus, decoded into memory. For SFX.
SoundHandle
playSound(const std::string &path, AudioBus bus, float volume = 1.0f, bool loop = false);
/// Streams @p path through the `Music` bus; loops by default.
SoundHandle playMusic(const std::string &path, float volume = 1.0f, bool loop = true);
/// Positional one-shot spatialized at world @p position against the engine
/// listener (the spatial-audio seam).
SoundHandle playSoundAt(
    const std::string &path,
    AudioBus bus,
    const IRMath::vec3 &position,
    float volume = 1.0f,
    bool loop = false
);
/// Streams @p path through the `Music` bus like @ref playMusic, loaded and held
/// at position 0 without starting. @ref startSound begins playback.
SoundHandle prepareMusic(const std::string &path, float volume = 1.0f, bool loop = true);
/// Starts a prepared sound, or resumes a paused one, from its position.
void startSound(SoundHandle handle);
/// Stops output and holds the position; a paused sound is not reaped.
void pauseSound(SoundHandle handle);
/// Moves a playing or paused sound to @p seconds, clamped to `[0, duration]`;
/// a non-finite @p seconds is a no-op.
void seekSound(SoundHandle handle, double seconds);
/// Sets how fast a sound plays: 1.0 is as recorded, 0.5 half speed and an
/// octave down (pitch follows the rate). Clamped to
/// `[kMinSoundPlaybackRate, kMaxSoundPlaybackRate]`; a non-finite @p rate is a
/// no-op. `soundPosition` advances at the new rate.
void setSoundPlaybackRate(SoundHandle handle, float rate);
/// The sound's playback rate, or `nullopt` for a handle that is not live.
std::optional<float> soundPlaybackRate(SoundHandle handle);
/// Seconds on the sound's own timeline of the audio most recently handed to
/// the output device (output latency not included): continuous while playing,
/// constant while paused or prepared. A creation that follows a sound derives
/// its frame from this, not from a count of UPDATE ticks, which drop under a
/// long frame. `nullopt` for an unknown or reaped handle.
std::optional<double> soundPosition(SoundHandle handle);
/// Length of the sound in seconds; `nullopt` for an unknown handle or a source
/// that reports no length.
std::optional<double> soundDuration(SoundHandle handle);
/// True while the sound is producing output (false when prepared, paused,
/// finished, or unknown).
bool isSoundPlaying(SoundHandle handle);
/// Stops and reclaims a live sound now.
void stopSound(SoundHandle handle);
/// Sets a live sound's linear volume (1.0 = unity).
void setSoundVolume(SoundHandle handle, float volume);
/// Fades a sound up from silence to its current volume over @p milliseconds.
void fadeInSound(SoundHandle handle, unsigned int milliseconds);
/// Fades a sound to silence over @p milliseconds, then stops it.
void fadeOutSound(SoundHandle handle, unsigned int milliseconds);
/// Sets a category bus's linear volume (scales every sound on the bus).
void setBusVolume(AudioBus bus, float volume);
/// Sets the master mix volume.
void setMasterVolume(float volume);
/// Moves the single engine listener (the positional-audio seam).
void setListenerPosition(const IRMath::vec3 &position);
/// Reclaims finished one-shots and faded-out sounds. Called once per frame by the
/// engine runtime next to `MidiIn::tick()`; creations do not call this.
void tickAudioPlayback();
/// @}

} // namespace IRAudio

#endif /* IR_AUDIO_H */
