#ifndef FRAME_START_PACING_H
#define FRAME_START_PACING_H

#include <irreden/ir_math.hpp>

#include <optional>

namespace IRRender::detail {

struct FrameStartPacingParameters {
    double longEnterRatio_ = 0.07;
    double longExitRatio_ = 0.05;
    double missStepSeconds_ = 0.000005;
    double hitStepSeconds_ = 0.0000005;
    double maxAdjustmentSeconds_ = 0.0001;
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

// The device owns admission. The scheduler only observes completion and delays
// CPU work against steady-clock timestamps for an already submitted frame.
class FrameStartPacing {
  public:
    explicit FrameStartPacing(FrameStartPacingParameters parameters = {})
        : m_parameters(parameters) {}

    void recordCpuTime(double elapsedSeconds, double inputHoldSeconds = 0.0) {
        updateEstimate(m_cpuSeconds, elapsedSeconds - inputHoldSeconds);
    }

    void recordGpuTime(double seconds) {
        updateEstimate(m_submitToEndSeconds, seconds);
    }

    // A disengaged result means the policy had no frame to pace. A zero delay
    // means its deadline had already passed when the CPU was ready.
    template <typename Clock, typename Sleep, typename Completed>
    std::optional<double>
    prepareCpuFrame(double submittedAt, Clock now, Sleep sleep, Completed completed) {
        if (!gpuBound() || completed()) {
            return std::nullopt;
        }
        const double ratio = m_cpuSeconds / m_submitToEndSeconds;
        m_longLead =
            ratio >= (m_longLead ? m_parameters.longExitRatio_ : m_parameters.longEnterRatio_);
        const double lead = m_longLead ? kLongFraction * m_cpuSeconds
                                       : kShortFraction * m_cpuSeconds + m_shortLeadAdjustment;
        const double deadline = submittedAt + m_submitToEndSeconds - lead;
        const double start = now();
        const double delay = deadline - start;
        double current = start;
        while (deadline - current > kSpinSeconds && !completed()) {
            sleep(IRMath::min(deadline - current - kSpinSeconds, kSleepSliceSeconds));
            current = now();
        }
        while (now() < deadline && !completed()) {
        }
        if (!m_longLead) {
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
        if (!gpuBound() || m_longLead) {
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
    static constexpr double kSleepSliceSeconds = 0.001;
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

    FrameStartPacingParameters m_parameters;
    double m_cpuSeconds = 0.0;
    double m_submitToEndSeconds = 0.0;
    double m_shortLeadAdjustment = 0.0;
    bool m_longLead = false;
};

} // namespace IRRender::detail

#endif /* FRAME_START_PACING_H */
