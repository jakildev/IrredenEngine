#include <gtest/gtest.h>

#include <irreden/render/frame_start_pacing.hpp>
#include <irreden/render/gpu_submission_fences.hpp>

namespace {

using IRRender::detail::FrameStartPacing;
using IRRender::detail::GpuSubmissionFences;
using IRRender::detail::kMetalFrameStartPacing;
using IRRender::detail::kOpenGLFrameStartPacing;

struct SimulatedFrame {
    double time_ = 1.0;
    double completionTime_ = 2.0;
    double sleepSeconds_ = 0.0;
    double maxSleepSeconds_ = 0.0;
    int sleeps_ = 0;
    int polls_ = 0;
    FrameStartPacing pacing_;
    GpuSubmissionFences<int> submissions_;

    explicit SimulatedFrame(IRRender::detail::FrameStartPacingParameters parameters = {})
        : pacing_(parameters) {
        submissions_.endSubmission(1);
    }

    double now() {
        time_ += 0.000001;
        return time_;
    }

    bool complete() {
        submissions_.pollCompleted([&](int) {
            ++polls_;
            return time_ >= completionTime_;
        });
        return submissions_.inFlight() == 0;
    }

    auto prepareCpu() {
        return pacing_.prepareCpuFrame(
            1.0,
            [this] { return now(); },
            [this](double seconds) {
                ++sleeps_;
                sleepSeconds_ += seconds;
                if (seconds > maxSleepSeconds_) {
                    maxSleepSeconds_ = seconds;
                }
                time_ += seconds;
            },
            [this] { return complete(); }
        );
    }

    double prepareInput() {
        return pacing_.prepareInput(1.0, [this] { return now(); }, [this] { return complete(); });
    }
};

TEST(FrameStartPacing, UnavailableTimingLeavesBothHooksIdle) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.001);
    frame.pacing_.recordGpuTime(0.0);
    EXPECT_FALSE(frame.prepareCpu());
    frame.prepareInput();
    EXPECT_EQ(frame.time_, 1.0);
    EXPECT_EQ(frame.polls_, 0);
}

TEST(FrameStartPacing, ShortCpuWorkStartsBeforeTheLaterInputDeadline) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.001);
    frame.pacing_.recordGpuTime(0.030);
    const auto delay = frame.prepareCpu();
    ASSERT_TRUE(delay);
    EXPECT_NEAR(*delay, 0.030 - 0.19 * 0.001, 0.000003);
    EXPECT_NEAR(frame.sleepSeconds_, *delay - 0.002, 0.0001);
    EXPECT_LE(frame.maxSleepSeconds_, 0.001);
    EXPECT_GT(frame.polls_, 0);
    frame.prepareInput();
    EXPECT_NEAR(frame.time_, 1.030 - 0.000020, 0.000003);
    EXPECT_EQ(frame.submissions_.inFlight(), 1u);
}

TEST(FrameStartPacing, OpenGLShortLeadLearnsEarlyCompletionButKeepsTheLateInputDeadline) {
    SimulatedFrame frame{kOpenGLFrameStartPacing};
    // Measured wall time includes a three-millisecond input hold. Only the two
    // milliseconds left are CPU construction, or this enters long-lead mode.
    frame.pacing_.recordCpuTime(0.005, 0.003);
    frame.pacing_.recordGpuTime(0.020);
    for (int miss = 0; miss < 15; ++miss) {
        frame.time_ = 1.0;
        frame.completionTime_ = 1.010;
        frame.submissions_.endSubmission(miss + 2);
        ASSERT_TRUE(frame.prepareCpu());
        EXPECT_EQ(frame.submissions_.inFlight(), 0u);
    }
    const double baseDelay = 0.020 - 0.002 * 0.19;
    frame.time_ = 1.0;
    frame.completionTime_ = 2.0;
    frame.submissions_.endSubmission(20);
    const auto atLimit = frame.prepareCpu();
    ASSERT_TRUE(atLimit);
    EXPECT_NEAR(*atLimit, baseDelay - 0.004, 0.000003);
    const double inputHold = frame.prepareInput();
    EXPECT_NEAR(inputHold, 0.020 - 0.000020 - *atLimit, 0.000005);
    EXPECT_NEAR(frame.time_, 1.020 - 0.000020, 0.000003);

    frame.time_ = 1.0;
    const auto afterHit = frame.prepareCpu();
    ASSERT_TRUE(afterHit);
    EXPECT_NEAR(*afterHit, *atLimit + 0.000020, 0.000003);
}

