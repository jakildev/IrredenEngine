#ifndef SOUND_POSITION_CLOCK_H
#define SOUND_POSITION_CLOCK_H

#include <irreden/ir_math.hpp>

#include <chrono>
#include <cstdint>
#include <optional>

namespace IRAudio::detail {

// The position of one sound on its own timeline, continuous between the
// mixer's reads. The mixer's cursor steps once per read (one device period of
// output); between steps the clock runs on `steady_clock` at the playback rate,
// at most one period of output past the cursor so a stalled mixer cannot run it
// away. Main thread only; the caller supplies the cursor and the time.
class SoundPositionClock {
  public:
    using TimePoint = std::chrono::steady_clock::time_point;

    // `sampleRate` is the source's frames per second, `periodSeconds` the
    // output time one mixer read covers.
    SoundPositionClock(double sampleRate, double periodSeconds)
        : m_sampleRate{sampleRate}
        , m_periodSeconds{periodSeconds} {}

    [[nodiscard]] double toSeconds(std::uint64_t frames) const {
        return static_cast<double>(frames) / m_sampleRate;
    }

    // Non-negative seconds only: adding a half and truncating rounds to the
    // nearest frame.
    [[nodiscard]] std::uint64_t toFrames(double seconds) const {
        return static_cast<std::uint64_t>(seconds * m_sampleRate + 0.5);
    }

    [[nodiscard]] float rate() const {
        return m_rate;
    }

    // The last position reported, which a stopped sound holds.
    [[nodiscard]] double heldPosition() const {
        return m_lastPosition;
    }

    // Restarts the extrapolation from `cursor`, leaving the held position.
    void anchor(std::uint64_t cursor, TimePoint now) {
        m_lastCursor = cursor;
        m_cursorSeenAt = now;
        m_ratedOutput = 0.0;
        m_ratedTimeline = 0.0;
    }

    void seek(std::uint64_t cursor, TimePoint now) {
        anchor(cursor, now);
        m_lastPosition = toSeconds(cursor);
    }

    // The position of a playing sound. Never moves backwards except when the
    // cursor does, which without a seek is a loop wrap.
    double advance(std::uint64_t cursor, std::optional<double> length, TimePoint now) {
        if (cursor != m_lastCursor) {
            if (cursor < m_lastCursor) {
                m_lastPosition = 0.0;
            }
            anchor(cursor, now);
        }
        double seconds = toSeconds(cursor) + timelineSinceStep(now);
        if (length) {
            seconds = IRMath::min(seconds, *length);
        }
        m_lastPosition = IRMath::max(seconds, m_lastPosition);
        return m_lastPosition;
    }

    // Output already run since the cursor stepped keeps the old rate; `rate`
    // covers what remains of the period. A playing sound is `advance`d to `now`
    // first, so that a step nobody has read yet is not measured at `rate`.
    void setRate(float rate, TimePoint now) {
        m_ratedTimeline = timelineSinceStep(now);
        m_ratedOutput = outputSinceStep(now);
        m_rate = rate;
    }

  private:
    double m_sampleRate;
    double m_periodSeconds;
    // Timeline seconds played per second of output.
    float m_rate = 1.0f;
    // The cursor the clock last saw change, and when it first saw it.
    std::uint64_t m_lastCursor = 0;
    TimePoint m_cursorSeenAt{};
    // Output since that step already played at earlier rates, and the timeline
    // it covered.
    double m_ratedOutput = 0.0;
    double m_ratedTimeline = 0.0;
    double m_lastPosition = 0.0;

    [[nodiscard]] double outputSinceStep(TimePoint now) const {
        return IRMath::min(
            std::chrono::duration<double>(now - m_cursorSeenAt).count(),
            m_periodSeconds
        );
    }

    [[nodiscard]] double timelineSinceStep(TimePoint now) const {
        return m_ratedTimeline + (outputSinceStep(now) - m_ratedOutput) * m_rate;
    }
};

} // namespace IRAudio::detail

#endif /* SOUND_POSITION_CLOCK_H */
