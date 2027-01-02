#ifndef IRREDEN_WIDGETS_H
#define IRREDEN_WIDGETS_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/render/image_data.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_image.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_gui_hover_state.hpp>
#include <irreden/render/components/component_widget_focus_request.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/components/component_widget_table.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_hotkeys.hpp>
#include <irreden/render/widget_text_layout.hpp>

#include <climits>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace IRPrefab::Widget {

struct SliderOptions {
    std::optional<float> defaultValue_;
    std::optional<float> step_;
    IREntity::EntityId fieldId_ = IREntity::kNullEntity;
};

inline float clampSliderValue(const IRComponents::C_WidgetSlider &slider, float value) {
    return IRMath::clamp(value, slider.minValue_, slider.maxValue_);
}

// @p value on the lattice of @p step anchored at @p minValue, inside
// [@p minValue, @p maxValue]. A caller that must agree with a slider's snap
// bit for bit (a value modelled away from the widget) calls this overload.
inline float snapSliderValue(float minValue, float maxValue, float step, float value) {
    const float clamped = IRMath::clamp(value, minValue, maxValue);
    const float steps = (clamped - minValue) / step;
    const float latticeValue =
        IRMath::fusedMultiplyAdd(static_cast<float>(IRMath::roundHalfUp(steps)), step, minValue);
    // The fused reconstruction makes every host round k * step + minValue once.
    return IRMath::clamp(latticeValue, minValue, maxValue);
}

inline float snapSliderValue(const IRComponents::C_WidgetSlider &slider, float value) {
    return snapSliderValue(slider.minValue_, slider.maxValue_, slider.step_, value);
}

inline void setSliderValue(IRComponents::C_WidgetSlider &slider, float value) {
    slider.currentValue_ = clampSliderValue(slider, value);
}

inline void resetSliderValue(IRComponents::C_WidgetSlider &slider) {
    slider.currentValue_ = slider.defaultValue_;
}

inline void nudgeSliderValue(IRComponents::C_WidgetSlider &slider, int steps) {
    setSliderValue(slider, slider.currentValue_ + static_cast<float>(steps) * slider.step_);
}

inline IRPrefab::GuiRect sliderThumbRect(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetSlider &slider,
    const IRComponents::C_GuiPosition &guiPos,
    const WidgetTheme &theme,
    const IRPrefab::Text::TextSpec &themeText = IRPrefab::WidgetText::latticeThemeText()
) {
    const int labelHeight = IRPrefab::WidgetText::sliderLabelHeight(slider, themeText);
    const float range = slider.maxValue_ - slider.minValue_;
    const float fraction =
        range > 0.0f ? IRMath::clamp((slider.currentValue_ - slider.minValue_) / range, 0.0f, 1.0f)
                     : 0.0f;
    const int thumbWidth = theme.sliderThumbWidth_;
    return {
        IRMath::ivec2(
            guiPos.pos_.x +
                static_cast<int>(fraction * static_cast<float>(widget.size_.x - thumbWidth)),
            guiPos.pos_.y + labelHeight
        ),
        IRMath::ivec2(thumbWidth, widget.size_.y - labelHeight),
    };
}

// A hit region draws nothing, so keyboard focus on one would be invisible.
inline bool isTabFocusCandidate(const IRComponents::C_Widget &widget) {
    return widget.visible_ && !widget.disabled_ &&
           widget.kind_ != IRComponents::WidgetKind::TEXT_INPUT &&
           widget.kind_ != IRComponents::WidgetKind::NUMBER_FIELD &&
           widget.kind_ != IRComponents::WidgetKind::HIT_REGION;
}

inline bool takesKeyboardFocus(const IRComponents::C_Widget &widget) {
    return widget.visible_ && !widget.disabled_ &&
           (widget.kind_ == IRComponents::WidgetKind::TEXT_INPUT ||
            widget.kind_ == IRComponents::WidgetKind::NUMBER_FIELD);
}

// The single widget WIDGET_INPUT routes hover to: among enabled widgets whose
// `C_HitBox2DGui::hovered_` is set, the highest `C_Widget::zOrder_`; on equal
// z-order the one met last in archetype iteration wins. Every
// `C_HitBox2DGui` entity must carry a `C_Widget`. kNullEntity when none.
inline IREntity::EntityId topmostHoveredWidget() {
    IREntity::EntityId topmost = IREntity::kNullEntity;
    int topZ = INT_MIN;
    IREntity::forEachComponent<IRComponents::C_HitBox2DGui>(
        [&topmost, &topZ](IREntity::EntityId &id, IRComponents::C_HitBox2DGui &hitbox) {
            if (!hitbox.hovered_) {
                return;
            }
            const auto &widget = IREntity::getComponent<IRComponents::C_Widget>(id);
            if (widget.visible_ && !widget.disabled_ && widget.zOrder_ >= topZ) {
                topZ = widget.zOrder_;
                topmost = id;
            }
        }
    );
    return topmost;
}

