#include <irreden/audio/audio_control.hpp>
#include <irreden/audio/audio_playback.hpp>
#include <irreden/audio/sound_position_clock.hpp>

#include <irreden/ir_profile.hpp>

// miniaudio: this is the single translation unit that pulls in the
// implementation. Playback-only (no encoders); the high-level engine API
// brings the audio thread, decoding, mixing, sound groups (our buses),
// a listener + 3D spatialization, and fades.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#include <miniaudio.h>

#include <irreden/ir_math.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <unordered_map>

namespace IRAudio {

namespace {
/// True if @p bus is a real category (not the `COUNT` sentinel / out of range).
inline bool isValidBus(AudioBus bus) {
    const int index = static_cast<int>(bus);
    return index >= 0 && index < kNumAudioBuses;
}

using PlaybackClock = std::chrono::steady_clock;

// Used when the engine reports no processing size.
constexpr double kFallbackDevicePeriodSeconds = 0.010;

// One live sound plus its main-thread position clock. The audio thread is
// reached only through miniaudio's own cursor query.
struct LiveSound {
    // Heap-owned so the `ma_sound` address is stable while miniaudio's audio
    // thread references it.
    std::unique_ptr<ma_sound> sound_;
    detail::SoundPositionClock clock_;
    // Prepared or paused: kept by the reaper while stopped.
    bool held_ = false;

    ma_sound *sound() {
        return sound_.get();
    }
    const ma_sound *sound() const {
        return sound_.get();
    }

    std::optional<double> durationSeconds() const {
        ma_uint64 length = 0;
        if (ma_sound_get_length_in_pcm_frames(sound(), &length) != MA_SUCCESS || length == 0) {
            return std::nullopt;
        }
        return clock_.toSeconds(length);
    }

    ma_uint64 cursorFrames() const {
        ma_uint64 cursor = 0;
        ma_sound_get_cursor_in_pcm_frames(sound(), &cursor);
        return cursor;
    }

    double playingPosition(PlaybackClock::time_point now) {
        return clock_.advance(cursorFrames(), durationSeconds(), now);
    }
};
} // namespace

struct AudioPlayback::Impl {
    // Live only for PlaybackOutput::SILENT; the default device uses the
    // engine's own context.
    ma_context context_{};
    bool contextInitialized_ = false;
    ma_engine engine_{};
    bool initialized_ = false;
    double devicePeriodSeconds_ = kFallbackDevicePeriodSeconds;
    // One mixer group per category bus, parented under the engine endpoint.
    std::array<ma_sound_group, kNumAudioBuses> buses_{};
    std::unordered_map<SoundHandle, LiveSound> sounds_;
    // Monotonic; 0 is reserved for kInvalidSoundHandle.
    SoundHandle nextHandle_ = kInvalidSoundHandle + 1;

    ma_sound_group *busGroup(AudioBus bus) {
        return &buses_[static_cast<std::size_t>(static_cast<int>(bus))];
    }

    // Shared load path for every play* / prepare variant. `spatialPosition`
    // non-null enables spatialization at that world position;
    // null plays the sound non-positionally (UI / music). `startNow` false
    // holds the sound at position 0.
    SoundHandle load(
        const std::string &path,
        AudioBus bus,
        float volume,
        bool loop,
        bool stream,
        const IRMath::vec3 *spatialPosition,
        bool startNow
    ) {
        if (!initialized_) {
            return kInvalidSoundHandle;
        }
        if (!isValidBus(bus)) {
            IRE_LOG_WARN("AudioPlayback: invalid bus for '{}'", path);
            return kInvalidSoundHandle;
        }

        ma_uint32 flags = stream ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE;
        if (spatialPosition == nullptr) {
            flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
        }

        auto sound = std::make_unique<ma_sound>();
        const ma_result result = ma_sound_init_from_file(
            &engine_,
            path.c_str(),
            flags,
            busGroup(bus),
            nullptr,
            sound.get()
        );
        if (result != MA_SUCCESS) {
            IRE_LOG_WARN(
                "AudioPlayback: failed to load '{}' (miniaudio error {})",
                path,
                static_cast<int>(result)
            );
            return kInvalidSoundHandle;
        }

        ma_sound_set_volume(sound.get(), volume);
        ma_sound_set_looping(sound.get(), loop ? MA_TRUE : MA_FALSE);
        if (spatialPosition != nullptr) {
            ma_sound_set_position(
                sound.get(),
                spatialPosition->x,
                spatialPosition->y,
                spatialPosition->z
            );
        }
        ma_uint32 sampleRate = 0;
        ma_sound_get_data_format(sound.get(), nullptr, nullptr, &sampleRate, nullptr, 0);

        const auto timelineRate =
            static_cast<double>(sampleRate > 0 ? sampleRate : ma_engine_get_sample_rate(&engine_));
        LiveSound live{
            std::move(sound),
            detail::SoundPositionClock{timelineRate, devicePeriodSeconds_},
            !startNow
        };
        live.clock_.anchor(0, PlaybackClock::now());
        if (startNow) {
            ma_sound_start(live.sound());
        }

        const SoundHandle handle = nextHandle_++;
        sounds_.emplace(handle, std::move(live));
        return handle;
    }

