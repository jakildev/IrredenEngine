#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"

#include <irreden/audio/audio_playback.hpp>
#include <irreden/audio/sound_position_clock.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

// Regression for the AudioPlayback graceful-degradation contract.
// On headless CI (no audio device, ma_engine_init fails) every play* call must
// return kInvalidSoundHandle and every setter must be a no-op — never a crash.
// On a dev machine the same no-crash invariant holds for bad file paths and
// kInvalidSoundHandle-valued handles.
//
// The transport suite plays a generated tone on the silent output (miniaudio's
// null backend), which runs the mixer in real time with no hardware. Its
// tolerances are sized for a loaded CI runner, not a quiet desktop.

namespace {

using namespace IRAudio;

TEST(AudioPlaybackDeadlineTest, HeldOpenLeavesEveryOperationSilent) {
    using namespace std::chrono_literals;
    auto held = std::make_shared<std::atomic<bool>>(true);
    auto entered = std::make_shared<std::atomic<bool>>(false);
    const auto start = std::chrono::steady_clock::now();
    {
        AudioPlayback player(PlaybackOutput::SILENT, {100ms, [held, entered] {
                                                          *entered = true;
                                                          held->wait(true);
                                                      }});
        EXPECT_TRUE(*entered);
        EXPECT_FALSE(player.isInitialized());
        EXPECT_EQ(player.playSound("", AudioBus::UI), kInvalidSoundHandle);
        EXPECT_EQ(player.playMusic(""), kInvalidSoundHandle);
        EXPECT_EQ(player.playSoundAt("", AudioBus::UI, {}), kInvalidSoundHandle);
        EXPECT_EQ(player.prepareMusic(""), kInvalidSoundHandle);
        player.start(1);
        player.pause(1);
        player.seek(1, 1.0);
        player.setPlaybackRate(1, 2.0f);
        EXPECT_FALSE(player.playbackRate(1));
        EXPECT_FALSE(player.position(1));
        EXPECT_FALSE(player.duration(1));
        EXPECT_FALSE(player.isPlaying(1));
        player.stop(1);
        player.setSoundVolume(1, 0.5f);
        player.fadeIn(1, 10);
        player.fadeOut(1, 10);
        player.setBusVolume(AudioBus::UI, 0.5f);
        player.setMasterVolume(0.5f);
        player.setListenerPosition({});
        player.tickPlayback();
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, 500ms);
    *held = false;
    held->notify_all();
}

class AudioPlaybackTest : public ::testing::Test {
  protected:
    AudioPlayback playback;
};

TEST_F(AudioPlaybackTest, IsInitializedDoesNotCrash) {
    EXPECT_NO_FATAL_FAILURE(playback.isInitialized());
}

TEST_F(AudioPlaybackTest, PlaySoundBadPathReturnsInvalidHandle) {
    // Whether the device is present or absent, a nonexistent path must
    // produce kInvalidSoundHandle, never UB or a crash.
    const SoundHandle h = playback.playSound("/irreden_test_audio_nonexistent.wav", AudioBus::UI);
    EXPECT_EQ(h, kInvalidSoundHandle);
}

TEST_F(AudioPlaybackTest, PlayMusicBadPathReturnsInvalidHandle) {
    const SoundHandle h = playback.playMusic("/irreden_test_audio_nonexistent.ogg");
    EXPECT_EQ(h, kInvalidSoundHandle);
}

TEST_F(AudioPlaybackTest, PlaySoundAtBadPathReturnsInvalidHandle) {
    const SoundHandle h = playback.playSoundAt(
        "/irreden_test_audio_nonexistent.wav",
        AudioBus::CREATURE,
        IRMath::vec3{0.f, 0.f, 0.f}
    );
    EXPECT_EQ(h, kInvalidSoundHandle);
}

TEST_F(AudioPlaybackTest, PrepareMusicBadPathReturnsInvalidHandle) {
    EXPECT_EQ(playback.prepareMusic("/irreden_test_audio_nonexistent.ogg"), kInvalidSoundHandle);
}

TEST_F(AudioPlaybackTest, InvalidHandleOpsDoNotCrash) {
    EXPECT_NO_FATAL_FAILURE(playback.stop(kInvalidSoundHandle));
    EXPECT_NO_FATAL_FAILURE(playback.setSoundVolume(kInvalidSoundHandle, 0.5f));
    EXPECT_NO_FATAL_FAILURE(playback.fadeIn(kInvalidSoundHandle, 100u));
    EXPECT_NO_FATAL_FAILURE(playback.fadeOut(kInvalidSoundHandle, 100u));
}

TEST_F(AudioPlaybackTest, InvalidHandleTransportDegrades) {
    EXPECT_NO_FATAL_FAILURE(playback.start(kInvalidSoundHandle));
    EXPECT_NO_FATAL_FAILURE(playback.pause(kInvalidSoundHandle));
    EXPECT_NO_FATAL_FAILURE(playback.seek(kInvalidSoundHandle, 1.0));
    EXPECT_NO_FATAL_FAILURE(playback.setPlaybackRate(kInvalidSoundHandle, 2.0f));
    EXPECT_EQ(playback.playbackRate(kInvalidSoundHandle), std::nullopt);
    EXPECT_EQ(playback.position(kInvalidSoundHandle), std::nullopt);
    EXPECT_EQ(playback.duration(kInvalidSoundHandle), std::nullopt);
    EXPECT_FALSE(playback.isPlaying(kInvalidSoundHandle));
}

TEST_F(AudioPlaybackTest, GlobalSettersDoNotCrash) {
    // No-ops when uninitialized; well-behaved when initialized.
    EXPECT_NO_FATAL_FAILURE(playback.setBusVolume(AudioBus::MUSIC, 0.5f));
    EXPECT_NO_FATAL_FAILURE(playback.setBusVolume(AudioBus::UI, 0.0f));
    EXPECT_NO_FATAL_FAILURE(playback.setMasterVolume(0.75f));
    EXPECT_NO_FATAL_FAILURE(playback.setListenerPosition(IRMath::vec3{0.f, 0.f, 0.f}));
}

TEST_F(AudioPlaybackTest, TickPlaybackDoesNotCrash) {
    for (int i = 0; i < 10; ++i) {
        EXPECT_NO_FATAL_FAILURE(playback.tickPlayback());
    }
}

using Clock = std::chrono::steady_clock;

constexpr int kToneSampleRate = 48000;
// Two hundred 1 ms sleeps can span over three seconds on the Windows timer tick.
constexpr double kToneSeconds = 5.0;

void writeLittleEndian(std::ofstream &out, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.put(static_cast<char>((value >> (8 * i)) & 0xFFu));
    }
}