// Ergonomic free-function constructors for the five Phase-0 minimum
// widgets. Each call produces a single entity carrying:
//   - C_Widget       (header — kind + size + disabled flag)
//   - C_GuiPosition  (top-left position on the GUI canvas)
//   - C_GuiElement   (tag for canvas-scoped iteration)
//   - C_WidgetState  (interactive state; default-constructed)
//   - C_WidgetPanel / C_WidgetLabel / C_WidgetButton / C_WidgetSlider
//                    / C_WidgetCheckbox (kind-specific data; HIT_REGION
//                    has none)
//   - C_HitBox2DGui  (only for interactive kinds — BUTTON, SLIDER,
//                    CHECKBOX, HIT_REGION. PANEL and LABEL skip the hitbox
//                    so they do not consume mouse hover.)
//
// Z-order routing (C_Widget::zOrder_) resolves overlap only among entities
// that carry C_HitBox2DGui. PANEL and LABEL have no hitbox and therefore
// do not participate in z-order routing — a panel placed over a button
// does NOT block the button's click. To make a panel click-blocking, add
// C_HitBox2DGui manually: IREntity::setComponent(panelId, C_HitBox2DGui{panelSize});
//
// Returned `EntityId` is the widget's address; consumers use
// `wasClicked`, `sliderValue`, `checkboxState` to read interaction
// results between frames.

inline IREntity::EntityId makePanel(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string title = "",
    bool drawBorder = true,
    int zOrder = 0,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_Widget widget{IRComponents::WidgetKind::PANEL, size, zOrder};
    widget.coversBelow_ = true;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        widget,
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        IRComponents::C_WidgetPanel{std::move(title), drawBorder, font}
    );
}

inline IREntity::EntityId makeLabel(
    IRMath::ivec2 pos,
    std::string text,
    IRMath::Color colorOverride = IRMath::Color{0, 0, 0, 0},
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetLabel labelData;
    labelData.text_ = std::move(text);
    labelData.colorOverride_ = colorOverride;
    labelData.textSize_ = textSize;
    labelData.font_ = font;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::LABEL, IRMath::ivec2(0, 0)},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        std::move(labelData)
    );
}

inline IREntity::EntityId makeButton(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string label,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetButton buttonData;
    buttonData.label_ = std::move(label);
    buttonData.textSize_ = textSize;
    buttonData.font_ = font;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::BUTTON, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(buttonData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeSlider(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string label,
    float minValue,
    float maxValue,
    float initialValue,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    SliderOptions options = {},
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetSlider sliderData;
    sliderData.label_ = std::move(label);
    sliderData.minValue_ = minValue;
    sliderData.maxValue_ = maxValue;
    sliderData.currentValue_ = IRMath::clamp(initialValue, minValue, maxValue);
    sliderData.defaultValue_ =
        IRMath::clamp(options.defaultValue_.value_or(sliderData.currentValue_), minValue, maxValue);
    const float range = maxValue - minValue;
    sliderData.step_ = options.step_.value_or(range > 0.0f ? range / 100.0f : 1.0f);
    IR_ASSERT(
        IRMath::isFinite(sliderData.step_) && sliderData.step_ > 0.0f,
        "C_WidgetSlider step must be finite and above zero"
    );
    sliderData.fieldId_ = options.fieldId_;
    sliderData.textSize_ = textSize;
    sliderData.font_ = font;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::SLIDER, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(sliderData),
        IRComponents::C_HitBox2DGui{size}
    );
}

// HIT_REGION — an invisible widget: hover, press and click route through
// WIDGET_INPUT exactly as for a button (z-order included), but no renderer
// draws it. Lay one over content drawn elsewhere to make that content one
// hover / click target; the caller draws its own hover feedback.
inline IREntity::EntityId makeHitRegion(IRMath::ivec2 pos, IRMath::ivec2 size, int zOrder = 0) {
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::HIT_REGION, size, zOrder},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeCheckbox(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string label,
    bool initialChecked = false,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetCheckbox checkboxData;
    checkboxData.label_ = std::move(label);
    checkboxData.checked_ = initialChecked;
    checkboxData.textSize_ = textSize;
    checkboxData.font_ = font;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::CHECKBOX, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(checkboxData),
        IRComponents::C_HitBox2DGui{size}
    );
}

// Read-the-interaction-result helpers. These DO `getComponent` —
// allowed because they belong to creation per-frame logic,
// not from inside a system tick.
inline bool wasClicked(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetState>(widget).fireAction_;
}

inline bool isHovered(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetState>(widget).hovered_;
}

inline bool isPressed(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetState>(widget).pressed_;
}

inline float sliderValue(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetSlider>(widget).currentValue_;
}

inline bool checkboxState(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetCheckbox>(widget).checked_;
}

// WIDGET_INPUT::create() calls this, so the singleton's first-use
// createEntity never runs from a focus() made inside a system tick.
inline void ensureFocusRequestSingleton() {
    IREntity::singleton<IRComponents::C_WidgetFocusRequest>();
}

// Moves keyboard focus to `widget` at the next WIDGET_INPUT beginTick, as a
// pointer click on it would, so a key command can focus a text input without
// typing its own key into it. The latest request in a frame wins.
inline void focus(IREntity::EntityId widget) {
    IREntity::singleton<IRComponents::C_WidgetFocusRequest>().widget_ = widget;
}

// The pending focus() request, cleared by the read; kNullEntity when none.
inline IREntity::EntityId takeFocusRequest() {
    auto *request = IREntity::singletonOrNull<IRComponents::C_WidgetFocusRequest>();
    if (request == nullptr) {
        return IREntity::kNullEntity;
    }
    return std::exchange(request->widget_, IREntity::kNullEntity);
}