    LiveSound *find(SoundHandle handle) {
        auto it = sounds_.find(handle);
        return it == sounds_.end() ? nullptr : &it->second;
    }
    const LiveSound *find(SoundHandle handle) const {
        auto it = sounds_.find(handle);
        return it == sounds_.end() ? nullptr : &it->second;
    }

    // Opens the silent output: a context restricted to miniaudio's null
    // backend, whose device thread runs the mixer in real time.
    bool initSilentContext() {
        const ma_backend nullBackend = ma_backend_null;
        const ma_context_config config = ma_context_config_init();
        if (ma_context_init(&nullBackend, 1, &config, &context_) != MA_SUCCESS) {
            return false;
        }
        contextInitialized_ = true;
        return true;
    }

    void uninitContext() {
        if (contextInitialized_) {
            ma_context_uninit(&context_);
            contextInitialized_ = false;
        }
    }
    std::string error_;
    void open(PlaybackOutput output);
    void close();
};

void AudioPlayback::Impl::open(PlaybackOutput output) {
    ma_engine_config config = ma_engine_config_init();
    if (output == PlaybackOutput::SILENT) {
        if (!initSilentContext()) {
            error_ = "null backend failed to init";
            return;
        }
        config.pContext = &context_;
    }
    const ma_result result = ma_engine_init(&config, &engine_);
    if (result != MA_SUCCESS) {
        uninitContext();
        error_ = "ma_engine_init failed (error " + std::to_string(result) + ")";
        return;
    }
    for (int i = 0; i < kNumAudioBuses; ++i) {
        if (ma_sound_group_init(&engine_, 0, nullptr, &buses_[static_cast<std::size_t>(i)]) !=
            MA_SUCCESS) {
            error_ = "failed to init bus group " + std::to_string(i);
            // Tear down groups already created + the engine, stay disabled.
            for (int j = 0; j < i; ++j) {
                ma_sound_group_uninit(&buses_[static_cast<std::size_t>(j)]);
            }
            ma_engine_uninit(&engine_);
            uninitContext();
            return;
        }
    }
    const ma_uint32 processingFrames =
        ma_node_graph_get_processing_size_in_frames(ma_engine_get_node_graph(&engine_));
    const ma_uint32 engineRate = ma_engine_get_sample_rate(&engine_);
    if (processingFrames > 0 && engineRate > 0) {
        devicePeriodSeconds_ =
            static_cast<double>(processingFrames) / static_cast<double>(engineRate);
    }
    initialized_ = true;
}

void AudioPlayback::Impl::close() {
    if (!initialized_) {
        return;
    }
    // Stop + free every live sound BEFORE the groups and engine die — mirrors
    // the MIDI stop-callbacks-before-teardown discipline.
    for (auto &entry : sounds_) {
        ma_sound_uninit(entry.second.sound());
    }
    sounds_.clear();
    for (int i = 0; i < kNumAudioBuses; ++i) {
        ma_sound_group_uninit(&buses_[static_cast<std::size_t>(i)]);
    }
    ma_engine_uninit(&engine_);
    uninitContext();
}

AudioPlayback::AudioPlayback(PlaybackOutput output)
    : AudioPlayback(output, {}) {}

AudioPlayback::AudioPlayback(PlaybackOutput output, detail::PlaybackStartup startup)
    : m_control(std::make_unique<detail::AudioControl>())
    , m_impl(std::make_shared<Impl>()) {
    const auto result = m_control->run(
        PlaybackClock::now() + startup.limit_,
        [impl = m_impl, output, beforeOpen = std::move(startup.beforeOpen_)](const auto &) {
            if (beforeOpen) {
                beforeOpen();
            }
            impl->open(output);
        },
        [impl = m_impl] { impl->close(); }
    );
    if (result != detail::AudioControl::Completion::DONE) {
        m_impl = std::make_shared<Impl>();
        IRE_LOG_WARN(
            "AudioPlayback: engine open timed out after {} ms; file playback disabled",
            startup.limit_.count()
        );
    } else if (!m_impl->initialized_) {
        IRE_LOG_WARN("AudioPlayback: {}; file playback disabled", m_impl->error_);
    } else {
        IRE_LOG_INFO("AudioPlayback: file playback engine up ({} buses)", kNumAudioBuses);
    }
}

AudioPlayback::~AudioPlayback() {
    if (m_impl->initialized_) {
        m_control->close(
            PlaybackClock::now() + kAudioInputBackendDeadline,
            [impl = std::move(m_impl)] { impl->close(); }
        );
    }
}

bool AudioPlayback::isInitialized() const {
    return m_impl->initialized_;
}

SoundHandle
AudioPlayback::playSound(const std::string &path, AudioBus bus, float volume, bool loop) {
    return m_impl->load(
        path,
        bus,
        volume,
        loop,
        /*stream=*/false,
        /*spatialPosition=*/nullptr,
        /*startNow=*/true
    );
}

SoundHandle AudioPlayback::playMusic(const std::string &path, float volume, bool loop) {
    return m_impl->load(
        path,
        AudioBus::MUSIC,
        volume,
        loop,
        /*stream=*/true,
        /*spatialPosition=*/nullptr,
        /*startNow=*/true
    );
}

SoundHandle AudioPlayback::prepareMusic(const std::string &path, float volume, bool loop) {
    return m_impl->load(
        path,
        AudioBus::MUSIC,
        volume,
        loop,
        /*stream=*/true,
        /*spatialPosition=*/nullptr,
        /*startNow=*/false
    );
}

SoundHandle AudioPlayback::playSoundAt(
    const std::string &path, AudioBus bus, const IRMath::vec3 &position, float volume, bool loop
) {
    return m_impl->load(path, bus, volume, loop, /*stream=*/false, &position, /*startNow=*/true);
}

void AudioPlayback::start(SoundHandle handle) {
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr || ma_sound_is_playing(live->sound()) == MA_TRUE) {
        return;
    }
    live->held_ = false;
    live->clock_.anchor(live->cursorFrames(), PlaybackClock::now());
    ma_sound_start(live->sound());
}

