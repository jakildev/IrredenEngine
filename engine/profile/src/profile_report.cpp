#include <irreden/profile/profile_report.hpp>
#include <irreden/ir_profile.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <numeric>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace IRProfile {

namespace {

struct Percentiles {
    float p50_ = 0.0f;
    float p95_ = 0.0f;
    float p99_ = 0.0f;
    float avg_ = 0.0f;
    float min_ = 0.0f;
    float max_ = 0.0f;
};

Percentiles computePercentiles(std::vector<float> values) {
    Percentiles p;
    if (values.empty())
        return p;

    std::sort(values.begin(), values.end());
    float sum = std::accumulate(values.begin(), values.end(), 0.0f);
    size_t n = values.size();

    p.avg_ = sum / static_cast<float>(n);
    p.min_ = values.front();
    p.max_ = values.back();
    p.p50_ = values[n * 50 / 100];
    p.p95_ = values[std::min(n * 95 / 100, n - 1)];
    p.p99_ = values[std::min(n * 99 / 100, n - 1)];
    return p;
}

const char *kCommandBufferSpansMetric = "commandBufferSpans";

const char *kPipelineOrder[] = {"INPUT", "UPDATE", "RENDER"};

int pipelineRank(const std::string &pipeline) {
    for (int i = 0; i < 3; ++i) {
        if (pipeline == kPipelineOrder[i])
            return i;
    }
    return 99;
}

// One value per recorded frame, in frame order, wrapped at perLine values; an
// empty series writes nothing, header included.
template <typename T, typename PrintValue>
void writeSeries(
    FILE *f, const char *header, const std::vector<T> &values, size_t perLine, PrintValue printValue
) {
    if (values.empty())
        return;
    std::fputs(header, f);
    for (size_t i = 0; i < values.size(); ++i) {
        printValue(values[i]);
        const bool endsLine = (i + 1) % perLine == 0 || i + 1 == values.size();
        std::fputc(endsLine ? '\n' : ' ', f);
    }
    std::fputc('\n', f);
}

// Milliseconds as whole thousandths, the precision the decomposition prints, so
// the printed rows add up to the printed frame mean exactly.
int64_t toThousandths(double ms) {
    return static_cast<int64_t>(std::llround(ms * 1000.0));
}

void writeDecompositionRow(
    FILE *f, const char *label, int64_t thousandths, int64_t meanThousandths, const char *note
) {
    const double share = meanThousandths != 0 ? 100.0 * static_cast<double>(thousandths) /
                                                    static_cast<double>(meanThousandths)
                                              : 0.0;
    std::fprintf(
        f,
        "%-10s %10.3f %8.2f%%%s\n",
        label,
        static_cast<double>(thousandths) / 1000.0,
        share,
        note
    );
}

// Splits the mean recorded frame into per-pipeline system CPU, GPU, offscreen
// pacing and a remainder. The GPU term is the command-buffer spans mean: the
// envelope also counts the gaps between submissions, in which the CPU runs
// systems. Every divisor is the recorded frame count, the frames of the
// `Frame time` line.
void writeFrameDecomposition(FILE *f, const ProfileReport &report, float frameMeanMs) {
    const double frames = static_cast<double>(report.frameTimesMs_.size());
    const int64_t mean = toThousandths(frameMeanMs);

    double pipelineNs[3] = {0.0, 0.0, 0.0};
    for (const auto &entry : report.systemTimings_) {
        const int rank = pipelineRank(entry.pipeline_);
        if (rank < 3)
            pipelineNs[rank] += static_cast<double>(entry.totalNs_);
    }

    const GpuStageEntry *spans = nullptr;
    for (const auto &metric : report.gpuFrameTimings_) {
        if (metric.name_ == kCommandBufferSpansMetric && metric.sampleCount_ > 0)
            spans = &metric;
    }

    double pacingTotalMs = 0.0;
    for (const auto &phase : report.cpuPhases_) {
        if (phase.name_ == kOffscreenPacingPhase)
            pacingTotalMs += phase.totalMs_;
    }

    std::fprintf(f, "--- Frame decomposition ---\n");
    std::fprintf(
        f,
        "Mean over the %zu recorded frames of the Frame time line; the rows add up to the frame "
        "mean.\n"
        "System rows are a pipeline's summed Total(ms) over those frames. GPU is the "
        "commandBufferSpans mean.\n"
        "Pacing is the offscreen pacer's sleep. Remainder is the frame mean minus the other "
        "rows; a negative remainder means the "
        "terms overlap.\n",
        report.frameTimesMs_.size()
    );
    std::fprintf(f, "%-10s %10s %9s\n", "Term", "ms/frame", "Share");

    int64_t accounted = 0;
    for (int rank = 0; rank < 3; ++rank) {
        const int64_t value = toThousandths(pipelineNs[rank] / 1e6 / frames);
        accounted += value;
        writeDecompositionRow(f, kPipelineOrder[rank], value, mean, "");
    }
    if (spans != nullptr) {
        const int64_t value =
            toThousandths(spans->totalMs_ / static_cast<double>(spans->sampleCount_));
        accounted += value;
        writeDecompositionRow(f, "GPU", value, mean, "");
    } else {
        std::fprintf(f, "%-10s %10s\n", "GPU", "unavailable");
    }
    const int64_t pacing = toThousandths(pacingTotalMs / frames);
    accounted += pacing;
    writeDecompositionRow(f, "Pacing", pacing, mean, "");
    writeDecompositionRow(
        f,
        "Remainder",
        mean - accounted,
        mean,
        spans != nullptr ? "" : "  includes GPU time"
    );
    writeDecompositionRow(f, "Frame", mean, mean, "");
    std::fprintf(f, "\n");
}

const char *frameEndEventName(FrameEndEvent event) {
    switch (event) {
    case FrameEndEvent::GPU_COMPLETE:
        return "gpu-complete";
    case FrameEndEvent::PRESENTED:
        return "presented";
    case FrameEndEvent::NOT_MEASURED:
        break;
    }
    return "not measured";
}

void writeLatencyRow(FILE *f, const char *name, const std::vector<float> &values) {
    if (values.empty()) {
        std::fprintf(f, "%s: no samples\n", name);
        return;
    }
    const Percentiles p = computePercentiles(values);
    std::fprintf(f, "%s: mean=%.3f p99=%.3f max=%.3f\n", name, p.avg_, p.p99_, p.max_);
}

const char *frameOverlapStartName(FrameOverlapStart start) {
    switch (start) {
    case FrameOverlapStart::JOINED:
        return "joined";
    case FrameOverlapStart::UNPACED:
        return "unpaced";
    case FrameOverlapStart::SHORT_LEAD:
        return "short";
    case FrameOverlapStart::LONG_LEAD:
        return "long";
    }
    return "unknown";
}

#if defined(__APPLE__)
std::optional<std::string> readSysctlString(const char *name) {
    std::size_t size = 0;
    if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size == 0) {
        return std::nullopt;
    }
    std::string value(size, '\0');
    if (sysctlbyname(name, value.data(), &size, nullptr, 0) != 0) {
        return std::nullopt;
    }
    if (!value.empty() && value.back() == '\0') {
        value.pop_back();
    }
    return value;
}

