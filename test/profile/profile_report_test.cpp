#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/profile/profile_report.hpp>
#include <irreden/utility/file_utils.hpp>
#include <irreden/profile/scope_timer.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/run_profile.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

// The read stream is closed before the directory is removed because Windows
// refuses to delete a file that still has an open handle.
std::string writeAndRead(const IRProfile::ProfileReport &report) {
    const IRTest::ScopedTempDir directory("profile-report");
    const auto path = directory / "profile_report.txt";
    IRProfile::writeProfileReport(report, path.string().c_str());
    std::string text = IRUtility::readFile(path).value_or(std::string{});
    // The byte reader preserves Windows CRLF, while the assertions expect logical lines.
    std::erase(text, '\r');
    return text;
}

TEST(ProfileReportWorkload, WritesOneLineOnlyWhenTheWorkloadIsSet) {
    IRProfile::ProfileReport report;
    report.workload_ = "perf_grid mode=voxel_set spacing=1";
    const std::string text = writeAndRead(report);
    const std::string line = "Workload: perf_grid mode=voxel_set spacing=1\n";

    ASSERT_NE(text.find(line), std::string::npos) << text;
    EXPECT_EQ(text.find(line), text.rfind(line)) << text;
    EXPECT_EQ(writeAndRead(IRProfile::ProfileReport{}).find("Workload: "), std::string::npos);
}

IRProfile::GpuStageEntry
stageEntry(const char *name, float avg, uint32_t samples, float windowAvg, uint32_t windowSamples) {
    IRProfile::GpuStageEntry entry;
    entry.name_ = name;
    entry.totalMs_ = avg * static_cast<float>(samples);
    entry.minMs_ = samples > 0 ? avg : 0.0f;
    entry.maxMs_ = samples > 0 ? avg : 0.0f;
    entry.sampleCount_ = samples;
    entry.windowTotalMs_ = windowAvg * static_cast<float>(windowSamples);
    entry.windowMinMs_ = windowAvg;
    entry.windowMaxMs_ = windowAvg;
    entry.windowSampleCount_ = windowSamples;
    return entry;
}

TEST(VoxelCullAccumulator, WinnerSamplesAccumulateSeparatelyAndReset) {
    IRRender::VoxelCullAccumulator counts;
    counts.record(500, 1000, 100);
    counts.recordWinners(5, 100);
    counts.recordWinners(8, 200);
    EXPECT_EQ(counts.winnersSum_, 13u);
    EXPECT_EQ(counts.winnerCandidatesSum_, 300u);
    EXPECT_EQ(counts.maxWinners_, 8u);
    EXPECT_EQ(counts.winnerSampleCount_, 2u);
    EXPECT_EQ(counts.visibleSum_, 500u);
    counts.reset();
    EXPECT_EQ(counts.winnersSum_, 0u);
    EXPECT_EQ(counts.winnerCandidatesSum_, 0u);
    EXPECT_EQ(counts.maxWinners_, 0u);
    EXPECT_EQ(counts.winnerSampleCount_, 0u);
}

TEST(VoxelCullAccumulator, RejectsMoreWinnersThanAdmittedCandidates) {
    IRRender::VoxelCullAccumulator counts;
    EXPECT_THROW(counts.recordWinners(101, 100), std::runtime_error);
    EXPECT_EQ(counts.winnerSampleCount_, 0u);
}

class RunProfileTest : public testing::Test {
  protected:
    RunProfileTest() {
        IRRender::gpuStageTiming().enabled_ = false;
        IRRender::resetRunProfile();
    }

    ~RunProfileTest() override {
        IRRender::resetRunProfile();
        IRRender::gpuStageTiming().enabled_ = false;
    }

    IREntity::EntityManager m_entityManager;
};

