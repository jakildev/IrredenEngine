#ifndef AUDIO_PLAYBACK_H
#define AUDIO_PLAYBACK_H

#include <irreden/audio/ir_audio_types.hpp>

#include <irreden/math/ir_math_types.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace IRAudio {

namespace detail {
class AudioControl;
struct PlaybackStartup {
    std::chrono::milliseconds limit_ = kPlaybackStartupDeadline;
    std::function<void()> beforeOpen_;
};
} // namespace detail

/// The output an @ref AudioPlayback opens. `SILENT` runs the mixer in real
/// time on miniaudio's null backend — no hardware, no sound — so a headless
/// test can play a sound and read its position.
enum class PlaybackOutput { DEFAULT_DEVICE, SILENT };

/// File-based audio playback: load and play `.wav` one-shots and streamed
/// music, mixed through per-category buses with master + per-bus volume,
/// looping, and fades. A thin wrapper over miniaudio's high-level engine
/// (`ma_engine` / `ma_sound` / `ma_sound_group`).
///
/// pImpl: miniaudio is an implementation detail and never leaks into this
/// header — only `audio_playback.cpp` defines `MINIAUDIO_IMPLEMENTATION`.
///
/// Threading: miniaudio runs its own audio thread internally. The public API
/// is main-thread only. Finished one-shot sounds are reclaimed on the main
/// thread by @ref tickPlayback (called once per frame from the input drain),
/// never from miniaudio's audio callback.
///
/// @ref setListenerPosition and @ref playSoundAt share the one built-in
/// `ma_engine` listener.
class AudioPlayback {
  public:
    explicit AudioPlayback(PlaybackOutput output = PlaybackOutput::DEFAULT_DEVICE);
    AudioPlayback(PlaybackOutput output, detail::PlaybackStartup startup);
    ~AudioPlayback();

    // Owns the audio device + a miniaudio engine — non-copyable, non-movable.
    AudioPlayback(const AudioPlayback &) = delete;
    AudioPlayback &operator=(const AudioPlayback &) = delete;
    AudioPlayback(AudioPlayback &&) = delete;
    AudioPlayback &operator=(AudioPlayback &&) = delete;

    /// True once the playback device + engine came up. When false (no device,
    /// or init failed) every `play*` call is a no-op returning
    /// @ref kInvalidSoundHandle and the setters do nothing — playback is
    /// simply absent, never a crash.
    bool isInitialized() const;

    /// Loads @p path fully into memory (decode-on-load) and plays it once
    /// through @p bus. Use for short SFX. @p loop keeps it repeating until
    /// @ref stop or @ref fadeOut. Returns the handle, or
    /// @ref kInvalidSoundHandle on failure.
    SoundHandle
    playSound(const std::string &path, AudioBus bus, float volume = 1.0f, bool loop = false);
    /// Streams @p path from disk through the `Music` bus (no full decode).
    /// Defaults to looping — the typical background-music case.
    SoundHandle playMusic(const std::string &path, float volume = 1.0f, bool loop = true);

    /// Positional variant of @ref playSound: spatialized at world @p position
    /// against the engine listener using miniaudio's default pan and distance
    /// attenuation. Occlusion and biome depth are not applied.
    SoundHandle playSoundAt(
        const std::string &path,
        AudioBus bus,
        const IRMath::vec3 &position,
        float volume = 1.0f,
        bool loop = false
    );

    /// Streams @p path through the `Music` bus like @ref playMusic, but holds it
    /// at position 0 without starting it. @ref start begins playback.
    SoundHandle prepareMusic(const std::string &path, float volume = 1.0f, bool loop = true);

    /// @name Transport — valid on any live handle; no-ops / `nullopt` / `false`
    /// on an unknown, reaped, or invalid handle and when uninitialised.
    /// @{
    /// Starts a prepared sound, or resumes a paused one, from its position.
    void start(SoundHandle handle);
    /// Stops output and holds the position. A paused sound is not reaped.
    void pause(SoundHandle handle);
    /// Moves the position to @p seconds, clamped to `[0, duration]`. A
    /// non-finite @p seconds is refused: a no-op, state unchanged.
    void seek(SoundHandle handle, double seconds);
    /// Seconds on the sound's own timeline of the audio most recently handed to
    /// the output device; output latency is not included. While playing it is
    /// continuous: between mixer reads it advances on `steady_clock`, at most
    /// one device period past the mixer's cursor, and it never decreases except
    /// across a seek or a loop wrap. Paused or prepared it is constant, and the
    /// read after @ref seek returns the seek target.
    std::optional<double> position(SoundHandle handle);
    /// Length of the sound in seconds, or `nullopt` when the source does not
    /// report one.
    std::optional<double> duration(SoundHandle handle) const;
    /// Sets how fast the sound plays: 1.0 is as recorded, 2.0 twice as fast and
    /// an octave up (pitch follows the rate). Clamped to
    /// `[kMinSoundPlaybackRate, kMaxSoundPlaybackRate]`; a non-finite @p rate is
    /// refused. Applies to a playing, paused or prepared sound, and
    /// @ref position advances at the new rate.
    void setPlaybackRate(SoundHandle handle, float rate);
    /// The rate @ref setPlaybackRate left the sound at (1.0 until it is called).
    std::optional<float> playbackRate(SoundHandle handle) const;
    bool isPlaying(SoundHandle handle) const;
    /// @}

    /// Stops and reclaims a sound now. No-op on an unknown / already-reaped handle.
    void stop(SoundHandle handle);
    /// Sets a live sound's linear volume (1.0 = unity). No-op on unknown handle.
    void setSoundVolume(SoundHandle handle, float volume);
    /// Fades a sound from silence to its current volume over @p milliseconds.
    void fadeIn(SoundHandle handle, unsigned int milliseconds);
    /// Fades a sound to silence over @p milliseconds, then stops it (reaped on
    /// the next @ref tickPlayback). No-op on unknown handle.
    void fadeOut(SoundHandle handle, unsigned int milliseconds);

    /// Sets a category bus's linear volume — scales every sound on the bus.
    void setBusVolume(AudioBus bus, float volume);
    /// Sets the master linear volume — scales the whole mix.
    void setMasterVolume(float volume);

    /// Moves the single engine listener.
    void setListenerPosition(const IRMath::vec3 &position);

    /// Reclaims finished one-shots and faded-out sounds, looping ones included,
    /// on the main thread (a prepared or paused sound is kept). Called once per
    /// frame from the INPUT drain (next to `MidiIn::tick`); cheap when idle.
    void tickPlayback();

  private:
    struct Impl;
    std::unique_ptr<detail::AudioControl> m_control;
    std::shared_ptr<Impl> m_impl;
};

} // namespace IRAudio

#endif /* AUDIO_PLAYBACK_H */