std::optional<int> readSysctlInt(const char *name) {
    int value = 0;
    std::size_t size = sizeof(value);
    if (sysctlbyname(name, &value, &size, nullptr, 0) != 0 || size != sizeof(value)) {
        return std::nullopt;
    }
    return value;
}

const std::optional<CpuPerformanceTopology> &currentCpuPerformanceTopology() {
    static const std::optional<CpuPerformanceTopology> topology = [] {
        const auto brand = readSysctlString("machdep.cpu.brand_string");
        const auto levels = readSysctlInt("hw.nperflevels");
        const auto level0Name = readSysctlString("hw.perflevel0.name");
        const auto level1Name = readSysctlString("hw.perflevel1.name");
        const auto level0Logical = readSysctlInt("hw.perflevel0.logicalcpu");
        const auto level1Logical = readSysctlInt("hw.perflevel1.logicalcpu");
        if (!brand || !levels || !level0Name || !level1Name || !level0Logical || !level1Logical) {
            return std::optional<CpuPerformanceTopology>{};
        }
        return std::optional<CpuPerformanceTopology>{CpuPerformanceTopology{
            *brand,
            *level0Name,
            *level1Name,
            *level0Logical,
            *level1Logical,
            *levels
        }};
    }();
    return topology;
}
#endif

void writeCoreRange(FILE *f, const std::vector<int16_t> &cores) {
    for (std::size_t i = 0; i < cores.size(); ++i) {
        if (i > 0) {
            std::fputc(',', f);
        }
        const int16_t first = cores[i];
        int16_t last = first;
        while (i + 1 < cores.size() && cores[i + 1] == last + 1) {
            last = cores[++i];
        }
        if (first == last) {
            std::fprintf(f, "%d", static_cast<int>(first));
        } else {
            std::fprintf(f, "%d-%d", static_cast<int>(first), static_cast<int>(last));
        }
    }
}

void writeOverlapStartCores(FILE *f, const ProfileReport &report) {
#if defined(__APPLE__)
    const std::vector<InputLatencyFrame> &frames = report.inputLatency_.frames_;
    const size_t recorded = report.frameTimesMs_.size();
    const size_t last = recorded < frames.size() ? recorded : frames.size();
    std::map<int16_t, size_t> histogram;
    for (size_t i = recorded / kProfileWarmupDivisor; i < last; ++i) {
        if (frames[i].overlap_ && frames[i].overlap_->startCore_ >= 0) {
            ++histogram[frames[i].overlap_->startCore_];
        }
    }
    if (histogram.empty()) {
        std::fputs("Steady frame start cores: not measured\n", f);
        std::fputs("Steady efficiency-core starts: not measured\n", f);
        return;
    }

    size_t samples = 0;
    std::fputs("Steady frame start cores:", f);
    for (const auto &[core, count] : histogram) {
        std::fprintf(f, " %d=%zu", static_cast<int>(core), count);
        samples += count;
    }
    std::fprintf(f, " of %zu\n", samples);

    const auto &topology = currentCpuPerformanceTopology();
    const auto efficiencyCores = topology ? efficiencyCoreIdsForTopology(*topology) : std::nullopt;
    if (!efficiencyCores) {
        std::fputs("Steady efficiency-core starts: not measured\n", f);
        return;
    }
    size_t efficiencyStarts = 0;
    for (const int16_t core : *efficiencyCores) {
        const auto found = histogram.find(core);
        efficiencyStarts += found == histogram.end() ? 0 : found->second;
    }
    std::fprintf(
        f,
        "Steady efficiency-core starts: %zu/%zu (%.2f%%) cores=",
        efficiencyStarts,
        samples,
        100.0 * static_cast<double>(efficiencyStarts) / static_cast<double>(samples)
    );
    writeCoreRange(f, *efficiencyCores);
    std::fputc('\n', f);
#else
    static_cast<void>(f);
    static_cast<void>(report);
#endif
}

void writeOverlapStartCounts(FILE *f, const ProfileReport &report) {
    const std::vector<InputLatencyFrame> &frames = report.inputLatency_.frames_;
    const size_t recorded = report.frameTimesMs_.size();
    const size_t last = std::min(recorded, frames.size());
    std::array<size_t, 4> starts{};
    size_t steadyRecords = 0;
    for (size_t i = recorded / kProfileWarmupDivisor; i < last; ++i) {
        if (frames[i].overlap_) {
            ++starts[static_cast<size_t>(frames[i].overlap_->start_)];
            ++steadyRecords;
        }
    }
    if (steadyRecords == 0) {
        return;
    }
    std::fprintf(
        f,
        "Steady frame overlap starts: joined=%zu unpaced=%zu short=%zu long=%zu of %zu\n",
        starts[0],
        starts[1],
        starts[2],
        starts[3],
        steadyRecords
    );
    writeOverlapStartCores(f, report);
}

