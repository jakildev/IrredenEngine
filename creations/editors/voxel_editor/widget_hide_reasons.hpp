#ifndef WIDGET_HIDE_REASONS_H
#define WIDGET_HIDE_REASONS_H

#include <irreden/ir_entity.hpp>
#include <irreden/render/widgets.hpp>

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace IRVoxelEditor {

enum class HideReason : std::uint8_t {
    DOCUMENT_MODAL = 0,
    MOTION_PREVIEW,
    LOD_COMPARISON,
    WORKSPACE,
    HELP_OVERLAY,
    ACTIONS_WINDOW,
};

static_assert(
    static_cast<unsigned>(HideReason::ACTIONS_WINDOW) < 8,
    "HideReason bitmask must fit in std::uint8_t"
);

// Every editor modal layer represents its visibility ownership in this registry.
class WidgetHideReasons {
  public:
    void
    add(IREntity::EntityId widget,
        IRComponents::C_Widget &widgetState,
        HideReason reason,
        bool disable = false) {
        auto [it, inserted] = m_records.try_emplace(widget);
        auto &record = it->second;
        if (inserted)
            record.baseVisible_ = widgetState.visible_;

        const std::uint8_t reasonBit = bit(reason);
        record.hideReasons_ |= reasonBit;
        IRPrefab::Widget::setVisible(widget, false);

        if (!disable)
            return;
        if (record.disableReasons_ == 0)
            record.baseDisabled_ = widgetState.disabled_;
        record.disableReasons_ |= reasonBit;
        IRPrefab::Widget::setDisabled(widget, true);
    }

    void remove(IREntity::EntityId widget, HideReason reason) {
        const auto found = m_records.find(widget);
        if (found == m_records.end())
            return;
        if (!IREntity::entityExists(widget)) {
            m_records.erase(found);
            return;
        }

        auto &record = found->second;
        const std::uint8_t reasonBit = bit(reason);
        const bool removedDisablingReason = (record.disableReasons_ & reasonBit) != 0;
        record.hideReasons_ &= static_cast<std::uint8_t>(~reasonBit);
        record.disableReasons_ &= static_cast<std::uint8_t>(~reasonBit);
        if (removedDisablingReason && record.disableReasons_ == 0)
            IRPrefab::Widget::setDisabled(widget, record.baseDisabled_);
        if (record.hideReasons_ != 0)
            return;

        IRPrefab::Widget::setVisible(widget, record.baseVisible_);
        m_records.erase(found);
    }

    void removeEverywhere(HideReason reason) {
        for (auto it = m_records.begin(); it != m_records.end();) {
            const auto widget = it->first;
            ++it;
            remove(widget, reason);
        }
    }

    bool contains(IREntity::EntityId widget, HideReason reason) const {
        const auto found = m_records.find(widget);
        return found != m_records.end() && (found->second.hideReasons_ & bit(reason)) != 0;
    }

    void reapply(HideReason reason) {
        for (auto it = m_records.begin(); it != m_records.end();) {
            const auto widget = it->first;
            const auto &record = it->second;
            if (!IREntity::entityExists(widget)) {
                it = m_records.erase(it);
                continue;
            }
            ++it;
            if ((record.hideReasons_ & bit(reason)) != 0)
                IRPrefab::Widget::setVisible(widget, false);
        }
    }

    std::size_t size() const {
        return m_records.size();
    }

  private:
    struct Record {
        std::uint8_t hideReasons_ = 0;
        std::uint8_t disableReasons_ = 0;
        bool baseVisible_ = true;
        bool baseDisabled_ = false;
    };

    static constexpr std::uint8_t bit(HideReason reason) {
        return static_cast<std::uint8_t>(1u << static_cast<unsigned>(reason));
    }

    std::unordered_map<IREntity::EntityId, Record> m_records;
};

} // namespace IRVoxelEditor

#endif // WIDGET_HIDE_REASONS_H
