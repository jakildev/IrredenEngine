#ifndef EVENT_PROFILER_H
#define EVENT_PROFILER_H

#include <irreden/ir_time.hpp>
#include <irreden/ir_profile.hpp>

constexpr int kUpdateTimeWarningThresholdMs = 10;
constexpr unsigned int kUpdateWarningCooldownTicks = 60;

namespace IRTime {
namespace detail {
class FpsWindow {
  public:
    void recordFrame(TimePoint tp) {
        m_timestamps[m_head] = tp;
        m_head = (m_head + 1) % kFpsWindowCapacity;
        if (m_count < kFpsWindowCapacity)
            m_count++;
    }
    double fps() const {
        if (m_count == 0)
            return 0.0;
        auto cutoff = Clock::now() - std::chrono::seconds(1);
        size_t count = 0;
        for (size_t i = 0; i < m_count; ++i) {
            size_t idx = (m_head + kFpsWindowCapacity - 1 - i) % kFpsWindowCapacity;
            if (m_timestamps[idx] >= cutoff)
                ++count;
            else
                break;
        }
        return static_cast<double>(count);
    }

  private:
    TimePoint m_timestamps[kFpsWindowCapacity];
    size_t m_head = 0;
    size_t m_count = 0;
};
} // namespace detail

template <> class EventProfiler<UPDATE> {
  public:
    EventProfiler()
        : m_timePointBeginEvent{}
        , m_lag{kFPSNanoDuration}
        , m_deltaTimeActual{0}
        , m_deltaTimeFixed{1.0 / static_cast<double>(IRConstants::kFPS)}
        , m_fixedStepCount(0) {}

    void addLag(NanoSeconds lag) {
        m_lag += lag;
    }

    NanoDuration getLag() const {
        return m_lag;
    }

    void beginEvent() {
        auto timePointPrevious = m_timePointBeginEvent;
        m_timePointBeginEvent = Clock::now();
        m_deltaTimeActual =
            std::chrono::duration_cast<Seconds>(m_timePointBeginEvent - timePointPrevious);
    }

    void endEvent() {
        TimePoint current = Clock::now();
        auto newTick = current - m_timePointBeginEvent;
        const auto tickMs = MilliDuration(newTick).count();
        if (tickMs > kUpdateTimeWarningThresholdMs) {
            if (m_warningLogCooldownTicks == 0) {
                IRE_LOG_WARN("Update took {} ms", tickMs);
                m_warningLogCooldownTicks = kUpdateWarningCooldownTicks;
            }
        } else {
            m_warningLogCooldownTicks = 0;
        }

        if (m_warningLogCooldownTicks > 0) {
            --m_warningLogCooldownTicks;
        }
        m_lag -= kFPSNanoDuration;
        ++m_fixedStepCount;

        m_fpsWindow.recordFrame(current);
    }

    void resetLag() {
        m_lag = NanoDuration{0};
    }

    bool shouldUpdate() {
        return m_lag >= kFPSNanoDuration;
    }

    void skipEvent() {
        if (m_lag >= kFPSNanoDuration) {
            m_lag -= kFPSNanoDuration;
            ++m_fixedStepCount;
        }
    }

    void clampLag(uint32_t maxTicks) {
        IR_ASSERT(maxTicks > 0, "max_update_ticks_per_frame must be > 0");
        NanoDuration maxLag = kFPSNanoDuration * static_cast<int64_t>(maxTicks);
        if (m_lag > maxLag) {
            m_lag = maxLag;
        }
    }

    TimePoint getTimePointBeginEvent() const {
        return m_timePointBeginEvent;
    }

    double deltaTime() const {
        return m_deltaTimeActual.count();
    }

    double deltaTimeFixed() const {
        return m_deltaTimeFixed;
    }

    /// Total fixed-step UPDATE ticks executed since startup. Monotonic,
    /// advances exactly once per UPDATE pipeline run (even while the sim
    /// clock is paused), so it stays wall-clock-aligned. Backs
    /// `IRTime::tick()`. Widened to 64 bits at the public boundary so the
    /// engine-tick counter never wraps over a long-running session.
    std::uint64_t fixedStepCount() const {
        return m_fixedStepCount;
    }

    double fps() const {
        return m_fpsWindow.fps();
    }

  private:
    TimePoint m_timePointBeginEvent;
    NanoDuration m_lag;
    SecondsDuration m_deltaTimeActual;
    const double m_deltaTimeFixed;
    unsigned int m_warningLogCooldownTicks = 0;
    unsigned int m_fixedStepCount;
    detail::FpsWindow m_fpsWindow;
};

template <> class EventProfiler<RENDER> {
  public:
    EventProfiler()
        : m_timePointBeginEvent{}
        , m_deltaTimeActual{0}
        , m_droppedFrameCount(0) {}

    void start() {
        auto current = Clock::now();
        m_timePointBeginEvent = current;
    }

    void beginEvent() {
        auto timePointPrevious = m_timePointBeginEvent;
        m_timePointBeginEvent = Clock::now();
        m_deltaTimeActual = m_timePointBeginEvent - timePointPrevious;
    }

    double deltaTime() const {
        return m_deltaTimeActual.count();
    }

    /// The next `beginEvent` measures its delta from @p from.
    void rebaseline(TimePoint from) {
        m_timePointBeginEvent = from;
    }

    double frameTimeMs() const {
        return std::chrono::duration<double, std::milli>(m_deltaTimeActual).count();
    }

    double deltaTimeSinceFixedUpdateStart(const EventProfiler<UPDATE> &updateProfiler) const {
        return (m_timePointBeginEvent - updateProfiler.getTimePointBeginEvent()).count();
    }

    void endEvent() {
        TimePoint current = Clock::now();

        constexpr double kDropThresholdSeconds = 2.0 / static_cast<double>(IRConstants::kFPS);
        if (m_deltaTimeActual.count() > kDropThresholdSeconds) {
            ++m_droppedFrameCount;
        }

        m_fpsWindow.recordFrame(current);
    }

    TimePoint getTimePointBeginEvent() const {
        return m_timePointBeginEvent;
    }

    double fps() const {
        return m_fpsWindow.fps();
    }

    unsigned int droppedFrames() const {
        return m_droppedFrameCount;
    }

    void resetDroppedFrames() {
        m_droppedFrameCount = 0;
    }

  private:
    TimePoint m_timePointBeginEvent;
    SecondsDuration m_deltaTimeActual;
    detail::FpsWindow m_fpsWindow;
    unsigned int m_droppedFrameCount;
};

} // namespace IRTime

#endif /* EVENT_PROFILER_H */