void writeOptionalMs(FILE *f, bool present, float ms) {
    if (present) {
        std::fprintf(f, " %.4f", ms);
    } else {
        std::fputs(" -", f);
    }
}

// A frame's GPU half against its predecessor's: the frame's own
// submit-to-end; its submission minus the predecessor's GPU end, positive when
// the GPU had nothing submitted and negative when the frame queued; and its GPU
// begin minus that end.
void writeGpuSuccession(
    FILE *f, const InputLatencyFrame *previous, const InputLatencyFrame &frame
) {
    writeOptionalMs(f, frame.ended_, frame.submitToEndMs_);
    const bool paired = previous != nullptr && previous->ended_ && frame.ended_;
    const double priorEnd = paired ? previous->gpuEndSeconds_ : 0.0;
    const double submit = frame.gpuEndSeconds_ - 0.001 * frame.submitToEndMs_;
    writeOptionalMs(f, paired, static_cast<float>((submit - priorEnd) * 1000.0));
    writeOptionalMs(
        f,
        paired && frame.gpuBeginSeconds_.has_value(),
        static_cast<float>((frame.gpuBeginSeconds_.value_or(0.0) - priorEnd) * 1000.0)
    );
}

void writeOptionalCore(FILE *f, int16_t core) {
    if (core >= 0) {
        std::fprintf(f, " %d", static_cast<int>(core));
    } else {
        std::fputs(" -", f);
    }
}

// One line per recorded frame, joined by frame index with the frame-time,
// update-tick and staged-byte series; written only when a backend recorded
// overlap scheduling for some frame. Every timed frame opens a latency record,
// so fewer records than timed frames means the two series start on different
// frames and an index join would pair neighbouring frames: no rows then.
void writeFrameOverlapRecords(FILE *f, const ProfileReport &report) {
    const std::vector<InputLatencyFrame> &frames = report.inputLatency_.frames_;
    const size_t timed = report.frameTimesMs_.size();
    const size_t count = std::min(timed, frames.size());
    const bool anyRecord = std::any_of(frames.begin(), frames.begin() + count, [](auto &frame) {
        return frame.overlap_.has_value();
    });
    if (!anyRecord) {
        return;
    }
    if (frames.size() < timed) {
        std::fprintf(
            f,
            "--- Frame overlap records: not written, %zu latency records for %zu timed "
            "frames ---\n\n",
            frames.size(),
            timed
        );
        return;
    }
    std::fputs(
        "--- Frame overlap records (per frame, in order; - = absent) ---\n"
        "frame frame_ms updates staged_bytes in_flight_at_start start cpu_est_ms gpu_est_ms "
        "lead_ms start_wait_ms start_wait_completed input_wait_ms input_waits start_core "
        "drawable_wait_ms cpu_sample_ms cpu_est_after_ms on_cpu_ms submit_join_ms "
        "serialize_join_ms cpu_bound left_in_flight present_core start_after_gpu_end_ms "
        "gpu_sample_limited start_to_submit_ms input_to_present_ms submit_to_end_ms "
        "submit_after_prior_end_ms begin_after_prior_end_ms\n",
        f
    );
    for (size_t i = 0; i < count; ++i) {
        const InputLatencyFrame &frame = frames[i];
        std::fprintf(f, "%zu %.4f", i, report.frameTimesMs_[i]);
        if (i < report.frameUpdateTicks_.size()) {
            std::fprintf(f, " %u", report.frameUpdateTicks_[i]);
        } else {
            std::fputs(" -", f);
        }
        if (i < report.frameStagedBytes_.size()) {
            std::fprintf(f, " %llu", static_cast<unsigned long long>(report.frameStagedBytes_[i]));
        } else {
            std::fputs(" -", f);
        }
        std::fprintf(f, " %u", frame.framesInFlight_);
        if (!frame.overlap_) {
            std::fputs(" - - - - - - - - -", f);
            writeOptionalMs(f, frame.drawableWaited_, frame.drawableWaitMs_);
            std::fputs(" - - - - - - - - - -", f);
        } else {
            const FrameOverlapRecord &overlap = *frame.overlap_;
            std::fprintf(f, " %s", frameOverlapStartName(overlap.start_));
            writeOptionalMs(f, overlap.hasEstimates_, overlap.cpuEstimateMs_);
            writeOptionalMs(f, overlap.hasEstimates_, overlap.gpuEstimateMs_);
            writeOptionalMs(f, overlap.hasEstimates_, overlap.leadMs_);
            std::fprintf(
                f,
                " %.4f %d %.4f %u",
                overlap.startWaitMs_,
                overlap.startWaitEndedByCompletion_ ? 1 : 0,
                overlap.inputWaitMs_,
                overlap.inputWaits_
            );
            writeOptionalCore(f, overlap.startCore_);
            writeOptionalMs(f, frame.drawableWaited_, frame.drawableWaitMs_);
            const bool presented = overlap.presented_;
            writeOptionalMs(f, presented, overlap.cpuSampleMs_);
            writeOptionalMs(f, presented, overlap.cpuEstimateAfterMs_);
            writeOptionalMs(
                f,
                presented && overlap.cpuOnCpuMs_.has_value(),
                overlap.cpuOnCpuMs_.value_or(0.0f)
            );
            writeOptionalMs(f, presented, overlap.submitJoinMs_);
            writeOptionalMs(f, presented, overlap.serializeJoinMs_);
            if (presented) {
                std::fprintf(f, " %d %d", overlap.cpuBound_ ? 1 : 0, overlap.leftInFlight_ ? 1 : 0);
            } else {
                std::fputs(" - -", f);
            }
            writeOptionalCore(f, presented ? overlap.presentCore_ : int16_t{-1});
            writeOptionalMs(f, overlap.precedingEnded_, overlap.startAfterGpuEndMs_);
            if (overlap.precedingEnded_) {
                std::fprintf(f, " %d", overlap.gpuSampleLimited_ ? 1 : 0);
            } else {
                std::fputs(" -", f);
            }
        }
        writeOptionalMs(f, frame.ended_, frame.startToSubmitMs_);
        writeOptionalMs(f, frame.ended_, frame.inputToEndMs_);
        writeGpuSuccession(f, i > 0 ? &frames[i - 1] : nullptr, frame);
        std::fputc('\n', f);
    }
    std::fputc('\n', f);
}

