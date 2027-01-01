#include <gtest/gtest.h>

#include <irreden/render/frame_start_pacing.hpp>
#include <irreden/render/gpu_submission_fences.hpp>

#include <limits>
#include <vector>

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

TEST(FrameStartPacing, BothDevicesKeepTheSameLongDeadline) {
    for (const auto &parameters : {kOpenGLFrameStartPacing, kMetalFrameStartPacing}) {
        SimulatedFrame frame{parameters};
        frame.pacing_.recordCpuTime(0.00813);
        frame.pacing_.recordGpuTime(0.01567);
        frame.completionTime_ = 1.01567;
        const auto delay = frame.prepareCpu();
        ASSERT_TRUE(delay);
        EXPECT_TRUE(frame.pacing_.latestStart().longLead_);
        EXPECT_NEAR(*delay, 0.0111985, 0.000003);
        EXPECT_EQ(frame.prepareInput(), 0.0);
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

struct PacedRun {
    // Per paced start, how far it fell past the end of the GPU frame it
    // waited on; zero for a start that overlapped that frame.
    std::vector<double> lateSeconds_;
    std::vector<double> estimates_;
    int limitedSamples_ = 0;

    double worstLateSeconds() const {
        double worst = 0.0;
        for (const double late : lateSeconds_) {
            worst = IRMath::max(worst, late);
        }
        return worst;
    }
};

// Virtual time through the overlap loop: pace against the submitted frame, do
// the CPU work, join that frame, record its samples, submit the next one.
PacedRun runPacedFrames(
    IRRender::detail::FrameStartPacingParameters parameters,
    const std::vector<double> &gpuSecondsPerFrame,
    double cpuSeconds = 0.0005
) {
    FrameStartPacing pacing{parameters};
    PacedRun run;
    double time = 1.0;
    double submittedAt = time;
    for (const double gpuSeconds : gpuSecondsPerFrame) {
        const double completesAt = submittedAt + gpuSeconds;
        const auto delay = pacing.prepareCpuFrame(
            submittedAt,
            [&time] { return time += 0.000001; },
            [&time](double seconds) { time += seconds; },
            [&time, completesAt] { return time >= completesAt; }
        );
        if (delay) {
            run.lateSeconds_.push_back(IRMath::max(time - completesAt, 0.0));
        }
        time += cpuSeconds;
        pacing.recordCpuTime(cpuSeconds);
        time = IRMath::max(time, completesAt);
        run.limitedSamples_ += pacing.recordGpuTime(gpuSeconds) ? 1 : 0;
        run.estimates_.push_back(pacing.gpuEstimate());
        submittedAt = time;
    }
    return run;
}

std::vector<double> steadyFramesWithSpike(double steadySeconds, double spikeSeconds) {
    std::vector<double> frames(80, steadySeconds);
    frames[20] = spikeSeconds;
    return frames;
}

TEST(FrameStartPacing, OneLongGpuFrameDoesNotDelayLaterMetalStarts) {
    auto unlimited = kMetalFrameStartPacing;
    unlimited.gpuSampleLimitRatio_ = std::numeric_limits<double>::infinity();
    const auto frames = steadyFramesWithSpike(0.011, 0.200);

    const PacedRun limited = runPacedFrames(kMetalFrameStartPacing, frames);
    EXPECT_GT(limited.lateSeconds_.size(), 70u);
    EXPECT_LE(limited.worstLateSeconds(), 0.0001);
    EXPECT_EQ(limited.limitedSamples_, 1);

    EXPECT_GT(runPacedFrames(unlimited, frames).worstLateSeconds(), 0.010);
}

TEST(FrameStartPacing, AlternatingLongGpuFramesEachStayLimited) {
    std::vector<double> frames(80, 0.011);
    for (const int spike : {20, 22, 24, 26}) {
        frames[spike] = 0.200;
    }
    const PacedRun run = runPacedFrames(kMetalFrameStartPacing, frames);
    EXPECT_EQ(run.limitedSamples_, 4);
    EXPECT_LE(run.worstLateSeconds(), 0.0001);
}

TEST(FrameStartPacing, TheMetalGpuEstimateFollowsALoadStepWithinTwentyFiveSamples) {
    FrameStartPacing pacing{kMetalFrameStartPacing};
    for (int sample = 0; sample < 20; ++sample) {
        pacing.recordGpuTime(0.0001);
    }
    int samples = 0;
    while (pacing.gpuEstimate() < 0.9 * 0.011 && samples < 100) {
        // The first long sample is the only one the limit can act on.
        EXPECT_EQ(pacing.recordGpuTime(0.011), samples == 0);
        ++samples;
    }
    EXPECT_LE(samples, 25);
}

// A sequence of GPU samples whose estimate must be the plain running mean, bit
// for bit.
void expectPlainRunningMean(
    IRRender::detail::FrameStartPacingParameters parameters, const std::vector<double> &samples
) {
    FrameStartPacing pacing{parameters};
    double mean = samples.front();
    pacing.recordGpuTime(mean);
    for (std::size_t i = 1; i < samples.size(); ++i) {
        mean = 0.9 * mean + 0.1 * samples[i];
        EXPECT_FALSE(pacing.recordGpuTime(samples[i]));
        EXPECT_EQ(pacing.gpuEstimate(), mean) << "sample " << i;
    }
}

TEST(FrameStartPacing, TheSampleLimitLeavesEveryOtherEstimateUntouched) {
    std::vector<double> steady;
    for (int sample = 0; sample < 60; ++sample) {
        steady.push_back(0.011 + 0.0004 * (sample % 7) - 0.0003 * (sample % 3));
    }
    expectPlainRunningMean(kMetalFrameStartPacing, steady);
    // OpenGL sets no limit, so not even a spike is changed.
    expectPlainRunningMean(kOpenGLFrameStartPacing, steadyFramesWithSpike(0.011, 0.200));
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
