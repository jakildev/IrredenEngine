#ifndef LIT_CANVAS_CHECK_H
#define LIT_CANVAS_CHECK_H

// `LIGHTING_TO_TRIXEL` matches only canvases carrying `C_TriangleCanvasTextures`,
// `C_TrixelCanvasRenderBehavior` and `C_CanvasAOTexture`. A pipeline that
// registers the lit stages without attaching those to any canvas renders
// unlit with no error, and the registered stages still flip the `findSystem`
// branches of their neighbours. This check names that state once.
//
// Pure: no render device, no ECS. The system feeds it one pass at a time.

namespace IRPrefab::LitCanvas {

class UnmatchedPassCheck {
  public:
    void beginPass() {
        matched_ = false;
    }
    void noteCanvas() {
        matched_ = true;
    }
    /// True exactly once per check: at the end of the first pass in which no
    /// canvas matched.
    bool endPassShouldWarn() {
        if (matched_ || warned_) {
            return false;
        }
        warned_ = true;
        return true;
    }

  private:
    bool matched_ = false;
    bool warned_ = false;
};

} // namespace IRPrefab::LitCanvas

#endif /* LIT_CANVAS_CHECK_H */