// A mono 16-bit PCM `.wav` of a square tone, @p seconds long, at @p path.
void writeToneWav(const std::filesystem::path &path, double seconds) {
    const auto frames = static_cast<std::uint32_t>(seconds * kToneSampleRate);
    const std::uint32_t dataBytes = frames * 2u;
    std::ofstream out(path, std::ios::binary);
    out.write("RIFF", 4);
    writeLittleEndian(out, 36u + dataBytes, 4);
    out.write("WAVEfmt ", 8);
    writeLittleEndian(out, 16u, 4);
    writeLittleEndian(out, 1u, 2);
    writeLittleEndian(out, 1u, 2);
    writeLittleEndian(out, static_cast<std::uint32_t>(kToneSampleRate), 4);
    writeLittleEndian(out, static_cast<std::uint32_t>(kToneSampleRate) * 2u, 4);
    writeLittleEndian(out, 2u, 2);
    writeLittleEndian(out, 16u, 2);
    out.write("data", 4);
    writeLittleEndian(out, dataBytes, 4);
    constexpr std::uint32_t kHalfPeriodFrames = kToneSampleRate / 880;
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        const bool high = (frame / kHalfPeriodFrames) % 2u == 0u;
        writeLittleEndian(out, high ? 0x1000u : 0xF000u, 2);
    }
}

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