inline IREntity::EntityId focusedWidget() {
    const auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
    if (frame == nullptr || !IREntity::entityExists(frame->focusedWidget_)) {
        return IREntity::kNullEntity;
    }
    return frame->focusedWidget_;
}

inline bool focusVisible() {
    const auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
    return frame != nullptr && frame->focusVisible_ &&
           IREntity::entityExists(frame->focusedWidget_);
}

inline bool hintsVisible() {
    const auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
    return frame != nullptr && frame->hintsVisible_;
}

// Hovered-widget export. Create one C_GuiHoverState singleton per
// world with makeGuiHoverState(); WIDGET_INPUT::endTick publishes the
// z-ordered topmost hovered widget into it each frame. hoveredWidget()
// reads it back — kNullEntity when nothing is hovered or no singleton
// exists. Lets a headless GUI test assert "which widget is hovered"
// without re-scanning every hitbox.
inline IREntity::EntityId makeGuiHoverState() {
    return IREntity::createEntity(IRComponents::C_GuiHoverState{});
}

inline IREntity::EntityId hoveredWidget() {
    IREntity::EntityId result = IREntity::kNullEntity;
    IREntity::forEachComponent<IRComponents::C_GuiHoverState>(
        [&result](IREntity::EntityId &, IRComponents::C_GuiHoverState &hoverState) {
            result = hoverState.hoveredWidget_;
        }
    );
    return result;
}

inline void setSliderValue(IREntity::EntityId widget, float value) {
    auto &slider = IREntity::getComponent<IRComponents::C_WidgetSlider>(widget);
    setSliderValue(slider, value);
}

inline void setCheckboxState(IREntity::EntityId widget, bool checked) {
    IREntity::getComponent<IRComponents::C_WidgetCheckbox>(widget).checked_ = checked;
}

inline void setDisabled(IREntity::EntityId widget, bool disabled) {
    IREntity::getComponent<IRComponents::C_Widget>(widget).disabled_ = disabled;
}

// Visibility is independent of disabled state. Hiding cancels gestures and edits;
// showing restores the same layout and values without restoring keyboard focus.
inline bool isVisible(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_Widget>(widget).visible_;
}

inline void setVisible(IREntity::EntityId widget, bool visible) {
    auto &header = IREntity::getComponent<IRComponents::C_Widget>(widget);
    if (header.visible_ == visible) {
        return;
    }
    header.visible_ = visible;
    if (auto hitbox = IREntity::getComponentOptional<IRComponents::C_HitBox2DGui>(widget)) {
        (*hitbox)->enabled_ = visible;
    }
    if (visible) {
        return;
    }
    if (auto state = IREntity::getComponentOptional<IRComponents::C_WidgetState>(widget)) {
        **state = IRComponents::C_WidgetState{};
    }
    if (auto hitbox = IREntity::getComponentOptional<IRComponents::C_HitBox2DGui>(widget)) {
        (*hitbox)->hovered_ = false;
        if (header.kind_ == IRComponents::WidgetKind::DROPDOWN) {
            (*hitbox)->size_ = header.size_;
            (*hitbox)->offset_ = IRMath::ivec2(0);
        }
    }
    if (auto dropdown = IREntity::getComponentOptional<IRComponents::C_WidgetDropdown>(widget)) {
        (*dropdown)->isOpen_ = false;
        (*dropdown)->typeahead_.clear();
        if (header.zOrder_ >= IRComponents::kWidgetDropdownOpenZBias) {
            header.zOrder_ -= IRComponents::kWidgetDropdownOpenZBias;
        }
    }
    if (auto field = IREntity::getComponentOptional<IRComponents::C_WidgetNumberField>(widget)) {
        (*field)->editing_ = false;
        (*field)->editBuffer_.clear();
    }
    if (auto *request = IREntity::singletonOrNull<IRComponents::C_WidgetFocusRequest>();
        request != nullptr && request->widget_ == widget) {
        request->widget_ = IREntity::kNullEntity;
    }
    if (auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
        frame != nullptr && frame->focusedWidget_ == widget) {
        frame->focusedWidget_ = IREntity::kNullEntity;
        frame->focusVisible_ = false;
    }
    IREntity::forEachComponent<IRComponents::C_GuiHoverState>(
        [widget](IREntity::EntityId &, IRComponents::C_GuiHoverState &hover) {
            if (hover.hoveredWidget_ == widget) {
                hover.hoveredWidget_ = IREntity::kNullEntity;
            }
        }
    );
    if (auto *layout = IREntity::singletonOrNull<IRComponents::C_LayoutState>();
        layout != nullptr && layout->draggedPanelEntity_ == widget) {
        layout->draggedPanelEntity_ = IREntity::kNullEntity;
        layout->draggedPanelNodeIdx_ = -1;
    }
}

// Declares (or withdraws) `widget` as a deliberate cover for the GUI layout
// audit (`C_Widget::coversBelow_`). makePanel and makeDropdown declare theirs.
inline void setCoversBelow(IREntity::EntityId widget, bool covers) {
    IREntity::getComponent<IRComponents::C_Widget>(widget).coversBelow_ = covers;
}

inline bool coversBelow(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_Widget>(widget).coversBelow_;
}

inline void setButtonLabel(IREntity::EntityId widget, std::string label) {
    IREntity::getComponent<IRComponents::C_WidgetButton>(widget).label_ = std::move(label);
}

