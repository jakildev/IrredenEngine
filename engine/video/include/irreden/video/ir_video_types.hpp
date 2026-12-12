#ifndef IR_VIDEO_TYPES_H
#define IR_VIDEO_TYPES_H

#include <cstdint>
#include <functional>

namespace IRVideo {

/// The image a recording reads this frame: the presented one (a screen post
/// pass's output, when one drew this tick) unless post effects are opted out
/// or none was drawn, in which case the composite itself.
template <class Image>
constexpr const Image *
captureSource(bool postEffects, const Image *presented, const Image *composite) {
    return (postEffects && presented != nullptr) ? presented : composite;
}

class VideoManager;

/// Receives each frame a recording hands to its encoder, in encode order, on
/// the main thread: @p width x @p height tightly packed RGBA8, rows in the
/// order the active backend reads its textures. @p rgbaData is valid for the
/// call only.
using EncodedFrameObserver =
    std::function<void(const std::uint8_t *rgbaData, int width, int height)>;

/// Lifecycle of the capture recorder as seen from the main thread.
/// @c FINALIZING is the window between a stop and the async finalize thread
/// closing the encoder, during which @c VideoManager::toggleCapture drops
/// every toggle — a caller that restarts a capture waits for @c IDLE first.
enum class RecordingState { IDLE, RECORDING, FINALIZING };

/// The engine-common headless capture verbs, `--auto-screenshot` and
/// `--auto-record`. A launch requests each independently, and each needs its
/// own handler: one that services the flag and closes the window when done.
enum class AutoCaptureVerb {
    SCREENSHOT,
    RECORD,
};

/// One flag per @c AutoCaptureVerb, for a set of requested verbs or a set of
/// verbs a handler was declared for.
struct AutoCaptureVerbs {
    bool screenshot_ = false;
    bool record_ = false;

    constexpr bool any() const {
        return screenshot_ || record_;
    }
    constexpr bool operator==(const AutoCaptureVerbs &) const = default;
};

/// The requested verbs no handler was declared for. Per verb on purpose: a
/// handler for one verb never covers a request for the other.
constexpr AutoCaptureVerbs
unhandledAutoCaptureVerbs(AutoCaptureVerbs requested, AutoCaptureVerbs declared) {
    return AutoCaptureVerbs{
        requested.screenshot_ && !declared.screenshot_,
        requested.record_ && !declared.record_
    };
}

/// The command-line spelling of the verbs in @p verbs, for a diagnostic.
/// Empty for the empty set.
constexpr const char *autoCaptureFlagList(AutoCaptureVerbs verbs) {
    if (verbs.screenshot_ && verbs.record_) {
        return "--auto-screenshot and --auto-record";
    }
    if (verbs.screenshot_) {
        return "--auto-screenshot";
    }
    return verbs.record_ ? "--auto-record" : "";
}

namespace detail {

enum class AutoCapturePacing {
    FIXED_STEP,
    FIXED_STEP_DETERMINISTIC_CAPTURE,
    REAL_TIME_REQUESTED,
    REAL_TIME_AUDIO_INPUT,
};

constexpr AutoCapturePacing autoCapturePacingFrom(
    bool autoRecordActive,
    bool screenshotOrGuiActive,
    bool autoRecordRealTime,
    bool commandRealTime,
    bool audioInputArmed
) {
    const bool realTimeRequested = autoRecordRealTime || commandRealTime;
    if (screenshotOrGuiActive && (realTimeRequested || audioInputArmed)) {
        return AutoCapturePacing::FIXED_STEP_DETERMINISTIC_CAPTURE;
    }
    if (!autoRecordActive) {
        return AutoCapturePacing::FIXED_STEP;
    }
    if (realTimeRequested) {
        return AutoCapturePacing::REAL_TIME_REQUESTED;
    }
    if (audioInputArmed) {
        return AutoCapturePacing::REAL_TIME_AUDIO_INPUT;
    }
    return AutoCapturePacing::FIXED_STEP;
}

constexpr bool usesFixedStep(AutoCapturePacing pacing) {
    return pacing == AutoCapturePacing::FIXED_STEP ||
           pacing == AutoCapturePacing::FIXED_STEP_DETERMINISTIC_CAPTURE;
}

struct AutoRecordWindowStep {
    std::int64_t seenTicks_ = 0;
    bool stop_ = false;
};

constexpr AutoRecordWindowStep
autoRecordWindowStep(std::int64_t previouslySeenTicks, std::int64_t currentTicks, int targetTicks) {
    if (previouslySeenTicks >= targetTicks) {
        return AutoRecordWindowStep{previouslySeenTicks, true};
    }
    return AutoRecordWindowStep{currentTicks, false};
}

} // namespace detail

/// Derives the lifecycle state from the two atomic flags @c VideoManager
/// publishes. @c FINALIZING wins when both are set: a stop raises the
/// finalize flag before it clears the capture flag, and the recorder is
/// already shutting down in between. Pure on purpose — a @c constexpr body
/// cannot take the recorder mutex, which the finalize thread holds for the
/// whole encoder flush.
constexpr RecordingState recordingStateFrom(bool finalizeInProgress, bool captureEnabled) {
    if (finalizeInProgress) {
        return RecordingState::FINALIZING;
    }
    return captureEnabled ? RecordingState::RECORDING : RecordingState::IDLE;
}

/// Resolved encoder output size, in pixels.
struct CaptureOutputResolution {
    int width_ = 0;
    int height_ = 0;
};

namespace detail {

/// Rounds down to even for yuv420p, floored at 2 so a degenerate override
/// (0 or 1) never hands the encoder a zero-sized dimension.
constexpr int floorCaptureDimension(int value) {
    const int even = value & ~1;
    return even < 2 ? 2 : even;
}

} // namespace detail

/// Resolves the encoder output size from the two `configureCaptureOutputResolution`
/// overrides (`<= 0` = unset) and the render output's width/height. Both
/// unset passes the render pair through unrounded, so that path stays
/// byte-identical to following the render output directly; any set
/// dimension, and every derived one, rounds down to even and floors at 2.
/// A render pair with a dimension `< 1` (the viewport is 0×0 before the
/// window reports its first size, and while minimized) has no aspect to
/// derive from and counts as square, so the derived axis mirrors the set
/// one instead of dividing by zero. Pure on purpose — no GPU or
/// render-manager access needed to test the derivation.
constexpr CaptureOutputResolution resolveCaptureOutputResolution(
    int overrideWidth, int overrideHeight, int renderWidth, int renderHeight
) {
    if (overrideWidth <= 0 && overrideHeight <= 0) {
        return CaptureOutputResolution{renderWidth, renderHeight};
    }
    const bool hasRenderAspect = renderWidth > 0 && renderHeight > 0;
    const int aspectWidth = hasRenderAspect ? renderWidth : 1;
    const int aspectHeight = hasRenderAspect ? renderHeight : 1;
    if (overrideHeight <= 0) {
        const int width = detail::floorCaptureDimension(overrideWidth);
        const int height = detail::floorCaptureDimension(width * aspectHeight / aspectWidth);
        return CaptureOutputResolution{width, height};
    }
    if (overrideWidth <= 0) {
        const int height = detail::floorCaptureDimension(overrideHeight);
        const int width = detail::floorCaptureDimension(height * aspectWidth / aspectHeight);
        return CaptureOutputResolution{width, height};
    }
    return CaptureOutputResolution{
        detail::floorCaptureDimension(overrideWidth),
        detail::floorCaptureDimension(overrideHeight)
    };
}

} // namespace IRVideo

#endif /* IR_VIDEO_TYPES_H */
