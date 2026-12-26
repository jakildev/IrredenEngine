#ifndef GPU_STAGE_TIMING_H
#define GPU_STAGE_TIMING_H

#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>

#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/profile/profile_report.hpp>
#include <irreden/render/render_device.hpp>

namespace IRRender {

inline constexpr float kFrameTimeBudgetMs = 1000.0f / 60.0f;

// Number of named GPU stages in `gpuStageRegistry()`. Single source of truth
// for both the registry array and the parallel per-stage accumulator array.
inline constexpr std::size_t kGpuStageCount = 57;

struct GpuStageTiming {
    float canvasClearMs_ = 0.0f;
    float voxelCompactMs_ = 0.0f;
    float voxelStage1Ms_ = 0.0f;
    float voxelCardinalOcclusionMs_ = 0.0f;
    float voxelCardinalElectMs_ = 0.0f;
    float voxelStage2Ms_ = 0.0f;
    float voxelSunFacesMs_ = 0.0f;
    // Per-axis rows retain the latest resolved invocation, including while
    // cardinal rendering parks their producers. No new sample is not zero cost.
    float voxelPerAxisStoreMs_ = 0.0f;
    float voxelPerAxisOverflowMs_ = 0.0f;
    float voxelPerAxisFinalizeMs_ = 0.0f;
    float perAxisCellCompactMs_ = 0.0f;
    float computeVoxelAoPerAxisMs_ = 0.0f;
    float lightingPerAxisMs_ = 0.0f;
    float lightingOverflowMs_ = 0.0f;
    float fogPerAxisMs_ = 0.0f;
    float fogOverflowMs_ = 0.0f;
    float perAxisScatterMs_ = 0.0f;
    float shapeCompactMs_ = 0.0f;
    float shapePass0Ms_ = 0.0f;
    float shapePass1Ms_ = 0.0f;
    float shapeOwnerClearMs_ = 0.0f;
    float shapeDepthMs_ = 0.0f;
    float shapeOwnerElectMs_ = 0.0f;
    float shapePublishMs_ = 0.0f;
    float shapeSunCastMs_ = 0.0f;
    float shapeCastClearMs_ = 0.0f;
    float shapeCastBoxesMs_ = 0.0f;
    float shapeCastFallbackMs_ = 0.0f;
    float shapeCastResolveMs_ = 0.0f;
    float shapeCastBakeMs_ = 0.0f;
    float textToTrixelMs_ = 0.0f;
    float canvasDrawMs_ = 0.0f;
    float updateGpuParticlesMs_ = 0.0f;
    float voxelWinnerCountMs_ = 0.0f;
    float revoxelizeDetachedMs_ = 0.0f;
    float updateVoxelPositionsMs_ = 0.0f;
    float screenTextMs_ = 0.0f;
    float screenTextToFbMs_ = 0.0f;
    float buildLightOcclusionGridMs_ = 0.0f;
    float computeVoxelAoMs_ = 0.0f;
    float bakeSunShadowMapMs_ = 0.0f;
    float computeSunShadowMs_ = 0.0f;
    float computeLightVolumeMs_ = 0.0f;
    float lightingToTrixelMs_ = 0.0f;
    float fogToTrixelMs_ = 0.0f;
    float trixelToTrixelMs_ = 0.0f;
    float trixelToFbMs_ = 0.0f;
    float cardinalSurfaceFbMs_ = 0.0f;
    float perAxisSurfaceFbMs_ = 0.0f;
    float entityCanvasToFbMs_ = 0.0f;
    float resolvePerAxisScreenDepthMs_ = 0.0f;
    float fbToScreenMs_ = 0.0f;
    float guiToScreenMs_ = 0.0f;
    // Zeroed by FRAMEBUFFER_GLITCH on every off frame: an off frame does no
    // work, so the live row must not keep the last enabled sample.
    float framebufferGlitchMs_ = 0.0f;
    // Zeroed by FRAMEBUFFER_POST_EFFECTS on every frame with no effect on.
    float framebufferPostEffectsMs_ = 0.0f;
    // Zeroed by TRIXEL_GLITCH on every frame with no active subject.
    float trixelGlitchMs_ = 0.0f;
    // Zeroed when TRIXEL_GLITCH has no live per-axis route.
    float trixelGlitchPerAxisMs_ = 0.0f;
    std::uint32_t visibleShapeCount_ = 0;
    std::uint32_t shapeGroupsZ_ = 0;
    // Last sampled compact dispatch; axis entries count repeated face routes.
    std::uint32_t visibleVoxelCount_ = 0;
    std::uint32_t totalVoxelCount_ = 0;
    std::uint32_t axisEntryCount_ = 0;
    // Pool slots admitted to the finite sun-face bake by the frame's
    // frustum-only chunk mask. Unlike visibleVoxelCount_, this includes every
    // slot in an admitted chunk and is never reduced by the occlusion pre-pass.
    std::uint32_t sunFaceAdmittedVoxelCount_ = 0;
    // Shadow-feeder (struct 1) survivors from the same prior-frame readback —
    // the shadow-feeder tail population targeted by the domain-widened cull.
    // 0 whenever shadows are off / per-axis split active (feeders
    // exist only on the single-canvas path).
    std::uint32_t feederVoxelCount_ = 0;
    // Light-gather diagnostic. Populated by COMPUTE_LIGHT_VOLUME each
    // frame: `lightsSeeded_` = sources written to the seed SSBO (in-window
    // plus boundary-discounted), `lightsEligible_` = non-directional
    // canvas-scoped sources considered. eligible − seeded = sources whose
    // influence cannot reach the camera-anchored volume window.
    std::uint32_t lightsSeeded_ = 0;
    std::uint32_t lightsEligible_ = 0;
    // Shadow-feeder diagnostic. Populated by BAKE_SUN_SHADOW_MAP
    // each frame: `worldPlacedCasterCount_` = world-placed detached
    // re-voxelize canvases gathered for the cast resolve
    // (`gatherWorldPlacedCasters()`); `shadowFeederMin_`/`Max_` = the
    // iso-space AABB (shared cull viewport widened toward the sun by
    // `kSunShadowMaxDistance`, gated off when shadows are disabled) that
    // determines which off-screen casters still feed the bake.
    std::uint32_t worldPlacedCasterCount_ = 0;
    IRMath::vec2 shadowFeederMin_ = IRMath::vec2(0.0f);
    IRMath::vec2 shadowFeederMax_ = IRMath::vec2(0.0f);
    // Only flipped between frames by Lua on the main thread (Lua runs in
    // INPUT/UPDATE, never RENDER). Stable across the RENDER pipeline, so
    // probes can read `enabled_` twice and rely on both values matching.
    bool enabled_ = false;
    // Compatibility fallback using finish()-bracketed timing. Keep this off for
    // throughput runs; use it only for A/B checks.
    bool legacyFinishTiming_ = false;
};

inline GpuStageTiming &gpuStageTiming() {
    static GpuStageTiming instance;
    return instance;
}

using SteadyClock = std::chrono::steady_clock;
using TimePoint = SteadyClock::time_point;

inline float elapsedMs(TimePoint start, TimePoint end) {
    return std::chrono::duration<float, std::milli>(end - start).count();
}

// `budgetShare_` values do not sum to 1.0 — they are per-pass soft
// budgets reflecting the relative weight of each pass at current
// scales. A pass exceeding its share is flagged as over-budget; the
// absolute 16.67 ms frame limit is a separate top-line check.
struct GpuStageInfo {
    std::string_view name_;
    float GpuStageTiming::*field_;
    float budgetShare_;
};

struct CpuPhaseTiming {
    double totalMs_ = 0.0;
    double maxMs_ = 0.0;
    std::uint32_t sampleCount_ = 0;