inline void setLabelText(IREntity::EntityId widget, std::string text) {
    IREntity::getComponent<IRComponents::C_WidgetLabel>(widget).text_ = std::move(text);
}

// ---------------------------------------------------------------------------
// Compound widgets: list, dropdown, radio, text input, scroll.
// ---------------------------------------------------------------------------

inline IREntity::EntityId makeList(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::vector<std::string> items,
    int initialSelected = -1,
    int itemHeight = 18,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetList listData;
    listData.items_ = std::move(items);
    listData.selectedIndex_ = initialSelected;
    listData.itemHeight_ = itemHeight;
    listData.textSize_ = textSize;
    listData.font_ = font;
    detail::prepareWidgetFont(font);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::LIST, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(listData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeDropdown(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::vector<std::string> items,
    int initialSelected = 0,
    int itemHeight = 18,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetDropdown ddData;
    ddData.items_ = std::move(items);
    ddData.selectedIndex_ = initialSelected;
    ddData.itemHeight_ = itemHeight;
    ddData.textSize_ = textSize;
    ddData.font_ = font;
    detail::prepareWidgetFont(font);
    IRComponents::C_Widget widget{IRComponents::WidgetKind::DROPDOWN, size};
    widget.coversBelow_ = true;
    return IREntity::createEntity(
        widget,
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(ddData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeRadio(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string label,
    std::uint32_t groupId,
    int value,
    bool initialSelected = false
) {
    IRComponents::C_WidgetRadio radioData;
    radioData.label_ = std::move(label);
    radioData.groupId_ = groupId;
    radioData.value_ = value;
    radioData.selected_ = initialSelected;
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::RADIO, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(radioData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeTextInput(
    IRMath::ivec2 pos, IRMath::ivec2 size, std::string initialText = "", int maxLength = 0
) {
    IRComponents::C_WidgetTextInput tiData;
    tiData.text_ = std::move(initialText);
    tiData.cursorPos_ = static_cast<int>(tiData.text_.size());
    tiData.maxLength_ = maxLength;
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::TEXT_INPUT, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(tiData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeNumberField(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    float value,
    float minValue,
    float maxValue,
    float step = 0.0f,
    IRRender::TextSize textSize = IRRender::TextSize::LARGE,
    IRComponents::WidgetFont font = {}
) {
    IRComponents::C_WidgetNumberField field;
    field.minValue_ = minValue;
    field.maxValue_ = maxValue;
    field.step_ = step;
    field.textSize_ = textSize;
    field.font_ = font;
    detail::prepareWidgetFont(font);
    field.setValue(value);
    field.defaultValue_ = field.value_;
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::NUMBER_FIELD, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(field),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IREntity::EntityId makeScroll(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    int contentSize,
    IRComponents::C_WidgetScroll::Axis axis = IRComponents::C_WidgetScroll::Axis::VERTICAL,
    int initialScroll = 0
) {
    IRComponents::C_WidgetScroll scrollData;
    scrollData.axis_ = axis;
    scrollData.contentSize_ = contentSize;
    scrollData.scrollPos_ = initialScroll;
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::SCROLL, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(scrollData),
        IRComponents::C_HitBox2DGui{size}
    );
}

// Readers and mutators for compound widgets. This getComponent use belongs to
// creation per-frame logic, not a system tick.
inline int listSelectedIndex(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetList>(widget).selectedIndex_;
}

// Scrolls the newly selected row into view when, and only when, the call
// changes the selection. A caller that mirrors its own state into the list
// every frame therefore never fights the mouse wheel over the scroll offset.
inline void setListSelectedIndex(IREntity::EntityId widget, int index) {
    auto &list = IREntity::getComponent<IRComponents::C_WidgetList>(widget);
    const int n = static_cast<int>(list.items_.size());
    const int selected = (n == 0) ? -1 : IRMath::clamp(index, -1, n - 1);
    if (selected == list.selectedIndex_) {
        return;
    }
    list.selectedIndex_ = selected;
    list.scrollIntoView(selected, IREntity::getComponent<IRComponents::C_Widget>(widget).size_.y);
}

// Replaces the list's items. A selection still inside the new items stays
// selected, any other clears; the scroll offset is only clamped, so a wheel
// position over a still-selected row is kept.
inline void setListItems(IREntity::EntityId widget, std::vector<std::string> items) {
    auto &list = IREntity::getComponent<IRComponents::C_WidgetList>(widget);
    list.items_ = std::move(items);
    if (list.selectedIndex_ >= static_cast<int>(list.items_.size())) {
        list.selectedIndex_ = -1;
    }
    list.scrollOffset_ =
        list.topIndex(IREntity::getComponent<IRComponents::C_Widget>(widget).size_.y);
}

// A table of text cells: `table` carries the header, the rows and the column
// options; the layout is made by WIDGET_RENDER_TABLE on the first frame it is
// drawn. A table takes a click only when `table.selectable_`.
inline IREntity::EntityId
makeTable(IRMath::ivec2 pos, IRMath::ivec2 size, IRComponents::C_WidgetTable table) {
    const int rowCount = static_cast<int>(table.rows_.size());
    table.selectedRow_ = rowCount == 0 ? -1 : IRMath::clamp(table.selectedRow_, -1, rowCount - 1);
    table.revealRow_ = table.selectedRow_;
    detail::prepareWidgetFont(table.font_);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::TABLE, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(table),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline void setTableHeader(IREntity::EntityId widget, std::vector<std::string> header) {
    IREntity::getComponent<IRComponents::C_WidgetTable>(widget).setHeader(std::move(header));
}

// Replaces the table's rows. A selection still inside the new rows stays
// selected, any other clears; the scroll offset is clamped when the new rows
// are laid out, so a wheel position over a still-selected row is kept.
inline void setTableRows(IREntity::EntityId widget, std::vector<std::vector<std::string>> rows) {
    IREntity::getComponent<IRComponents::C_WidgetTable>(widget).setRows(std::move(rows));
}

inline int tableSelectedRow(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetTable>(widget).selectedRow_;
}

// Scrolls the newly selected row into view, on the next drawn frame, when and
// only when the call changes the selection: the `setListSelectedIndex`
// contract. A negative row clears the selection.
inline void setTableSelectedRow(IREntity::EntityId widget, int row) {
    auto &table = IREntity::getComponent<IRComponents::C_WidgetTable>(widget);
    const int rowCount = static_cast<int>(table.rows_.size());
    const int selected = rowCount == 0 ? -1 : IRMath::clamp(row, -1, rowCount - 1);
    if (selected == table.selectedRow_) {
        return;
    }
    table.selectedRow_ = selected;
    table.revealRow_ = selected;
}

// The GUI canvas size widget geometry is laid out against outside a tick: the
// size WIDGET_INPUT last published, or the live canvas before its first frame.
inline IRMath::ivec2 guiCanvasSize() {
    const auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
    if (frame != nullptr && frame->guiCanvasSize_ != IRMath::ivec2(0)) {
        return frame->guiCanvasSize_;
    }
    return IRPrefab::Layout::guiCanvasSize();
}

// Where @p widget's open strip sits against `guiCanvasSize()` — the placement
// WIDGET_APPLY_DROPDOWN routes and WIDGET_RENDER_DROPDOWN paints.
inline IRComponents::C_WidgetDropdown::StripLayout dropdownStripLayout(IREntity::EntityId widget) {
    const auto &dropdown = IREntity::getComponent<IRComponents::C_WidgetDropdown>(widget);
    const int headerY = IREntity::getComponent<IRComponents::C_GuiPosition>(widget).pos_.y;
    const int headerHeight = IREntity::getComponent<IRComponents::C_Widget>(widget).size_.y;
    return dropdown.stripLayout(headerY, headerHeight, guiCanvasSize().y);
}

inline int dropdownSelectedIndex(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetDropdown>(widget).selectedIndex_;
}

inline bool isDropdownOpen(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetDropdown>(widget).isOpen_;
}

// A negative index clears the selection, as for setListSelectedIndex.
inline void setDropdownSelectedIndex(IREntity::EntityId widget, int index) {
    auto &dd = IREntity::getComponent<IRComponents::C_WidgetDropdown>(widget);
    const int n = static_cast<int>(dd.items_.size());
    dd.selectedIndex_ = (n == 0) ? -1 : IRMath::clamp(index, -1, n - 1);
}

inline void
setDropdownItems(IREntity::EntityId widget, std::vector<std::string> items, int selectedIndex = 0) {
    IREntity::getComponent<IRComponents::C_WidgetDropdown>(widget).items_ = std::move(items);
    setDropdownSelectedIndex(widget, selectedIndex);
}

inline bool radioSelected(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetRadio>(widget).selected_;
}

inline const std::string &textInputValue(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetTextInput>(widget).text_;
}

inline void setTextInputValue(IREntity::EntityId widget, std::string text) {
    auto &ti = IREntity::getComponent<IRComponents::C_WidgetTextInput>(widget);
    ti.text_ = std::move(text);
    ti.cursorPos_ = static_cast<int>(ti.text_.size());
}

inline float numberFieldValue(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetNumberField>(widget).value_;
}

inline void setNumberFieldValue(IREntity::EntityId widget, float value) {
    IREntity::getComponent<IRComponents::C_WidgetNumberField>(widget).setValue(value);
}

inline void setScrollPosition(IREntity::EntityId widget, int pos) {
    auto &sc = IREntity::getComponent<IRComponents::C_WidgetScroll>(widget);
    sc.scrollPos_ = IRMath::max(0, pos);
}

// COLOR_SWATCH — clickable solid-color cell, primarily for palette
// panels. Each swatch carries its own RGBA so a grid of distinct
// colors can be built without theme overrides. Consumers maintain
// "active swatch" mutual exclusion themselves (clear siblings when
// one fires) — the widget framework does not group color swatches.
inline IREntity::EntityId makeColorSwatch(
    IRMath::ivec2 pos, IRMath::ivec2 size, IRMath::Color color, bool initialSelected = false
) {
    IRComponents::C_WidgetColorSwatch swatchData;
    swatchData.color_ = color;
    swatchData.selected_ = initialSelected;
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::COLOR_SWATCH, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        IRComponents::C_WidgetState{},
        std::move(swatchData),
        IRComponents::C_HitBox2DGui{size}
    );
}

inline IRMath::Color colorSwatchColor(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetColorSwatch>(widget).color_;
}

inline void setColorSwatchColor(IREntity::EntityId widget, IRMath::Color color) {
    IREntity::getComponent<IRComponents::C_WidgetColorSwatch>(widget).color_ = color;
}

inline bool colorSwatchSelected(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetColorSwatch>(widget).selected_;
}

inline void setColorSwatchSelected(IREntity::EntityId widget, bool selected) {
    IREntity::getComponent<IRComponents::C_WidgetColorSwatch>(widget).selected_ = selected;
}

// IMAGE — a PNG drawn into the widget's trixel rect by WIDGET_RENDER_IMAGE.
// The file is decoded and box-filtered here, on the calling thread, and again
// only when `setImagePath` / `setImageSize` change its inputs; the component
// keeps the path and the texels, never the decoded image. A missing or
// undecodable file draws a diagonal hatch in the theme's disabled colours and
// `imageError` names the path. The path is trusted: a caller taking it from
// script resolves it inside a base first (`IRGui.makeImage` does). A relative
// path resolves from the working directory.
namespace detail {

// One hatch line every period texels along a row, two texels wide: on the
// parity-aligned origin WIDGET_RENDER_IMAGE draws from, each line is a chain
// of lattice diamonds stepping one column per row, a straight diagonal.
constexpr int kImageHatchPeriod = 8;
constexpr int kImageHatchWidth = 2;

// Decodes the PNG at @p path and box-filters it into @p texelSize texels over
// @p background. False, with @p error naming the path, when it cannot decode.
using ImageDecoder = bool (*)(
    const std::string &path,
    IRMath::ivec2 texelSize,
    IRMath::Color background,
    std::vector<IRMath::Color> &texels,
    std::string &error
);

inline bool decodeImageTexels(
    const std::string &path,
    IRMath::ivec2 texelSize,
    IRMath::Color background,
    std::vector<IRMath::Color> &texels,
    std::string &error
) {
    const IRRender::ImageData decoded{path.c_str(), error};
    if (decoded.data_ == nullptr) {
        return false;
    }
    texels = IRRender::boxFilterToTrixels(
        decoded.data_,
        IRMath::ivec2(decoded.width_, decoded.height_),
        texelSize,
        background
    );
    return true;
}

inline void
loadImageTexels(IRComponents::C_WidgetImage &image, IRMath::ivec2 size, ImageDecoder decoder) {
    const WidgetTheme &theme = defaultTheme();
    image.texelSize_ = IRMath::max(size, IRMath::ivec2(0));
    image.error_.clear();
    image.loaded_ =
        decoder(image.path_, image.texelSize_, theme.backgroundIdle_, image.texels_, image.error_);
    if (image.loaded_) {
        return;
    }
    IRE_LOG_WARN("IRPrefab::Widget::makeImage: {}", image.error_);
    image.texels_.assign(
        static_cast<std::size_t>(image.texelSize_.x) * image.texelSize_.y,
        theme.backgroundDisabled_
    );
    for (int y = 0; y < image.texelSize_.y; ++y) {
        for (int x = 0; x < image.texelSize_.x; ++x) {
            if ((x + y) % kImageHatchPeriod < kImageHatchWidth) {
                image.texels_[static_cast<std::size_t>(y) * image.texelSize_.x + x] =
                    theme.textDisabled_;
            }
        }
    }
}

} // namespace detail

inline IREntity::EntityId makeImage(
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    std::string path,
    detail::ImageDecoder decoder = &detail::decodeImageTexels
) {
    IRComponents::C_WidgetImage imageData;
    imageData.path_ = std::move(path);
    detail::loadImageTexels(imageData, size, decoder);
    return IREntity::createEntity(
        IRComponents::C_Widget{IRComponents::WidgetKind::IMAGE, size},
        IRComponents::C_GuiPosition{pos},
        IRComponents::C_GuiElement{},
        std::move(imageData)
    );
}

inline void setImagePath(
    IREntity::EntityId widget,
    std::string path,
    detail::ImageDecoder decoder = &detail::decodeImageTexels
) {
    auto &image = IREntity::getComponent<IRComponents::C_WidgetImage>(widget);
    image.path_ = std::move(path);
    detail::loadImageTexels(
        image,
        IREntity::getComponent<IRComponents::C_Widget>(widget).size_,
        decoder
    );
}

inline void setImageSize(
    IREntity::EntityId widget,
    IRMath::ivec2 size,
    detail::ImageDecoder decoder = &detail::decodeImageTexels
) {
    IREntity::getComponent<IRComponents::C_Widget>(widget).size_ = size;
    detail::loadImageTexels(
        IREntity::getComponent<IRComponents::C_WidgetImage>(widget),
        size,
        decoder
    );
}

// Empty when the image decoded; otherwise the load failure, naming the path.
inline const std::string &imageError(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetImage>(widget).error_;
}

inline bool imageLoaded(IREntity::EntityId widget) {
    return IREntity::getComponent<IRComponents::C_WidgetImage>(widget).loaded_;
}

} // namespace IRPrefab::Widget

#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_widget_apply_checkbox.hpp>
#include <irreden/render/systems/system_widget_apply_dropdown.hpp>
#include <irreden/render/systems/system_widget_apply_list.hpp>
#include <irreden/render/systems/system_widget_apply_number_field.hpp>
#include <irreden/render/systems/system_widget_apply_radio.hpp>
#include <irreden/render/systems/system_widget_apply_scroll.hpp>
#include <irreden/render/systems/system_widget_apply_slider.hpp>
#include <irreden/render/systems/system_widget_apply_table.hpp>
#include <irreden/render/systems/system_widget_apply_text_input.hpp>
#include <irreden/render/systems/system_widget_input.hpp>
#include <irreden/render/systems/system_widget_render_button.hpp>
#include <irreden/render/systems/system_widget_render_checkbox.hpp>
#include <irreden/render/systems/system_widget_render_color_swatch.hpp>
#include <irreden/render/systems/system_widget_render_dropdown.hpp>
#include <irreden/render/systems/system_widget_render_image.hpp>
#include <irreden/render/systems/system_widget_render_label.hpp>
#include <irreden/render/systems/system_widget_render_list.hpp>
#include <irreden/render/systems/system_widget_render_number_field.hpp>
#include <irreden/render/systems/system_widget_render_panel.hpp>
#include <irreden/render/systems/system_widget_render_radio.hpp>
#include <irreden/render/systems/system_widget_render_scroll.hpp>
#include <irreden/render/systems/system_widget_render_slider.hpp>
#include <irreden/render/systems/system_widget_render_table.hpp>
#include <irreden/render/systems/system_widget_render_text_input.hpp>

namespace IRPrefab::Widget {

namespace detail {

using Kind = IRComponents::WidgetKind;
using SystemFactory = IRSystem::SystemId (*)();

struct SystemSpec {
    IRSystem::SystemName name_;
    SystemFactory create_;
};

enum class SuiteEvent { INPUT, RENDER };

constexpr std::uint32_t kindMask(Kind kind) {
    return std::uint32_t{1} << static_cast<int>(kind);
}

constexpr std::uint32_t kInteractiveKinds =
    kindMask(Kind::BUTTON) | kindMask(Kind::SLIDER) | kindMask(Kind::CHECKBOX) |
    kindMask(Kind::LIST) | kindMask(Kind::DROPDOWN) | kindMask(Kind::RADIO) |
    kindMask(Kind::TEXT_INPUT) | kindMask(Kind::SCROLL) | kindMask(Kind::COLOR_SWATCH) |
    kindMask(Kind::HIT_REGION) | kindMask(Kind::NUMBER_FIELD) | kindMask(Kind::TABLE);

constexpr std::uint32_t kRenderedKinds =
    kindMask(Kind::PANEL) | kindMask(Kind::LABEL) | kindMask(Kind::BUTTON) |
    kindMask(Kind::SLIDER) | kindMask(Kind::CHECKBOX) | kindMask(Kind::LIST) |
    kindMask(Kind::DROPDOWN) | kindMask(Kind::RADIO) | kindMask(Kind::TEXT_INPUT) |
    kindMask(Kind::SCROLL) | kindMask(Kind::COLOR_SWATCH) | kindMask(Kind::NUMBER_FIELD) |
    kindMask(Kind::IMAGE) | kindMask(Kind::TABLE);

inline std::optional<SystemSpec> inputSystemSpec(Kind kind) {
    switch (kind) {
    case Kind::SLIDER:
        return SystemSpec{IRSystem::WIDGET_APPLY_SLIDER, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_SLIDER>();
                          }};
    case Kind::CHECKBOX:
        return SystemSpec{IRSystem::WIDGET_APPLY_CHECKBOX, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_CHECKBOX>();
                          }};
    case Kind::LIST:
        return SystemSpec{IRSystem::WIDGET_APPLY_LIST, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_LIST>();
                          }};
    case Kind::DROPDOWN:
        return SystemSpec{IRSystem::WIDGET_APPLY_DROPDOWN, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_DROPDOWN>();
                          }};
    case Kind::RADIO:
        return SystemSpec{IRSystem::WIDGET_APPLY_RADIO, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_RADIO>();
                          }};
    case Kind::TEXT_INPUT:
        return SystemSpec{IRSystem::WIDGET_APPLY_TEXT_INPUT, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_TEXT_INPUT>();
                          }};
    case Kind::NUMBER_FIELD:
        return SystemSpec{IRSystem::WIDGET_APPLY_NUMBER_FIELD, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_NUMBER_FIELD>();
                          }};
    case Kind::SCROLL:
        return SystemSpec{IRSystem::WIDGET_APPLY_SCROLL, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_SCROLL>();
                          }};
    case Kind::TABLE:
        return SystemSpec{IRSystem::WIDGET_APPLY_TABLE, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_APPLY_TABLE>();
                          }};
    default:
        return std::nullopt;
    }
}

inline std::optional<SystemSpec> renderSystemSpec(Kind kind) {
    switch (kind) {
    case Kind::PANEL:
        return SystemSpec{IRSystem::WIDGET_RENDER_PANEL, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_PANEL>();
                          }};
    case Kind::IMAGE:
        return SystemSpec{IRSystem::WIDGET_RENDER_IMAGE, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_IMAGE>();
                          }};
    case Kind::LABEL:
        return SystemSpec{IRSystem::WIDGET_RENDER_LABEL, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_LABEL>();
                          }};
    case Kind::BUTTON:
        return SystemSpec{IRSystem::WIDGET_RENDER_BUTTON, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_BUTTON>();
                          }};
    case Kind::SLIDER:
        return SystemSpec{IRSystem::WIDGET_RENDER_SLIDER, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_SLIDER>();
                          }};
    case Kind::CHECKBOX:
        return SystemSpec{IRSystem::WIDGET_RENDER_CHECKBOX, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_CHECKBOX>();
                          }};
    case Kind::LIST:
        return SystemSpec{IRSystem::WIDGET_RENDER_LIST, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_LIST>();
                          }};
    case Kind::TABLE:
        return SystemSpec{IRSystem::WIDGET_RENDER_TABLE, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_TABLE>();
                          }};
    case Kind::RADIO:
        return SystemSpec{IRSystem::WIDGET_RENDER_RADIO, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_RADIO>();
                          }};
    case Kind::TEXT_INPUT:
        return SystemSpec{IRSystem::WIDGET_RENDER_TEXT_INPUT, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_TEXT_INPUT>();
                          }};
    case Kind::NUMBER_FIELD:
        return SystemSpec{IRSystem::WIDGET_RENDER_NUMBER_FIELD, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_NUMBER_FIELD>();
                          }};
    case Kind::SCROLL:
        return SystemSpec{IRSystem::WIDGET_RENDER_SCROLL, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_SCROLL>();
                          }};
    case Kind::COLOR_SWATCH:
        return SystemSpec{IRSystem::WIDGET_RENDER_COLOR_SWATCH, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_COLOR_SWATCH>();
                          }};
    case Kind::DROPDOWN:
        return SystemSpec{IRSystem::WIDGET_RENDER_DROPDOWN, []() {
                              return IRSystem::createSystem<IRSystem::WIDGET_RENDER_DROPDOWN>();
                          }};
    default:
        return std::nullopt;
    }
}