void sleepMs(int milliseconds) {
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

class AudioPlaybackTransportTest : public ::testing::Test {
  protected:
    // Every test streams its own fixture: a path shared between processes is
    // truncated or unlinked under a concurrent reader.
    void SetUp() override {
        writeToneWav(m_tone_path, kToneSeconds);
    }

    SoundHandle prepareTone(bool loop = false) {
        return playback.prepareMusic(m_tone_path.string(), 1.0f, loop);
    }

    double positionOf(SoundHandle handle) {
        const std::optional<double> seconds = playback.position(handle);
        EXPECT_TRUE(seconds.has_value());
        return seconds.value_or(-1.0);
    }

    IRTest::ScopedTempDir m_tempDir{"audio-transport"};
    const std::filesystem::path m_tone_path = m_tempDir / "tone.wav";
    AudioPlayback playback{PlaybackOutput::SILENT};
};

// The clock under a cursor that does not move, on timestamps the test picks.
class SoundPositionClockTest : public ::testing::Test {
  protected:
    static constexpr double kPeriodSeconds = 0.010;
    static constexpr std::uint64_t kCursor = 48000;

    static Clock::time_point at(int milliseconds) {
        return Clock::time_point{} + std::chrono::milliseconds(milliseconds);
    }

    // Milliseconds of timeline past the cursor.
    double pastCursorMs(int milliseconds) {
        return (clock.advance(kCursor, std::nullopt, at(milliseconds)) - 1.0) * 1000.0;
    }

    void SetUp() override {
        clock.seek(kCursor, at(0));
    }

    IRAudio::detail::SoundPositionClock clock{static_cast<double>(kToneSampleRate), kPeriodSeconds};
};

TEST_F(SoundPositionClockTest, SpeedingUpKeepsElapsedOutputAtTheOldRate) {
    EXPECT_NEAR(pastCursorMs(5), 5.0, 1e-6);
    clock.setRate(8.0f, at(5));
    EXPECT_NEAR(pastCursorMs(5), 5.0, 1e-6);
    EXPECT_NEAR(pastCursorMs(6), 13.0, 1e-6);
    EXPECT_NEAR(pastCursorMs(10), 45.0, 1e-6);
    EXPECT_NEAR(pastCursorMs(50), 45.0, 1e-6);
}

TEST_F(SoundPositionClockTest, SlowingDownKeepsMoving) {
    clock.setRate(8.0f, at(0));
    EXPECT_NEAR(pastCursorMs(5), 40.0, 1e-6);
    clock.setRate(0.5f, at(5));
    EXPECT_NEAR(pastCursorMs(5), 40.0, 1e-6);
    EXPECT_NEAR(pastCursorMs(6), 40.5, 1e-6);
    EXPECT_NEAR(pastCursorMs(10), 42.5, 1e-6);
    EXPECT_NEAR(pastCursorMs(50), 42.5, 1e-6);
}

TEST_F(SoundPositionClockTest, RepeatedChangesShareOnePeriod) {
    clock.setRate(2.0f, at(2));
    clock.setRate(4.0f, at(4));
    EXPECT_NEAR(pastCursorMs(5), 2.0 + 4.0 + 4.0, 1e-6);
    clock.setRate(1.0f, at(20));
    EXPECT_NEAR(pastCursorMs(30), 2.0 + 4.0 + 24.0, 1e-6);
}

TEST_F(SoundPositionClockTest, CursorStepRunsWhollyAtTheNewRate) {
    clock.setRate(2.0f, at(5));
    EXPECT_NEAR(pastCursorMs(9), 13.0, 1e-6);
    const std::uint64_t stepped = kCursor + 960;
    EXPECT_NEAR(clock.advance(stepped, std::nullopt, at(10)), 1.020, 1e-9);
    EXPECT_NEAR(clock.advance(stepped, std::nullopt, at(13)), 1.026, 1e-9);
}

TEST_F(AudioPlaybackTransportTest, SilentOutputRunsTheMixer) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(200);
    EXPECT_GT(positionOf(handle), 0.05);
}