// Statistics cover the steady frames of the `Steady frame time` line; frames
// whose end never arrived count toward the frames but not the samples.
void writeInputLatency(FILE *f, const ProfileReport &report) {
    const InputLatencySummary &latency = report.inputLatency_;
    std::fprintf(f, "--- Input latency ---\n");
    std::fprintf(f, "End event: %s\n", frameEndEventName(latency.endEvent_));
    std::fprintf(
        f,
        "Stale pick input ticks: %llu\n",
        static_cast<unsigned long long>(latency.stalePickInputTicks_)
    );
    if (latency.endEvent_ == FrameEndEvent::NOT_MEASURED) {
        std::fprintf(f, "Frames in flight at frame start: not measured\n\n");
        return;
    }
    std::fprintf(
        f,
        "input_to_present runs from the frame's last OS-event poll to the end event; "
        "cursor_to_present\n"
        "from RENDER's cursor sample; submit_to_present from the frame's last commit.\n"
        "frame_start_to_submit is the frame's CPU time, from CPU work's start after frame "
        "pacing to that commit.\n"
    );
    const size_t recorded = report.frameTimesMs_.size();
    const size_t warmup = recorded / kProfileWarmupDivisor;
    const size_t last = std::min(recorded, latency.frames_.size());
    std::vector<float> preparationDelay;
    std::vector<float> inputHold;
    size_t confirmedOverlap = 0;
    size_t uncertainOverlap = 0;
    size_t timedPredecessors = 0;
    size_t pacedFrames = 0;
    std::vector<float> input;
    std::vector<float> cursor;
    std::vector<float> cpu;
    std::vector<float> submit;
    std::vector<float> observedLag;
    std::vector<float> drawableWait;
    std::vector<float> cpuWork;
    uint32_t maxInFlight = 0;
    size_t overlappingFrames = 0;
    for (size_t i = warmup; i < last; ++i) {
        const InputLatencyFrame &frame = latency.frames_[i];
        if (frame.pacing_) {
            pacedFrames += frame.pacing_->active_;
            preparationDelay.push_back(frame.pacing_->delayMs_);
            inputHold.push_back(frame.pacing_->inputHoldMs_);
            if (i > 0 && latency.frames_[i - 1].ended_ && frame.cpuStartSeconds_ > 0.0) {
                const auto &previous = latency.frames_[i - 1];
                const double lead = previous.gpuEndSeconds_ - frame.cpuStartSeconds_;
                ++timedPredecessors;
                if (lead > previous.mappingErrorSeconds_) {
                    ++confirmedOverlap;
                } else if (lead >= -previous.mappingErrorSeconds_) {
                    ++uncertainOverlap;
                }
            }
        }
        maxInFlight = std::max(maxInFlight, frame.framesInFlight_);
        overlappingFrames += frame.framesInFlight_ > 0;
        if (frame.drawableWaited_) {
            drawableWait.push_back(frame.drawableWaitMs_);
        }
        if (!frame.ended_)
            continue;
        input.push_back(frame.inputToEndMs_);
        cursor.push_back(frame.cursorToEndMs_);
        cpu.push_back(frame.startToSubmitMs_);
        submit.push_back(frame.submitToEndMs_);
        observedLag.push_back(frame.endObservedLagMs_);
        if (frame.drawableWaited_) {
            cpuWork.push_back(std::max(frame.startToSubmitMs_ - frame.drawableWaitMs_, 0.0f));
        }
    }
    std::fprintf(
        f,
        "Steady frames: %zu (first %zu of %zu excluded) samples=%zu\n",
        recorded - warmup,
        warmup,
        recorded,
        input.size()
    );
    writeLatencyRow(f, "input_to_present_ms", input);
    writeLatencyRow(f, "cursor_to_present_ms", cursor);
    if (!preparationDelay.empty()) {
        std::fprintf(
            f,
            "Frame-start pacing active: %zu/%zu\n",
            pacedFrames,
            preparationDelay.size()
        );
        writeLatencyRow(f, "frame_preparation_delay_ms", preparationDelay);
        writeLatencyRow(f, "input_hold_ms", inputHold);
        std::fprintf(
            f,
            "Steady CPU starts before prior GPU end (timestamp): %zu/%zu (%.2f%%), uncertain=%zu\n",
            confirmedOverlap,
            timedPredecessors,
            timedPredecessors ? 100.0 * confirmedOverlap / timedPredecessors : 0.0,
            uncertainOverlap
        );
    }
    std::fprintf(
        f,
        "Presented GPU submissions: %llu\n",
        static_cast<unsigned long long>(latency.presentedSubmissions_)
    );
    writeLatencyRow(f, "frame_start_to_submit_ms", cpu);
    writeLatencyRow(f, "submit_to_present_ms", submit);
    // A frame with no drawable acquisition (OFFSCREEN) contributes no sample;
    // a run without any writes no drawable rows rather than a zero reading.
    if (!drawableWait.empty()) {
        std::fprintf(
            f,
            "presented_drawable_wait is the frame's drawable acquisition, inside "
            "frame_start_to_submit, over steady frames that acquired one;\n"
            "frame_cpu_work is frame_start_to_submit less the same frame's wait, over steady "
            "frames that acquired and ended:\n"
            "elapsed time, not on-CPU time, and not the overlap predictor's CPU sample.\n"
        );
        writeLatencyRow(f, "presented_drawable_wait_ms", drawableWait);
        writeLatencyRow(f, "frame_cpu_work_ms", cpuWork);
        std::fprintf(
            f,
            "Presented drawable wait samples: %zu cpu_work_samples=%zu\n",
            drawableWait.size(),
            cpuWork.size()
        );
    }
    std::fprintf(f, "Frames in flight at frame start: max=%u\n", maxInFlight);
    std::fprintf(
        f,
        "Steady frames starting with GPU work in flight: %zu/%zu (%.2f%%)\n",
        overlappingFrames,
        last > warmup ? last - warmup : 0,
        last > warmup ? 100.0 * overlappingFrames / (last - warmup) : 0.0
    );
    std::fprintf(
        f,
        "Mid-frame GPU drains: %llu\n",
        static_cast<unsigned long long>(latency.midFrameGpuDrains_)
    );
    writeOverlapStartCounts(f, report);
    writeLatencyRow(f, "pick_age_at_dispatch_ms", latency.pickAgeMs_);
    const Percentiles lag = computePercentiles(observedLag);
    std::fprintf(
        f,
        "End observed by the CPU after the end event: mean=%.3fms max=%.3fms; "
        "clock mapping error <= %.4fms\n\n",
        lag.avg_,
        lag.max_,
        latency.clockMappingErrorMs_
    );
}

} // namespace

