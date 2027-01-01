// The input latency probe pairs a frame loop record (last poll, RENDER's
// cursor sample) with the render device's report of that frame's end. A
// scripted clock stands in for steady_clock so the tests can name every time
// and count every read.

#include <gtest/gtest.h>

#include <irreden/render/input_latency.hpp>
#include <irreden/render/render_device.hpp>

#include <cstdint>
#include <optional>
#include <vector>

#include "../common/null_render_device.hpp"

namespace {

using IRRender::FrameCompletion;
using IRRender::FrameCompletionQueue;
using IRRender::FrameEndEvent;
using IRRender::InputLatencyAccumulator;

struct ScriptedClock {
    std::vector<double> times_;
    std::size_t reads_ = 0;

    double operator()() {
        const double t = reads_ < times_.size() ? times_[reads_] : 0.0;
        ++reads_;
        return t;
    }
};

auto read(ScriptedClock &clock) {
    return [&clock]() { return clock(); };
}

FrameCompletion
completion(std::uint64_t frameId, double submit, double end, double observed, bool valid = true) {
    FrameCompletion c;
    c.frameId_ = frameId;
    c.submitSeconds_ = submit;
    c.endSeconds_ = end;
    c.observedSeconds_ = observed;
    c.valid_ = valid;
    return c;
}

TEST(InputLatencyAccumulator, DisabledTakesNoTimestampAndRecordsNothing) {
    InputLatencyAccumulator latency;
    latency.reset(false, 16);
    ScriptedClock clock{{1.0, 2.0}};
    latency.recordPoll(read(clock));
    latency.beginFrame(3, read(clock));
    latency.recordRender(1, read(clock));
    latency.addCompletion(completion(1, 1.0, 1.1, 1.1));
    EXPECT_EQ(clock.reads_, 0u);
    EXPECT_TRUE(latency.frames().empty());
    EXPECT_EQ(
        latency.takeSummary(FrameEndEvent::GPU_COMPLETE).endEvent_,
        FrameEndEvent::NOT_MEASURED
    );
}

TEST(InputLatencyAccumulator, PairsTheEndWithItsFrame) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{0.995, 1.000, 1.004}};
    latency.beginFrame(0, read(clock));
    latency.recordPoll(read(clock));
    latency.recordRender(7, read(clock), IRProfile::FrameStartPacingSample{true, 1.25f, 0.5f});
    FrameCompletion end = completion(7, 1.010, 1.020, 1.0201);
    end.mappingErrorSeconds_ = 0.000002;
    end.beginSeconds_ = 1.0085;
    latency.addCompletion(end);

    ASSERT_EQ(latency.frames().size(), 1u);
    const auto &frame = latency.frames()[0];
    EXPECT_TRUE(frame.ended_);
    EXPECT_EQ(frame.gpuBeginSeconds_, end.beginSeconds_);
    EXPECT_NEAR(frame.inputToEndMs_, 20.0f, 1e-3f);
    EXPECT_NEAR(frame.cursorToEndMs_, 16.0f, 1e-3f);
    EXPECT_NEAR(frame.submitToEndMs_, 10.0f, 1e-3f);
    EXPECT_NEAR(frame.startToSubmitMs_, 15.0f, 1e-3f);
    ASSERT_TRUE(frame.pacing_);
    EXPECT_TRUE(frame.pacing_->active_);
    EXPECT_EQ(frame.pacing_->delayMs_, 1.25f);
    EXPECT_EQ(frame.pacing_->inputHoldMs_, 0.5f);
    EXPECT_DOUBLE_EQ(frame.cpuStartSeconds_, 0.995);
    EXPECT_DOUBLE_EQ(frame.gpuEndSeconds_, end.endSeconds_);
    EXPECT_DOUBLE_EQ(frame.mappingErrorSeconds_, end.mappingErrorSeconds_);
    EXPECT_NEAR(frame.endObservedLagMs_, 0.1f, 1e-3f);
    EXPECT_EQ(frame.framesInFlight_, 0u);

    const auto summary = latency.takeSummary(FrameEndEvent::GPU_COMPLETE);
    EXPECT_EQ(summary.endEvent_, FrameEndEvent::GPU_COMPLETE);
    EXPECT_EQ(summary.frames_.size(), 1u);
    EXPECT_NEAR(summary.clockMappingErrorMs_, 0.002, 1e-9);
}