inline std::uint32_t requestedKindsMask(std::initializer_list<Kind> kinds) {
    std::uint32_t mask = 0;
    for (const Kind kind : kinds) {
        mask |= kindMask(kind);
    }
    return mask;
}

inline std::vector<SystemSpec> selectedSystemSpecs(
    std::initializer_list<Kind> kinds, SuiteEvent event, bool includeTextToTrixel = true
) {
    const std::uint32_t requested = requestedKindsMask(kinds);
    std::vector<SystemSpec> specs;
    if (event == SuiteEvent::INPUT && (requested & kInteractiveKinds) != 0) {
        specs.push_back({IRSystem::WIDGET_INPUT, []() {
                             return IRSystem::createSystem<IRSystem::WIDGET_INPUT>();
                         }});
    } else if (
        event == SuiteEvent::RENDER && includeTextToTrixel && (requested & kRenderedKinds) != 0
    ) {
        specs.push_back({IRSystem::TEXT_TO_TRIXEL, []() {
                             return IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>();
                         }});
    }

    std::uint32_t seen = 0;
    std::optional<SystemSpec> dropdownRender;
    for (const Kind kind : kinds) {
        const std::uint32_t bit = kindMask(kind);
        if ((seen & bit) != 0) {
            continue;
        }
        seen |= bit;
        const std::optional<SystemSpec> spec =
            event == SuiteEvent::INPUT ? inputSystemSpec(kind) : renderSystemSpec(kind);
        if (!spec) {
            continue;
        }
        if (event == SuiteEvent::RENDER && kind == Kind::DROPDOWN) {
            dropdownRender = spec;
            continue;
        }
        specs.push_back(*spec);
    }
    if (dropdownRender) {
        specs.push_back(*dropdownRender);
    }
    return specs;
}

