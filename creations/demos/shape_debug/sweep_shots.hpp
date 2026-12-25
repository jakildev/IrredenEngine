#ifndef SHAPE_DEBUG_SWEEP_SHOTS_H
#define SHAPE_DEBUG_SWEEP_SHOTS_H

#include <irreden/ir_video.hpp>

#include <vector>

namespace IRShapeDebug {

// Shared shot-table emission for the sweep-flag family (--spin-yaw,
// --pivot-focus-demo, --pivot-verify, --pan-sweep, --yaw-sweep): reserves
// both vectors up front — `shots`/`labels` must never reallocate mid-loop,
// since every shot's `label_` points into `labels` — then for each index
// formats the label (`formatLabel`) and asks `makeShot` for the rest of the
// shot's fields.
template <typename LabelArray, typename FormatLabelFn, typename MakeShotFn>
void emitSweepShots(
    std::vector<IRVideo::AutoScreenshotShot> &shots,
    std::vector<LabelArray> &labels,
    int n,
    FormatLabelFn &&formatLabel,
    MakeShotFn &&makeShot
) {
    labels.reserve(n);
    shots.reserve(n);
    for (int i = 0; i < n; ++i) {
        auto &label = labels.emplace_back();
        formatLabel(label, i);
        IRVideo::AutoScreenshotShot shot = makeShot(i);
        shot.label_ = label.data();
        shots.push_back(shot);
    }
}

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_SWEEP_SHOTS_H
