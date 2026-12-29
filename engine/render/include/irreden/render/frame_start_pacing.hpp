#ifndef FRAME_START_PACING_H
#define FRAME_START_PACING_H

#include <irreden/ir_math.hpp>

#include <limits>
#include <optional>

namespace IRRender::detail {

struct FrameStartPacingParameters {
    double longEnterRatio_ = 0.07;
    double longExitRatio_ = 0.05;
    double missStepSeconds_ = 0.000005;
    double hitStepSeconds_ = 0.0000005;
    double maxAdjustmentSeconds_ = 0.0001;
    // Longest sleep between completion polls before the active tail.
    double sleepSliceSeconds_ = 0.001;
    // Long lead also needs the latest frame's own CPU sample at the ratio.
    bool longLeadNeedsLatestSample_ = false;
    // A GPU sample enters the estimate at no more than this multiple of the
    // estimate, or the preceding raw sample when that is larger: one long frame
    // barely moves the estimate, and a second in a row counts as a load change.
    double gpuSampleLimitRatio_ = std::numeric_limits<double>::infinity();
};

// An early GPU completion on OpenGL can miss the prediction by milliseconds.
// A 19:1 miss/hit step ratio targets 95% overlap within the adjustment limit.
inline constexpr FrameStartPacingParameters kOpenGLFrameStartPacing{
    .longEnterRatio_ = 0.15,
    .longExitRatio_ = 0.12,
    .missStepSeconds_ = 0.00038,
    .hitStepSeconds_ = 0.00002,
    .maxAdjustmentSeconds_ = 0.004,
};

// One sleep, not slices: on an M4 Max at the million scene, 1 ms slices raised
// the input-to-present mean by 0.50 ms and 4 ms slices by 0.39 ms; one sleep
// read +0.002 ms. The smoothed CPU estimate lags a core-placement change by
// many frames, so by itself it would hold long lead past the slow frames.
// One sleep does not see an early completion, so the estimate that sets it must
// not follow a single long GPU frame: the limit keeps it within the active tail.
inline constexpr FrameStartPacingParameters kMetalFrameStartPacing{
    .sleepSliceSeconds_ = std::numeric_limits<double>::infinity(),
    .longLeadNeedsLatestSample_ = true,
    .gpuSampleLimitRatio_ = 1.5,
};

// The device owns admission. The scheduler only observes completion and delays
// CPU work against steady-clock timestamps for an already submitted frame.
class FrameStartPacing {
  public:
    // How prepareCpuFrame scheduled the last frame it paced.
    struct Start {
        double leadSeconds_ = 0.0;
        bool longLead_ = false;
        // The submitted frame finished before the deadline.
        bool endedByCompletion_ = false;
    };

    explicit FrameStartPacing(FrameStartPacingParameters parameters = {})
        : m_parameters(parameters) {}

    void recordCpuTime(double elapsedSeconds, double inputHoldSeconds = 0.0) {
        m_latestCpuSeconds = elapsedSeconds - inputHoldSeconds;
        updateEstimate(m_cpuSeconds, m_latestCpuSeconds);
    }

    // Returns whether the sample limit replaced the sample.
    bool recordGpuTime(double seconds) {
        const double limit = m_submitToEndSeconds > 0.0
                                 ? IRMath::max(
                                       m_parameters.gpuSampleLimitRatio_ * m_submitToEndSeconds,
                                       m_latestGpuSeconds
                                   )
                                 : std::numeric_limits<double>::infinity();
        const bool limited = seconds > limit;
        updateEstimate(m_submitToEndSeconds, limited ? limit : seconds);
        if (seconds > 0.0) {
            m_latestGpuSeconds = seconds;
        }
        return limited;
    }

    // Measurement only: fixes the lead mode; empty chooses it from the estimates.
    void pinLongLead(std::optional<bool> longLead) {
        m_pinnedLongLead = longLead;
    }