    void record(double ms) {
        totalMs_ += ms;
        maxMs_ = IRMath::max(maxMs_, ms);
        ++sampleCount_;
    }

    void reset() {
        totalMs_ = 0.0;
        maxMs_ = 0.0;
        sampleCount_ = 0;
    }
};

struct ComputeLightVolumeTiming {
    CpuPhaseTiming clear_;
    CpuPhaseTiming populate_;
    CpuPhaseTiming upload_;

    void reset() {
        clear_.reset();
        populate_.reset();
        upload_.reset();
    }
};

inline ComputeLightVolumeTiming &computeLightVolumeTiming() {
    static ComputeLightVolumeTiming instance;
    return instance;
}

struct BuildLightOcclusionGridTiming : IRProfile::LightOcclusionChunkStatsSummary {
    CpuPhaseTiming clear_;
    CpuPhaseTiming refresh_;
    CpuPhaseTiming visit_;
    CpuPhaseTiming upload_;
    void recordChunks(
        std::uint32_t visited,
        std::uint32_t total,
        std::uint32_t staleVisited = 0,
        std::uint32_t worldBoundsRebuilt = 0
    ) {
        visitedSum_ += visited;
        totalSum_ += total;
        staleVisitedSum_ += staleVisited;
        worldBoundsRebuiltSum_ += worldBoundsRebuilt;
        maxVisited_ = IRMath::max(maxVisited_, visited);
        maxTotal_ = IRMath::max(maxTotal_, total);
        maxStaleVisited_ = IRMath::max(maxStaleVisited_, staleVisited);
        maxWorldBoundsRebuilt_ = IRMath::max(maxWorldBoundsRebuilt_, worldBoundsRebuilt);
        ++sampleCount_;
    }

