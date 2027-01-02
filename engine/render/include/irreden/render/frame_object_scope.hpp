#ifndef FRAME_OBJECT_SCOPE_H
#define FRAME_OBJECT_SCOPE_H

namespace IRRender {

/// Bounds the lifetime of the graphics objects one frame creates.
///
/// Metal hands out drawables, command buffers and encoders autoreleased, so
/// without a scope each one lives until the process exits. Anything that must
/// outlive the scope is retained by its owner. Scopes nest and close in
/// reverse order on the thread that opened them. Other backends do nothing.
class FrameObjectScope {
  public:
    FrameObjectScope();
    ~FrameObjectScope();

    FrameObjectScope(const FrameObjectScope &) = delete;
    FrameObjectScope &operator=(const FrameObjectScope &) = delete;

  private:
    [[maybe_unused]] void *m_pool = nullptr;
};

} // namespace IRRender

#endif /* FRAME_OBJECT_SCOPE_H */
