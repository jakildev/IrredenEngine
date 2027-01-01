#include <gtest/gtest.h>

#include <irreden/ir_video.hpp>
#include <irreden/video/video_manager.hpp>

#include "common/scoped_temp_dir.hpp"
#include "video_manager_test_access.hpp"

#include <chrono>
#include <future>
#include <string>
#include <thread>

namespace {

using namespace std::chrono_literals;
using IRVideo::RecordingState;

constexpr auto kTimeout = 5s;
constexpr char kFailure[] = "Injected encoder flush failure";

class FinalizePause {
  public:
    void park() {
        m_arrived.set_value();
        EXPECT_EQ(m_resume.get_future().wait_for(kTimeout), std::future_status::ready)
            << "main thread blocked during finalization";
    }

    bool reached() {
        return m_arrived.get_future().wait_for(kTimeout) == std::future_status::ready;
    }

    void resume() {
        if (!m_resumed) {
            m_resume.set_value();
            m_resumed = true;
        }
    }

  private:
    std::promise<void> m_arrived;
    std::promise<void> m_resume;
    bool m_resumed = false;
};

class RecorderErrorPublicationTest : public testing::Test {
  protected:
    void TearDown() override {
        m_beforeWrite.resume();
        m_afterStop.resume();
        m_manager.shutdown();
    }

    bool startTake() {
        IRVideo::VideoRecorderConfig config;
        config.output_file_path_ = (m_dir / "take.mp4").string();
        config.width_ = config.source_width_ = 64;
        config.height_ = config.source_height_ = 64;
        config.audio_mux_enabled_ = false;
        config.audio_wav_enabled_ = false;
        return m_manager.startRecording(config);
    }

    void finalizeFailedTake() {
        ASSERT_TRUE(startTake()) << m_manager.getLastError();
        IRVideo::VideoManagerTestAccess::armCapture(
            m_manager,
            [](void *context) {
                static_cast<FinalizePause *>(context)->park();
                return std::string(kFailure);
            },
            &m_beforeWrite,
            [this] { m_afterStop.park(); }
        );
        m_manager.toggleRecording();
        m_manager.render();
        ASSERT_TRUE(m_beforeWrite.reached());
    }

    bool finished() {
        const auto deadline = std::chrono::steady_clock::now() + kTimeout;
        while (m_manager.recordingState() == RecordingState::FINALIZING) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            std::this_thread::yield();
        }
        return true;
    }

    IRTest::ScopedTempDir m_dir{"recorder-error"};
    FinalizePause m_beforeWrite;
    FinalizePause m_afterStop;
    IRVideo::VideoManager m_manager;
};

TEST_F(RecorderErrorPublicationTest, FailedStartPublishesImmediately) {
    ASSERT_FALSE(m_manager.startRecording({}));
    EXPECT_TRUE(m_manager.getLastError().starts_with("Invalid video recorder config"));
#if IR_VIDEO_HAS_FFMPEG
    ASSERT_TRUE(startTake());
    EXPECT_TRUE(m_manager.getLastError().empty());
#endif
}

#if IR_VIDEO_HAS_FFMPEG
TEST_F(RecorderErrorPublicationTest, BorrowedErrorSurvivesAsyncStop) {
    ASSERT_NO_FATAL_FAILURE(finalizeFailedTake());
    EXPECT_EQ(m_manager.recordingState(), RecordingState::FINALIZING);
    const std::string &borrowed = IRVideo::getLastError();
    EXPECT_EQ(borrowed, "");

    m_beforeWrite.resume();
    ASSERT_TRUE(m_afterStop.reached());
    EXPECT_EQ(m_manager.recordingState(), RecordingState::FINALIZING);
    EXPECT_EQ(borrowed, "");
    EXPECT_EQ(m_manager.getLastError(), "");

    m_afterStop.resume();
    ASSERT_TRUE(finished());
    EXPECT_EQ(borrowed, "");
    EXPECT_EQ(IRVideo::getLastError(), kFailure);
    ASSERT_TRUE(startTake());
    EXPECT_TRUE(m_manager.getLastError().empty());
}

TEST_F(RecorderErrorPublicationTest, StartDuringFinalizeTailPublishesItsOwnResult) {
    ASSERT_NO_FATAL_FAILURE(finalizeFailedTake());
    m_beforeWrite.resume();
    ASSERT_TRUE(m_afterStop.reached());
    ASSERT_EQ(m_manager.recordingState(), RecordingState::FINALIZING);
    ASSERT_FALSE(m_manager.startRecording({}));
    EXPECT_TRUE(m_manager.getLastError().starts_with("Invalid video recorder config"));
    ASSERT_TRUE(startTake());
    EXPECT_TRUE(m_manager.getLastError().empty());
    m_afterStop.resume();
    ASSERT_TRUE(finished());
    EXPECT_TRUE(m_manager.getLastError().empty());
}

TEST_F(RecorderErrorPublicationTest, GoodStartDiscardsUnreadFinalizeError) {
    ASSERT_NO_FATAL_FAILURE(finalizeFailedTake());
    m_beforeWrite.resume();
    ASSERT_TRUE(m_afterStop.reached());
    m_afterStop.resume();
    ASSERT_TRUE(finished());
    ASSERT_TRUE(startTake());
    EXPECT_TRUE(m_manager.getLastError().empty());
}
#endif

} // namespace
