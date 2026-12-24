#ifndef PRESENTED_MAIN_COLOR_H
#define PRESENTED_MAIN_COLOR_H

#include <cstdint>
#include <limits>

namespace IRRender {

class Texture2D;

// The colour image a screen pass drew to be presented in place of the main
// framebuffer's own, and the RENDER tick it drew it on. The last pass to
// publish in a tick owns the presented image. Non-owning: the publisher keeps
// the image alive through the tick it published on.
class PresentedMainColorSlot {
  public:
    void publish(const Texture2D *color, std::uint64_t renderTick) {
        m_color = color;
        m_renderTick = renderTick;
    }

    // Null on a tick no pass published: the composite is presented.
    const Texture2D *colorOrNull(std::uint64_t renderTick) const {
        return m_renderTick == renderTick ? m_color : nullptr;
    }

  private:
    static constexpr std::uint64_t kNeverPublished = std::numeric_limits<std::uint64_t>::max();

    const Texture2D *m_color = nullptr;
    std::uint64_t m_renderTick = kNeverPublished;
};

// Names the slot `publishPresentedMainColor` and `presentedMainColorOrNull`
// use while no RenderManager exists, so a headless test can drive the screen
// passes. The caller owns @p slot and clears the hook with null before the
// slot dies. Ignored whenever a RenderManager is live.
void setHeadlessPresentedMainColorSlot(PresentedMainColorSlot *slot);

} // namespace IRRender

#endif /* PRESENTED_MAIN_COLOR_H */
