#ifndef SYSTEM_SETTINGS_MENU_H
#define SYSTEM_SETTINGS_MENU_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/components/component_sim_clock.hpp>
#include <irreden/common/settings_registry.hpp>
#include <irreden/common/sim_clock.hpp>
#include <irreden/render/settings_menu_state.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/settings_menu_layout.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widgets.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::SettingsMenu::detail {

struct RowLabelEntities {
    IREntity::EntityId label_ = IREntity::kNullEntity;
    IREntity::EntityId helpRegion_ = IREntity::kNullEntity;
};

inline RowLabelEntities
makeRowLabel(const RowLayout &layout, std::string_view name, std::string_view description) {
    RowLabelEntities entities;
    entities.label_ = Widget::makeLabel(layout.labelOrigin_, std::string{name});
    if (!description.empty()) {
        entities.helpRegion_ = Widget::makeHitRegion(layout.label_.pos_, layout.label_.size_);
        HoverHelp::set(entities.helpRegion_, description);
    }
    return entities;
}

} // namespace IRPrefab::SettingsMenu::detail

namespace IRSystem {

// Slider round-trips its float through widget pixels, so an exact compare
// would ping-pong a value between the widget and its setter. BOOL and ENUM
// values are integral and compare exactly.
inline constexpr float kSettingsMenuFloatEpsilon = 1e-4f;

// Standard pause/settings menu.
//
// Renders one interactive row per `C_SettingsRegistry` entry — checkbox for
// BOOL, dropdown for ENUM, slider for FLOAT — and applies edits back through
// the entry's setter. A creation registers settings; it does not lay out,
// poll, or draw anything.
//
// **Zero cost while closed.** The menu owns no entities until it opens: the
// whole closed-frame cost is the one-row tick below plus a branch in endTick.
// That is what keeps every existing `--auto-screenshot` capture byte-identical
// — an unopened menu contributes nothing to the GUI canvas.
//
// Widget entities are spawned in `endTick` (main-thread, past this system's
// own iteration) and torn down with `IREntity::destroyEntity`, which marks
// rather than destroys. Both edges land safely inside the frame: INPUT runs
// before `destroyMarkedEntities()`, which runs before RENDER, so a menu opened
// this frame draws this frame and a menu closed this frame never does.
//
// Pipeline placement: INPUT, after the `WIDGET_APPLY_*` chain whose output it
// polls. `IRPrefab::SettingsMenu::inputSystems()` / `renderSystems()` splice
// the full set in the right order.
template <> struct System<SETTINGS_MENU> {
    struct Params {
        // Freeze the sim clock while the menu is open, restoring the previous
        // time scale on close (never `IRSim::resume()`, which would clobber a
        // custom rate with 1.0). Leave false when the creation would rather
        // expose pause as its own registered BOOL setting — running both means
        // two writers race over one clock.
        bool pauseSimWhileOpen_ = false;
    };

    // One rendered setting. `label_` is used only by ENUM rows; checkbox and
    // slider render their own name, so spawning a second label for them would
    // double-draw it.
    struct Row {
        int settingIndex_ = -1;
        IRComponents::SettingEntry::Kind kind_ = IRComponents::SettingEntry::Kind::BOOL;
        IREntity::EntityId control_ = IREntity::kNullEntity;
        IREntity::EntityId label_ = IREntity::kNullEntity;
        IREntity::EntityId labelHelpRegion_ = IREntity::kNullEntity;
        // Last synchronized widget value. A slider can display a clamped
        // endpoint while the underlying setting remains outside its range.
        float lastValue_ = 0.0f;
    };

    Params params_;

    bool open_ = false;
    bool built_ = false;
    bool enumRowsStacked_ = false;
    float savedTimeScale_ = 1.0f;

    std::vector<Row> rows_;
    IREntity::EntityId panel_ = IREntity::kNullEntity;
    IREntity::EntityId controlsLabel_ = IREntity::kNullEntity;
    IREntity::EntityId quitButton_ = IREntity::kNullEntity;

    void beginTick() {
        open_ = false;
    }

    void tick(const IRComponents::C_SettingsMenuState &state) {
        open_ = state.open_;
    }

    void endTick() {
        if (open_ && !built_) {
            buildMenu();
        } else if (!open_ && built_) {
            destroyMenu();
        } else if (open_) {
            // Skipped on the frame the menu is built: its widgets were seeded
            // straight from the getters, so there is nothing to reconcile yet.
            applyEdits();
        }
    }

    static SystemId create() {
        return create(Params{});
    }

    static SystemId create(const Params &initialParams) {
        // Registration-time singleton touches, for the main-thread reason
        // `widget_theme.hpp` documents: `singleton<T>()`'s first call is a
        // `createEntity`, which must not first run inside a beginTick.
        // Touching the menu-state singleton is also what puts the row in the
        // archetype this system iterates, so the tick fires from frame 1.
        IRPrefab::SettingsMenu::ensureStateSingleton();
        IRPrefab::Settings::ensureRegistrySingleton();
        IRPrefab::HoverHelp::ensureStateSingleton();
        IRPrefab::Widget::ensureThemeSingleton();
        const SystemId systemId =
            registerSystem<SETTINGS_MENU, IRComponents::C_SettingsMenuState, MainThread>(
                "SettingsMenu"
            );
        auto *params = getSystemParams<System<SETTINGS_MENU>>(systemId);
        params->params_ = initialParams;
        // panel_ (and every other widget id below) is not C_Persistent, so
        // IREntity::resetGameplay() destroys it mid-open (destroyAllExceptPreserved
        // destroys per-entity via destroyEntity, which fires this hook) while
        // C_SettingsMenuState::open_ survives as a preserved singleton. Key off
        // panel_ — it exists whenever the menu is built, regardless of registry
        // size — and take the same non-destructive tail destroyMenu() takes, so
        // the two paths cannot forget the built state differently: the widget ids
        // and rows_ are dropped (destroyMenu() never runs on this path, so rows_
        // would otherwise still hold stale entries the next buildMenu() appends
        // onto), the paused sim clock is restored, and built_ falls so the next
        // endTick's `!built_` branch rebuilds instead of applyEdits() reaching
        // getComponent through dead control_/label_ ids.
        IREntity::getEntityManager().registerPreDestroyHook([params](IREntity::EntityId destroyed) {
            if (params->panel_ != destroyed) {
                return;
            }
            params->forgetBuiltState();
        });
        return systemId;
    }

    static Row buildRow(
        const IRComponents::SettingEntry &setting,
        int settingIndex,
        const IRPrefab::SettingsMenu::RowLayout &layout
    ) {
        Row row;
        row.settingIndex_ = settingIndex;
        row.kind_ = setting.kind_;
        row.lastValue_ = valueForWidget(
            setting,
            IRPrefab::Settings::registry().get(static_cast<std::size_t>(settingIndex))
        );

        switch (setting.kind_) {
        case IRComponents::SettingEntry::Kind::BOOL:
            row.control_ = IRPrefab::Widget::makeCheckbox(
                layout.control_.pos_,
                layout.control_.size_,
                setting.name_,
                row.lastValue_ != 0.0f
            );
            break;
        case IRComponents::SettingEntry::Kind::ENUM: {
            const auto label = IRPrefab::SettingsMenu::detail::makeRowLabel(
                layout,
                setting.name_,
                setting.description_
            );
            row.label_ = label.label_;
            row.labelHelpRegion_ = label.helpRegion_;
            row.control_ = IRPrefab::Widget::makeDropdown(
                layout.control_.pos_,
                layout.control_.size_,
                setting.enumLabels_,
                static_cast<int>(row.lastValue_)
            );
            break;
        }
        case IRComponents::SettingEntry::Kind::FLOAT:
            row.control_ = IRPrefab::Widget::makeSlider(
                layout.control_.pos_,
                layout.control_.size_,
                setting.name_,
                setting.min_,
                setting.max_,
                row.lastValue_
            );
            break;
        }
        if (!setting.description_.empty()) {
            IRPrefab::HoverHelp::set(row.control_, setting.description_);
        }
        return row;
    }

    void buildMenuForCanvas(IRMath::ivec2 canvasSize) {
        auto &registry = IRPrefab::Settings::registry();
        const auto &settings = registry.settings_;
        const int rowCount = static_cast<int>(settings.size());
        for (std::size_t i = 0; i < settings.size(); ++i) {
            registry.refreshEnumLabels(i);
        }
        const std::string hint = controlsHintText();
        IRPrefab::SettingsMenu::LayoutInput layoutInput;
        layoutInput.canvasSize_ = canvasSize;
        const IRPrefab::Text::TextSpec textSpec =
            IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
        layoutInput.hintTextWidth_ = IRPrefab::Text::measure(hint, textSpec).size_.x;
        layoutInput.rows_.reserve(settings.size());
        const int dropdownPadding = IRPrefab::Widget::defaultTheme().padding_;
        for (const IRComponents::SettingEntry &setting : settings) {
            IRPrefab::SettingsMenu::LayoutRowInput rowInput;
            rowInput.hasSeparateLabel_ = setting.kind_ == IRComponents::SettingEntry::Kind::ENUM;
            if (rowInput.hasSeparateLabel_) {
                rowInput.labelTextWidth_ = IRPrefab::Text::measure(setting.name_, textSpec).size_.x;
                for (const std::string &item : setting.enumLabels_) {
                    rowInput.controlMinWidth_ = IRMath::max(
                        rowInput.controlMinWidth_,
                        IRPrefab::Widget::detail::dropdownHorizontalInset(dropdownPadding) +
                            IRPrefab::Widget::detail::kDropdownTextParityAllowance +
                            IRPrefab::Text::measure(item, textSpec).size_.x +
                            IRPrefab::Widget::detail::kDropdownTextChevronGap +
                            IRPrefab::Widget::detail::kDropdownChevronWidth +
                            IRPrefab::Widget::detail::dropdownHorizontalInset(dropdownPadding)
                    );
                }
            }
            layoutInput.rows_.push_back(rowInput);
        }
        const IRPrefab::SettingsMenu::MenuLayout layout =
            IRPrefab::SettingsMenu::layoutMenu(layoutInput);
        enumRowsStacked_ = layout.enumRowsStacked_;

        // No hitbox on the panel: `makePanel` deliberately leaves interactive
        // routing to the controls on top of it (see `widgets.hpp`), and adding
        // one at the same z-order would let the backdrop steal their hover.
        panel_ = IRPrefab::Widget::makePanel(layout.panel_.pos_, layout.panel_.size_, "SETTINGS");

        rows_.reserve(static_cast<std::size_t>(rowCount));
        for (int i = 0; i < rowCount; ++i) {
            rows_.push_back(buildRow(
                settings[static_cast<std::size_t>(i)],
                i,
                layout.rows_[static_cast<std::size_t>(i)]
            ));
        }

        if (!hint.empty()) {
            controlsLabel_ = IRPrefab::Widget::makeLabel(layout.hintOrigin_, hint);
        }

        quitButton_ = IRPrefab::Widget::makeButton(layout.quit_.pos_, layout.quit_.size_, "QUIT");
        IRPrefab::HoverHelp::set(quitButton_, "Close this window.");

        if (params_.pauseSimWhileOpen_) {
            savedTimeScale_ = IRSim::timeScale();
            IRSim::pause();
        }
        built_ = true;
    }

  private:
    void buildMenu() {
        const IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
        if (guiCanvas == IREntity::kNullEntity) {
            return;
        }
        buildMenuForCanvas(
            IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas).size_
        );
    }