TEST_F(RunProfileTest, AppendsEveryRenderAccumulatorAndResetsTheRun) {
    auto &cull = IRRender::voxelCullAccumulator();
    cull.record(7, 11, 3, 5, 13);
    cull.record(17, 19, 2, 23, 11);
    cull.recordWinners(2, 4);
    cull.recordWinners(3, 8);

    auto &occlusion = IRRender::buildLightOcclusionGridTiming();
    occlusion.recordChunks(6, 9, 2, 1);
    occlusion.recordChunks(4, 12, 3, 5);
    occlusion.clear_.record(1.0);
    occlusion.refresh_.record(2.0);
    occlusion.visit_.record(3.0);
    occlusion.upload_.record(4.0);
    auto &lightVolume = IRRender::computeLightVolumeTiming();
    lightVolume.clear_.record(5.0);
    lightVolume.populate_.record(6.0);
    lightVolume.upload_.record(7.0);
    IRRender::fogLosBuildTiming().build_.record(8.0);
    IRRender::fogLosBuildTiming().upload_.record(9.0);
    IRRender::fogWindowGatherTiming().gather_.record(10.0);

    auto &witness = IRRender::renderRunWitness();
    witness.perAxisAllocate_.record(11.0);
    witness.perAxisRelease_.record(12.0);
    witness.perAxisPark_.record(13.0);
    witness.perAxisUnpark_.record(14.0);
    witness.recordPose(IRMath::kHalfPi, 3.0f, true);
    witness.recordVoxelUploads(100, 50);
    witness.recordVoxelUploads(20, 10);
    witness.recordOverflow(31, 2, 1, 64);
    witness.recordOverflowRejection(29, 2, 3, 5);
    witness.recordOverflowCensus(37, 17, 13, 7);
    witness.openPoolFrame();
    witness.framePositionBytes_ = 101;
    witness.frameCullSlots_ = 102;
    witness.frameCullWholeCacheSlots_ = 103;
    witness.frameCullWriteNotifications_ = 104;
    witness.recordChunkGate(41, 42, 43);
    witness.recordSunFaceChunkGate(44);

    m_entityManager.getComponentType<IRComponents::C_Static>();
    auto &staticCounters = IREntity::singleton<IRComponents::C_StaticState>().counters_;
    staticCounters.promoted_ = 21;
    staticCounters.thawed_ = 22;
    staticCounters.resettled_ = 23;
    staticCounters.restarted_ = 24;
    staticCounters.held_ = 25;
    staticCounters.heldByGlobal_ = 26;
    staticCounters.refused_ = 27;
    staticCounters.promotionMsMax_ = 28.0;
    staticCounters.drainMsMax_ = 29.0;

    IRRender::gpuStageTiming().enabled_ = true;
    IRRender::gpuStageAccumulators().front().record({1.25f, 2.5f, true});

    IRProfile::ProfileReport report;
    report.totalFrames_ = 1;
    IRRender::appendRunProfile(report);
    IRProfile::CpuFrameHistogram histogram;
    histogram.enabled_ = true;
    histogram.record("Histogram", 15.0);
    IRProfile::appendCpuScopePhases(report, histogram);

    const auto &cullSummary = report.voxelCullStats_;
    EXPECT_EQ(cullSummary.winnersSum_, 5u);
    EXPECT_EQ(cullSummary.winnerCandidatesSum_, 12u);
    EXPECT_EQ(cullSummary.maxWinners_, 3u);
    EXPECT_EQ(cullSummary.winnerSampleCount_, 2u);
    EXPECT_EQ(cullSummary.visibleSum_, 24u);
    EXPECT_EQ(cullSummary.totalSum_, 30u);
    EXPECT_EQ(cullSummary.feederSum_, 5u);
    EXPECT_EQ(cullSummary.axisEntrySum_, 28u);
    EXPECT_EQ(cullSummary.sunFaceAdmittedSum_, 24u);
    EXPECT_EQ(cullSummary.maxAxisEntries_, 23u);
    EXPECT_EQ(cullSummary.maxSunFaceAdmitted_, 13u);
    EXPECT_EQ(cullSummary.maxVisible_, 17u);
    EXPECT_EQ(cullSummary.maxTotal_, 19u);
    EXPECT_EQ(cullSummary.maxFeeder_, 3u);
    EXPECT_EQ(cullSummary.sampleCount_, 2u);

    const auto &chunkSummary = report.lightOcclusionChunkStats_;
    EXPECT_EQ(chunkSummary.visitedSum_, 10u);
    EXPECT_EQ(chunkSummary.totalSum_, 21u);
    EXPECT_EQ(chunkSummary.staleVisitedSum_, 5u);
    EXPECT_EQ(chunkSummary.worldBoundsRebuiltSum_, 6u);
    EXPECT_EQ(chunkSummary.maxVisited_, 6u);
    EXPECT_EQ(chunkSummary.maxTotal_, 12u);
    EXPECT_EQ(chunkSummary.maxStaleVisited_, 3u);
    EXPECT_EQ(chunkSummary.maxWorldBoundsRebuilt_, 5u);
    EXPECT_EQ(chunkSummary.sampleCount_, 2u);

    const std::vector<std::string> expectedPhases{
        "BuildLightOcclusionGrid::Clear",
        "BuildLightOcclusionGrid::Refresh",
        "BuildLightOcclusionGrid::Visit",
        "BuildLightOcclusionGrid::Upload",
        "ComputeLightVolume::Clear",
        "ComputeLightVolume::Populate",
        "ComputeLightVolume::Upload",
        "FogLosBuild::Build",
        "FogLosBuild::Upload",
        "FogWindowGather",
        "PerAxisCanvas::Allocate",
        "PerAxisCanvas::Release",
        "PerAxisCanvas::Park",
        "PerAxisCanvas::Unpark",
        "Histogram",
    };
    ASSERT_EQ(report.cpuPhases_.size(), expectedPhases.size());
    for (std::size_t i = 0; i < expectedPhases.size(); ++i) {
        EXPECT_EQ(report.cpuPhases_[i].name_, expectedPhases[i]);
        if (i + 1 < expectedPhases.size()) {
            const double expectedMs = static_cast<double>(i + 1);
            EXPECT_DOUBLE_EQ(report.cpuPhases_[i].totalMs_, expectedMs);
            EXPECT_DOUBLE_EQ(report.cpuPhases_[i].maxMs_, expectedMs);
            EXPECT_EQ(report.cpuPhases_[i].sampleCount_, 1u);
        }
    }

    EXPECT_FLOAT_EQ(report.witness_.yawFirstDeg_, 90.0f);
    EXPECT_FLOAT_EQ(report.witness_.yawLastDeg_, 90.0f);
    EXPECT_EQ(report.witness_.poseSamples_, 1u);
    EXPECT_EQ(report.witness_.explicitPivotSamples_, 1u);
    EXPECT_EQ(report.witness_.recordUploads_.firstFrameBytes_, 100u);
    EXPECT_DOUBLE_EQ(report.witness_.recordUploads_.laterMeanBytes_, 20.0);
    EXPECT_EQ(report.witness_.recordUploads_.laterMaxBytes_, 20u);
    EXPECT_EQ(report.witness_.recordUploads_.frames_, 2u);
    EXPECT_EQ(report.witness_.maskUploads_.firstFrameBytes_, 50u);
    EXPECT_DOUBLE_EQ(report.witness_.maskUploads_.laterMeanBytes_, 10.0);
    EXPECT_EQ(report.witness_.maskUploads_.laterMaxBytes_, 10u);
    EXPECT_EQ(report.witness_.maskUploads_.frames_, 2u);
    EXPECT_EQ(report.witness_.overflowSamples_, 1u);
    EXPECT_EQ(report.witness_.maxOverflowEntries_, 31u);
    EXPECT_EQ(report.witness_.maxOverflowDropped_, 2u);
    EXPECT_EQ(report.witness_.maxStoreDropped_, 1u);
    EXPECT_EQ(report.witness_.overflowCap_, 64u);
    EXPECT_EQ(report.witness_.rejectionCandidates_, 39u);
    EXPECT_EQ(report.witness_.rejectionUnsampled_, 3u);
    EXPECT_EQ(report.witness_.rejectionHidden_, 5u);
    EXPECT_EQ(report.witness_.rejectionSurviving_, 29u);
    EXPECT_EQ(report.witness_.censusSamples_, 1u);
    EXPECT_EQ(report.witness_.censusRecords_, 37u);
    EXPECT_EQ(report.witness_.censusOwners_, 17u);
    EXPECT_EQ(report.witness_.censusInterior_, 13u);
    EXPECT_EQ(report.witness_.censusUnsampled_, 7u);
    // The frame is still open when the report is appended.
    EXPECT_EQ(report.witness_.chunkGate_.admitted_, 41u);
    EXPECT_EQ(report.witness_.chunkGate_.tested_, 42u);
    EXPECT_EQ(report.witness_.chunkGate_.total_, 43u);
    EXPECT_EQ(report.witness_.chunkGate_.maxFrameAdmitted_, 41u);
    EXPECT_EQ(report.witness_.chunkGate_.maxFrameTotal_, 43u);
    EXPECT_EQ(report.witness_.chunkGate_.frames_, 1u);
    EXPECT_EQ(report.witness_.chunkGate_.sunFaceAdmitted_, 44u);
    EXPECT_EQ(report.witness_.chunkGate_.sunFaceFrames_, 1u);

    EXPECT_EQ(report.staticResidents_.promoted_, 21u);
    EXPECT_EQ(report.staticResidents_.thawed_, 22u);
    EXPECT_EQ(report.staticResidents_.resettled_, 23u);
    EXPECT_EQ(report.staticResidents_.restarted_, 24u);
    EXPECT_EQ(report.staticResidents_.held_, 25u);
    EXPECT_EQ(report.staticResidents_.heldByGlobal_, 26u);
    EXPECT_EQ(report.staticResidents_.refused_, 27u);
    EXPECT_DOUBLE_EQ(report.staticResidents_.promotionMsMax_, 28.0);
    EXPECT_DOUBLE_EQ(report.staticResidents_.drainMsMax_, 29.0);
    EXPECT_EQ(report.staticResidents_.positionBytes_, 101u);
    EXPECT_EQ(report.staticResidents_.maxFramePositionBytes_, 101u);
    EXPECT_EQ(report.staticResidents_.positionUploadFrames_, 1u);
    EXPECT_EQ(report.staticResidents_.cullSlots_, 102u);
    EXPECT_EQ(report.staticResidents_.maxFrameCullSlots_, 102u);
    EXPECT_EQ(report.staticResidents_.cullRebuildFrames_, 1u);
    EXPECT_EQ(report.staticResidents_.cullWholeCacheSlots_, 103u);
    EXPECT_EQ(report.staticResidents_.cullWholeCacheFrames_, 1u);
    EXPECT_EQ(report.staticResidents_.cullWriteNotifications_, 104u);
    EXPECT_EQ(report.staticResidents_.cullWriteFrames_, 1u);
    EXPECT_EQ(report.staticResidents_.poolFrames_, 1u);

    ASSERT_EQ(report.gpuStages_.size(), IRRender::gpuStageRegistry().size());
    EXPECT_EQ(report.gpuStages_.front().name_, IRRender::gpuStageRegistry().front().name_);
    EXPECT_FLOAT_EQ(report.gpuStages_.front().totalMs_, 1.25f);
    EXPECT_FLOAT_EQ(report.gpuStages_.front().minMs_, 1.25f);
    EXPECT_FLOAT_EQ(report.gpuStages_.front().maxMs_, 1.25f);
    EXPECT_EQ(report.gpuStages_.front().sampleCount_, 1u);
    EXPECT_FLOAT_EQ(report.gpuStages_.front().windowTotalMs_, 2.5f);
    EXPECT_EQ(report.gpuStages_.front().windowSampleCount_, 1u);

    IRRender::resetRunProfile();
    IRProfile::ProfileReport resetReport;
    resetReport.totalFrames_ = 1;
    IRRender::appendRunProfile(resetReport);
    EXPECT_EQ(resetReport.voxelCullStats_.sampleCount_, 0u);
    EXPECT_EQ(resetReport.voxelCullStats_.winnerSampleCount_, 0u);
    EXPECT_EQ(resetReport.lightOcclusionChunkStats_.sampleCount_, 0u);
    EXPECT_EQ(resetReport.witness_.poseSamples_, 0u);
    EXPECT_EQ(resetReport.witness_.overflowSamples_, 0u);
    EXPECT_EQ(resetReport.witness_.censusSamples_, 0u);
    EXPECT_EQ(resetReport.witness_.recordUploads_.frames_, 0u);
    EXPECT_EQ(resetReport.witness_.maskUploads_.frames_, 0u);
    EXPECT_EQ(resetReport.witness_.chunkGate_.frames_, 0u);
    EXPECT_EQ(resetReport.staticResidents_.poolFrames_, 0u);
    for (const auto &phase : resetReport.cpuPhases_) {
        EXPECT_EQ(phase.sampleCount_, 0u);
    }
    for (const auto &stage : resetReport.gpuStages_) {
        EXPECT_EQ(stage.sampleCount_, 0u);
        EXPECT_EQ(stage.windowSampleCount_, 0u);
    }
}