    void reset() {
        *this = BuildLightOcclusionGridTiming{};
    }
};

inline BuildLightOcclusionGridTiming &buildLightOcclusionGridTiming() {
    static BuildLightOcclusionGridTiming instance;
    return instance;
}

// `FOG_LOS_BUILD`'s two halves: the CPU column-field build and the LOS
// texture upload. The system row covers both.
struct FogLosBuildTiming {
    CpuPhaseTiming build_;
    CpuPhaseTiming upload_;

    void reset() {
        build_.reset();
        upload_.reset();
    }
};

inline FogLosBuildTiming &fogLosBuildTiming() {
    static FogLosBuildTiming instance;
    return instance;
}

// `VOXEL_TO_TRIXEL_STAGE_1`'s fog window gather: the pending drain, the
// re-expansion and upload of the planned rectangles, and the region eviction
// a window move triggers. One sample per gather call (two per frame on a
// scene with a world-placed detached canvas).
struct FogWindowGatherTiming {
    CpuPhaseTiming gather_;

    void reset() {
        gather_.reset();
    }
};

inline FogWindowGatherTiming &fogWindowGatherTiming() {
    static FogWindowGatherTiming instance;
    return instance;
}

class ScopedCpuPhaseTimer {
  public:
    explicit ScopedCpuPhaseTimer(CpuPhaseTiming &timing)
        : m_timing{timing}
        , m_start{std::chrono::steady_clock::now()} {}

    ~ScopedCpuPhaseTimer() {
        const auto end = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration<double, std::milli>(end - m_start);
        m_timing.record(elapsed.count());
    }

  private:
    CpuPhaseTiming &m_timing;
    std::chrono::steady_clock::time_point m_start;
};

// Samples are compact dispatches, not frame totals: shared buffers can pass
// between canvases within a frame. Visible and feeder are disjoint source
// candidates; axis entries count repeated per-axis list work.
struct VoxelCullAccumulator : IRProfile::VoxelCullStatsSummary {
    void record(
        std::uint32_t visible,
        std::uint32_t total,
        std::uint32_t feeder,
        std::uint32_t axisEntries = 0,
        std::uint32_t sunFaceAdmitted = 0
    ) {
        visibleSum_ += visible;
        totalSum_ += total;
        feederSum_ += feeder;
        axisEntrySum_ += axisEntries;
        sunFaceAdmittedSum_ += sunFaceAdmitted;
        maxAxisEntries_ = IRMath::max(maxAxisEntries_, axisEntries);
        maxSunFaceAdmitted_ = IRMath::max(maxSunFaceAdmitted_, sunFaceAdmitted);
        maxVisible_ = IRMath::max(maxVisible_, visible);
        maxTotal_ = IRMath::max(maxTotal_, total);
        maxFeeder_ = IRMath::max(maxFeeder_, feeder);
        ++sampleCount_;
    }

    void recordWinners(std::uint32_t winners, std::uint32_t candidates) {
        IR_ASSERT(winners <= candidates, "Winners exceed admitted voxels");
        winnersSum_ += winners;
        winnerCandidatesSum_ += candidates;
        maxWinners_ = IRMath::max(maxWinners_, winners);
        ++winnerSampleCount_;
    }

    void reset() {
        *this = VoxelCullAccumulator{};
    }
};

inline VoxelCullAccumulator &voxelCullAccumulator() {
    static VoxelCullAccumulator instance;
    return instance;
}

// Per-frame byte counts of one upload stream: the first recorded frame alone,
// then the sum and maximum of every later frame.
struct VoxelUploadBytes {
    std::uint64_t firstFrame_ = 0;
    std::uint64_t laterSum_ = 0;
    std::uint64_t laterMax_ = 0;
    std::uint32_t frames_ = 0;

