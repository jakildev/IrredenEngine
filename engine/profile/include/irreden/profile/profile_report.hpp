#ifndef IR_PROFILE_REPORT_H
#define IR_PROFILE_REPORT_H

#include <irreden/profile/scope_timer.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace IRProfile {

/// Per-system timing entry for agent-readable profile reports.
struct SystemTimingEntry {
    std::string name_;
    std::string pipeline_; // "INPUT", "UPDATE", "RENDER"
    uint64_t totalNs_ = 0;
    uint64_t minNs_ = UINT64_MAX;
    uint64_t maxNs_ = 0;
    uint32_t callCount_ = 0;
    /// Rows in the archetype nodes the system matched, summed over calls.
    uint64_t totalEntityCount_ = 0;
    /// Rows the system iterated, summed over calls; differs from the matched
    /// count only for a whole-node tick that reported it.
    uint64_t totalWalkedCount_ = 0;
};

/// Per-GPU-stage timing entry. The top-level figures are exclusive time (the
/// stage's own encoders executing), the stage's cost; the `window*` figures span
/// first encoder start to last encoder end and include other stages' work.
/// `windowSampleCount_` counts every resolved invocation, so the difference from
/// `sampleCount_` is the invocations that resolved a window only. A GPU frame
/// metric uses the top-level figures alone.
struct GpuStageEntry {
    std::string name_;
    float totalMs_ = 0.0f;
    float minMs_ = 0.0f;
    float maxMs_ = 0.0f;
    uint32_t sampleCount_ = 0;
    float windowTotalMs_ = 0.0f;
    float windowMinMs_ = 0.0f;
    float windowMaxMs_ = 0.0f;
    uint32_t windowSampleCount_ = 0;
};

/// Value of the `Format:` line in the GPU stage section. A report without the
/// line predates exclusive time: its stage rows are windows.
inline constexpr const char *kGpuStageReportFormat = "exclusive+window";

/// Name of the CPU phase row holding the offscreen frame pacer's sleep: one
/// sample per paced frame, 0 ms for a late frame. The frame decomposition reads
/// it; a report without the row has no pacing.
inline constexpr std::string_view kOffscreenPacingPhase = "offscreenPacing";

/// Named CPU phase timing entry for manually instrumented system sub-blocks.
struct CpuPhaseEntry {
    std::string name_;
    double totalMs_ = 0.0;
    double maxMs_ = 0.0;
    uint32_t sampleCount_ = 0;
};

/// Bytes one voxel upload stream sent per frame: the first frame, then the
/// mean and maximum of every later frame.
struct VoxelUploadSummary {
    uint64_t firstFrameBytes_ = 0;
    double laterMeanBytes_ = 0.0;
    uint64_t laterMaxBytes_ = 0;
    uint32_t frames_ = 0;
};

/// Per-compact-dispatch candidates and repeated axis work. Total counts pool
/// slots, including inactive slots; visible plus feeder counts unique survivors.
struct VoxelCullStatsSummary {
    uint64_t winnersSum_ = 0;
    uint64_t winnerCandidatesSum_ = 0;
    uint32_t maxWinners_ = 0;
    uint32_t winnerSampleCount_ = 0;
    uint64_t visibleSum_ = 0;
    uint64_t totalSum_ = 0;
    // Shadow-feeder (struct 1) survivors — the off-screen caster list the
    // domain-widened per-voxel cull targets. 0 with shadows off.
    uint64_t feederSum_ = 0;
    uint64_t axisEntrySum_ = 0;
    uint64_t sunFaceAdmittedSum_ = 0;
    uint32_t maxAxisEntries_ = 0;
    uint32_t maxSunFaceAdmitted_ = 0;
    uint32_t maxVisible_ = 0;
    uint32_t maxTotal_ = 0;
    uint32_t maxFeeder_ = 0;
    uint32_t sampleCount_ = 0;
};

struct LightOcclusionChunkStatsSummary {
    uint64_t visitedSum_ = 0;
    uint64_t totalSum_ = 0;
    uint64_t staleVisitedSum_ = 0;
    uint64_t worldBoundsRebuiltSum_ = 0;
    uint32_t maxVisited_ = 0;
    uint32_t maxTotal_ = 0;
    uint32_t maxStaleVisited_ = 0;
    uint32_t maxWorldBoundsRebuilt_ = 0;
    uint32_t sampleCount_ = 0;
};

/// Voxel-pool chunks the visibility gate handled, summed over frames of each
/// frame's total across the world canvases: chunks admitted, bounds tested
/// against the viewport, and chunks in the pools. `frames_` counts the frames
/// that queried the gate. The sun-face figures are the separate query for the
/// finite sun-face casters, which runs only while that bake does.
struct ChunkGateSummary {
    uint64_t admitted_ = 0;
    uint64_t tested_ = 0;
    uint64_t total_ = 0;
    uint64_t maxFrameAdmitted_ = 0;
    uint64_t maxFrameTotal_ = 0;
    uint32_t frames_ = 0;
    uint64_t sunFaceAdmitted_ = 0;
    uint32_t sunFaceFrames_ = 0;
};

