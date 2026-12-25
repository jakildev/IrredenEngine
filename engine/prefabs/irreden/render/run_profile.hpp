#ifndef RUN_PROFILE_H
#define RUN_PROFILE_H

#include <irreden/ir_math.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/profile/profile_report.hpp>
#include <irreden/render/gpu_stage_timing.hpp>

#include <string>
#include <utility>

namespace IRRender {

// Every render run accumulator is reset and appended through this pair.
inline void resetRunProfile() {
    buildLightOcclusionGridTiming().reset();
    computeLightVolumeTiming().reset();
    fogLosBuildTiming().reset();
    fogWindowGatherTiming().reset();
    voxelCullAccumulator().reset();
    renderRunWitness().reset();
    resetGpuStageAccumulators();
}

inline void appendRunProfile(IRProfile::ProfileReport &report) {
    const auto appendPhase = [&report](const char *name, const CpuPhaseTiming &phase) {
        report.cpuPhases_.push_back({name, phase.totalMs_, phase.maxMs_, phase.sampleCount_});
    };

    const auto &occlusionGrid = buildLightOcclusionGridTiming();
    appendPhase("BuildLightOcclusionGrid::Clear", occlusionGrid.clear_);
    appendPhase("BuildLightOcclusionGrid::Refresh", occlusionGrid.refresh_);
    appendPhase("BuildLightOcclusionGrid::Visit", occlusionGrid.visit_);
    appendPhase("BuildLightOcclusionGrid::Upload", occlusionGrid.upload_);

    const auto &lightVolume = computeLightVolumeTiming();
    appendPhase("ComputeLightVolume::Clear", lightVolume.clear_);
    appendPhase("ComputeLightVolume::Populate", lightVolume.populate_);
    appendPhase("ComputeLightVolume::Upload", lightVolume.upload_);

    appendPhase("FogLosBuild::Build", fogLosBuildTiming().build_);
    appendPhase("FogLosBuild::Upload", fogLosBuildTiming().upload_);
    appendPhase("FogWindowGather", fogWindowGatherTiming().gather_);

    auto &witness = renderRunWitness();
    appendPhase("PerAxisCanvas::Allocate", witness.perAxisAllocate_);
    appendPhase("PerAxisCanvas::Release", witness.perAxisRelease_);
    appendPhase("PerAxisCanvas::Park", witness.perAxisPark_);
    appendPhase("PerAxisCanvas::Unpark", witness.perAxisUnpark_);

    report.voxelCullStats_ = voxelCullAccumulator();
    report.lightOcclusionChunkStats_ = occlusionGrid;

    // degrees(1.0f) is the folded 180/pi ratio; degrees(x) multiplies first and
    // rounds differently.
    report.witness_.yawFirstDeg_ = witness.yawFirst_ * IRMath::degrees(1.0f);
    report.witness_.yawLastDeg_ = witness.yawLast_ * IRMath::degrees(1.0f);
    report.witness_.yawTravelDeg_ = witness.yawTravel_ * IRMath::degrees(1.0f);
    report.witness_.zoomFirst_ = witness.zoomFirst_;
    report.witness_.zoomLast_ = witness.zoomLast_;
    report.witness_.zoomMin_ = witness.zoomMin_;
    report.witness_.zoomMax_ = witness.zoomMax_;
    report.witness_.poseSamples_ = witness.poseSamples_;
    report.witness_.explicitPivotSamples_ = witness.explicitPivotSamples_;
    report.witness_.rejectionCandidates_ = witness.rejectionCandidates_;
    report.witness_.rejectionUnsampled_ = witness.rejectionUnsampled_;
    report.witness_.rejectionHidden_ = witness.rejectionHidden_;
    report.witness_.rejectionSurviving_ = witness.rejectionSurviving_;
    report.witness_.censusSamples_ = witness.censusSamples_;
    report.witness_.censusRecords_ = witness.censusRecords_;
    report.witness_.censusOwners_ = witness.censusOwners_;
    report.witness_.censusInterior_ = witness.censusInterior_;
    report.witness_.censusUnsampled_ = witness.censusUnsampled_;
    report.witness_.overflowSamples_ = witness.overflowSamples_;
    report.witness_.maxOverflowEntries_ = witness.maxOverflowEntries_;
    report.witness_.maxOverflowDropped_ = witness.maxOverflowDropped_;
    report.witness_.maxStoreDropped_ = witness.maxStoreDropped_;
    report.witness_.overflowCap_ = witness.overflowCap_;
    const auto summarizeUploads = [](const VoxelUploadBytes &uploads) {
        IRProfile::VoxelUploadSummary summary;
        summary.firstFrameBytes_ = uploads.firstFrame_;
        summary.laterMeanBytes_ = uploads.frames_ > 1 ? static_cast<double>(uploads.laterSum_) /
                                                            static_cast<double>(uploads.frames_ - 1)
                                                      : 0.0;
        summary.laterMaxBytes_ = uploads.laterMax_;
        summary.frames_ = uploads.frames_;
        return summary;
    };
    report.witness_.recordUploads_ = summarizeUploads(witness.recordUploads_);
    report.witness_.maskUploads_ = summarizeUploads(witness.maskUploads_);

    witness.closePoolFrame();
    report.witness_.chunkGate_ = witness.chunkGate_;
    const IRPrefab::Static::Stats residents = IRPrefab::Static::stats();
    report.staticResidents_.static_ = residents.static_;
    report.staticResidents_.settling_ = residents.settling_;
    report.staticResidents_.settled_ = residents.settled_;
    report.staticResidents_.promoted_ = residents.counters_.promoted_;
    report.staticResidents_.thawed_ = residents.counters_.thawed_;
    report.staticResidents_.resettled_ = residents.counters_.resettled_;
    report.staticResidents_.restarted_ = residents.counters_.restarted_;
    report.staticResidents_.held_ = residents.counters_.held_;
    report.staticResidents_.heldByGlobal_ = residents.counters_.heldByGlobal_;
    report.staticResidents_.refused_ = residents.counters_.refused_;
    report.staticResidents_.promotionMsMax_ = residents.counters_.promotionMsMax_;
    report.staticResidents_.drainMsMax_ = residents.counters_.drainMsMax_;
    report.staticResidents_.positionBytes_ = witness.positionBytes_;
    report.staticResidents_.maxFramePositionBytes_ = witness.maxFramePositionBytes_;
    report.staticResidents_.positionUploadFrames_ = witness.positionUploadFrames_;
    report.staticResidents_.positionCopies_ = witness.positionCopies_;
    report.staticResidents_.maxFramePositionCopies_ = witness.maxFramePositionCopies_;
    report.staticResidents_.positionCopiesSupported_ = witness.positionCopiesSupported_;
    report.staticResidents_.cullSlots_ = witness.cullSlots_;
    report.staticResidents_.maxFrameCullSlots_ = witness.maxFrameCullSlots_;
    report.staticResidents_.cullRebuildFrames_ = witness.cullRebuildFrames_;
    report.staticResidents_.cullWholeCacheSlots_ = witness.cullWholeCacheSlots_;
    report.staticResidents_.cullWholeCacheFrames_ = witness.cullWholeCacheFrames_;
    report.staticResidents_.cullWriteNotifications_ = witness.cullWriteNotifications_;
    report.staticResidents_.cullWriteFrames_ = witness.cullWriteFrames_;
    report.staticResidents_.poolFrames_ = witness.poolFrames_;

    if (!gpuStageTiming().enabled_ || report.totalFrames_ == 0) {
        return;
    }
    const auto &accumulators = gpuStageAccumulators();
    const auto &registry = gpuStageRegistry();
    for (std::size_t i = 0; i < registry.size(); ++i) {
        const auto &accumulator = accumulators[i];
        IRProfile::GpuStageEntry stage;
        stage.name_ = std::string(registry[i].name_);
        stage.totalMs_ = static_cast<float>(accumulator.sumMs_);
        stage.minMs_ = accumulator.minMs_;
        stage.maxMs_ = accumulator.maxMs_;
        stage.sampleCount_ = accumulator.sampleCount_;
        stage.windowTotalMs_ = static_cast<float>(accumulator.window_.sumMs_);
        stage.windowMinMs_ = accumulator.window_.minMs_;
        stage.windowMaxMs_ = accumulator.window_.maxMs_;
        stage.windowSampleCount_ = accumulator.window_.sampleCount_;
        report.gpuStages_.push_back(std::move(stage));
    }
}

} // namespace IRRender

#endif /* RUN_PROFILE_H */