TEST(FrameStartPacing, LongCpuLeadReleasesInputAtFrameStart) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.005);
    frame.pacing_.recordGpuTime(0.030);
    const auto delay = frame.prepareCpu();
    ASSERT_TRUE(delay);
    EXPECT_NEAR(*delay, 0.030 - 0.55 * 0.005, 0.000003);
    const double start = frame.time_;
    frame.prepareInput();
    EXPECT_EQ(frame.time_, start);
}

TEST(FrameStartPacing, OpenGLLeadsALongCpuFrameByMoreThanMetal) {
    SimulatedFrame openGL{kOpenGLFrameStartPacing};
    SimulatedFrame metal{kMetalFrameStartPacing};
    for (SimulatedFrame *frame : {&openGL, &metal}) {
        frame->pacing_.recordCpuTime(0.00813);
        frame->pacing_.recordGpuTime(0.01567);
        frame->completionTime_ = 1.01567;
    }
    const auto openGLDelay = openGL.prepareCpu();
    const auto metalDelay = metal.prepareCpu();
    ASSERT_TRUE(openGLDelay);
    ASSERT_TRUE(metalDelay);
    EXPECT_NEAR(*openGLDelay, 0.01567 - 0.70 * 0.00813, 0.000003);
    EXPECT_NEAR(*metalDelay, 0.0111985, 0.000003);
    for (SimulatedFrame *frame : {&openGL, &metal}) {
        EXPECT_TRUE(frame->pacing_.latestStart().longLead_);
        EXPECT_EQ(frame->prepareInput(), 0.0);
    }
}

TEST(FrameStartPacing, BothDevicesKeepTheSameShortDeadlines) {
    for (const auto &parameters : {kOpenGLFrameStartPacing, kMetalFrameStartPacing}) {
        SimulatedFrame frame{parameters};
        frame.pacing_.recordCpuTime(0.001);
        frame.pacing_.recordGpuTime(0.030);
        const auto delay = frame.prepareCpu();
        ASSERT_TRUE(delay);
        EXPECT_FALSE(frame.pacing_.latestStart().longLead_);
        EXPECT_NEAR(*delay, 0.030 - 0.19 * 0.001, 0.000003);
        frame.prepareInput();
        EXPECT_NEAR(frame.time_, 1.030 - 0.000020, 0.000003);
    }
}

TEST(FrameStartPacing, CpuAtOrAboveTheGpuEstimateKeepsOneSubmissionWithoutEitherDelay) {
    for (const double cpuSeconds : {0.030, 0.050}) {
        SimulatedFrame frame;
        frame.pacing_.recordCpuTime(cpuSeconds);
        frame.pacing_.recordGpuTime(0.030);
        EXPECT_FALSE(frame.prepareCpu());
        frame.prepareInput();
        EXPECT_EQ(frame.time_, 1.0);
        EXPECT_EQ(frame.polls_, 0);
        EXPECT_EQ(frame.submissions_.inFlight(), 1u);
    }
}

TEST(FrameStartPacing, CpuBoundNeedsAGpuEstimateAndCpuAtOrAboveIt) {
    FrameStartPacing unavailable;
    EXPECT_FALSE(unavailable.cpuBound());
    unavailable.recordCpuTime(0.050);
    EXPECT_FALSE(unavailable.cpuBound());

    FrameStartPacing gpuBound;
    gpuBound.recordCpuTime(0.010);
    gpuBound.recordGpuTime(0.030);
    EXPECT_FALSE(gpuBound.cpuBound());

    for (const double cpuSeconds : {0.030, 0.050}) {
        FrameStartPacing cpuBound;
        cpuBound.recordGpuTime(0.030);
        cpuBound.recordCpuTime(cpuSeconds);
        EXPECT_TRUE(cpuBound.cpuBound());
    }
}

TEST(FrameStartPacing, CompletedTimestampReleasesTheSpinBeforeItsDeadline) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.001);
    frame.pacing_.recordGpuTime(0.030);
    frame.completionTime_ = 1.029;
    ASSERT_TRUE(frame.prepareCpu());
    EXPECT_NEAR(frame.time_, frame.completionTime_, 0.000003);
    EXPECT_EQ(frame.submissions_.completedSerial(), 1u);
    EXPECT_EQ(frame.submissions_.inFlight(), 0u);
}

TEST(FrameStartPacing, GpuSpikeDoesNotDelayTheNextFramePastCompletion) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.002);
    for (int sample = 0; sample < 10; ++sample) {
        frame.pacing_.recordGpuTime(0.018);
    }
    frame.pacing_.recordGpuTime(0.180);
    frame.completionTime_ = 1.018;

    const auto delay = frame.prepareCpu();

    ASSERT_TRUE(delay);
    EXPECT_LE(frame.time_, frame.completionTime_ + 0.001003);
    EXPECT_EQ(frame.submissions_.completedSerial(), 1u);
    EXPECT_EQ(frame.submissions_.inFlight(), 0u);
}