    // A disengaged result means the policy had no frame to pace. A zero delay
    // means its deadline had already passed when the CPU was ready.
    template <typename Clock, typename Sleep, typename Completed>
    std::optional<double>
    prepareCpuFrame(double submittedAt, Clock now, Sleep sleep, Completed completed) {
        if (!gpuBound() || completed()) {
            return std::nullopt;
        }
        m_start.longLead_ = m_pinnedLongLead.value_or(estimatesSupportLongLead());
        m_start.leadSeconds_ = m_start.longLead_
                                   ? kLongFraction * m_cpuSeconds
                                   : kShortFraction * m_cpuSeconds + m_shortLeadAdjustment;
        const double deadline = submittedAt + m_submitToEndSeconds - m_start.leadSeconds_;
        const double start = now();
        const double delay = deadline - start;
        double current = start;
        while (deadline - current > kSpinSeconds && !completed()) {
            sleep(IRMath::min(deadline - current - kSpinSeconds, m_parameters.sleepSliceSeconds_));
            current = now();
        }
        while ((current = now()) < deadline && !completed()) {
        }
        m_start.endedByCompletion_ = current < deadline;
        if (!m_start.longLead_) {
            m_shortLeadAdjustment =
                completed()
                    ? IRMath::min(
                          m_shortLeadAdjustment + m_parameters.missStepSeconds_,
                          m_parameters.maxAdjustmentSeconds_
                      )
                    : IRMath::max(m_shortLeadAdjustment - m_parameters.hitStepSeconds_, 0.0);
        }
        return delay > 0.0 ? now() - start : 0.0;
    }

    template <typename Clock, typename Completed>
    double prepareInput(double submittedAt, Clock now, Completed completed) const {
        if (!gpuBound() || m_start.longLead_) {
            return 0.0;
        }
        const double deadline = submittedAt + m_submitToEndSeconds - kInputLeadSeconds;
        const double start = now();
        if (start >= deadline || completed()) {
            return 0.0;
        }
        while (now() < deadline && !completed()) {
        }
        return now() - start;
    }

    double cpuEstimate() const {
        return m_cpuSeconds;
    }

    double gpuEstimate() const {
        return m_submitToEndSeconds;
    }

    // Meaningful only after prepareCpuFrame returned a value.
    const Start &latestStart() const {
        return m_start;
    }

    // The device's admission rule: CPU work at or above a measured GPU frame.
    // Without a GPU estimate the frame is not CPU-bound, so startup keeps its
    // first submission in flight.
    bool cpuBound() const {
        return m_submitToEndSeconds > 0.0 && m_cpuSeconds >= m_submitToEndSeconds;
    }

  private:
    static constexpr double kShortFraction = 0.19;
    static constexpr double kLongFraction = 0.55;
    static constexpr double kInputLeadSeconds = 0.00002;
    // A coalesced sleep can overshoot a sub-millisecond CPU frame, so the last
    // 2 ms before the deadline spin instead.
    static constexpr double kSpinSeconds = 0.002;

    static void updateEstimate(double &estimate, double sample) {
        if (sample > 0.0) {
            estimate = estimate == 0.0 ? sample : 0.9 * estimate + 0.1 * sample;
        }
    }

    bool gpuBound() const {
        return m_cpuSeconds > 0.0 && m_submitToEndSeconds > m_cpuSeconds;
    }

    bool estimatesSupportLongLead() const {
        const double threshold =
            m_start.longLead_ ? m_parameters.longExitRatio_ : m_parameters.longEnterRatio_;
        return m_cpuSeconds / m_submitToEndSeconds >= threshold &&
               (!m_parameters.longLeadNeedsLatestSample_ ||
                m_latestCpuSeconds / m_submitToEndSeconds >= threshold);
    }

    FrameStartPacingParameters m_parameters;
    std::optional<bool> m_pinnedLongLead;
    Start m_start;
    double m_cpuSeconds = 0.0;
    double m_latestCpuSeconds = 0.0;
    double m_submitToEndSeconds = 0.0;
    double m_latestGpuSeconds = 0.0;
    double m_shortLeadAdjustment = 0.0;
};

} // namespace IRRender::detail

#endif /* FRAME_START_PACING_H */