    void record(std::uint64_t bytes) {
        if (frames_ == 0) {
            firstFrame_ = bytes;
        } else {
            laterSum_ += bytes;
            laterMax_ = IRMath::max(laterMax_, bytes);
        }
        ++frames_;
    }
};

// What a profile report vouches for in a build that logs nothing: the camera
// pose the voxel pass rendered at and the per-axis overflow lane's worst
// frame. Recorded every frame, independent of stage timing. Yaw is radians in
// [-π, π); travel sums the wrapped per-frame yaw change, so a static pose
// reads 0 and a sweep reads its arc across the ±π seam. Overflow samples stay
// 0 at a cardinal pose, where the per-axis canvases are not live. The overflow
// counters are read one frame late: the first sample after an allocation is
// the zero-seeded block, the first after an unpark is the last frame before the
// park, and the last rotating frame before a release or exit is never read.
// Unsynchronized: every writer is reached from VOXEL_TO_TRIXEL_STAGE_1, which
// runs serially on the main thread.
struct RenderRunWitness {
    float yawFirst_ = 0.0f;
    float yawLast_ = 0.0f;
    float yawTravel_ = 0.0f;
    float zoomFirst_ = 0.0f;
    float zoomLast_ = 0.0f;
    float zoomMin_ = 0.0f;
    float zoomMax_ = 0.0f;
    std::uint32_t poseSamples_ = 0;
    // Pose samples rendered with an explicit yaw pivot focus. With the default
    // pivot the part of the world a yaw shows depends on how the run began.
    std::uint32_t explicitPivotSamples_ = 0;
    std::uint32_t overflowSamples_ = 0;
    std::uint32_t maxOverflowEntries_ = 0;
    std::uint32_t maxOverflowDropped_ = 0;
    std::uint32_t maxStoreDropped_ = 0;
    std::uint32_t overflowCap_ = 0;
    // Overflow-lane rejection, from the sampled frame with the most
    // candidates. A candidate is an exposed face that lost its cardinal store
    // cell; it is rejected (no framebuffer sample in its footprint, or hidden
    // behind the occluder prepass), kept as a lane entry, or dropped at the
    // cap. Read one frame late, like the lane's entry and drop counts.
    std::uint32_t rejectionCandidates_ = 0;
    std::uint32_t rejectionUnsampled_ = 0;
    std::uint32_t rejectionHidden_ = 0;
    std::uint32_t rejectionSurviving_ = 0;
    // Overflow-lane owner census: the frame with the most records owning a
    // framebuffer pixel. Sampled only while the census diagnostic is enabled,
    // so the sample count is 0 in an ordinary run.
    std::uint32_t censusSamples_ = 0;
    std::uint32_t censusRecords_ = 0;
    std::uint32_t censusOwners_ = 0;
    std::uint32_t censusInterior_ = 0;
    std::uint32_t censusUnsampled_ = 0;
    // CPU time inside the per-axis set's lifecycle calls, recorded on each
    // transition and not every frame; a GPU driver may defer part of an
    // allocation's cost to first use. Park and unpark are pointer swaps, so
    // their sample counts, not their milliseconds, are the record.
    CpuPhaseTiming perAxisAllocate_;
    CpuPhaseTiming perAxisRelease_;
    CpuPhaseTiming perAxisPark_;
    CpuPhaseTiming perAxisUnpark_;
    // Bytes VOXEL_TO_TRIXEL_STAGE_1 uploaded to the voxel record and
    // active-mask buffers, summed over the frame's pool canvases. The first
    // frame of a run uploads every live prefix; later frames upload the
    // queued ranges, so a frozen scene reads 0 after it.
    VoxelUploadBytes recordUploads_;
    VoxelUploadBytes maskUploads_;
    // Voxel-pool work per rendered frame: bytes submitted to the voxel
    // position buffer; cull-bound slots rebuilt, in total and the part a
    // whole-cache sweep (a camera or full rebuild) rebuilt; and the position
    // and alpha write notifications the cull caches received. The `frame*`
    // fields are the frame in progress; `closePoolFrame` folds them into
    // the run.
    std::uint64_t framePositionBytes_ = 0;
    std::uint64_t framePositionCopies_ = 0;
    std::uint64_t frameCullSlots_ = 0;
    std::uint64_t frameCullWholeCacheSlots_ = 0;
    std::uint64_t frameCullWriteNotifications_ = 0;
    std::uint64_t positionBytes_ = 0;
    std::uint64_t maxFramePositionBytes_ = 0;
    std::uint32_t positionUploadFrames_ = 0;
    std::uint64_t positionCopies_ = 0;
    std::uint64_t maxFramePositionCopies_ = 0;
    bool positionCopiesSupported_ = false;
    std::uint64_t cullSlots_ = 0;
    std::uint64_t maxFrameCullSlots_ = 0;
    std::uint32_t cullRebuildFrames_ = 0;
    std::uint64_t cullWholeCacheSlots_ = 0;
    std::uint32_t cullWholeCacheFrames_ = 0;
    std::uint64_t cullWriteNotifications_ = 0;
    std::uint32_t cullWriteFrames_ = 0;
    std::uint32_t poolFrames_ = 0;
    bool poolFrameOpen_ = false;
    // Chunk visibility gate over the world pool canvases. A detached canvas
    // never queries the gate, so it adds nothing here. `frame*` and the two
    // flags are the frame in progress, folded like the pool work above.
    std::uint64_t frameChunksAdmitted_ = 0;
    std::uint64_t frameChunksTested_ = 0;
    std::uint64_t frameChunksTotal_ = 0;
    std::uint64_t frameSunFaceChunksAdmitted_ = 0;
    bool frameChunkGateRan_ = false;
    bool frameSunFaceChunkGateRan_ = false;
    IRProfile::ChunkGateSummary chunkGate_;

    void openPoolFrame() {
        closePoolFrame();
        poolFrameOpen_ = true;
    }