TEST(ProfileReportVoxelWinners, UsesOnlyTheCandidatesPairedWithWinnerSamples) {
    IRProfile::ProfileReport report;
    auto &counts = report.voxelCullStats_;
    counts.sampleCount_ = 8;
    counts.visibleSum_ = 8000;
    counts.winnersSum_ = 10;
    counts.winnerCandidatesSum_ = 100;
    counts.maxWinners_ = 6;
    counts.winnerSampleCount_ = 2;
    const auto text = writeAndRead(report);
    EXPECT_NE(text.find("Winners"), std::string::npos);
    EXPECT_NE(text.find("Winner ratio: 0.100000"), std::string::npos);
}

TEST(ProfileReportGpuStages, RowsCarryExclusiveTimeAndTheWindowBesideIt) {
    IRProfile::ProfileReport report;
    report.gpuFrameTimings_.push_back({"envelope", 200.0f, 18.0f, 22.0f, 10});
    report.gpuFrameTimings_.push_back({"commandBufferSpans", 200.0f, 18.0f, 22.0f, 10});
    report.gpuStages_.push_back(stageEntry("computeLightVolume", 0.5f, 10, 17.0f, 10));
    report.gpuStages_.push_back(stageEntry("voxelStage1", 4.5f, 8, 5.0f, 10));
    report.gpuStages_.push_back(stageEntry("voxelPerAxisOverflow", 0.0f, 0, 16.0f, 10));
    report.gpuStages_.push_back(stageEntry("shapePass0", 0.0f, 0, 0.0f, 0));
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("--- GPU stage timing ---\nFormat: exclusive+window\n"), std::string::npos)
        << text;
    EXPECT_NE(
        text.find(
            "Stage                                  Avg(ms)   Min(ms)   Max(ms) Samples "
            "Window(ms) WindowOnly\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "computeLightVolume                       0.500     0.500     0.500      10     "
            "17.000          0\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "voxelStage1                              4.500     4.500     4.500       8      "
            "5.000          2\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "voxelPerAxisOverflow                         -         -         -       0     "
            "16.000         10 window-only\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_EQ(text.find("shapePass0"), std::string::npos) << text;
    // A window-only row adds nothing to the sum: 0.5 + 4.5 against a 20 ms span.
    EXPECT_NE(
        text.find("Exclusive sum: 5.000 ms; commandBufferSpans: 20.000 ms (25.0%)\n"),
        std::string::npos
    ) << text;
}

TEST(ProfileReportGpuStages, TheSumLineSaysWhenThereIsNoSpan) {
    IRProfile::ProfileReport report;
    report.gpuStages_.push_back(stageEntry("trixelToFb", 0.25f, 4, 0.25f, 4));
    const std::string text = writeAndRead(report);
    EXPECT_NE(
        text.find("Exclusive sum: 0.250 ms; commandBufferSpans: unavailable\n"),
        std::string::npos
    ) << text;
}

TEST(ProfileReportVoxelCull, SunFaceAdmittedRowCarriesAverageMaximumAndSamples) {
    IRProfile::ProfileReport report;
    report.voxelCullStats_.sunFaceAdmittedSum_ = 1536;
    report.voxelCullStats_.maxSunFaceAdmitted_ = 1024;
    report.voxelCullStats_.sampleCount_ = 2;
    const std::string text = writeAndRead(report);

    EXPECT_NE(
        text.find("SunFaceAdmit          768.0           1024          2\n"),
        std::string::npos
    ) << text;
}

TEST(ProfileReportDeviceErrors, CountersAndFirstErrorAreWrittenInReleaseData) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_ = {16.0f};
    report.deviceCountersSupported_ = true;
    report.deviceCounters_.push_back({"commandBufferErrors", 0, 0, 0});
    report.deviceCounters_.push_back({"skippedFrames", 0, 0, 0});
    report.firstCommandBufferErrorFrame_ = 23;
    report.firstCommandBufferError_ = "injected command failure";

    const std::string text = writeAndRead(report);
    EXPECT_NE(text.find("commandBufferErrors"), std::string::npos) << text;
    EXPECT_NE(text.find("skippedFrames"), std::string::npos) << text;
    EXPECT_NE(
        text.find("First command-buffer error: frame=23 text=injected command failure\n"),
        std::string::npos
    ) << text;
}

TEST(ProfileReportWitness, SteadyLineExcludesTheLeadingQuarter) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_ = {100.0f, 90.0f, 20.0f, 21.0f, 19.0f, 20.0f, 22.0f, 20.0f};
    report.totalFrames_ = 8;
    const std::string text = writeAndRead(report);
    EXPECT_NE(text.find("Frame time:   avg=39.00ms"), std::string::npos) << text;
    EXPECT_NE(
        text.find("Steady frame time (first 2 of 8 frames excluded):   avg=20.33ms"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("p99=22.00ms   min=19.00ms   max=22.00ms"), std::string::npos) << text;
    EXPECT_NE(
        text.find(
            "--- Frame times (ms, in order) ---\n100.000 90.000 20.000 21.000 19.000 "
            "20.000 22.000 20.000\n"
        ),
        std::string::npos
    ) << text;
}