/// The camera pose the run rendered at and the per-axis overflow lane's worst
/// frame, so a report vouches for its own scene in a build that logs nothing.
/// Yaw is degrees in [-180, 180); travel is the summed per-frame yaw change.
/// Overflow samples are 0 when the lane never ran (a cardinal pose).
struct RunWitnessSummary {
    float yawFirstDeg_ = 0.0f;
    float yawLastDeg_ = 0.0f;
    float yawTravelDeg_ = 0.0f;
    float zoomFirst_ = 0.0f;
    float zoomLast_ = 0.0f;
    float zoomMin_ = 0.0f;
    float zoomMax_ = 0.0f;
    uint32_t poseSamples_ = 0;
    /// Pose samples rendered with an explicit yaw pivot focus.
    uint32_t explicitPivotSamples_ = 0;
    /// Overflow-lane rejection on the frame with the most candidates (exposed
    /// faces that lost their cardinal store cell): rejected with no
    /// framebuffer sample in the footprint, rejected behind the occluder
    /// prepass, and kept as lane entries.
    uint32_t rejectionCandidates_ = 0;
    uint32_t rejectionUnsampled_ = 0;
    uint32_t rejectionHidden_ = 0;
    uint32_t rejectionSurviving_ = 0;
    /// Overflow-lane owner census, from the frame with the most owning
    /// records; samples are 0 unless the census diagnostic ran. Owners is an
    /// upper bound; interior is the owners with an owned sample inside their
    /// quad proper.
    uint32_t censusSamples_ = 0;
    uint32_t censusRecords_ = 0;
    uint32_t censusOwners_ = 0;
    uint32_t censusInterior_ = 0;
    uint32_t censusUnsampled_ = 0;
    uint32_t overflowSamples_ = 0;
    uint32_t maxOverflowEntries_ = 0;
    uint32_t maxOverflowDropped_ = 0;
    uint32_t maxStoreDropped_ = 0;
    uint32_t overflowCap_ = 0;
    /// Bytes uploaded per frame to the voxel record and active-mask buffers:
    /// the first frame, then the mean and maximum of every later frame.
    VoxelUploadSummary recordUploads_;
    VoxelUploadSummary maskUploads_;
    ChunkGateSummary chunkGate_;
};

/// Static-resident witnesses (docs/design/static-residents.md): the live
/// populations and the transition step's lifetime counters at report time,
/// and the voxel-pool work of each rendered frame in the window.
struct StaticResidentsSummary {
    uint64_t static_ = 0;
    uint64_t settling_ = 0;
    uint64_t settled_ = 0;
    uint64_t promoted_ = 0;
    uint64_t thawed_ = 0;
    uint64_t resettled_ = 0;
    uint64_t restarted_ = 0;
    uint64_t held_ = 0;
    uint64_t heldByGlobal_ = 0;
    uint64_t refused_ = 0;
    double promotionMsMax_ = 0.0;
    double drainMsMax_ = 0.0;
    /// Bytes submitted to the voxel position buffer: run total, the largest
    /// single frame, and the frames that submitted any.
    uint64_t positionBytes_ = 0;
    uint64_t maxFramePositionBytes_ = 0;
    uint32_t positionUploadFrames_ = 0;
    /// GPU copy operations used by position uploads: run total and largest frame.
    uint64_t positionCopies_ = 0;
    uint64_t maxFramePositionCopies_ = 0;
    bool positionCopiesSupported_ = false;
    /// Cull-bound slots rebuilt, in the same three figures.
    uint64_t cullSlots_ = 0;
    uint64_t maxFrameCullSlots_ = 0;
    uint32_t cullRebuildFrames_ = 0;
    /// Of `cullSlots_`, the slots a whole-cache sweep (a camera or full
    /// rebuild) rebuilt and the frames that ran one. A sweep also covers the
    /// chunks writes left pending, so no subtraction yields the write-driven
    /// part; the write witness below is its record.
    uint64_t cullWholeCacheSlots_ = 0;
    uint32_t cullWholeCacheFrames_ = 0;
    /// Position and alpha write notifications the cull caches received,
    /// counted at the producer: run total and the frames that received any.
    uint64_t cullWriteNotifications_ = 0;
    uint32_t cullWriteFrames_ = 0;
    /// Rendered frames the pool figures cover.
    uint32_t poolFrames_ = 0;
};

/// Leading share of the recorded frames the steady frame-time line excludes:
/// pipeline compilation, first-use allocation and the fixed-step catch-up land
/// there, and a tail percentile over them describes startup.
inline constexpr uint32_t kProfileWarmupDivisor = 4;