TEST(InputLatencyAccumulator, PositionalInitializersLeaveTheBeginTimeEmpty) {
    const FrameCompletion end{7, 1.010, 1.020, 1.0201, 0.000002, true};
    EXPECT_TRUE(end.valid_);
    EXPECT_DOUBLE_EQ(end.mappingErrorSeconds_, 0.000002);
    EXPECT_FALSE(end.beginSeconds_);

    const IRProfile::InputLatencyFrame frame{0.0f, 0.0f, 0.0f, 0.0f, 1.0, 2.0, 0.000002};
    EXPECT_DOUBLE_EQ(frame.mappingErrorSeconds_, 0.000002);
    EXPECT_FALSE(frame.gpuBeginSeconds_);
}

TEST(InputLatencyAccumulator, AFrameWithNoPollOfItsOwnKeepsTheEarlierPoll) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{1.000, 1.002, 1.019}};
    latency.recordPoll(read(clock));
    latency.recordRender(1, read(clock));
    latency.addCompletion(completion(1, 1.005, 1.010, 1.010));
    latency.recordRender(2, read(clock));
    latency.addCompletion(completion(2, 1.022, 1.030, 1.030));

    ASSERT_EQ(latency.frames().size(), 2u);
    EXPECT_NEAR(latency.frames()[1].inputToEndMs_, 30.0f, 1e-3f);
    EXPECT_NEAR(latency.frames()[1].cursorToEndMs_, 11.0f, 1e-3f);
}

TEST(InputLatencyAccumulator, AFrameBeforeAnyPollHasNoReading) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{1.000}};
    latency.recordRender(1, read(clock));
    latency.addCompletion(completion(1, 1.001, 1.002, 1.002));
    ASSERT_EQ(latency.frames().size(), 1u);
    EXPECT_FALSE(latency.frames()[0].ended_);
}

TEST(InputLatencyAccumulator, EndsArrivingFramesLaterLandOnTheirOwnFrames) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{0.0, 1.000, 1.001, 0.0, 1.010, 1.011, 0.0, 1.020, 1.021}};
    for (std::uint64_t id = 1; id <= 3; ++id) {
        latency.beginFrame(static_cast<std::uint32_t>(id - 1), read(clock));
        latency.recordPoll(read(clock));
        latency.recordRender(id, read(clock));
    }
    latency.addCompletion(completion(1, 1.002, 1.030, 1.030));
    latency.addCompletion(completion(2, 1.012, 1.040, 1.040));

    ASSERT_EQ(latency.frames().size(), 3u);
    EXPECT_NEAR(latency.frames()[0].inputToEndMs_, 30.0f, 1e-3f);
    EXPECT_NEAR(latency.frames()[1].inputToEndMs_, 30.0f, 1e-3f);
    EXPECT_FALSE(latency.frames()[2].ended_);
    EXPECT_EQ(latency.frames()[2].framesInFlight_, 2u);
}

TEST(InputLatencyAccumulator, EachDrawableWaitLandsOnTheFrameThatAcquired) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{0.0, 1.000, 1.001, 0.0, 1.010, 1.011, 0.0, 1.020, 1.021}};
    const std::optional<double> waits[] = {0.004, std::nullopt, 0.0005};
    for (std::uint64_t id = 1; id <= 3; ++id) {
        latency.beginFrame(0, read(clock));
        latency.recordPoll(read(clock));
        latency.recordRender(id, read(clock));
        latency.recordDrawableWait(waits[id - 1]);
    }

    ASSERT_EQ(latency.frames().size(), 3u);
    EXPECT_TRUE(latency.frames()[0].drawableWaited_);
    EXPECT_NEAR(latency.frames()[0].drawableWaitMs_, 4.0f, 1e-4f);
    EXPECT_FALSE(latency.frames()[1].drawableWaited_);
    EXPECT_EQ(latency.frames()[1].drawableWaitMs_, 0.0f);
    EXPECT_TRUE(latency.frames()[2].drawableWaited_);
    EXPECT_NEAR(latency.frames()[2].drawableWaitMs_, 0.5f, 1e-4f);
}

TEST(InputLatencyAccumulator, ADrawableWaitWithNoOpenFrameOrWhenDisabledIsDropped) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    latency.recordDrawableWait(0.002);
    EXPECT_TRUE(latency.frames().empty());

    latency.reset(false, 16);
    ScriptedClock clock{{1.0}};
    latency.recordRender(1, read(clock));
    latency.recordDrawableWait(0.002);
    EXPECT_TRUE(latency.frames().empty());
}