TEST(ProfileReportWitness, WitnessSectionIsWrittenEvenWhenNothingWasSampled) {
    IRProfile::ProfileReport report;
    report.witness_.yawFirstDeg_ = -135.0f;
    report.witness_.yawLastDeg_ = -135.0f;
    report.witness_.zoomFirst_ = 4.0f;
    report.witness_.zoomLast_ = 4.0f;
    report.witness_.zoomMin_ = 1.0f;
    report.witness_.zoomMax_ = 32.0f;
    report.witness_.poseSamples_ = 8;
    report.witness_.explicitPivotSamples_ = 8;
    report.witness_.overflowSamples_ = 7;
    report.witness_.maxOverflowEntries_ = 630842;
    report.witness_.maxOverflowDropped_ = 3;
    report.witness_.overflowCap_ = 1048576;
    report.witness_.rejectionCandidates_ = 2364165;
    report.witness_.rejectionUnsampled_ = 668580;
    report.witness_.rejectionHidden_ = 1643866;
    report.witness_.rejectionSurviving_ = 51719;
    report.witness_.censusSamples_ = 300;
    report.witness_.censusRecords_ = 51719;
    report.witness_.censusOwners_ = 1483;
    report.witness_.censusInterior_ = 1481;
    report.witness_.censusUnsampled_ = 5118;
    report.witness_.chunkGate_ = {
        .admitted_ = 21000000000,
        .tested_ = 23000000000,
        .total_ = 24000000000,
        .maxFrameAdmitted_ = 3500,
        .maxFrameTotal_ = 3907,
        .frames_ = 60,
        .sunFaceAdmitted_ = 22000000000,
        .sunFaceFrames_ = 59
    };
    const std::string text = writeAndRead(report);
    EXPECT_NE(
        text.find("Camera yaw: first=-135.000deg last=-135.000deg travel=0.000deg samples=8\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("Camera zoom: first=4.000 last=4.000\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Camera zoom range: min=1.000 max=32.000\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Camera pivot: explicit focus on 8 of 8 frames\n"), std::string::npos)
        << text;
    EXPECT_NE(
        text.find("Per-axis overflow: maxEntries=630842 maxDropped=3 cap=1048576 samples=7\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "Per-axis overflow rejection: candidates=2364165 unsampled=668580 hidden=1643866 "
            "surviving=51719\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "Per-axis overflow census: records=51719 owners=1483 interior=1481 unsampled=5118 "
            "samples=300\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find(
            "Chunk gate: admitted=21000000000 tested=23000000000 total=24000000000 "
            "max_frame_admitted=3500 max_frame_total=3907 frames=60\n"
            "Chunk gate sun faces: admitted=22000000000 frames=59\n"
        ),
        std::string::npos
    ) << text;

    const std::string empty = writeAndRead(IRProfile::ProfileReport{});
    EXPECT_NE(empty.find("Camera zoom range: min=0.000 max=0.000\n"), std::string::npos) << empty;
    EXPECT_NE(
        empty.find(
            "Chunk gate: admitted=0 tested=0 total=0 max_frame_admitted=0 max_frame_total=0 "
            "frames=0\nChunk gate sun faces: admitted=0 frames=0\n"
        ),
        std::string::npos
    ) << empty;
    EXPECT_NE(
        empty.find("Per-axis overflow: maxEntries=0 maxDropped=0 cap=0 samples=0\n"),
        std::string::npos
    ) << empty;
    EXPECT_EQ(empty.find("Steady frame time"), std::string::npos);
    EXPECT_EQ(empty.find("--- Frame times"), std::string::npos);
}

TEST(ProfileReportWitness, UpdateTickSeriesIsWrittenInFrameOrder) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_ = {40.0f, 700.0f, 160.0f};
    report.frameUpdateTicks_ = {2, 8, 8};
    report.totalFrames_ = 3;
    const std::string text = writeAndRead(report);
    EXPECT_NE(text.find("--- Update ticks (per frame, in order) ---\n2 8 8\n"), std::string::npos)
        << text;
}

TEST(ProfileReportWitness, ALongRunKeepsItsSteadyLineAndDropsItsSeries) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(IRProfile::kProfileSeriesMaxFrames + 1, 16.0f);
    report.totalFrames_ = static_cast<uint32_t>(report.frameTimesMs_.size());
    const std::string text = writeAndRead(report);
    EXPECT_NE(
        text.find("Steady frame time (first 2048 of 8193 frames excluded)"),
        std::string::npos
    );
    EXPECT_EQ(text.find("--- Frame times"), std::string::npos);
}

TEST(ProfileReportCpuScopes, ScopeRowsFollowTheFixedPhasesWithRunWideSampleCounts) {
    IRProfile::CpuFrameHistogram histogram;
    histogram.enabled_ = true;
    histogram.record("ScopeB", 0.5);
    histogram.record("ScopeA", 1.0);
    histogram.record("ScopeA", 3.0);
    histogram.endFrame();
    histogram.record("ScopeA", 2.0);
    histogram.endFrame();

    IRProfile::ProfileReport report;
    report.cpuPhases_.push_back({"FixedPhase", 4.0, 4.0, 1});
    IRProfile::appendCpuScopePhases(report, histogram);
    const std::string text = writeAndRead(report);

    // Same row format as the writer: the name column is 36 wide.
    const auto row = [&](const char *name, double avg, double max, unsigned samples) {
        char line[128];
        std::snprintf(line, sizeof(line), "%-36s %9.3f %9.3f %7u\n", name, avg, max, samples);
        return text.find(line);
    };
    const auto fixed = row("FixedPhase", 4.0, 4.0, 1);
    const auto a = row("ScopeA", 2.0, 3.0, 3);
    const auto b = row("ScopeB", 0.5, 0.5, 1);
    ASSERT_NE(fixed, std::string::npos) << text;
    ASSERT_NE(a, std::string::npos) << text;
    ASSERT_NE(b, std::string::npos) << text;
    EXPECT_LT(fixed, a) << text;
    EXPECT_LT(a, b) << text;
}

// A scope still open at the frame boundary exits after it, so no later
// `endFrame()` sees its final exit; the report must count it anyway.
TEST(ProfileReportCpuScopes, AScopeOpenAcrossTheFrameBoundaryKeepsItsFinalExit) {
    auto &histogram = IRProfile::cpuFrameHistogram();
    const bool wasEnabled = histogram.enabled_;
    histogram.enabled_ = true;
    histogram.resetRun();
    constexpr unsigned kFrames = 3;
    for (unsigned frame = 0; frame < kFrames; ++frame) {
        IRProfile::ScopeTimer outer{"OpenAcrossBoundary"};
        histogram.endFrame();
    }

    IRProfile::ProfileReport report;
    IRProfile::appendCpuScopePhases(report, histogram);
    histogram.endFrame();
    histogram.resetRun();
    histogram.enabled_ = wasEnabled;

    unsigned samples = 0;
    for (const auto &phase : report.cpuPhases_) {
        if (phase.name_ == "OpenAcrossBoundary") {
            samples = phase.sampleCount_;
        }
    }
    EXPECT_EQ(samples, kFrames);
}