inline std::vector<IRSystem::SystemName> selectedSystemNames(
    std::initializer_list<Kind> kinds, SuiteEvent event, bool includeTextToTrixel = true
) {
    std::vector<IRSystem::SystemName> names;
    for (const SystemSpec &spec : selectedSystemSpecs(kinds, event, includeTextToTrixel)) {
        names.push_back(spec.name_);
    }
    return names;
}

inline std::list<IRSystem::SystemId> createSelectedSystems(
    std::initializer_list<Kind> kinds, SuiteEvent event, bool includeTextToTrixel = true
) {
    std::list<IRSystem::SystemId> systems;
    for (const SystemSpec &spec : selectedSystemSpecs(kinds, event, includeTextToTrixel)) {
        systems.push_back(spec.create_());
    }
    return systems;
}

} // namespace detail

inline std::list<IRSystem::SystemId>
inputSystems(std::initializer_list<IRComponents::WidgetKind> kinds) {
    return detail::createSelectedSystems(kinds, detail::SuiteEvent::INPUT);
}

// TEXT_TO_TRIXEL heads every non-empty render suite because its beginTick clears
// the GUI canvas before widget renderers paint it. The kind sequence is the
// painter order, except that DROPDOWN's renderer is last wherever it sits in
// `kinds`: an open strip covers every other kind. A renderer a creation adds
// by hand goes before the list's last entry for the same reason.
inline std::list<IRSystem::SystemId>
renderSystems(std::initializer_list<IRComponents::WidgetKind> kinds) {
    return detail::createSelectedSystems(kinds, detail::SuiteEvent::RENDER);
}

// For a widget surface spliced after a TEXT_TO_TRIXEL already owned by its
// surrounding pipeline. The kind sequence retains the same painter order.
inline std::list<IRSystem::SystemId>
renderSystemsAfterText(std::initializer_list<IRComponents::WidgetKind> kinds) {
    return detail::createSelectedSystems(kinds, detail::SuiteEvent::RENDER, false);
}

} // namespace IRPrefab::Widget

#endif /* IRREDEN_WIDGETS_H */
