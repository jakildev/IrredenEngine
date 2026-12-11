#ifndef SCREEN_PASS_PUBLICATION_H
#define SCREEN_PASS_PUBLICATION_H

#include <cstdint>
#include <limits>

namespace IRPrefab {

// Tracks an output that becomes presentable only after its screen pass finishes.
struct ScreenPassPublication {
    void beginFrame(std::uint64_t renderTick) {
        m_renderTick_ = renderTick;
    }

    void withdraw() {
        m_publishedRenderTick_ = kNotPublished;
    }

    void publish() {
        m_publishedRenderTick_ = m_renderTick_;
    }

    bool current(std::uint64_t renderTick) const {
        return m_publishedRenderTick_ == renderTick;
    }

  private:
    static constexpr std::uint64_t kNotPublished = std::numeric_limits<std::uint64_t>::max();

    std::uint64_t m_renderTick_ = 0;
    std::uint64_t m_publishedRenderTick_ = kNotPublished;
};

} // namespace IRPrefab

#endif /* SCREEN_PASS_PUBLICATION_H */