void AudioPlayback::pause(SoundHandle handle) {
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return;
    }
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        live->playingPosition(PlaybackClock::now());
        ma_sound_stop(live->sound());
    }
    live->held_ = true;
}

void AudioPlayback::seek(SoundHandle handle, double seconds) {
    // NaN passes both clamps, and a non-finite value cast to a frame index is
    // undefined.
    if (!IRMath::isFinite(seconds)) {
        return;
    }
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return;
    }
    double target = IRMath::max(seconds, 0.0);
    if (const std::optional<double> length = live->durationSeconds()) {
        target = IRMath::min(target, *length);
    }
    const ma_uint64 frame = live->clock_.toFrames(target);
    if (ma_sound_seek_to_pcm_frame(live->sound(), frame) != MA_SUCCESS) {
        return;
    }
    // miniaudio applies the seek at the mixer's next read; until then its
    // cursor reports the target, so the clock anchors there now.
    live->clock_.seek(frame, PlaybackClock::now());
}

void AudioPlayback::setPlaybackRate(SoundHandle handle, float rate) {
    // NaN passes the clamp, and miniaudio rejects a rate that is not positive.
    if (!IRMath::isFinite(rate)) {
        return;
    }
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return;
    }
    const PlaybackClock::time_point now = PlaybackClock::now();
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        live->playingPosition(now);
    }
    live->clock_.setRate(IRMath::clamp(rate, kMinSoundPlaybackRate, kMaxSoundPlaybackRate), now);
    ma_sound_set_pitch(live->sound(), live->clock_.rate());
}