TEST(InputLatencyAccumulator, EachOverlapRecordLandsOnTheFrameThatPresentedIt) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{0.0, 1.000, 1.001, 0.0, 1.010, 1.011, 0.0, 1.020, 1.021}};
    IRProfile::FrameOverlapRecord shortLead;
    shortLead.start_ = IRProfile::FrameOverlapStart::SHORT_LEAD;
    shortLead.cpuSampleMs_ = 0.5f;
    shortLead.startCore_ = 7;
    IRProfile::FrameOverlapRecord longLead;
    longLead.start_ = IRProfile::FrameOverlapStart::LONG_LEAD;
    longLead.cpuSampleMs_ = 2.0f;
    longLead.startCore_ = 1;
    const std::optional<IRProfile::FrameOverlapRecord> records[] =
        {shortLead, std::nullopt, longLead};
    for (std::uint64_t id = 1; id <= 3; ++id) {
        latency.beginFrame(0, read(clock));
        latency.recordPoll(read(clock));
        latency.recordRender(id, read(clock));
        latency.recordFrameOverlap(records[id - 1]);
    }

    ASSERT_EQ(latency.frames().size(), 3u);
    ASSERT_TRUE(latency.frames()[0].overlap_.has_value());
    EXPECT_EQ(latency.frames()[0].overlap_->start_, IRProfile::FrameOverlapStart::SHORT_LEAD);
    EXPECT_EQ(latency.frames()[0].overlap_->cpuSampleMs_, 0.5f);
    EXPECT_EQ(latency.frames()[0].overlap_->startCore_, 7);
    EXPECT_FALSE(latency.frames()[1].overlap_.has_value());
    ASSERT_TRUE(latency.frames()[2].overlap_.has_value());
    EXPECT_EQ(latency.frames()[2].overlap_->start_, IRProfile::FrameOverlapStart::LONG_LEAD);
    EXPECT_EQ(latency.frames()[2].overlap_->startCore_, 1);
}

TEST(InputLatencyAccumulator, AnOverlapRecordWithNoOpenFrameOrWhenDisabledIsDropped) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    latency.recordFrameOverlap(IRProfile::FrameOverlapRecord{});
    EXPECT_TRUE(latency.frames().empty());

    latency.reset(false, 16);
    ScriptedClock clock{{1.0}};
    latency.recordRender(1, read(clock));
    latency.recordFrameOverlap(IRProfile::FrameOverlapRecord{});
    EXPECT_TRUE(latency.frames().empty());
}

TEST(InputLatencyAccumulator, ASkippedEndGivesUpTheOlderFrame) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{1.000, 1.001, 1.002}};
    latency.recordPoll(read(clock));
    latency.recordRender(1, read(clock));
    latency.recordRender(2, read(clock));
    latency.addCompletion(completion(2, 1.003, 1.010, 1.010));
    latency.addCompletion(completion(1, 1.003, 1.010, 1.010));

    EXPECT_FALSE(latency.frames()[0].ended_);
    EXPECT_TRUE(latency.frames()[1].ended_);
}

TEST(InputLatencyAccumulator, AnInvalidEndClosesTheFrameWithoutAReading) {
    InputLatencyAccumulator latency;
    latency.reset(true, 16);
    ScriptedClock clock{{1.000, 1.001}};
    latency.recordPoll(read(clock));
    latency.recordRender(1, read(clock));
    latency.addCompletion(completion(1, 1.002, 0.0, 1.003, false));
    latency.addCompletion(completion(1, 1.002, 1.004, 1.004));
    EXPECT_FALSE(latency.frames()[0].ended_);
}

TEST(InputLatencyFrameCompletionQueue, DisabledOrUnmeasuredReadsNoClock) {
    FrameCompletionQueue queue;
    ScriptedClock clock{{1.0}};
    queue.submitted(read(clock));
    queue.reset(true, FrameEndEvent::NOT_MEASURED);
    queue.submitted(read(clock));
    queue.reset(false, FrameEndEvent::GPU_COMPLETE);
    queue.submitted(read(clock));
    queue.finished(1.0, 1.0, 0.0, true);
    FrameCompletion out;
    EXPECT_FALSE(queue.poll(out));
    EXPECT_EQ(queue.inFlight(), 0u);
    EXPECT_EQ(clock.reads_, 0u);
}