TEST(FrameStartPacing, TheSleepSliceSetsHowSoonAnEarlyCompletionEndsTheWait) {
    constexpr double kCompletedAt = 1.010;
    SimulatedFrame openGL{kOpenGLFrameStartPacing};
    SimulatedFrame metal{kMetalFrameStartPacing};
    for (SimulatedFrame *frame : {&openGL, &metal}) {
        frame->pacing_.recordCpuTime(0.001);
        frame->pacing_.recordGpuTime(0.030);
        frame->completionTime_ = kCompletedAt;
        ASSERT_TRUE(frame->prepareCpu());
        EXPECT_TRUE(frame->pacing_.latestStart().endedByCompletion_);
    }
    EXPECT_GT(openGL.sleeps_, 1);
    EXPECT_LE(openGL.maxSleepSeconds_, 0.001);
    EXPECT_LE(openGL.time_, kCompletedAt + 0.001003);

    EXPECT_EQ(metal.sleeps_, 1);
    EXPECT_NEAR(metal.sleepSeconds_, 0.030 - 0.19 * 0.001 - 0.002, 0.000003);
    EXPECT_NEAR(metal.time_, 1.0 + metal.sleepSeconds_, 0.000005);
}

TEST(FrameStartPacing, OnlyMetalNeedsTheLatestSampleToKeepLongLead) {
    SimulatedFrame openGL{kOpenGLFrameStartPacing};
    SimulatedFrame metal{kMetalFrameStartPacing};
    for (SimulatedFrame *frame : {&openGL, &metal}) {
        frame->pacing_.recordCpuTime(0.005);
        frame->pacing_.recordGpuTime(0.030);
        ASSERT_TRUE(frame->prepareCpu());
        EXPECT_TRUE(frame->pacing_.latestStart().longLead_);
        // The estimate stays at 4.51 ms, 15% of the GPU frame.
        frame->pacing_.recordCpuTime(0.0001);
        frame->time_ = 1.0;
        ASSERT_TRUE(frame->prepareCpu());
    }
    EXPECT_TRUE(openGL.pacing_.latestStart().longLead_);
    EXPECT_FALSE(metal.pacing_.latestStart().longLead_);
    EXPECT_NEAR(metal.pacing_.latestStart().leadSeconds_, 0.19 * 0.00451, 0.000001);

    // Both values are back over the entry ratio.
    metal.pacing_.recordCpuTime(0.005);
    metal.time_ = 1.0;
    ASSERT_TRUE(metal.prepareCpu());
    EXPECT_TRUE(metal.pacing_.latestStart().longLead_);
}

TEST(FrameStartPacing, APinnedLeadIgnoresTheEstimatesUntilItIsReleased) {
    SimulatedFrame frame{kMetalFrameStartPacing};
    frame.pacing_.recordCpuTime(0.001);
    frame.pacing_.recordGpuTime(0.030);
    frame.pacing_.pinLongLead(true);
    ASSERT_TRUE(frame.prepareCpu());
    EXPECT_TRUE(frame.pacing_.latestStart().longLead_);
    frame.pacing_.pinLongLead(std::nullopt);
    frame.time_ = 1.0;
    ASSERT_TRUE(frame.prepareCpu());
    EXPECT_FALSE(frame.pacing_.latestStart().longLead_);
}

TEST(FrameStartPacing, MissingDrawableAcrossFramesDoesNotSubmitOrWaitOnTheFence) {
    SimulatedFrame frame;
    frame.pacing_.recordCpuTime(0.001);
    frame.pacing_.recordGpuTime(0.030);
    // With no drawable supplied, the outstanding submission stays pending
    // throughout repeated CPU preparation and input polls.
    for (int noDrawable = 0; noDrawable < 4; ++noDrawable) {
        ASSERT_TRUE(frame.prepareCpu());
        frame.prepareInput();
        EXPECT_EQ(frame.submissions_.submissionSerial(), 2u);
        EXPECT_EQ(frame.submissions_.completedSerial(), 0u);
        EXPECT_EQ(frame.submissions_.inFlight(), 1u);
    }
    EXPECT_GT(frame.polls_, 0);
    int waits = 0;
    frame.submissions_.endSubmission(2);
    frame.submissions_.throttle(
        1,
        [](int) { return false; },
        [&](int fence) {
            EXPECT_EQ(fence, 1);
            ++waits;
        }
    );
    EXPECT_EQ(waits, 1);
    EXPECT_EQ(frame.submissions_.inFlight(), 1u);
}

} // namespace