TEST(ProfileReportCpuScopes, ADisabledHistogramAppendsNothing) {
    IRProfile::CpuFrameHistogram histogram;
    histogram.record("ScopeA", 1.0);
    histogram.endFrame();

    IRProfile::ProfileReport report;
    IRProfile::appendCpuScopePhases(report, histogram);
    EXPECT_TRUE(report.cpuPhases_.empty());
}

TEST(ProfileReportCpuScopes, ResetRunDropsTotalsButKeepsTheHistogramEnabled) {
    IRProfile::CpuFrameHistogram histogram;
    histogram.enabled_ = true;
    histogram.record("ScopeA", 1.0);
    histogram.endFrame();
    histogram.resetRun();

    EXPECT_TRUE(histogram.runTotals().empty());
    EXPECT_TRUE(histogram.enabled_);
}

IRProfile::SystemTimingEntry systemEntry(const char *pipeline, uint64_t totalNs) {
    IRProfile::SystemTimingEntry entry;
    entry.name_ = std::string(pipeline) + "_SYSTEM";
    entry.pipeline_ = pipeline;
    entry.totalNs_ = totalNs;
    entry.callCount_ = 1;
    return entry;
}

// The decomposition's rows, in print order: label, ms per frame, share of the mean.
struct DecompositionRow {
    std::string label_;
    double ms_ = 0.0;
    double percent_ = 0.0;
    std::string line_;
};

bool isDecompositionLabel(const std::string &label) {
    for (const char *known : {"INPUT", "UPDATE", "RENDER", "GPU", "Pacing", "Remainder", "Frame"}) {
        if (label == known)
            return true;
    }
    return false;
}

std::vector<DecompositionRow> decompositionRows(const std::string &text) {
    std::vector<DecompositionRow> rows;
    const std::string header = "--- Frame decomposition ---\n";
    const size_t begin = text.find(header);
    if (begin == std::string::npos)
        return rows;
    const size_t end = text.find("\n\n", begin);
    std::istringstream lines(text.substr(begin + header.size(), end - begin - header.size()));
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        DecompositionRow row;
        std::string msWord;
        std::string percentWord;
        if (!(words >> row.label_ >> msWord) || !isDecompositionLabel(row.label_))
            continue;
        row.line_ = line;
        char *parsedEnd = nullptr;
        row.ms_ = std::strtod(msWord.c_str(), &parsedEnd);
        if (parsedEnd == msWord.c_str() || *parsedEnd != '\0') {
            if (msWord == "unavailable")
                rows.push_back(row);
            continue;
        }
        if (words >> percentWord)
            row.percent_ = std::strtod(percentWord.c_str(), nullptr);
        rows.push_back(row);
    }
    return rows;
}

const DecompositionRow &requireRow(const std::vector<DecompositionRow> &rows, const char *label) {
    for (const auto &row : rows) {
        if (row.label_ == label)
            return row;
    }
    throw std::runtime_error(std::string{"Missing frame decomposition row: "} + label);
}

IRProfile::ProfileReport decompositionReport() {
    IRProfile::ProfileReport report;
    report.totalFrames_ = 4;
    report.frameTimesMs_ = {50.0f, 50.0f, 50.0f, 50.0f};
    report.systemTimings_.push_back(systemEntry("INPUT", 40000));
    report.systemTimings_.push_back(systemEntry("UPDATE", 30000000));
    report.systemTimings_.push_back(systemEntry("UPDATE", 10000000));
    report.systemTimings_.push_back(systemEntry("RENDER", 24000000));
    report.gpuFrameTimingSupported_ = true;
    report.gpuFrameTimings_.push_back({"envelope", 100.0f, 25.0f, 25.0f, 4});
    report.gpuFrameTimings_.push_back({"commandBufferSpans", 80.0f, 20.0f, 20.0f, 4});
    report.cpuPhases_.push_back({std::string(IRProfile::kOffscreenPacingPhase), 33.32, 8.33, 4});
    return report;
}

TEST(ProfileReportDecomposition, RowsCarryTheExpectedPerFrameFigures) {
    const auto rows = decompositionRows(writeAndRead(decompositionReport()));
    ASSERT_EQ(rows.size(), 7u);
    EXPECT_NEAR(requireRow(rows, "INPUT").ms_, 0.010, 1e-9);
    EXPECT_NEAR(requireRow(rows, "UPDATE").ms_, 10.0, 1e-9);
    EXPECT_NEAR(requireRow(rows, "RENDER").ms_, 6.0, 1e-9);
    EXPECT_NEAR(requireRow(rows, "GPU").ms_, 20.0, 1e-9);
    EXPECT_NEAR(requireRow(rows, "Pacing").ms_, 8.33, 1e-9);
    EXPECT_NEAR(requireRow(rows, "Remainder").ms_, 5.66, 1e-9);
    EXPECT_NEAR(requireRow(rows, "Frame").ms_, 50.0, 1e-9);
    EXPECT_NEAR(requireRow(rows, "UPDATE").percent_, 20.0, 1e-9);
    EXPECT_NEAR(requireRow(rows, "Frame").percent_, 100.0, 1e-9);
}

TEST(ProfileReportDecomposition, RowsAddUpToTheFrameMeanAtThePrintedPrecision) {
    IRProfile::ProfileReport report = decompositionReport();
    report.frameTimesMs_ = {33.3333f, 41.1111f, 38.7777f};
    report.systemTimings_[1].totalNs_ = 13333333;
    report.systemTimings_[3].totalNs_ = 7777777;
    const auto rows = decompositionRows(writeAndRead(report));
    ASSERT_EQ(rows.size(), 7u);
    double sum = 0.0;
    for (const auto &row : rows) {
        if (row.label_ != "Frame")
            sum += row.ms_;
    }
    EXPECT_NEAR(sum, requireRow(rows, "Frame").ms_, 1e-9);
}

TEST(ProfileReportDecomposition, ANegativeRemainderPrintsAsItIs) {
    IRProfile::ProfileReport report = decompositionReport();
    report.gpuFrameTimings_[1] = {"commandBufferSpans", 160.0f, 40.0f, 40.0f, 4};
    const auto rows = decompositionRows(writeAndRead(report));
    EXPECT_NEAR(requireRow(rows, "Remainder").ms_, -14.34, 1e-9);
}

TEST(ProfileReportDecomposition, UnsupportedGpuTimingMarksTheRowUnavailable) {
    IRProfile::ProfileReport report = decompositionReport();
    report.gpuFrameTimingSupported_ = false;
    report.gpuFrameTimings_.clear();
    const auto rows = decompositionRows(writeAndRead(report));
    ASSERT_EQ(rows.size(), 7u);
    EXPECT_NE(requireRow(rows, "GPU").line_.find("unavailable"), std::string::npos);
    EXPECT_NE(requireRow(rows, "Remainder").line_.find("includes GPU time"), std::string::npos);
    EXPECT_NEAR(requireRow(rows, "Remainder").ms_, 25.66, 1e-9);
}

TEST(ProfileReportDecomposition, AGpuTimingWithNoValidFrameMarksTheRowUnavailable) {
    IRProfile::ProfileReport report = decompositionReport();
    report.gpuFrameTimings_[0].sampleCount_ = 0;
    report.gpuFrameTimings_[1].sampleCount_ = 0;
    const auto rows = decompositionRows(writeAndRead(report));
    EXPECT_NE(requireRow(rows, "GPU").line_.find("unavailable"), std::string::npos);
    EXPECT_NE(requireRow(rows, "Remainder").line_.find("includes GPU time"), std::string::npos);
}