std::optional<float> AudioPlayback::playbackRate(SoundHandle handle) const {
    const LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return std::nullopt;
    }
    return live->clock_.rate();
}

std::optional<double> AudioPlayback::position(SoundHandle handle) {
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return std::nullopt;
    }
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        return live->playingPosition(PlaybackClock::now());
    }
    if (live->held_) {
        return live->clock_.heldPosition();
    }
    // Stopped by a fade or at its end, awaiting the reaper.
    return live->clock_.toSeconds(live->cursorFrames());
}

std::optional<double> AudioPlayback::duration(SoundHandle handle) const {
    const LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return std::nullopt;
    }
    return live->durationSeconds();
}

bool AudioPlayback::isPlaying(SoundHandle handle) const {
    const LiveSound *live = m_impl->find(handle);
    return live != nullptr && ma_sound_is_playing(live->sound()) == MA_TRUE;
}

void AudioPlayback::stop(SoundHandle handle) {
    auto it = m_impl->sounds_.find(handle);
    if (it == m_impl->sounds_.end()) {
        return;
    }
    ma_sound_uninit(it->second.sound());
    m_impl->sounds_.erase(it);
}

void AudioPlayback::setSoundVolume(SoundHandle handle, float volume) {
    if (LiveSound *live = m_impl->find(handle)) {
        ma_sound_set_volume(live->sound(), volume);
    }
}

void AudioPlayback::fadeIn(SoundHandle handle, unsigned int milliseconds) {
    if (LiveSound *live = m_impl->find(handle)) {
        // Ramp from silence to the sound's current volume.
        ma_sound *sound = live->sound();
        ma_sound_set_fade_in_milliseconds(sound, 0.0f, ma_sound_get_volume(sound), milliseconds);
    }
}

void AudioPlayback::fadeOut(SoundHandle handle, unsigned int milliseconds) {
    if (LiveSound *live = m_impl->find(handle)) {
        // Fades to silence then stops; reaped on the next tickPlayback once it
        // is no longer playing. A held sound is released to the reaper too.
        live->held_ = false;
        ma_sound_stop_with_fade_in_milliseconds(live->sound(), milliseconds);
    }
}

void AudioPlayback::setBusVolume(AudioBus bus, float volume) {
    if (!m_impl->initialized_ || !isValidBus(bus)) {
        return;
    }
    ma_sound_group_set_volume(m_impl->busGroup(bus), volume);
}

void AudioPlayback::setMasterVolume(float volume) {
    if (m_impl->initialized_) {
        ma_engine_set_volume(&m_impl->engine_, volume);
    }
}

void AudioPlayback::setListenerPosition(const IRMath::vec3 &position) {
    if (m_impl->initialized_) {
        ma_engine_listener_set_position(&m_impl->engine_, 0, position.x, position.y, position.z);
    }
}

void AudioPlayback::tickPlayback() {
    if (!m_impl->initialized_ || m_impl->sounds_.empty()) {
        return;
    }
    // Reap finished one-shots (and faded-out sounds that have stopped). A
    // looping sound never auto-reaps — it lives until an explicit stop() — and
    // neither does a prepared or paused one.
    for (auto it = m_impl->sounds_.begin(); it != m_impl->sounds_.end();) {
        ma_sound *sound = it->second.sound();
        if (!it->second.held_ && ma_sound_is_looping(sound) == MA_FALSE &&
            ma_sound_is_playing(sound) == MA_FALSE) {
            ma_sound_uninit(sound);
            it = m_impl->sounds_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace IRAudio