/// Longest run whose per-frame series the report carries. Every creation that
/// enables frame timing writes a report, an interactive session included, and
/// the series is for profile windows, not for half an hour of frames.
inline constexpr size_t kProfileSeriesMaxFrames = 8192;

/// One render-device counter over the recorded frames. The steady total covers
/// the frames the steady frame-time line covers.
struct DeviceCounterEntry {
    std::string name_;
    uint64_t total_ = 0;
    uint64_t steadyTotal_ = 0;
    uint64_t maxPerFrame_ = 0;
};

/// The event a frame's input-to-present reading ends at. NOT_MEASURED: the
/// render device reports no frame end, so the section holds no reading.
enum class FrameEndEvent : uint8_t {
    NOT_MEASURED,
    GPU_COMPLETE,
    PRESENTED,
};

struct FrameStartPacingSample {
    bool active_ = false;
    float delayMs_ = 0.0f;
    float inputHoldMs_ = 0.0f;
};

/// How an overlapping backend started a frame's CPU work against the
/// submission before it. JOINED: nothing was executing (overlap off, or the
/// preceding frame was waited for). UNPACED: a submitted frame was uncollected
/// but the predictor set no deadline (no estimate yet, the CPU estimate reached
/// the GPU estimate, or the frame had already finished). SHORT_LEAD /
/// LONG_LEAD: the predictor's two lead modes.
enum class FrameOverlapStart : uint8_t {
    JOINED,
    UNPACED,
    SHORT_LEAD,
    LONG_LEAD,
};

/// One frame's overlap scheduling, as the backend's predictor saw it. Times
/// are milliseconds. The `*EstimateMs_` fields are the smoothed values the
/// frame's start read, before its own sample; `hasEstimates_` is false when
/// the start read none. `cpuSampleMs_` is the predictor's raw CPU sample, an
/// elapsed interval from the CPU start to the top of present();
/// `cpuOnCpuMs_` is the main thread's on-CPU time over the same interval,
/// empty on a backend that does not measure it.
/// Present-side fields are meaningless when `presented_` is false. A core
/// number of -1 is unavailable.
struct FrameOverlapRecord {
    FrameOverlapStart start_ = FrameOverlapStart::JOINED;
    bool hasEstimates_ = false;
    float cpuEstimateMs_ = 0.0f;
    float gpuEstimateMs_ = 0.0f;
    float leadMs_ = 0.0f;
    /// The start's wait: the pacing sleep and spin, or the join on the
    /// executing frame when overlap is off.
    float startWaitMs_ = 0.0f;
    /// Pacing sleep calls made by the start's wait; 0 when it only spun or
    /// did not wait.
    uint32_t startWaitSleeps_ = 0;
    /// The executing frame finished before the pacing deadline.
    bool startWaitEndedByCompletion_ = false;
    /// Sum over the frame's input polls of the hold before each poll.
    float inputWaitMs_ = 0.0f;
    /// The polls among them that were held.
    uint32_t inputWaits_ = 0;
    bool presented_ = false;
    float cpuSampleMs_ = 0.0f;
    float cpuEstimateAfterMs_ = 0.0f;
    std::optional<float> cpuOnCpuMs_;
    /// present()'s wait for the preceding submission: before this frame's
    /// commit on Metal, after it on OpenGL.
    float submitJoinMs_ = 0.0f;
    /// The wait for this frame's own submission when present() serializes.
    float serializeJoinMs_ = 0.0f;
    bool cpuBound_ = false;
    bool leftInFlight_ = false;
    int16_t startCore_ = -1;
    int16_t presentCore_ = -1;
    /// The submitted frame this start read finished with a GPU end time. False
    /// on a JOINED start, which has no such frame; the two fields below are then
    /// meaningless.
    bool precedingEnded_ = false;
    /// The CPU start less that frame's GPU end: negative when the start
    /// overlapped its GPU work, positive when it came late.
    float startAfterGpuEndMs_ = 0.0f;
    /// The predictor limited that frame's GPU sample.
    bool gpuSampleLimited_ = false;
};

