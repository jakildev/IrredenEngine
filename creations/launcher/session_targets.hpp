#ifndef IR_LAUNCHER_SESSION_TARGETS_HPP
#define IR_LAUNCHER_SESSION_TARGETS_HPP

// Click targets of the launcher's scripted GUI sessions. A step names the
// control it aims at; the window point comes from that control's live rect on
// the frame the pointer moves, so a session follows the layout at every window
// size and text scale.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/widgets.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace IRLauncher {

/// A place on a widget the scripts named through `IRTest.mark`.
struct Target {
    enum class Spot {
        CENTER,
        DROPDOWN_ITEM, ///< the center of item `index_` of an open dropdown
        TITLE_BAR,     ///< the title run of a panel, where a panel drag starts
        SPLITTER,      ///< the splitter right of a panel `index_` GUI units wide
    };
    const char *name_ = nullptr; ///< null: the event has no position
    Spot spot_ = Spot::CENTER;
    int index_ = 0;
};

struct Step {
    IRVideo::GuiInputEvent event_;
    Target target_;
};

struct SessionShot {
    const char *label_;
    std::span<const Step> steps_;
};

/// The GUI-test shot table of one session. Owns the events the harness reads,
/// so it outlives the game loop and is never rebuilt after `load`.
class SessionScript {
  public:
    void load(std::span<const SessionShot> shots) {
        source_ = shots;
        events_.clear();
        shots_.clear();
        events_.reserve(shots.size());
        for (const SessionShot &shot : shots) {
            auto &events = events_.emplace_back();
            for (const Step &step : shot.steps_) {
                events.push_back(step.event_);
            }
            shots_.push_back(
                {{1.0f, IRMath::vec2(0.0f), 0.0f, shot.label_},
                 events.data(),
                 static_cast<int>(events.size())}
            );
        }
    }

    std::span<const IRVideo::GuiTestShot> shots() const {
        return shots_;
    }

    void mark(std::string name, IREntity::EntityId widget) {
        widgets_[std::move(name)] = widget;
    }

    /// The live, visible widget marked @p name.
    std::optional<IREntity::EntityId> widget(const char *name) const {
        const auto found = widgets_.find(name);
        if (found == widgets_.end() || !IREntity::entityExists(found->second) ||
            !IRPrefab::Widget::isVisible(found->second)) {
            return std::nullopt;
        }
        return found->second;
    }

    /// Aims the pointer moves due on this frame of @p shotIndex. Call it once
    /// per live frame, before the harness dispatches that frame's events.
    void aim(int shotIndex) {
        frame_ = shotIndex == shot_ ? frame_ + 1 : 0;
        shot_ = shotIndex;
        const auto steps = source_[static_cast<std::size_t>(shotIndex)].steps_;
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const Step &step = steps[i];
            if (step.event_.frameOffset_ != frame_ || step.target_.name_ == nullptr) {
                continue;
            }
            const auto point = resolve(step.target_);
            if (!point) {
                IR_LOG_ERROR(
                    "GUI session: no live '{}' at shot {} frame {}",
                    step.target_.name_,
                    shotIndex,
                    frame_
                );
            }
            events_[static_cast<std::size_t>(shotIndex)][i].screenPx_ =
                point ? IRRender::guiTrixelToScreenPx(*point) : IRMath::ivec2(0);
        }
    }

  private:
    std::optional<IRMath::vec2> resolve(const Target &target) const {
        const auto live = widget(target.name_);
        if (!live) {
            return std::nullopt;
        }
        const IREntity::EntityId id = *live;
        const auto origin =
            IRMath::vec2(IREntity::getComponent<IRComponents::C_GuiPosition>(id).pos_);
        const auto size = IRMath::vec2(IREntity::getComponent<IRComponents::C_Widget>(id).size_);
        switch (target.spot_) {
        case Target::Spot::CENTER:
            break;
        case Target::Spot::DROPDOWN_ITEM: {
            if (!IRPrefab::Widget::isDropdownOpen(id)) {
                return std::nullopt;
            }
            const auto &dropdown = IREntity::getComponent<IRComponents::C_WidgetDropdown>(id);
            const auto strip = IRPrefab::Widget::dropdownStripLayout(id);
            return origin +
                   IRMath::vec2(size.x * 0.5f, dropdown.itemCenterOffsetY(strip, target.index_));
        }
        case Target::Spot::TITLE_BAR:
            return origin + IRMath::vec2(size.x * 0.5f, kTitleInset);
        case Target::Spot::SPLITTER:
            return origin +
                   IRMath::vec2(static_cast<float>(target.index_) + kSplitterInset, size.y * 0.4f);
        }
        return origin + size * 0.5f;
    }

    static constexpr float kTitleInset = 9.0f;
    static constexpr float kSplitterInset = 3.0f;

    std::span<const SessionShot> source_;
    std::vector<std::vector<IRVideo::GuiInputEvent>> events_;
    std::vector<IRVideo::GuiTestShot> shots_;
    std::unordered_map<std::string, IREntity::EntityId> widgets_;
    int shot_ = -1;
    int frame_ = 0;
};

} // namespace IRLauncher

#endif /* IR_LAUNCHER_SESSION_TARGETS_HPP */