    void destroyMenu() {
        for (Row &row : rows_) {
            destroyIfLive(row.control_);
            destroyIfLive(row.label_);
            destroyIfLive(row.labelHelpRegion_);
        }
        destroyIfLive(panel_);
        destroyIfLive(controlsLabel_);
        destroyIfLive(quitButton_);
        forgetBuiltState();
    }

    // The non-destroying half of destroyMenu(): forgets the built state without
    // touching entities, so the pre-destroy hook — which runs while the widgets
    // are already being destroyed underneath it — can share it. Every teardown
    // responsibility lives here rather than in destroyMenu(), so a path that
    // performs only some of them cannot exist: dropping the widget ids while
    // leaving the clock paused would make the next buildMenu() re-save a
    // savedTimeScale_ of 0 and freeze the sim with no way back.
    void forgetBuiltState() {
        rows_.clear();
        enumRowsStacked_ = false;
        panel_ = IREntity::kNullEntity;
        controlsLabel_ = IREntity::kNullEntity;
        quitButton_ = IREntity::kNullEntity;

        // Restore the scale that was running, not 1.0 — `IRSim::resume()` hard-
        // resets to 1x and would silently discard a demo's custom rate.
        //
        // The no-create probe comes first because the pre-destroy hook shares
        // this path: during `destroyAllEntities` the hook can fire *after* the
        // clock singleton's own entity has already been destroyed, and
        // `IRSim::setTimeScale` reaches the lazy-create accessor. That would
        // mint a replacement C_SimClock the teardown's snapshot cannot see,
        // which its trailing cache-clear then strands as a row
        // `forEachComponent` still walks with no `singletonEntity` route back —
        // the ghost the `engine/entity/CLAUDE.md` §"Pre-destroy hooks" ban
        // exists to prevent. A clock that is already gone has nothing to
        // restore, so skipping is also the right answer on the merits.
        if (params_.pauseSimWhileOpen_ &&
            IREntity::singletonOrNull<IRComponents::C_SimClock>() != nullptr) {
            IRSim::setTimeScale(savedTimeScale_);
        }
        built_ = false;
    }