TEST(InputLatencyFrameCompletionQueue, SubmissionsFinishInOrderUnderTheirFrameIds) {
    FrameCompletionQueue queue;
    queue.reset(true, FrameEndEvent::GPU_COMPLETE);
    EXPECT_EQ(queue.endEvent(), FrameEndEvent::GPU_COMPLETE);
    ScriptedClock clock{{1.0, 2.0}};
    queue.setFrameId(10);
    queue.submitted(read(clock));
    queue.setFrameId(11);
    queue.submitted(read(clock));
    EXPECT_EQ(queue.inFlight(), 2u);
    EXPECT_EQ(queue.submittedCount(), 2u);

    queue.finished(1.5, 1.6, 0.001, true);
    EXPECT_EQ(queue.inFlight(), 1u);
    FrameCompletion out;
    ASSERT_TRUE(queue.poll(out));
    EXPECT_EQ(out.frameId_, 10u);
    EXPECT_DOUBLE_EQ(out.submitSeconds_, 1.0);
    EXPECT_DOUBLE_EQ(out.endSeconds_, 1.5);
    EXPECT_DOUBLE_EQ(out.observedSeconds_, 1.6);
    EXPECT_DOUBLE_EQ(out.mappingErrorSeconds_, 0.001);
    EXPECT_FALSE(out.beginSeconds_);
    EXPECT_TRUE(out.valid_);
    EXPECT_FALSE(queue.poll(out));

    queue.finished(2.5, 2.5, 0.0, false, 2.25);
    ASSERT_TRUE(queue.poll(out));
    EXPECT_EQ(out.beginSeconds_, 2.25);
    EXPECT_EQ(out.frameId_, 11u);
    EXPECT_FALSE(out.valid_);
    EXPECT_EQ(queue.inFlight(), 0u);
    EXPECT_EQ(queue.submittedCount(), 2u);
    queue.reset(true, FrameEndEvent::GPU_COMPLETE);
    EXPECT_EQ(queue.submittedCount(), 0u);
}

TEST(InputLatencyFrameCompletionQueue, AFinishWithNothingInFlightIsIgnored) {
    FrameCompletionQueue queue;
    queue.reset(true, FrameEndEvent::GPU_COMPLETE);
    queue.finished(1.0, 1.0, 0.0, true);
    FrameCompletion out;
    EXPECT_FALSE(queue.poll(out));
}

// Times frame ends the way the Metal device does: a blocking present that
// stamps the submission, then reports the GPU end.
class BlockingPresentDevice final : public IRTest::NullRenderDevice {
  public:
    void setGpuFrameTimingEnabled(bool enabled) override {
        m_frameCompletions.reset(enabled, FrameEndEvent::GPU_COMPLETE);
    }
    void present() override {
        m_frameCompletions.submitted([this]() { return now_; });
        m_frameCompletions.finished(now_ + gpuMs_ / 1000.0, now_ + gpuMs_ / 1000.0, 0.0, true);
    }
    double now_ = 0.0;
    double gpuMs_ = 0.0;
};

TEST(InputLatencyRenderDevice, ADeviceThatAcquiresNoDrawableReportsNoWait) {
    IRTest::NullRenderDevice device;
    device.beginFrame();
    EXPECT_FALSE(device.drawableWaitSeconds().has_value());
}

TEST(InputLatencyRenderDevice, ADeviceThatTimesNoFrameEndReportsNotMeasured) {
    IRTest::NullRenderDevice device;
    device.setGpuFrameTimingEnabled(true);
    device.setPresentingFrame(1);
    device.present();
    EXPECT_EQ(device.frameEndEvent(), FrameEndEvent::NOT_MEASURED);
    EXPECT_EQ(device.framesInFlight(), 0u);
    FrameCompletion out;
    EXPECT_FALSE(device.pollFrameCompletion(out));
}

TEST(InputLatencyRenderDevice, ABlockingPresentLeavesNoFrameInFlight) {
    BlockingPresentDevice device;
    device.setGpuFrameTimingEnabled(true);
    InputLatencyAccumulator latency;
    latency.reset(device.frameEndEvent() != FrameEndEvent::NOT_MEASURED, 16);
    ScriptedClock clock{{0.999, 1.000, 1.002, 1.019, 1.020, 1.021}};
    for (std::uint64_t id = 1; id <= 2; ++id) {
        latency.beginFrame(device.framesInFlight(), read(clock));
        latency.recordPoll(read(clock));
        latency.recordRender(id, read(clock));
        device.setPresentingFrame(id);
        device.now_ = 1.005 + 0.020 * static_cast<double>(id - 1);
        device.gpuMs_ = 4.0;
        device.present();
        FrameCompletion completion;
        while (device.pollFrameCompletion(completion)) {
            latency.addCompletion(completion);
        }
    }
    ASSERT_EQ(latency.frames().size(), 2u);
    for (const auto &frame : latency.frames()) {
        EXPECT_TRUE(frame.ended_);
        EXPECT_EQ(frame.framesInFlight_, 0u);
        EXPECT_NEAR(frame.submitToEndMs_, 4.0f, 1e-3f);
    }
    EXPECT_NEAR(latency.frames()[0].inputToEndMs_, 9.0f, 1e-3f);
    EXPECT_NEAR(latency.frames()[1].inputToEndMs_, 9.0f, 1e-3f);
}

} // namespace