    void closePoolFrame() {
        if (!poolFrameOpen_) {
            return;
        }
        poolFrameOpen_ = false;
        ++poolFrames_;
        positionBytes_ += framePositionBytes_;
        maxFramePositionBytes_ = IRMath::max(maxFramePositionBytes_, framePositionBytes_);
        positionUploadFrames_ += framePositionBytes_ != 0 ? 1u : 0u;
        positionCopies_ += framePositionCopies_;
        maxFramePositionCopies_ = IRMath::max(maxFramePositionCopies_, framePositionCopies_);
        cullSlots_ += frameCullSlots_;
        maxFrameCullSlots_ = IRMath::max(maxFrameCullSlots_, frameCullSlots_);
        cullRebuildFrames_ += frameCullSlots_ != 0 ? 1u : 0u;
        cullWholeCacheSlots_ += frameCullWholeCacheSlots_;
        cullWholeCacheFrames_ += frameCullWholeCacheSlots_ != 0 ? 1u : 0u;
        cullWriteNotifications_ += frameCullWriteNotifications_;
        cullWriteFrames_ += frameCullWriteNotifications_ != 0 ? 1u : 0u;
        framePositionBytes_ = 0;
        framePositionCopies_ = 0;
        frameCullSlots_ = 0;
        frameCullWholeCacheSlots_ = 0;
        frameCullWriteNotifications_ = 0;
        chunkGate_.admitted_ += frameChunksAdmitted_;
        chunkGate_.tested_ += frameChunksTested_;
        chunkGate_.total_ += frameChunksTotal_;
        chunkGate_.maxFrameAdmitted_ =
            IRMath::max(chunkGate_.maxFrameAdmitted_, frameChunksAdmitted_);
        chunkGate_.maxFrameTotal_ = IRMath::max(chunkGate_.maxFrameTotal_, frameChunksTotal_);
        chunkGate_.frames_ += frameChunkGateRan_ ? 1u : 0u;
        chunkGate_.sunFaceAdmitted_ += frameSunFaceChunksAdmitted_;
        chunkGate_.sunFaceFrames_ += frameSunFaceChunkGateRan_ ? 1u : 0u;
        frameChunksAdmitted_ = 0;
        frameChunksTested_ = 0;
        frameChunksTotal_ = 0;
        frameSunFaceChunksAdmitted_ = 0;
        frameChunkGateRan_ = false;
        frameSunFaceChunkGateRan_ = false;
    }

    // One world canvas's raster and shadow-feeder gate query in the open frame.
    void recordChunkGate(std::uint32_t admitted, std::uint32_t tested, std::uint32_t total) {
        frameChunksAdmitted_ += admitted;
        frameChunksTested_ += tested;
        frameChunksTotal_ += total;
        frameChunkGateRan_ = true;
    }

    // One world canvas's sun-face caster gate query in the open frame.
    void recordSunFaceChunkGate(std::uint32_t admitted) {
        frameSunFaceChunksAdmitted_ += admitted;
        frameSunFaceChunkGateRan_ = true;
    }

    void recordPose(float yaw, float zoom, bool explicitPivot) {
        explicitPivotSamples_ += explicitPivot ? 1u : 0u;
        if (poseSamples_ == 0) {
            yawFirst_ = yaw;
            zoomFirst_ = zoom;
            zoomMin_ = zoom;
            zoomMax_ = zoom;
        } else {
            yawTravel_ += IRMath::abs(IRMath::wrapAnglePi(yaw - yawLast_));
            zoomMin_ = IRMath::min(zoomMin_, zoom);
            zoomMax_ = IRMath::max(zoomMax_, zoom);
        }
        yawLast_ = yaw;
        zoomLast_ = zoom;
        ++poseSamples_;
    }

    void recordVoxelUploads(std::uint64_t recordBytes, std::uint64_t maskBytes) {
        recordUploads_.record(recordBytes);
        maskUploads_.record(maskBytes);
    }

    void recordOverflow(
        std::uint32_t entries, std::uint32_t dropped, std::uint32_t storeDropped, std::uint32_t cap
    ) {
        maxOverflowEntries_ = IRMath::max(maxOverflowEntries_, entries);
        maxOverflowDropped_ = IRMath::max(maxOverflowDropped_, dropped);
        maxStoreDropped_ = IRMath::max(maxStoreDropped_, storeDropped);
        overflowCap_ = cap;
        ++overflowSamples_;
    }

    void recordOverflowRejection(
        std::uint32_t entries, std::uint32_t dropped, std::uint32_t unsampled, std::uint32_t hidden
    ) {
        const std::uint32_t candidates = entries + dropped + unsampled + hidden;
        if (candidates >= rejectionCandidates_) {
            rejectionCandidates_ = candidates;
            rejectionUnsampled_ = unsampled;
            rejectionHidden_ = hidden;
            rejectionSurviving_ = entries;
        }
    }

