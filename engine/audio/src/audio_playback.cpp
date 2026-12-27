#include <irreden/audio/audio_playback.hpp>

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

// One live sound plus the main-thread state its position clock extrapolates
// from. Every field but `sound_` is touched only on the main thread; the audio
// thread is reached only through miniaudio's own cursor query.
struct LiveSound {
    // Heap-owned so the `ma_sound` address is stable while miniaudio's audio
    // thread references it.
    std::unique_ptr<ma_sound> sound_;
    // Rate of the sound's own timeline (its source's frames per second).
    double sampleRate_ = 0.0;
    // Prepared or paused: kept by the reaper while stopped.
    bool held_ = false;
    // Timeline seconds played per second of output.
    float playbackRate_ = 1.0f;
    // The cursor the clock last saw change, and when it first saw it.
    ma_uint64 lastCursor_ = 0;
    PlaybackClock::time_point cursorSeenAt_{};
    // The last position reported; the floor that keeps a playing read monotonic.
    double lastPosition_ = 0.0;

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
        return static_cast<double>(length) / sampleRate_;
    }

    ma_uint64 cursorFrames() const {
        ma_uint64 cursor = 0;
        ma_sound_get_cursor_in_pcm_frames(sound(), &cursor);
        return cursor;
    }

    // Re-anchors the clock on the cursor as it stands now.
    void anchor(ma_uint64 cursor, PlaybackClock::time_point now) {
        lastCursor_ = cursor;
        cursorSeenAt_ = now;
    }

    // The playing read. The cursor steps once per mixer read (one device
    // period of output, `playbackRate_` times that on the timeline); between
    // steps the clock runs on `steady_clock`, capped at @p periodSeconds of
    // output past the cursor so a stalled mixer cannot run it away.
    double playingPosition(double periodSeconds) {
        const PlaybackClock::time_point now = PlaybackClock::now();
        const ma_uint64 cursor = cursorFrames();
        if (cursor != lastCursor_) {
            if (cursor < lastCursor_) {
                // A loop wrap: the one backwards step without a seek.
                lastPosition_ = 0.0;
            }
            anchor(cursor, now);
        }
        const double sinceStep = std::chrono::duration<double>(now - cursorSeenAt_).count();
        double seconds = static_cast<double>(cursor) / sampleRate_ +
                         IRMath::min(sinceStep, periodSeconds) * playbackRate_;
        if (const std::optional<double> length = durationSeconds()) {
            seconds = IRMath::min(seconds, *length);
        }
        lastPosition_ = IRMath::max(seconds, lastPosition_);
        return lastPosition_;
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

        LiveSound live;
        live.sound_ = std::move(sound);
        live.sampleRate_ = sampleRate > 0
                               ? static_cast<double>(sampleRate)
                               : static_cast<double>(ma_engine_get_sample_rate(&engine_));
        live.held_ = !startNow;
        live.anchor(0, PlaybackClock::now());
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
};

AudioPlayback::AudioPlayback(PlaybackOutput output)
    : m_impl(std::make_unique<Impl>()) {
    ma_engine_config config = ma_engine_config_init();
    if (output == PlaybackOutput::SILENT) {
        if (!m_impl->initSilentContext()) {
            IRE_LOG_WARN("AudioPlayback: null backend failed to init; file playback disabled");
            return;
        }
        config.pContext = &m_impl->context_;
    }
    const ma_result result = ma_engine_init(&config, &m_impl->engine_);
    if (result != MA_SUCCESS) {
        m_impl->uninitContext();
        // No device / init failure is non-fatal: playback is simply absent.
        IRE_LOG_WARN(
            "AudioPlayback: ma_engine_init failed (error {}); file playback disabled",
            static_cast<int>(result)
        );
        return;
    }
    for (int i = 0; i < kNumAudioBuses; ++i) {
        if (ma_sound_group_init(
                &m_impl->engine_,
                0,
                nullptr,
                &m_impl->buses_[static_cast<std::size_t>(i)]
            ) != MA_SUCCESS) {
            IRE_LOG_WARN("AudioPlayback: failed to init bus group {}; file playback disabled", i);
            // Tear down groups already created + the engine, stay disabled.
            for (int j = 0; j < i; ++j) {
                ma_sound_group_uninit(&m_impl->buses_[static_cast<std::size_t>(j)]);
            }
            ma_engine_uninit(&m_impl->engine_);
            m_impl->uninitContext();
            return;
        }
    }
    const ma_uint32 processingFrames =
        ma_node_graph_get_processing_size_in_frames(ma_engine_get_node_graph(&m_impl->engine_));
    const ma_uint32 engineRate = ma_engine_get_sample_rate(&m_impl->engine_);
    if (processingFrames > 0 && engineRate > 0) {
        m_impl->devicePeriodSeconds_ =
            static_cast<double>(processingFrames) / static_cast<double>(engineRate);
    }
    m_impl->initialized_ = true;
    IRE_LOG_INFO("AudioPlayback: file playback engine up ({} buses)", kNumAudioBuses);
}

AudioPlayback::~AudioPlayback() {
    if (!m_impl->initialized_) {
        return;
    }
    // Stop + free every live sound BEFORE the groups and engine die — mirrors
    // the MIDI stop-callbacks-before-teardown discipline.
    for (auto &entry : m_impl->sounds_) {
        ma_sound_uninit(entry.second.sound());
    }
    m_impl->sounds_.clear();
    for (int i = 0; i < kNumAudioBuses; ++i) {
        ma_sound_group_uninit(&m_impl->buses_[static_cast<std::size_t>(i)]);
    }
    ma_engine_uninit(&m_impl->engine_);
    m_impl->uninitContext();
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
    live->anchor(live->cursorFrames(), PlaybackClock::now());
    ma_sound_start(live->sound());
}

void AudioPlayback::pause(SoundHandle handle) {
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return;
    }
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        live->playingPosition(m_impl->devicePeriodSeconds_);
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
    // Non-negative, so adding a half and truncating rounds to the nearest frame.
    const auto frame = static_cast<ma_uint64>(target * live->sampleRate_ + 0.5);
    if (ma_sound_seek_to_pcm_frame(live->sound(), frame) != MA_SUCCESS) {
        return;
    }
    // miniaudio applies the seek at the mixer's next read; until then its
    // cursor reports the target, so the clock anchors there now.
    live->anchor(frame, PlaybackClock::now());
    live->lastPosition_ = static_cast<double>(frame) / live->sampleRate_;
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
    // The time already run since the cursor last stepped was played at the
    // old rate: fold it into the floor before the clock changes scale.
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        live->playingPosition(m_impl->devicePeriodSeconds_);
    }
    live->playbackRate_ = IRMath::clamp(rate, kMinSoundPlaybackRate, kMaxSoundPlaybackRate);
    ma_sound_set_pitch(live->sound(), live->playbackRate_);
}

std::optional<float> AudioPlayback::playbackRate(SoundHandle handle) const {
    const LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return std::nullopt;
    }
    return live->playbackRate_;
}

std::optional<double> AudioPlayback::position(SoundHandle handle) {
    LiveSound *live = m_impl->find(handle);
    if (live == nullptr) {
        return std::nullopt;
    }
    if (ma_sound_is_playing(live->sound()) == MA_TRUE) {
        return live->playingPosition(m_impl->devicePeriodSeconds_);
    }
    if (live->held_) {
        return live->lastPosition_;
    }
    // Stopped by a fade or at its end, awaiting the reaper.
    return static_cast<double>(live->cursorFrames()) / live->sampleRate_;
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