std::optional<std::vector<int16_t>>
efficiencyCoreIdsForTopology(const CpuPerformanceTopology &topology) {
    // A per-CPU timing probe and IODeviceTree cluster types both place this
    // M4 Max topology's efficiency cores at ids 0-3. Perf-level counts alone
    // do not define that id mapping, so every other topology stays unclassified.
    if (topology.brand_ != "Apple M4 Max" || topology.performanceLevels_ != 2 ||
        topology.level0Name_ != "Performance" || topology.level1Name_ != "Efficiency" ||
        topology.level0LogicalCpus_ != 10 || topology.level1LogicalCpus_ != 4) {
        return std::nullopt;
    }
    return std::vector<int16_t>{0, 1, 2, 3};
}

void appendCpuScopePhases(ProfileReport &report, const CpuFrameHistogram &histogram) {
    const size_t first = report.cpuPhases_.size();
    for (const auto &[name, stats] : histogram.runTotals()) {
        report.cpuPhases_.push_back({name, stats.totalMs_, stats.maxMs_, stats.count_});
    }
    std::sort(report.cpuPhases_.begin() + first, report.cpuPhases_.end(), [](auto &a, auto &b) {
        return a.name_ < b.name_;
    });
}

void writeProfileReport(const ProfileReport &report, const char *outputPath) {
    std::filesystem::path outPath(outputPath);
    std::filesystem::create_directories(outPath.parent_path());

    FILE *f = std::fopen(outputPath, "w");
    if (!f) {
        IRE_LOG_ERROR("Failed to open profile report output: {}", outputPath);
        return;
    }

    // --- Header ---
    std::fprintf(f, "=== PROFILE REPORT (%u frames) ===\n", report.totalFrames_);
    if (!report.workload_.empty())
        std::fprintf(f, "Workload: %s\n", report.workload_.c_str());

    // --- Frame timing ---
    if (!report.frameTimesMs_.empty()) {
        Percentiles fp = computePercentiles(report.frameTimesMs_);
        std::fprintf(
            f,
            "Frame time:   avg=%.2fms   p50=%.2fms   p95=%.2fms   p99=%.2fms   "
            "min=%.2fms   max=%.2fms\n",
            fp.avg_,
            fp.p50_,
            fp.p95_,
            fp.p99_,
            fp.min_,
            fp.max_
        );
        const size_t warmupFrames = report.frameTimesMs_.size() / kProfileWarmupDivisor;
        Percentiles steady = computePercentiles(
            std::vector<float>(
                report.frameTimesMs_.begin() + static_cast<std::ptrdiff_t>(warmupFrames),
                report.frameTimesMs_.end()
            )
        );
        std::fprintf(
            f,
            "Steady frame time (first %zu of %zu frames excluded):   avg=%.2fms   p50=%.2fms   "
            "p95=%.2fms   p99=%.2fms   min=%.2fms   max=%.2fms\n",
            warmupFrames,
            report.frameTimesMs_.size(),
            steady.avg_,
            steady.p50_,
            steady.p95_,
            steady.p99_,
            steady.min_,
            steady.max_
        );
    }

    float avgUpdateTicks = report.totalFrames_ > 0 ? static_cast<float>(report.totalUpdateTicks_) /
                                                         static_cast<float>(report.totalFrames_)
                                                   : 0.0f;
    std::fprintf(
        f,
        "Update ticks: avg=%.1f/frame  max=%u\n",
        avgUpdateTicks,
        report.maxUpdateTicksPerFrame_
    );
    std::fprintf(
        f,
        "Entity count: %llu (%u archetypes)\n",
        static_cast<unsigned long long>(report.entityCount_),
        report.archetypeCount_
    );
    std::fprintf(f, "\n");

    // --- Per-system timing ---
    if (!report.systemTimings_.empty()) {
        // Sort by pipeline order, then by total time descending within each pipeline.
        std::vector<const SystemTimingEntry *> sorted;
        sorted.reserve(report.systemTimings_.size());
        for (auto &e : report.systemTimings_) {
            sorted.push_back(&e);
        }
        std::sort(
            sorted.begin(),
            sorted.end(),
            [](const SystemTimingEntry *a, const SystemTimingEntry *b) {
                int ra = pipelineRank(a->pipeline_);
                int rb = pipelineRank(b->pipeline_);
                if (ra != rb)
                    return ra < rb;
                return a->totalNs_ > b->totalNs_;
            }
        );

        std::fprintf(f, "--- Per-system timing (by pipeline, then total descending) ---\n");
        std::fprintf(
            f,
            "%-8s %-36s %10s %9s %9s %9s %7s %10s %10s\n",
            "Pipeline",
            "System",
            "Total(ms)",
            "Avg(ms)",
            "Min(ms)",
            "Max(ms)",
            "Calls",
            "Entities",
            "Walked"
        );

        for (auto *entry : sorted) {
            if (entry->callCount_ == 0)
                continue;
            double totalMs = static_cast<double>(entry->totalNs_) / 1e6;
            double avgMs = totalMs / static_cast<double>(entry->callCount_);
            double minMs = static_cast<double>(entry->minNs_) / 1e6;
            double maxMs = static_cast<double>(entry->maxNs_) / 1e6;

            std::fprintf(
                f,
                "%-8s %-36s %10.2f %9.3f %9.3f %9.3f %7u %10llu %10llu\n",
                entry->pipeline_.c_str(),
                entry->name_.c_str(),
                totalMs,
                avgMs,
                minMs,
                maxMs,
                entry->callCount_,
                static_cast<unsigned long long>(entry->totalEntityCount_),
                static_cast<unsigned long long>(entry->totalWalkedCount_)
            );
        }
        std::fprintf(f, "\n");
    }

    std::fprintf(f, "--- GPU frame timing ---\n");
    std::fprintf(
        f,
        "Envelope includes inter-submission gaps; buffer spans include GPU stalls.\n"
        "Neither is GPU busy time. commandBuffers counts valid frames only.\n"
    );
    const auto validGpuFrames =
        report.gpuFrameTimings_.empty() ? 0u : report.gpuFrameTimings_.front().sampleCount_;
    std::fprintf(
        f,
        "Coverage: supported=%u attempted=%llu valid=%u invalid=%llu commandBuffers=%llu\n",
        report.gpuFrameTimingSupported_ ? 1u : 0u,
        static_cast<unsigned long long>(report.gpuFrameAttempted_),
        validGpuFrames,
        static_cast<unsigned long long>(report.gpuFrameInvalid_),
        static_cast<unsigned long long>(report.gpuFrameCommandBuffers_)
    );
    std::fprintf(f, "Metric Avg(ms) Min(ms) Max(ms) Samples\n");
    for (const auto &metric : report.gpuFrameTimings_) {
        if (metric.sampleCount_ == 0)
            continue;
        std::fprintf(
            f,
            "%s %.3f %.3f %.3f %u\n",
            metric.name_.c_str(),
            metric.totalMs_ / metric.sampleCount_,
            metric.minMs_,
            metric.maxMs_,
            metric.sampleCount_
        );
    }
    std::fprintf(f, "\n");

    // --- Frame decomposition ---
    if (!report.frameTimesMs_.empty()) {
        writeFrameDecomposition(f, report, computePercentiles(report.frameTimesMs_).avg_);
    }

    writeInputLatency(f, report);

    std::fprintf(f, "--- Render device counters ---\n");
    std::fprintf(f, "Supported: %u\n", report.deviceCountersSupported_ ? 1u : 0u);
    const size_t steadyFrames =
        report.frameTimesMs_.size() - report.frameTimesMs_.size() / kProfileWarmupDivisor;
    std::fprintf(f, "%-36s %14s %14s %14s\n", "Counter", "Total", "Steady/frame", "Max/frame");
    for (const auto &counter : report.deviceCounters_) {
        const double steadyPerFrame =
            steadyFrames == 0
                ? 0.0
                : static_cast<double>(counter.steadyTotal_) / static_cast<double>(steadyFrames);
        std::fprintf(
            f,
            "%-36s %14llu %14.3f %14llu\n",
            counter.name_.c_str(),
            static_cast<unsigned long long>(counter.total_),
            steadyPerFrame,
            static_cast<unsigned long long>(counter.maxPerFrame_)
        );
    }
    if (!report.firstCommandBufferError_.empty()) {
        std::fprintf(
            f,
            "First command-buffer error: frame=%llu text=%s\n",
            static_cast<unsigned long long>(report.firstCommandBufferErrorFrame_),
            report.firstCommandBufferError_.c_str()
        );
    }
    std::fprintf(
        f,
        "GPU process allocation: peak=%llu bytes\n",
        static_cast<unsigned long long>(report.gpuProcessPeakBytes_)
    );
    std::fprintf(f, "\n");

    // --- GPU stage timing ---
    if (!report.gpuStages_.empty()) {
        std::fprintf(f, "--- GPU stage timing ---\n");
        std::fprintf(f, "Format: %s\n", kGpuStageReportFormat);
        std::fprintf(
            f,
            "Avg/Min/Max(ms) are exclusive time, while the stage's own encoders executed: the "
            "stage's cost.\n"
            "Window(ms) spans its first encoder's start to its last encoder's end and includes "
            "other stages' work; it is not a cost.\n"
            "Samples counts invocations with exclusive time; WindowOnly counts invocations with a "
            "window only.\n"
            "Each row is one sampled invocation per frame, not a frame total for a stage run on "
            "several canvases.\n"
        );
        std::fprintf(
            f,
            "%-36s %9s %9s %9s %7s %10s %10s\n",
            "Stage",
            "Avg(ms)",
            "Min(ms)",
            "Max(ms)",
            "Samples",
            "Window(ms)",
            "WindowOnly"
        );

        double exclusiveSumMs = 0.0;
        for (const auto &stage : report.gpuStages_) {
            if (stage.windowSampleCount_ == 0)
                continue;
            const float windowAvgMs =
                stage.windowTotalMs_ / static_cast<float>(stage.windowSampleCount_);
            const uint32_t windowOnly = stage.windowSampleCount_ - stage.sampleCount_;
            if (stage.sampleCount_ == 0) {
                std::fprintf(
                    f,
                    "%-36s %9s %9s %9s %7u %10.3f %10u window-only\n",
                    stage.name_.c_str(),
                    "-",
                    "-",
                    "-",
                    0u,
                    windowAvgMs,
                    windowOnly
                );
                continue;
            }
            const float avgMs = stage.totalMs_ / static_cast<float>(stage.sampleCount_);
            exclusiveSumMs += avgMs;
            std::fprintf(
                f,
                "%-36s %9.3f %9.3f %9.3f %7u %10.3f %10u\n",
                stage.name_.c_str(),
                avgMs,
                stage.minMs_,
                stage.maxMs_,
                stage.sampleCount_,
                windowAvgMs,
                windowOnly
            );
        }

        const GpuStageEntry *spans = nullptr;
        for (const auto &metric : report.gpuFrameTimings_) {
            if (metric.name_ == kCommandBufferSpansMetric && metric.sampleCount_ > 0) {
                spans = &metric;
            }
        }
        if (spans != nullptr) {
            const double spanAvgMs = spans->totalMs_ / static_cast<double>(spans->sampleCount_);
            std::fprintf(
                f,
                "Exclusive sum: %.3f ms; commandBufferSpans: %.3f ms (%.1f%%)\n",
                exclusiveSumMs,
                spanAvgMs,
                spanAvgMs > 0.0 ? 100.0 * exclusiveSumMs / spanAvgMs : 0.0
            );
        } else {
            std::fprintf(
                f,
                "Exclusive sum: %.3f ms; commandBufferSpans: unavailable\n",
                exclusiveSumMs
            );
        }
        std::fprintf(f, "\n");
    }

    // --- Voxel cull stats ---
    if (report.voxelCullStats_.sampleCount_ > 0) {
        const auto &c = report.voxelCullStats_;
        const double samples = static_cast<double>(c.sampleCount_);
        const double avgVisible = static_cast<double>(c.visibleSum_) / samples;
        const double avgTotal = static_cast<double>(c.totalSum_) / samples;
        const double avgRetained = static_cast<double>(c.visibleSum_ + c.feederSum_) / samples;
        const double ratio = avgTotal > 0.0 ? avgRetained / avgTotal : 0.0;
        std::fprintf(f, "--- Voxel cull stats ---\n");
        std::fprintf(f, "%-12s %14s %14s %10s\n", "", "Avg", "Max", "Samples");
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "Visible",
            avgVisible,
            c.maxVisible_,
            c.sampleCount_
        );
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "SunFaceAdmit",
            static_cast<double>(c.sunFaceAdmittedSum_) / samples,
            c.maxSunFaceAdmitted_,
            c.sampleCount_
        );
        std::fprintf(f, "%-12s %14.1f %14u %10u\n", "Total", avgTotal, c.maxTotal_, c.sampleCount_);
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "AxisEntries",
            static_cast<double>(c.axisEntrySum_) / samples,
            c.maxAxisEntries_,
            c.sampleCount_
        );
        const double avgFeeder = static_cast<double>(c.feederSum_) / samples;
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "Feeder",
            avgFeeder,
            c.maxFeeder_,
            c.sampleCount_
        );
        if (c.winnerSampleCount_ > 0) {
            std::fprintf(
                f,
                "%-12s %14.1f %14u %10u\n",
                "Winners",
                static_cast<double>(c.winnersSum_) / c.winnerSampleCount_,
                c.maxWinners_,
                c.winnerSampleCount_
            );
            std::fprintf(
                f,
                "Winner ratio: %.6f (distinct elected voxels / admitted visible candidates)\n",
                c.winnerCandidatesSum_ > 0
                    ? static_cast<double>(c.winnersSum_) / c.winnerCandidatesSum_
                    : 0.0
            );
        }
        std::fprintf(
            f,
            "Ratio:       %14.4f (unique retained candidates / pool slots; includes separate "
            "feeders)\n",
            ratio
        );
        std::fprintf(
            f,
            "Feeder ratio: cross-run only — this report's Avg is one config's feeder count, "
            "not a total to divide by. Compute pv-on Avg / pv-off Avg from two separate "
            "--occlusion-cull on/off invocations of the same scene.\n"
        );
        std::fprintf(f, "\n");
    }

    if (report.lightOcclusionChunkStats_.sampleCount_ > 0) {
        const auto &c = report.lightOcclusionChunkStats_;
        const double samples = static_cast<double>(c.sampleCount_);
        std::fprintf(f, "--- Light occlusion chunk stats ---\n");
        std::fprintf(f, "%-12s %14s %14s %10s\n", "", "Avg", "Max", "Samples");
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "Visited",
            static_cast<double>(c.visitedSum_) / samples,
            c.maxVisited_,
            c.sampleCount_
        );
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "Total",
            static_cast<double>(c.totalSum_) / samples,
            c.maxTotal_,
            c.sampleCount_
        );
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n",
            "StaleVisit",
            static_cast<double>(c.staleVisitedSum_) / samples,
            c.maxStaleVisited_,
            c.sampleCount_
        );
        std::fprintf(
            f,
            "%-12s %14.1f %14u %10u\n\n",
            "WorldRebuild",
            static_cast<double>(c.worldBoundsRebuiltSum_) / samples,
            c.maxWorldBoundsRebuilt_,
            c.sampleCount_
        );
    }

    // --- CPU phase timing ---
    if (!report.cpuPhases_.empty()) {
        std::fprintf(f, "--- CPU phase timing ---\n");
        std::fprintf(f, "%-36s %9s %9s %7s\n", "Phase", "Avg(ms)", "Max(ms)", "Samples");

        for (auto &phase : report.cpuPhases_) {
            if (phase.sampleCount_ == 0)
                continue;
            double avgMs = phase.totalMs_ / static_cast<double>(phase.sampleCount_);
            std::fprintf(
                f,
                "%-36s %9.3f %9.3f %7u\n",
                phase.name_.c_str(),
                avgMs,
                phase.maxMs_,
                phase.sampleCount_
            );
        }
        std::fprintf(f, "\n");
    }

    // scripts/perf/compare_perf_runs.py parses this section, the steady frame
    // line and the frame series by their literal text, and
    // scripts/perf/test_profile_parser.py pins that text to these format strings.
    const auto &w = report.witness_;
    std::fprintf(f, "--- Run witness ---\n");
    std::fprintf(
        f,
        "Camera yaw: first=%.3fdeg last=%.3fdeg travel=%.3fdeg samples=%u\n",
        w.yawFirstDeg_,
        w.yawLastDeg_,
        w.yawTravelDeg_,
        w.poseSamples_
    );
    std::fprintf(f, "Camera zoom: first=%.3f last=%.3f\n", w.zoomFirst_, w.zoomLast_);
    std::fprintf(f, "Camera zoom range: min=%.3f max=%.3f\n", w.zoomMin_, w.zoomMax_);
    std::fprintf(
        f,
        "Camera pivot: explicit focus on %u of %u frames\n",
        w.explicitPivotSamples_,
        w.poseSamples_
    );
    std::fprintf(
        f,
        "Per-axis overflow rejection: candidates=%u unsampled=%u hidden=%u surviving=%u\n",
        w.rejectionCandidates_,
        w.rejectionUnsampled_,
        w.rejectionHidden_,
        w.rejectionSurviving_
    );
    std::fprintf(
        f,
        "Per-axis overflow census: records=%u owners=%u interior=%u unsampled=%u samples=%u\n",
        w.censusRecords_,
        w.censusOwners_,
        w.censusInterior_,
        w.censusUnsampled_,
        w.censusSamples_
    );
    std::fprintf(
        f,
        "Per-axis overflow: maxEntries=%u maxDropped=%u cap=%u samples=%u\n",
        w.maxOverflowEntries_,
        w.maxOverflowDropped_,
        w.overflowCap_,
        w.overflowSamples_
    );
    for (const auto &[label, uploads] :
         {std::pair{"record", &w.recordUploads_}, std::pair{"mask", &w.maskUploads_}}) {
        std::fprintf(
            f,
            "Voxel %s upload bytes: first=%llu laterMean=%.1f laterMax=%llu frames=%u\n",
            label,
            static_cast<unsigned long long>(uploads->firstFrameBytes_),
            uploads->laterMeanBytes_,
            static_cast<unsigned long long>(uploads->laterMaxBytes_),
            uploads->frames_
        );
    }
    std::fprintf(f, "Per-axis store: maxDropped=%u\n", w.maxStoreDropped_);
    std::fprintf(
        f,
        "Chunk gate: admitted=%llu tested=%llu total=%llu max_frame_admitted=%llu "
        "max_frame_total=%llu frames=%u\n",
        static_cast<unsigned long long>(w.chunkGate_.admitted_),
        static_cast<unsigned long long>(w.chunkGate_.tested_),
        static_cast<unsigned long long>(w.chunkGate_.total_),
        static_cast<unsigned long long>(w.chunkGate_.maxFrameAdmitted_),
        static_cast<unsigned long long>(w.chunkGate_.maxFrameTotal_),
        w.chunkGate_.frames_
    );
    std::fprintf(
        f,
        "Chunk gate sun faces: admitted=%llu frames=%u\n",
        static_cast<unsigned long long>(w.chunkGate_.sunFaceAdmitted_),
        w.chunkGate_.sunFaceFrames_
    );
    std::fprintf(f, "\n");

    // Parsed by scripts/perf/compare_perf_runs.py like the section above.
    const auto &residents = report.staticResidents_;
    std::fprintf(f, "--- Static residents ---\n");
    std::fprintf(
        f,
        "Population: static=%llu settling=%llu settled=%llu\n",
        static_cast<unsigned long long>(residents.static_),
        static_cast<unsigned long long>(residents.settling_),
        static_cast<unsigned long long>(residents.settled_)
    );
    std::fprintf(
        f,
        "Transitions: promoted=%llu thawed=%llu resettled=%llu restarted=%llu held=%llu "
        "held_by_global=%llu refused=%llu\n",
        static_cast<unsigned long long>(residents.promoted_),
        static_cast<unsigned long long>(residents.thawed_),
        static_cast<unsigned long long>(residents.resettled_),
        static_cast<unsigned long long>(residents.restarted_),
        static_cast<unsigned long long>(residents.held_),
        static_cast<unsigned long long>(residents.heldByGlobal_),
        static_cast<unsigned long long>(residents.refused_)
    );
    std::fprintf(
        f,
        "Transition cost: promotion_ms_max=%.3f drain_ms_max=%.3f\n",
        residents.promotionMsMax_,
        residents.drainMsMax_
    );
    std::fprintf(
        f,
        "Position upload: bytes=%llu max_frame_bytes=%llu frames=%u of %u\n",
        static_cast<unsigned long long>(residents.positionBytes_),
        static_cast<unsigned long long>(residents.maxFramePositionBytes_),
        residents.positionUploadFrames_,
        residents.poolFrames_
    );
    if (residents.positionCopiesSupported_) {
        std::fprintf(
            f,
            "Position copies: total=%llu max_frame=%llu\n",
            static_cast<unsigned long long>(residents.positionCopies_),
            static_cast<unsigned long long>(residents.maxFramePositionCopies_)
        );
    }
    std::fprintf(
        f,
        "Cull bounds: slots_rebuilt=%llu max_frame_slots=%llu frames=%u of %u\n",
        static_cast<unsigned long long>(residents.cullSlots_),
        static_cast<unsigned long long>(residents.maxFrameCullSlots_),
        residents.cullRebuildFrames_,
        residents.poolFrames_
    );
    std::fprintf(
        f,
        "Cull bounds camera/full rebuild: slots=%llu frames=%u of %u\n",
        static_cast<unsigned long long>(residents.cullWholeCacheSlots_),
        residents.cullWholeCacheFrames_,
        residents.poolFrames_
    );
    std::fprintf(
        f,
        "Cull writes: notifications=%llu frames=%u of %u\n",
        static_cast<unsigned long long>(residents.cullWriteNotifications_),
        residents.cullWriteFrames_,
        residents.poolFrames_
    );
    std::fprintf(f, "\n");

    if (report.frameTimesMs_.size() <= kProfileSeriesMaxFrames) {
        writeSeries(
            f,
            "--- Frame times (ms, in order) ---\n",
            report.frameTimesMs_,
            10,
            [f](float ms) { std::fprintf(f, "%.3f", ms); }
        );
        writeSeries(
            f,
            "--- Update ticks (per frame, in order) ---\n",
            report.frameUpdateTicks_,
            30,
            [f](uint32_t ticks) { std::fprintf(f, "%u", ticks); }
        );
        writeSeries(
            f,
            "--- Input to present (ms, in order; - = no end) ---\n",
            report.inputLatency_.frames_,
            10,
            [f](const InputLatencyFrame &frame) {
                if (frame.ended_) {
                    std::fprintf(f, "%.3f", frame.inputToEndMs_);
                } else {
                    std::fputc('-', f);
                }
            }
        );
        writeFrameOverlapRecords(f, report);
    }

    std::fprintf(f, "=== END REPORT ===\n");
    std::fclose(f);
}

} // namespace IRProfile