    // @p owners is an upper bound (it admits a sample in the slack just
    // outside a record's quad); @p interior counts the owners with an owned
    // sample inside the quad proper; @p unsampled counts records whose
    // footprint holds no sample of the raster target.
    void recordOverflowCensus(
        std::uint32_t records, std::uint32_t owners, std::uint32_t interior, std::uint32_t unsampled
    ) {
        if (censusSamples_ == 0 || owners > censusOwners_) {
            censusRecords_ = records;
            censusOwners_ = owners;
            censusInterior_ = interior;
            censusUnsampled_ = unsampled;
        }
        ++censusSamples_;
    }

    void reset() {
        *this = RenderRunWitness{};
    }
};

inline RenderRunWitness &renderRunWitness() {
    static RenderRunWitness instance;
    return instance;
}

struct GpuSampleStats {
    double sumMs_ = 0.0;
    float maxMs_ = 0.0f;
    float minMs_ = 0.0f;
    std::uint32_t sampleCount_ = 0;

    void record(float ms) {
        sumMs_ += ms;
        maxMs_ = IRMath::max(maxMs_, ms);
        minMs_ = sampleCount_ == 0 ? ms : IRMath::min(minMs_, ms);
        ++sampleCount_;
    }
};

// Per-registry sampled-invocation statistics, reset when frame timing is enabled.
// Live fields retain only the latest resolved sample; these accumulators preserve
// the run's sampled mean/range and count. Neither is a sum over all frame work.
// The top-level fields are exclusive time, the stage's cost; `window_` counts
// every resolved invocation, so `window_.sampleCount_ - sampleCount_` is the
// number of invocations whose exclusive time could not be measured.
struct GpuStageAccumulator : GpuSampleStats {
    GpuSampleStats window_;

    void record(const GpuTimestampSample &sample) {
        window_.record(sample.windowMs_);
        if (sample.exclusiveValid_) {
            GpuSampleStats::record(sample.exclusiveMs_);
        }
    }