TEST_F(AudioPlaybackTransportTest, PreparedSoundHoldsAtZero) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    EXPECT_EQ(positionOf(handle), 0.0);
    EXPECT_FALSE(playback.isPlaying(handle));
    const std::optional<double> length = playback.duration(handle);
    ASSERT_TRUE(length.has_value());
    EXPECT_NEAR(*length, kToneSeconds, 0.001);
    sleepMs(200);
    playback.tickPlayback();
    EXPECT_EQ(positionOf(handle), 0.0);
    EXPECT_FALSE(playback.isPlaying(handle));
}

TEST_F(AudioPlaybackTransportTest, PositionFollowsRealTime) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    const Clock::time_point started = Clock::now();
    playback.start(handle);
    sleepMs(300);
    const double elapsed = secondsSince(started);
    EXPECT_NEAR(positionOf(handle), elapsed, 0.1);
    EXPECT_TRUE(playback.isPlaying(handle));
}

TEST_F(AudioPlaybackTransportTest, PositionIsContinuous) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(50);
    double previous = positionOf(handle);
    int lower = 0;
    int higher = 0;
    for (int i = 0; i < 200; ++i) {
        sleepMs(1);
        const double current = positionOf(handle);
        lower += current < previous ? 1 : 0;
        higher += current > previous ? 1 : 0;
        previous = current;
    }
    EXPECT_EQ(lower, 0);
    EXPECT_GE(higher, 150);
}

TEST_F(AudioPlaybackTransportTest, PositionIsIndependentOfTheReader) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(100);
    const double before = positionOf(handle);
    sleepMs(500);
    EXPECT_NEAR(positionOf(handle) - before, 0.5, 0.1);
}

TEST_F(AudioPlaybackTransportTest, PauseHoldsAndResumes) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(300);
    playback.pause(handle);
    const double paused = positionOf(handle);
    EXPECT_GT(paused, 0.0);
    EXPECT_FALSE(playback.isPlaying(handle));
    sleepMs(150);
    playback.tickPlayback();
    EXPECT_EQ(positionOf(handle), paused);
    EXPECT_FALSE(playback.isPlaying(handle));

    playback.start(handle);
    EXPECT_TRUE(playback.isPlaying(handle));
    const double resumed = positionOf(handle);
    EXPECT_GE(resumed, paused);
    EXPECT_LE(resumed, paused + 0.05);
    sleepMs(100);
    EXPECT_GT(positionOf(handle), paused + 0.03);
}

TEST_F(AudioPlaybackTransportTest, SeekIsReadBackAndFollowed) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(100);
    playback.pause(handle);
    playback.seek(handle, 1.0);
    EXPECT_NEAR(positionOf(handle), 1.0, 0.001);

    playback.start(handle);
    sleepMs(50);
    playback.seek(handle, 0.5);
    sleepMs(100);
    const double followed = positionOf(handle);
    EXPECT_GE(followed, 0.5);
    EXPECT_LE(followed, 0.75);

    playback.pause(handle);
    playback.seek(handle, 10.0);
    EXPECT_NEAR(positionOf(handle), kToneSeconds, 0.001);
    playback.seek(handle, -1.0);
    EXPECT_EQ(positionOf(handle), 0.0);
}

TEST_F(AudioPlaybackTransportTest, NonFiniteSeekIsRefused) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.seek(handle, 1.0);
    for (const double seconds :
         {std::numeric_limits<double>::quiet_NaN(),
          std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity()}) {
        playback.seek(handle, seconds);
        EXPECT_NEAR(positionOf(handle), 1.0, 0.001) << seconds;
        EXPECT_FALSE(playback.isPlaying(handle));
    }
    EXPECT_NO_FATAL_FAILURE(
        playback.seek(kInvalidSoundHandle, std::numeric_limits<double>::quiet_NaN())
    );
}

TEST_F(AudioPlaybackTransportTest, FinishedSoundIsReaped) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.seek(handle, kToneSeconds - 0.05);
    playback.start(handle);
    sleepMs(300);
    playback.tickPlayback();
    EXPECT_EQ(playback.position(handle), std::nullopt);
    EXPECT_EQ(playback.duration(handle), std::nullopt);
    EXPECT_FALSE(playback.isPlaying(handle));
}

