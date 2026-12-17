#ifndef PRESENTED_PICK_H
#define PRESENTED_PICK_H

#include <irreden/ir_entity.hpp>

#include <irreden/render/ir_render_types.hpp>

#include <cstdint>

namespace IRRender {

struct MouseTrixelPick {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    int priority_ = 0;
    int isoDepth_ = 0;
    std::uint64_t frameId_ = 0;
    // Newest completed record's frame id in the same history state the served
    // record came from; frameId_ is below it only while the test-only
    // previous-record fault is armed. 0 when nothing has completed.
    std::uint64_t newestCompletedFrameId_ = 0;
    IRMath::ivec2 renderedCursorPixel_{};
    bool stale_ = false;
};

struct PresentedPickRecord {
    HoveredEntityIdLayout layout_{};
    std::uint64_t frameId_ = 0;
    IRMath::ivec2 cursorPixel_{};
    double cursorSampleSeconds_ = 0.0;
};

enum class PickConsumer : unsigned {
    ENTITY_HOVER = 1u << 0,
    GIZMO = 1u << 1,
};

namespace detail {

class PresentedPickQuery {
  public:
    enum class Request { BUSY, SHARED, QUEUED };

    Request request(
        std::uint64_t frameId,
        IRMath::ivec2 cursorPixel,
        PickConsumer consumer,
        std::uint64_t completedSerial
    ) {
        const auto bit = static_cast<unsigned>(consumer);
        if (matches(frameId, cursorPixel)) {
            m_consumers |= bit;
            return Request::SHARED;
        }
        // The shared result stays available to existing consumers. A submitted
        // slot cannot be reused before its GPU write retires, even after cancellation.
        if (m_consumers != 0 || (submitted() && completedSerial < m_submissionSerial)) {
            return Request::BUSY;
        }
        m_record.frameId_ = frameId;
        m_record.cursorPixel_ = cursorPixel;
        m_consumers = bit;
        m_state = State::QUEUED;
        return Request::QUEUED;
    }

    void cancel(std::uint64_t frameId, IRMath::ivec2 cursorPixel, PickConsumer consumer) {
        if (!matches(frameId, cursorPixel)) {
            return;
        }
        m_consumers &= ~static_cast<unsigned>(consumer);
        if (m_consumers == 0 && queued()) {
            m_state = State::IDLE;
        }
    }

    bool queued() const {
        return m_state == State::QUEUED;
    }

    bool submitted() const {
        return m_state == State::SUBMITTED;
    }

    IRMath::ivec2 cursorPixel() const {
        return m_record.cursorPixel_;
    }

    void submit(std::uint64_t submissionSerial) {
        m_submissionSerial = submissionSerial;
        m_state = State::SUBMITTED;
    }

    template <typename ReadLayout>
    const PresentedPickRecord *take(
        std::uint64_t frameId,
        IRMath::ivec2 cursorPixel,
        PickConsumer consumer,
        std::uint64_t completedSerial,
        ReadLayout readLayout
    ) {
        const auto bit = static_cast<unsigned>(consumer);
        if (!matches(frameId, cursorPixel) || (m_consumers & bit) == 0) {
            return nullptr;
        }
        if (submitted() && completedSerial >= m_submissionSerial) {
            readLayout(m_record.layout_);
            m_state = State::READY;
        }
        if (m_state != State::READY) {
            return nullptr;
        }
        m_consumers &= ~bit;
        return &m_record;
    }

  private:
    enum class State { IDLE, QUEUED, SUBMITTED, READY };

    bool matches(std::uint64_t frameId, IRMath::ivec2 cursorPixel) const {
        return m_state != State::IDLE && m_record.frameId_ == frameId &&
               m_record.cursorPixel_ == cursorPixel;
    }

    PresentedPickRecord m_record{};
    unsigned m_consumers = 0;
    State m_state = State::IDLE;
    std::uint64_t m_submissionSerial = 0;
};

} // namespace detail

class PresentedPickHistory {
  public:
    void accept(const PresentedPickRecord &record) {
        if (!m_hasNewest || record.frameId_ > m_newest.frameId_) {
            if (m_hasNewest) {
                m_previous = m_newest;
                m_hasPrevious = true;
            }
            m_newest = record;
            m_hasNewest = true;
            return;
        }
        if (record.frameId_ == m_newest.frameId_) {
            m_newest = record;
            return;
        }
        if (!m_hasPrevious || record.frameId_ > m_previous.frameId_) {
            m_previous = record;
            m_hasPrevious = true;
        }
    }

    const PresentedPickRecord *served(bool servePrevious) const {
        if (servePrevious && m_hasPrevious) {
            return &m_previous;
        }
        return m_hasNewest ? &m_newest : nullptr;
    }

    std::uint64_t newestFrameId() const {
        return m_hasNewest ? m_newest.frameId_ : 0;
    }

  private:
    PresentedPickRecord m_newest{};
    PresentedPickRecord m_previous{};
    bool m_hasNewest = false;
    bool m_hasPrevious = false;
};

template <typename IsEntityLive>
MouseTrixelPick resolvePresentedPick(
    const PresentedPickRecord *record, IRMath::ivec2 currentCursorPixel, IsEntityLive isEntityLive
) {
    if (record == nullptr) {
        return {};
    }

    MouseTrixelPick result;
    result.frameId_ = record->frameId_;
    result.renderedCursorPixel_ = record->cursorPixel_;
    result.stale_ = record->cursorPixel_ != currentCursorPixel;

    const IREntity::EntityId entity =
        static_cast<IREntity::EntityId>(decodeCarrierEntityId(record->layout_.entityId_));
    if (entity == IREntity::kNullEntity || !isEntityLive(entity)) {
        return result;
    }

    const DecodedCompositeDepth depth =
        decodeCompositeDepth(compositeRawDepthFromNormalized(record->layout_.depth_));
    result.entity_ = entity;
    result.priority_ = depth.tier_;
    result.isoDepth_ = depth.iso_;
    return result;
}

// Resolves the served record and pairs it with the history's newest frame id
// in one read, so no completion can land between the two.
template <typename IsEntityLive>
MouseTrixelPick resolveServedPick(
    const PresentedPickHistory &history,
    bool servePrevious,
    IRMath::ivec2 currentCursorPixel,
    IsEntityLive isEntityLive
) {
    MouseTrixelPick result =
        resolvePresentedPick(history.served(servePrevious), currentCursorPixel, isEntityLive);
    result.newestCompletedFrameId_ = history.newestFrameId();
    return result;
}

} // namespace IRRender

#endif /* PRESENTED_PICK_H */