    void reset() {
        *this = GpuStageAccumulator{};
    }
};

inline std::array<GpuStageAccumulator, kGpuStageCount> &gpuStageAccumulators() {
    static std::array<GpuStageAccumulator, kGpuStageCount> instance{};
    return instance;
}

inline void resetGpuStageAccumulators() {
    for (auto &acc : gpuStageAccumulators()) {
        acc.reset();
    }
}

// Commit one resolved GPU-timing sample for a registry stage: overwrite the
// live last-sample field the perf overlay reads, and feed the running
// accumulator the shutdown profile report drains. Shared by the per-system
// `GpuStageTimingObserver` and the intra-tick `GpuSubStageScope` so both write
// samples through one code path. `registryIndex` is the stage's slot in
// `gpuStageRegistry()` order (== its `gpuStageAccumulators()` index). The live
// field carries exclusive time only; a window-only invocation leaves it as is.
inline void commitGpuStageSample(
    const GpuStageInfo &info, int registryIndex, const GpuTimestampSample &sample
) {
    if (sample.exclusiveValid_) {
        gpuStageTiming().*(info.field_) = sample.exclusiveMs_;
    }
    if (registryIndex >= 0 &&
        static_cast<std::size_t>(registryIndex) < gpuStageAccumulators().size()) {
        gpuStageAccumulators()[registryIndex].record(sample);
    }
}

// Authoritative mapping name → field → budget. `gpu_stage_timing_observer`
// resolves a system's tag against this table; pass the same name to
// `IRRender::tagGpuStage(system, "<name>")` and the observer fills the
// matching `GpuStageTiming::*Ms_` field at end-of-tick.
//
// Every row carries two figures. Exclusive time, the union of the row's own
// encoder intervals, is its cost: the live field and the accumulator's
// top-level statistics. The window, first encoder start to last encoder end,
// holds other rows' work the GPU ran concurrently and is kept beside it
// (`GpuStageAccumulator::window_`); never rank rows by it. An invocation whose
// encoders outnumber the backend's sample capacity resolves a window only.
//
// Per-system mapping (one `GpuStageTimingObserver` fire per `SystemId`):
//   Most remaining names map 1:1 to single-stage systems.
//
// Intra-tick sub-stage rows: VOXEL_TO_TRIXEL_STAGE_1 is NOT tagged for
// the per-system observer. Instead its per-canvas tick brackets each of its
// dispatch groups with a `GpuSubStageScope` (gpu_substage_timing.hpp),
// so these rows are attributed individually rather than bundled:
//   `canvasClear`  ← the per-frame distance-texture clear (blit)
//   `voxelCompact` ← the visibility-compaction dispatch
//   `voxelStage1`  ← the stage-1 raster dispatch only
//   `voxelCardinalOcclusion` ← depth resolve, Hi-Z build, chunk cull and
//                                second compact
//   `voxelCardinalElect` ← single-canvas winner election + storage barrier;
//                           excludes winner allocation, clear and binding setup
//   `voxelStage2`  ← the stage-2 dispatch (runs inside STAGE_1's tick)
// These scopes do not reconstruct the whole tick: initialization, uploads and
// CPU encoding between scopes are excluded. Samples describe invocations, not
// frame totals; live fields hold the last completed sample across canvases.
//
// Per-axis burst sub-rows: COMPUTE_VOXEL_AO,
// LIGHTING_TO_TRIXEL, and TRIXEL_TO_FRAMEBUFFER are likewise NOT tagged for
// the per-system observer; each brackets its dispatch groups with
// GpuSubStageScopes so the rotating-only per-axis work is attributed
// separately from the always-on main-canvas work:
//   `computeVoxelAO`        ← the main-canvas AO dispatch ONLY
//   `computeVoxelAoPerAxis` ← the 3 per-axis AO dispatches
//   `lightingToTrixel`      ← the main-canvas lighting dispatch ONLY
//   `lightingPerAxis`       ← the 3 per-axis relight dispatches
//   `lightingOverflow`      ← the overflow-face relight dispatch
//   `fogPerAxis`            ← the 3 per-axis fog dispatches
//   `fogOverflow`           ← the overflow-face fog dispatch
//   `trixelToFb`            ← gathers without cardinal surface lighting
//   `cardinalSurfaceFb`     ← gathers with cardinal surface lighting
//   `perAxisSurfaceFb`      ← per-axis scatter with surface lighting
//   `perAxisScatter`        ← per-axis scatter without surface lighting
// and VOXEL_TO_TRIXEL_STAGE_1's rotating-only per-axis dispatch groups get
// their own rows (phases per docs/design/per-axis-trixel-canvas-rotation.md
// §"The overflow lane"):
//   `voxelPerAxisStore`     ← per-axis clears + cardinal stores ×3
//   `voxelPerAxisFinalize`  ← winner election + stage-2 ×3
//   `perAxisCellCompact`    ← the occupied-cell compaction + finalize
//                             dispatches feeding every per-axis consumer
//   `voxelPerAxisOverflow`  ← occluder prepass + pyramid, overflow append ×3,
//                             canonical sort
// Cardinal frames produce no per-axis samples. Live fields retain earlier
// resolved values; compare sampled counts and scopes before attributing a yaw delta.
//
// FRAMEBUFFER_GLITCH is untagged too: `framebufferGlitch` brackets its
// hold-tick history copy plus the fullscreen draw that replaces the
// main framebuffer's screen blit on enabled frames.
// FRAMEBUFFER_POST_EFFECTS likewise: `framebufferPostEffects` brackets its
// frame-data upload and every blur, bloom and resolve draw. TRIXEL_GLITCH too:
// `trixelGlitch` brackets its tick-start history copies and its canvas
// dispatch; `trixelGlitchPerAxis` owns the corresponding per-axis copies and
// compacted-cell dispatches.
//
// SDF scopes are non-nested and per canvas: owner clear, depth, owner election,
// publication and separate analytic clear/box/fallback/resolve/bake scopes.
// CPU encoding between scopes and
// canvas initialization clears are excluded. Multi-canvas samples are not totals.
// shapePass0, shapePass1, shapeSunCast and shapeCompact retain public fields but have
// no writer; historical shapePass1 bundle values are not comparable to a sub-row.
inline const std::array<GpuStageInfo, kGpuStageCount> &gpuStageRegistry() {
    static const std::array<GpuStageInfo, kGpuStageCount> registry{{
        {"canvasClear", &GpuStageTiming::canvasClearMs_, 0.05f},
        {"voxelCompact", &GpuStageTiming::voxelCompactMs_, 0.10f},
        {"voxelStage1", &GpuStageTiming::voxelStage1Ms_, 0.20f},
        {"voxelCardinalOcclusion", &GpuStageTiming::voxelCardinalOcclusionMs_, 0.0f},
        {"voxelCardinalElect", &GpuStageTiming::voxelCardinalElectMs_, 0.0f},
        {"voxelStage2", &GpuStageTiming::voxelStage2Ms_, 0.15f},
        {"voxelSunFaces", &GpuStageTiming::voxelSunFacesMs_, 0.0f},
        {"voxelPerAxisStore", &GpuStageTiming::voxelPerAxisStoreMs_, 0.10f},
        {"voxelPerAxisOverflow", &GpuStageTiming::voxelPerAxisOverflowMs_, 0.05f},
        {"voxelPerAxisFinalize", &GpuStageTiming::voxelPerAxisFinalizeMs_, 0.10f},
        {"perAxisCellCompact", &GpuStageTiming::perAxisCellCompactMs_, 0.05f},
        {"computeVoxelAoPerAxis", &GpuStageTiming::computeVoxelAoPerAxisMs_, 0.05f},
        {"lightingPerAxis", &GpuStageTiming::lightingPerAxisMs_, 0.05f},
        {"lightingOverflow", &GpuStageTiming::lightingOverflowMs_, 0.05f},
        {"fogPerAxis", &GpuStageTiming::fogPerAxisMs_, 0.05f},
        {"fogOverflow", &GpuStageTiming::fogOverflowMs_, 0.05f},
        {"perAxisScatter", &GpuStageTiming::perAxisScatterMs_, 0.10f},
        {"shapeCompact", &GpuStageTiming::shapeCompactMs_, 0.05f},
        {"shapePass0", &GpuStageTiming::shapePass0Ms_, 0.10f},
        {"shapePass1", &GpuStageTiming::shapePass1Ms_, 0.10f},
        {"shapeOwnerClear", &GpuStageTiming::shapeOwnerClearMs_, 0.0f},
        {"shapeDepth", &GpuStageTiming::shapeDepthMs_, 0.0f},
        {"shapeOwnerElect", &GpuStageTiming::shapeOwnerElectMs_, 0.0f},
        {"shapePublish", &GpuStageTiming::shapePublishMs_, 0.0f},
        {"shapeSunCast", &GpuStageTiming::shapeSunCastMs_, 0.0f},
        {"shapeCastClear", &GpuStageTiming::shapeCastClearMs_, 0.0f},
        {"shapeCastBoxes", &GpuStageTiming::shapeCastBoxesMs_, 0.0f},
        {"shapeCastFallback", &GpuStageTiming::shapeCastFallbackMs_, 0.0f},
        {"shapeCastResolve", &GpuStageTiming::shapeCastResolveMs_, 0.0f},
        {"shapeCastBake", &GpuStageTiming::shapeCastBakeMs_, 0.0f},
        {"textToTrixel", &GpuStageTiming::textToTrixelMs_, 0.05f},
        {"canvasDraw", &GpuStageTiming::canvasDrawMs_, 0.05f},
        {"updateGpuParticles", &GpuStageTiming::updateGpuParticlesMs_, 0.05f},
        {"voxelWinnerCount", &GpuStageTiming::voxelWinnerCountMs_, 0.0f},
        {"revoxelizeDetached", &GpuStageTiming::revoxelizeDetachedMs_, 0.0f},
        {"updateVoxelPositions", &GpuStageTiming::updateVoxelPositionsMs_, 0.0f},
        {"screenText", &GpuStageTiming::screenTextMs_, 0.05f},
        {"screenTextToFb", &GpuStageTiming::screenTextToFbMs_, 0.05f},
        {"buildLightOcclusionGrid", &GpuStageTiming::buildLightOcclusionGridMs_, 0.10f},
        {"computeVoxelAO", &GpuStageTiming::computeVoxelAoMs_, 0.10f},
        {"bakeSunShadowMap", &GpuStageTiming::bakeSunShadowMapMs_, 0.10f},
        {"computeSunShadow", &GpuStageTiming::computeSunShadowMs_, 0.10f},
        {"computeLightVolume", &GpuStageTiming::computeLightVolumeMs_, 0.10f},
        {"lightingToTrixel", &GpuStageTiming::lightingToTrixelMs_, 0.10f},
        {"fogToTrixel", &GpuStageTiming::fogToTrixelMs_, 0.05f},
        {"trixelToTrixel", &GpuStageTiming::trixelToTrixelMs_, 0.05f},
        {"trixelToFb", &GpuStageTiming::trixelToFbMs_, 0.15f},
        {"cardinalSurfaceFb", &GpuStageTiming::cardinalSurfaceFbMs_, 0.0f},
        {"perAxisSurfaceFb", &GpuStageTiming::perAxisSurfaceFbMs_, 0.0f},
        {"entityCanvasToFb", &GpuStageTiming::entityCanvasToFbMs_, 0.05f},
        {"resolvePerAxisScreenDepth", &GpuStageTiming::resolvePerAxisScreenDepthMs_, 0.05f},
        {"fbToScreen", &GpuStageTiming::fbToScreenMs_, 0.05f},
        {"guiToScreen", &GpuStageTiming::guiToScreenMs_, 0.05f},
        {"framebufferGlitch", &GpuStageTiming::framebufferGlitchMs_, 0.05f},
        {"framebufferPostEffects", &GpuStageTiming::framebufferPostEffectsMs_, 0.05f},
        {"trixelGlitch", &GpuStageTiming::trixelGlitchMs_, 0.05f},
        {"trixelGlitchPerAxis", &GpuStageTiming::trixelGlitchPerAxisMs_, 0.05f},
    }};
    return registry;
}

inline float budgetMsFor(const GpuStageInfo &info) {
    return kFrameTimeBudgetMs * info.budgetShare_;
}

} // namespace IRRender

#endif /* GPU_STAGE_TIMING_H */