TEST(ProfileReportDecomposition, AMissingPacingSampleReadsZero) {
    IRProfile::ProfileReport report = decompositionReport();
    report.cpuPhases_.clear();
    const auto rows = decompositionRows(writeAndRead(report));
    EXPECT_EQ(requireRow(rows, "Pacing").ms_, 0.0);
    EXPECT_NEAR(requireRow(rows, "Remainder").ms_, 13.99, 1e-9);
}

TEST(ProfileReportDecomposition, NoRecordedFrameWritesNoSection) {
    IRProfile::ProfileReport report = decompositionReport();
    report.frameTimesMs_.clear();
    EXPECT_EQ(writeAndRead(report).find("Frame decomposition"), std::string::npos);
}

// The scope timer must exist in every build type: a Release `--auto-profile`
// report is only as detailed as the scopes this macro records.
TEST(ProfileScope, EnabledHistogramRecordsOneSamplePerScopeExit) {
    auto &histogram = IRProfile::cpuFrameHistogram();
    histogram.enabled_ = true;
    histogram.resetRun();
    {
        IR_PROFILE_SCOPE("profile_scope_test_enabled");
    }
    const auto totals = histogram.runTotals();
    histogram.enabled_ = false;
    histogram.resetRun();
    const auto it = totals.find(std::string_view{"profile_scope_test_enabled"});
    ASSERT_NE(it, totals.end());
    EXPECT_EQ(it->second.count_, 1u);
}

TEST(ProfileScope, DisabledHistogramRecordsNothing) {
    auto &histogram = IRProfile::cpuFrameHistogram();
    histogram.enabled_ = false;
    histogram.resetRun();
    {
        IR_PROFILE_SCOPE("profile_scope_test_disabled");
    }
    const auto totals = histogram.runTotals();
    EXPECT_EQ(totals.find(std::string_view{"profile_scope_test_disabled"}), totals.end());
}

} // namespace