/// One recorded frame's input-to-present reading, in milliseconds on the
/// steady clock. `ended_` is false for a frame whose end never arrived; its
/// times are then meaningless. `startToSubmitMs_` is the frame's CPU time, from
/// the start of its loop iteration to its last commit; `submitToEndMs_` its GPU
/// time. `framesInFlight_` is the submitted frames still unfinished when this
/// frame started its CPU work. `drawableWaitMs_` is the frame's presentation
/// drawable acquisition, inside `startToSubmitMs_`; it is recorded whether or
/// not the frame ended and is meaningless when `drawableWaited_` is false.
/// `startToSubmitMs_` less that wait is still elapsed time, not on-CPU time,
/// and is not the sample a backend's overlap predictor reads: the predictor's
/// interval starts and ends at different points of the frame.
struct InputLatencyFrame {
    float inputToEndMs_ = 0.0f;
    float cursorToEndMs_ = 0.0f;
    float startToSubmitMs_ = 0.0f;
    float submitToEndMs_ = 0.0f;
    double cpuStartSeconds_ = 0.0;
    double gpuEndSeconds_ = 0.0;
    double mappingErrorSeconds_ = 0.0;
    std::optional<FrameStartPacingSample> pacing_;
    std::optional<FrameOverlapRecord> overlap_;
    /// From the end event to the CPU learning of it.
    float endObservedLagMs_ = 0.0f;
    float drawableWaitMs_ = 0.0f;
    uint32_t framesInFlight_ = 0;
    bool ended_ = false;
    bool drawableWaited_ = false;
    /// When the GPU reached the frame's first command; empty on a backend that
    /// does not time it. A driver may flush part of a frame early, so this can
    /// precede the frame's submission.
    std::optional<double> gpuBeginSeconds_;
};

/// The input latency probe's run. `frames_` runs parallel to the report's
/// `frameTimesMs_`. `clockMappingErrorMs_` bounds the error of converting the
/// device's end time onto the steady clock, the largest over the run.
struct InputLatencySummary {
    FrameEndEvent endEvent_ = FrameEndEvent::NOT_MEASURED;
    std::vector<InputLatencyFrame> frames_;
    double clockMappingErrorMs_ = 0.0;
    uint64_t stalePickInputTicks_ = 0;
    uint64_t midFrameGpuDrains_ = 0;
    std::vector<float> pickAgeMs_;
    uint64_t presentedSubmissions_ = 0;
};

/// Host facts used to classify sampled CPU ids. Apple documents the
/// performance-level counts but not their mapping to `pthread_cpu_number_np`
/// ids, so only explicitly validated topologies return a classification.
struct CpuPerformanceTopology {
    std::string brand_;
    std::string level0Name_;
    std::string level1Name_;
    int level0LogicalCpus_ = 0;
    int level1LogicalCpus_ = 0;
    int performanceLevels_ = 0;
};

std::optional<std::vector<int16_t>>
efficiencyCoreIdsForTopology(const CpuPerformanceTopology &topology);

/// Aggregated data for a profile report, populated by World at shutdown.
struct ProfileReport {
    std::string workload_;
    std::vector<float> frameTimesMs_;
    /// Fixed updates run inside each recorded frame, parallel to frameTimesMs_.
    std::vector<uint32_t> frameUpdateTicks_;
    /// Bytes each recorded frame staged through GPU copies, parallel to
    /// frameTimesMs_; empty when the device counts none.
    std::vector<uint64_t> frameStagedBytes_;
    RunWitnessSummary witness_;
    StaticResidentsSummary staticResidents_;
    uint32_t totalFrames_ = 0;
    uint32_t totalUpdateTicks_ = 0;
    uint32_t maxUpdateTicksPerFrame_ = 0;
    uint64_t entityCount_ = 0;
    uint32_t archetypeCount_ = 0;
    std::vector<SystemTimingEntry> systemTimings_;
    std::vector<GpuStageEntry> gpuStages_;
    std::vector<GpuStageEntry> gpuFrameTimings_;
    bool gpuFrameTimingSupported_ = false;
    uint64_t gpuFrameAttempted_ = 0;
    uint64_t gpuFrameInvalid_ = 0;
    uint64_t gpuFrameCommandBuffers_ = 0;
    /// False when the backend counts nothing, so every counter row is unknown.
    bool deviceCountersSupported_ = false;
    std::vector<DeviceCounterEntry> deviceCounters_;
    uint64_t firstCommandBufferErrorFrame_ = 0;
    std::string firstCommandBufferError_;
    /// Highest process GPU allocation sampled at a frame end; 0 when unavailable.
    uint64_t gpuProcessPeakBytes_ = 0;
    std::vector<CpuPhaseEntry> cpuPhases_;
    InputLatencySummary inputLatency_;
    VoxelCullStatsSummary voxelCullStats_;
    LightOcclusionChunkStatsSummary lightOcclusionChunkStats_;
};

/// Appends one `cpuPhases_` row per `IR_PROFILE_SCOPE` name in the histogram's
/// run totals, sorted by name. Sample count is the number of scope exits, so
/// avg is per invocation. Main-thread scopes only (see `CpuFrameHistogram`).
void appendCpuScopePhases(ProfileReport &report, const CpuFrameHistogram &histogram);

/// Write a plain-text profile report to the given file path.
/// Creates parent directories if they don't exist.
void writeProfileReport(const ProfileReport &report, const char *outputPath);

} // namespace IRProfile

#endif /* IR_PROFILE_REPORT_H */