    static void destroyIfLive(IREntity::EntityId &entity) {
        if (entity == IREntity::kNullEntity) {
            return;
        }
        IREntity::destroyEntity(entity);
        entity = IREntity::kNullEntity;
    }

    void applyEdits() {
        if (quitButton_ != IREntity::kNullEntity && IRPrefab::Widget::wasClicked(quitButton_)) {
            IRWindow::closeWindow();
            return;
        }

        auto &settings = IRPrefab::Settings::registry().settings_;
        for (Row &row : rows_) {
            if (row.settingIndex_ < 0 || row.settingIndex_ >= static_cast<int>(settings.size())) {
                continue;
            }
            const std::size_t settingIndex = static_cast<std::size_t>(row.settingIndex_);

            // A changed label list gives every index a new meaning, so the
            // widget's selection is not an edit: the row takes the list and
            // the getter's value.
            if (row.kind_ == IRComponents::SettingEntry::Kind::ENUM &&
                IRPrefab::Settings::registry().refreshEnumLabels(settingIndex)) {
                row.lastValue_ = IRPrefab::Settings::registry().get(settingIndex);
                IRPrefab::Widget::setDropdownItems(
                    row.control_,
                    settings[settingIndex].enumLabels_,
                    static_cast<int>(row.lastValue_)
                );
                continue;
            }

            // The user's edit wins over an external write in the same frame:
            // it is the more recent intent, and re-reading the getter first
            // would overwrite the click that just happened.
            const float widgetValue = readWidget(row);
            if (differs(row.kind_, widgetValue, row.lastValue_)) {
                IRPrefab::Settings::registry().set(settingIndex, widgetValue);
                row.lastValue_ = widgetValue;
                continue;
            }
            const auto &setting = settings[settingIndex];
            if (!setting.get_) {
                continue;
            }
            const float targetValue =
                valueForWidget(setting, IRPrefab::Settings::registry().get(settingIndex));
            if (differs(row.kind_, targetValue, row.lastValue_)) {
                writeWidget(row, targetValue);
                row.lastValue_ = targetValue;
            }
        }
    }