TEST_F(AudioPlaybackTransportTest, FadedOutLoopingSoundIsReaped) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone(true);
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.start(handle);
    sleepMs(100);
    playback.tickPlayback();
    EXPECT_TRUE(playback.isPlaying(handle));

    playback.fadeOut(handle, 500u);
    playback.tickPlayback();
    ASSERT_TRUE(playback.position(handle).has_value());

    const Clock::time_point faded = Clock::now();
    while (playback.position(handle).has_value() && secondsSince(faded) < 3.0) {
        sleepMs(10);
        playback.tickPlayback();
    }
    EXPECT_EQ(playback.position(handle), std::nullopt);
    EXPECT_EQ(playback.duration(handle), std::nullopt);
    EXPECT_FALSE(playback.isPlaying(handle));
}

TEST_F(AudioPlaybackTransportTest, HeldLoopingSoundsSurviveTheReaper) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle prepared = prepareTone(true);
    const SoundHandle paused = prepareTone(true);
    ASSERT_NE(prepared, kInvalidSoundHandle);
    ASSERT_NE(paused, kInvalidSoundHandle);
    playback.start(paused);
    sleepMs(100);
    playback.pause(paused);
    const double pausedAt = positionOf(paused);
    sleepMs(100);
    playback.tickPlayback();
    EXPECT_EQ(positionOf(prepared), 0.0);
    EXPECT_EQ(positionOf(paused), pausedAt);
}

TEST_F(AudioPlaybackTransportTest, PlaybackRateScalesThePositionClock) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    EXPECT_EQ(playback.playbackRate(handle), 1.0f);

    playback.setPlaybackRate(handle, 2.0f);
    EXPECT_EQ(playback.playbackRate(handle), 2.0f);
    EXPECT_EQ(positionOf(handle), 0.0);
    const Clock::time_point started = Clock::now();
    playback.start(handle);
    sleepMs(300);
    const double atDouble = positionOf(handle);
    EXPECT_NEAR(atDouble, 2.0 * secondsSince(started), 0.2);

    playback.setPlaybackRate(handle, 0.5f);
    const Clock::time_point slowed = Clock::now();
    const double atSwitch = positionOf(handle);
    EXPECT_GE(atSwitch, atDouble);
    sleepMs(300);
    EXPECT_NEAR(positionOf(handle) - atSwitch, 0.5 * secondsSince(slowed), 0.1);
}

TEST_F(AudioPlaybackTransportTest, PlaybackRateIsClampedAndNonFiniteRefused) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.setPlaybackRate(handle, 100.0f);
    EXPECT_EQ(playback.playbackRate(handle), kMaxSoundPlaybackRate);
    playback.setPlaybackRate(handle, 0.0f);
    EXPECT_EQ(playback.playbackRate(handle), kMinSoundPlaybackRate);
    playback.setPlaybackRate(handle, -3.0f);
    EXPECT_EQ(playback.playbackRate(handle), kMinSoundPlaybackRate);
    playback.setPlaybackRate(handle, 1.5f);
    for (const float rate :
         {std::numeric_limits<float>::quiet_NaN(),
          std::numeric_limits<float>::infinity(),
          -std::numeric_limits<float>::infinity()}) {
        playback.setPlaybackRate(handle, rate);
        EXPECT_EQ(playback.playbackRate(handle), 1.5f) << rate;
    }
}

TEST_F(AudioPlaybackTransportTest, StaleHandleTransportDegrades) {
    ASSERT_TRUE(playback.isInitialized());
    const SoundHandle handle = prepareTone();
    ASSERT_NE(handle, kInvalidSoundHandle);
    playback.stop(handle);
    EXPECT_NO_FATAL_FAILURE(playback.setPlaybackRate(handle, 2.0f));
    EXPECT_EQ(playback.playbackRate(handle), std::nullopt);
    EXPECT_NO_FATAL_FAILURE(playback.start(handle));
    EXPECT_NO_FATAL_FAILURE(playback.pause(handle));
    EXPECT_NO_FATAL_FAILURE(playback.seek(handle, 0.5));
    EXPECT_EQ(playback.position(handle), std::nullopt);
    EXPECT_EQ(playback.duration(handle), std::nullopt);
    EXPECT_FALSE(playback.isPlaying(handle));
}

} // namespace