namespace {

IRProfile::InputLatencyFrame
latencyFrame(float inputMs, float cursorMs, float submitMs, uint32_t inFlight, bool ended = true) {
    IRProfile::InputLatencyFrame frame;
    frame.inputToEndMs_ = inputMs;
    frame.cursorToEndMs_ = cursorMs;
    frame.submitToEndMs_ = submitMs;
    frame.startToSubmitMs_ = 2.0f * submitMs;
    frame.endObservedLagMs_ = 0.05f;
    frame.framesInFlight_ = inFlight;
    frame.ended_ = ended;
    return frame;
}

TEST(InputLatencyReport, StatisticsCoverTheSteadyFramesOnly) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(8, 16.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    report.inputLatency_.clockMappingErrorMs_ = 0.0001;
    report.inputLatency_.stalePickInputTicks_ = 7;
    report.inputLatency_.midFrameGpuDrains_ = 3;
    report.inputLatency_.pickAgeMs_ = {10.0f, 20.0f};
    // The first two of eight frames are warm-up: their 100 ms and in-flight
    // count of 5 must not reach the statistics.
    report.inputLatency_.frames_ = {
        latencyFrame(100.0f, 90.0f, 50.0f, 5),
        latencyFrame(100.0f, 90.0f, 50.0f, 5),
        latencyFrame(10.0f, 6.0f, 2.0f, 0),
        latencyFrame(12.0f, 8.0f, 2.0f, 0),
        latencyFrame(0.0f, 0.0f, 0.0f, 1, false),
        latencyFrame(14.0f, 10.0f, 2.0f, 0),
        latencyFrame(10.0f, 6.0f, 2.0f, 0),
        latencyFrame(14.0f, 10.0f, 2.0f, 0),
    };
    report.inputLatency_.presentedSubmissions_ = 8;
    for (size_t i = 0; i < report.inputLatency_.frames_.size(); ++i) {
        auto &frame = report.inputLatency_.frames_[i];
        frame.pacing_ = IRProfile::FrameStartPacingSample{
            .active_ = i != 3,
            .delayMs_ = i < 2 ? 100.0f : (i == 3 ? 0.0f : 6.0f),
            .inputHoldMs_ = i == 3 ? 0.0f : 3.0f,
        };
        frame.cpuStartSeconds_ = static_cast<double>(i) + 1.0;
        frame.gpuEndSeconds_ = static_cast<double>(i) + 2.25;
        frame.mappingErrorSeconds_ = 0.05;
    }
    // The CPU start following frame 2 is within clock uncertainty. Frame 3
    // finished before the next start, and frame 4 has no end timestamp.
    report.inputLatency_.frames_[2].gpuEndSeconds_ = 4.0;
    report.inputLatency_.frames_[3].gpuEndSeconds_ = 4.75;
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("Frame-start pacing active: 5/6\n"), std::string::npos) << text;
    EXPECT_NE(
        text.find("frame_preparation_delay_ms: mean=5.000 p99=6.000 max=6.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("input_hold_ms: mean=2.500 p99=3.000 max=3.000\n"), std::string::npos)
        << text;
    EXPECT_NE(
        text.find(
            "Steady CPU starts before prior GPU end (timestamp): 3/5 (60.00%), uncertain=1\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("Presented GPU submissions: 8\n"), std::string::npos) << text;
    EXPECT_NE(text.find("--- Input latency ---\nEnd event: gpu-complete\n"), std::string::npos)
        << text;
    EXPECT_NE(text.find("Stale pick input ticks: 7\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Steady frames: 6 (first 2 of 8 excluded) samples=5\n"), std::string::npos)
        << text;
    EXPECT_NE(
        text.find("input_to_present_ms: mean=12.000 p99=14.000 max=14.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find("cursor_to_present_ms: mean=8.000 p99=10.000 max=10.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find("submit_to_present_ms: mean=2.000 p99=2.000 max=2.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find("frame_start_to_submit_ms: mean=4.000 p99=4.000 max=4.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("Frames in flight at frame start: max=1\n"), std::string::npos) << text;
    EXPECT_NE(
        text.find("Steady frames starting with GPU work in flight: 1/6 (16.67%)\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("Mid-frame GPU drains: 3\n"), std::string::npos) << text;
    EXPECT_NE(
        text.find("pick_age_at_dispatch_ms: mean=15.000 p99=20.000 max=20.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("clock mapping error <= 0.0001ms\n"), std::string::npos) << text;
    EXPECT_NE(
        text.find(
            "--- Input to present (ms, in order; - = no end) ---\n"
            "100.000 100.000 10.000 12.000 - 14.000 10.000 14.000\n"
        ),
        std::string::npos
    ) << text;
}

IRProfile::InputLatencyFrame presentedFrame(float startToSubmitMs, float drawableWaitMs) {
    IRProfile::InputLatencyFrame frame = latencyFrame(12.0f, 8.0f, 2.0f, 1);
    frame.startToSubmitMs_ = startToSubmitMs;
    frame.drawableWaitMs_ = drawableWaitMs;
    frame.drawableWaited_ = true;
    return frame;
}

TEST(InputLatencyReport, APresentedRunReportsDrawableWaitAndTheCpuWorkWithoutIt) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(8, 16.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    IRProfile::InputLatencyFrame unended = presentedFrame(0.0f, 6.0f);
    unended.ended_ = false;
    // Warm-up frames carry a 50 ms wait that must not reach the statistics.
    // The unended frame contributes a wait sample but no CPU-work sample, and
    // a wait longer than its frame clamps that frame's CPU work to zero.
    report.inputLatency_.frames_ = {
        presentedFrame(60.0f, 50.0f),
        presentedFrame(60.0f, 50.0f),
        presentedFrame(5.0f, 1.0f),
        presentedFrame(5.0f, 1.0f),
        unended,
        presentedFrame(5.0f, 1.0f),
        presentedFrame(2.0f, 3.0f),
        presentedFrame(5.0f, 1.0f),
    };
    const std::string text = writeAndRead(report);

    EXPECT_NE(
        text.find("frame_start_to_submit_ms: mean=4.400 p99=5.000 max=5.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(
        text.find("presented_drawable_wait_ms: mean=2.167 p99=6.000 max=6.000\n"),
        std::string::npos
    ) << text;
    EXPECT_NE(text.find("frame_cpu_work_ms: mean=3.200 p99=4.000 max=4.000\n"), std::string::npos)
        << text;
    EXPECT_NE(
        text.find("Presented drawable wait samples: 6 cpu_work_samples=5\n"),
        std::string::npos
    ) << text;
}

TEST(InputLatencyReport, ARunWithoutADrawableAcquisitionWritesNoDrawableRows) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(4, 16.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    report.inputLatency_.frames_.assign(4, latencyFrame(10.0f, 6.0f, 2.0f, 1));
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("frame_start_to_submit_ms: mean=4.000"), std::string::npos) << text;
    EXPECT_EQ(text.find("presented_drawable_wait"), std::string::npos) << text;
    EXPECT_EQ(text.find("frame_cpu_work"), std::string::npos) << text;
}

TEST(InputLatencyReport, OverlapRecordsAlignWithTheirFramesAndMarkAbsentFields) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(4, 16.0f);
    report.frameUpdateTicks_ = {1, 0, 1, 1};
    report.frameStagedBytes_ = {0, 16, 2048, 4};
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;

    IRProfile::InputLatencyFrame noRecord = latencyFrame(10.0f, 6.0f, 2.0f, 0);

    IRProfile::InputLatencyFrame joined = latencyFrame(12.0f, 6.0f, 2.0f, 0);
    joined.drawableWaited_ = true;
    joined.drawableWaitMs_ = 0.25f;
    IRProfile::FrameOverlapRecord joinedRecord;
    joinedRecord.startWaitMs_ = 3.5f;
    joinedRecord.startCore_ = 5;
    joinedRecord.presented_ = true;
    joinedRecord.cpuSampleMs_ = 0.5f;
    joinedRecord.cpuEstimateAfterMs_ = 0.5f;
    joinedRecord.cpuOnCpuMs_ = 0.4f;
    joinedRecord.serializeJoinMs_ = 10.0f;
    joinedRecord.presentCore_ = 6;
    // A joined start has no frame to be late against, so its value stays out.
    joinedRecord.startAfterGpuEndMs_ = 7.0f;
    joined.overlap_ = joinedRecord;

    IRProfile::InputLatencyFrame unended = latencyFrame(12.0f, 6.0f, 2.0f, 1, false);
    IRProfile::FrameOverlapRecord shortRecord;
    shortRecord.start_ = IRProfile::FrameOverlapStart::SHORT_LEAD;
    shortRecord.hasEstimates_ = true;
    shortRecord.cpuEstimateMs_ = 0.6f;
    shortRecord.gpuEstimateMs_ = 11.0f;
    shortRecord.leadMs_ = 0.114f;
    shortRecord.startWaitMs_ = 9.0f;
    shortRecord.startWaitEndedByCompletion_ = true;
    shortRecord.inputWaitMs_ = 0.02f;
    shortRecord.inputWaits_ = 1;
    shortRecord.startCore_ = 2;
    shortRecord.presented_ = true;
    shortRecord.cpuSampleMs_ = 1.25f;
    shortRecord.cpuEstimateAfterMs_ = 0.665f;
    shortRecord.cpuOnCpuMs_ = 1.0f;
    shortRecord.submitJoinMs_ = 0.125f;
    shortRecord.leftInFlight_ = true;
    shortRecord.presentCore_ = 3;
    shortRecord.precedingEnded_ = true;
    shortRecord.startAfterGpuEndMs_ = -0.125f;
    shortRecord.gpuSampleLimited_ = true;
    unended.overlap_ = shortRecord;

    IRProfile::InputLatencyFrame unpresented = latencyFrame(12.0f, 6.0f, 2.0f, 1);
    IRProfile::FrameOverlapRecord longRecord;
    longRecord.start_ = IRProfile::FrameOverlapStart::LONG_LEAD;
    longRecord.hasEstimates_ = true;
    longRecord.cpuEstimateMs_ = 2.0f;
    longRecord.gpuEstimateMs_ = 11.0f;
    longRecord.leadMs_ = 1.1f;
    longRecord.startWaitMs_ = 4.0f;
    longRecord.presentCore_ = 9;
    unpresented.overlap_ = longRecord;

    // The second frame is submitted 3 ms after its predecessor ended and
    // begins 1 ms before that submission. An unended predecessor leaves the
    // last frame nothing to be measured against.
    noRecord.gpuEndSeconds_ = 1.0;
    joined.gpuEndSeconds_ = 1.005;
    joined.gpuBeginSeconds_ = 1.002;
    unpresented.gpuEndSeconds_ = 1.05;

    report.inputLatency_.frames_ = {noRecord, joined, unended, unpresented};
    const std::string text = writeAndRead(report);

    EXPECT_NE(
        text.find("Steady frame overlap starts: joined=1 unpaced=0 short=1 long=1 of 3\n"),
        std::string::npos
    ) << text;
#if defined(__APPLE__)
    EXPECT_NE(text.find("Steady frame start cores: 2=1 5=1 of 2\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Steady efficiency-core starts:"), std::string::npos) << text;
#else
    EXPECT_EQ(text.find("Steady frame start cores:"), std::string::npos) << text;
    EXPECT_EQ(text.find("Steady efficiency-core starts:"), std::string::npos) << text;
#endif
    EXPECT_NE(
        text.find(
            "--- Frame overlap records (per frame, in order; - = absent) ---\n"
            "frame frame_ms updates staged_bytes in_flight_at_start start cpu_est_ms gpu_est_ms "
            "lead_ms start_wait_ms start_wait_completed input_wait_ms input_waits start_core "
            "drawable_wait_ms cpu_sample_ms cpu_est_after_ms on_cpu_ms submit_join_ms "
            "serialize_join_ms cpu_bound left_in_flight present_core start_after_gpu_end_ms "
            "gpu_sample_limited start_to_submit_ms input_to_present_ms submit_to_end_ms "
            "submit_after_prior_end_ms begin_after_prior_end_ms\n"
            "0 16.0000 1 0 0 - - - - - - - - - - - - - - - - - - - - 4.0000 10.0000 2.0000 - -\n"
            "1 16.0000 0 16 0 joined - - - 3.5000 0 0.0000 0 5 0.2500 0.5000 0.5000 0.4000 "
            "0.0000 10.0000 0 0 6 - - 4.0000 12.0000 2.0000 3.0000 2.0000\n"
            "2 16.0000 1 2048 1 short 0.6000 11.0000 0.1140 9.0000 1 0.0200 1 2 - 1.2500 "
            "0.6650 1.0000 0.1250 0.0000 0 1 3 -0.1250 1 - - - - -\n"
            "3 16.0000 1 4 1 long 2.0000 11.0000 1.1000 4.0000 0 0.0000 0 - - - - - - - - - - - - "
            "4.0000 12.0000 2.0000 - -\n"
        ),
        std::string::npos
    ) << text;
}

// The OpenGL shape: no on-CPU time, no core numbers and no drawable. A queued
// frame's submission precedes its predecessor's end, so the column is signed.
TEST(InputLatencyReport, AnOpenGLOverlapRecordMarksUnmeasuredFieldsAndSignsTheQueue) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(2, 18.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    IRProfile::FrameOverlapRecord record;
    record.start_ = IRProfile::FrameOverlapStart::SHORT_LEAD;
    record.hasEstimates_ = true;
    record.cpuEstimateMs_ = 1.5f;
    record.gpuEstimateMs_ = 17.0f;
    record.leadMs_ = 0.5f;
    record.startWaitMs_ = 15.0f;
    record.presented_ = true;
    record.cpuSampleMs_ = 2.0f;
    record.cpuEstimateAfterMs_ = 1.5f;
    record.submitJoinMs_ = 0.25f;
    record.leftInFlight_ = true;
    IRProfile::InputLatencyFrame first = latencyFrame(20.0f, 19.0f, 17.0f, 1);
    first.startToSubmitMs_ = 2.0f;
    first.overlap_ = record;
    first.gpuEndSeconds_ = 1.0;
    IRProfile::InputLatencyFrame queued = first;
    queued.gpuEndSeconds_ = 1.0165;
    queued.gpuBeginSeconds_ = 1.0;
    report.inputLatency_.frames_ = {first, queued};
    const std::string text = writeAndRead(report);

    EXPECT_NE(
        text.find(
            "0 18.0000 - - 1 short 1.5000 17.0000 0.5000 15.0000 0 0.0000 0 - - 2.0000 1.5000 - "
            "0.2500 0.0000 0 1 - - - 2.0000 20.0000 17.0000 - -\n"
            "1 18.0000 - - 1 short 1.5000 17.0000 0.5000 15.0000 0 0.0000 0 - - 2.0000 1.5000 - "
            "0.2500 0.0000 0 1 - - - 2.0000 20.0000 17.0000 -0.5000 0.0000\n"
        ),
        std::string::npos
    ) << text;
}

TEST(ProfileCpuTopology, ClassifiesOnlyTheValidatedM4MaxLayout) {
    const IRProfile::CpuPerformanceTopology
        m4Max{"Apple M4 Max", "Performance", "Efficiency", 10, 4, 2};
    ASSERT_TRUE(IRProfile::efficiencyCoreIdsForTopology(m4Max).has_value());
    EXPECT_EQ(*IRProfile::efficiencyCoreIdsForTopology(m4Max), (std::vector<int16_t>{0, 1, 2, 3}));

    IRProfile::CpuPerformanceTopology otherBrand = m4Max;
    otherBrand.brand_ = "Apple M4 Pro";
    EXPECT_FALSE(IRProfile::efficiencyCoreIdsForTopology(otherBrand).has_value());

    IRProfile::CpuPerformanceTopology otherCounts = m4Max;
    otherCounts.level0LogicalCpus_ = 12;
    EXPECT_FALSE(IRProfile::efficiencyCoreIdsForTopology(otherCounts).has_value());

    IRProfile::CpuPerformanceTopology oneLevel = m4Max;
    oneLevel.performanceLevels_ = 1;
    EXPECT_FALSE(IRProfile::efficiencyCoreIdsForTopology(oneLevel).has_value());
}

// A window restarted inside RENDER loses that frame's latency record but keeps
// its frame time, so each record would sit beside its predecessor's series.
TEST(InputLatencyReport, FewerLatencyRecordsThanTimedFramesWritesNoOverlapRows) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_ = {16.0f, 11.0f, 12.0f, 13.0f};
    report.frameUpdateTicks_ = {1, 0, 1, 1};
    report.frameStagedBytes_ = {8, 2048, 2048, 2048};
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    IRProfile::InputLatencyFrame frame = latencyFrame(10.0f, 6.0f, 2.0f, 1);
    frame.overlap_ = IRProfile::FrameOverlapRecord{};
    report.inputLatency_.frames_.assign(3, frame);
    const std::string text = writeAndRead(report);

    EXPECT_EQ(text.find("--- Frame overlap records (per frame"), std::string::npos) << text;
    EXPECT_NE(
        text.find("--- Frame overlap records: not written, 3 latency records for 4 timed frames"),
        std::string::npos
    ) << text;
}

// A loop that stops after RENDER keeps a latency record with no frame time;
// the trailing record has no row and every earlier row keeps its frame.
TEST(InputLatencyReport, ATrailingLatencyRecordPastTheTimedFramesIsDropped) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_ = {11.0f, 12.0f};
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    IRProfile::InputLatencyFrame frame = latencyFrame(10.0f, 6.0f, 2.0f, 1);
    frame.overlap_ = IRProfile::FrameOverlapRecord{};
    report.inputLatency_.frames_.assign(3, frame);
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("\n0 11.0000 "), std::string::npos) << text;
    EXPECT_NE(text.find("\n1 12.0000 "), std::string::npos) << text;
    EXPECT_EQ(text.find("\n2 "), std::string::npos) << text;
#if defined(__APPLE__)
    EXPECT_NE(text.find("Steady frame start cores: not measured\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Steady efficiency-core starts: not measured\n"), std::string::npos)
        << text;
#else
    EXPECT_EQ(text.find("Steady frame start cores:"), std::string::npos) << text;
#endif
}

TEST(InputLatencyReport, ARunWithoutOverlapRecordsWritesNoOverlapRows) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(4, 16.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    report.inputLatency_.frames_.assign(4, latencyFrame(10.0f, 6.0f, 2.0f, 1));
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("--- Input to present"), std::string::npos) << text;
    EXPECT_EQ(text.find("overlap starts"), std::string::npos) << text;
    EXPECT_EQ(text.find("Frame overlap records"), std::string::npos) << text;
}

TEST(InputLatencyReport, ADeviceWithoutFrameEndsIsNotMeasuredRatherThanZero) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(4, 16.0f);
    const std::string text = writeAndRead(report);

    EXPECT_NE(
        text.find(
            "--- Input latency ---\nEnd event: not measured\n"
            "Stale pick input ticks: 0\n"
            "Frames in flight at frame start: not measured\n"
        ),
        std::string::npos
    ) << text;
    EXPECT_EQ(text.find("input_to_present_ms"), std::string::npos) << text;
    EXPECT_EQ(text.find("--- Input to present"), std::string::npos) << text;
}

TEST(InputLatencyReport, ARunWithNoEndedFrameSaysSo) {
    IRProfile::ProfileReport report;
    report.frameTimesMs_.assign(4, 16.0f);
    report.inputLatency_.endEvent_ = IRProfile::FrameEndEvent::GPU_COMPLETE;
    report.inputLatency_.frames_.assign(4, latencyFrame(0.0f, 0.0f, 0.0f, 0, false));
    const std::string text = writeAndRead(report);

    EXPECT_NE(text.find("samples=0\ninput_to_present_ms: no samples\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Frames in flight at frame start: max=0\n"), std::string::npos) << text;
}

} // namespace