    static float valueForWidget(const IRComponents::SettingEntry &setting, float value) {
        if (setting.kind_ == IRComponents::SettingEntry::Kind::FLOAT) {
            // Match the range applied by Widget::makeSlider and setSliderValue.
            return IRMath::clamp(value, setting.min_, setting.max_);
        }
        return value;
    }

    static bool differs(IRComponents::SettingEntry::Kind kind, float a, float b) {
        if (kind == IRComponents::SettingEntry::Kind::FLOAT) {
            return IRMath::abs(a - b) > kSettingsMenuFloatEpsilon;
        }
        return a != b;
    }

    static float readWidget(const Row &row) {
        switch (row.kind_) {
        case IRComponents::SettingEntry::Kind::BOOL:
            return IRPrefab::Widget::checkboxState(row.control_) ? 1.0f : 0.0f;
        case IRComponents::SettingEntry::Kind::ENUM:
            return static_cast<float>(IRPrefab::Widget::dropdownSelectedIndex(row.control_));
        case IRComponents::SettingEntry::Kind::FLOAT:
            return IRPrefab::Widget::sliderValue(row.control_);
        }
        return 0.0f;
    }

    static void writeWidget(const Row &row, float value) {
        switch (row.kind_) {
        case IRComponents::SettingEntry::Kind::BOOL:
            IRPrefab::Widget::setCheckboxState(row.control_, value != 0.0f);
            return;
        case IRComponents::SettingEntry::Kind::ENUM:
            IRPrefab::Widget::setDropdownSelectedIndex(row.control_, static_cast<int>(value));
            return;
        case IRComponents::SettingEntry::Kind::FLOAT:
            IRPrefab::Widget::setSliderValue(row.control_, value);
            return;
        }
    }

    // The Controls line links to the help overlay rather than re-rendering the
    // key list: already owns that surface, and two renderers of one
    // registry drift apart. The key is read back out of the command registry
    // so the line stays correct in a creation that rebound the toggle, and the
    // line is omitted entirely when no help overlay is bound.
    static std::string controlsHintText() {
        const std::string helpName = IRCommand::commandNameToString(IRCommand::TOGGLE_HELP_OVERLAY);
        for (const auto &registration : IRCommand::getCommandManager().getCommandRegistrations()) {
            if (registration.name != helpName) {
                continue;
            }
            return "CONTROLS: " + IRCommand::modifierString(registration.requiredModifiers) +
                   IRCommand::keyButtonToString(registration.button);
        }
        return std::string{};
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SETTINGS_MENU_H */
