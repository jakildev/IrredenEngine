#ifndef IR_PREFAB_SETTINGS_REGISTRY_H
#define IR_PREFAB_SETTINGS_REGISTRY_H

// World-scoped registry of live-togglable settings.
//
// A creation (or an engine prefab) registers a named setting backed by a
// getter/setter pair; `IRPrefab::SettingsMenu` renders one row per entry and
// applies edits back through the setter. Registration is the only wiring an
// adopter needs — the menu discovers everything from this registry:
//
//   IRPrefab::Settings::registerBool(
//       "CHECKERBOARD",
//       [] { return g_checkerboard; },
//       [](bool on) { g_checkerboard = on; reapplyVoxelTint(); }
//   );
//
// This is the *typed-settings* half of the discoverability pair. The other
// half — which key does what — is the command registry that renders through
// `IRPrefab::HelpOverlay`. Two registries, two concerns, one surface each;
// the menu links to the overlay rather than duplicating its rows.
//
// Storage is a singleton component rather than a header global or a Meyers
// singleton: the setters capture creation-owned state, so the registry must
// die with the world that state belongs to. See `.claude/rules/cpp-globals.md`
// §"World-scoped settings / game state".

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRComponents {

// One registered setting. The public `registerBool` / `registerEnum` /
// `registerFloat` entry points take typed callbacks and adapt them onto the
// single float-valued pair stored here: a bool is 0/1, an enum is its index,
// a float is itself. One pair rather than three keeps the apply loop in
// `System<SETTINGS_MENU>` uniform — the widget kind is the only thing that
// varies — and keeps the entry from carrying five unused `std::function`s.
struct SettingEntry {
    enum class Kind : std::uint8_t { BOOL, ENUM, FLOAT };

    // Rendered as the row's label by the uppercase-only trixel font. Keep it
    // short (~20 chars) so the control still fits beside it.
    std::string name_;
    std::string description_;
    Kind kind_ = Kind::BOOL;

    // Read on every menu frame so a value changed elsewhere (a hotkey, a
    // script, another setting's setter) shows up in the open menu.
    //
    // **Neither may register a setting.** Registration push_backs into
    // `C_SettingsRegistry::settings_`, so a re-entrant one would reallocate
    // the vector — and destroy the `std::function` that is mid-call — while
    // the menu is iterating it. Settings are registered at init; a setter that
    // wants to reveal more knobs should toggle a flag the already-registered
    // rows read, not grow the registry.
    std::function<float()> get_;
    std::function<void(float)> set_;

    // ENUM only — one label per value, indexed by the value itself.
    std::vector<std::string> enumLabels_;

    // ENUM only, optional — for a list that changes while the program runs.
    // Brings the `enumLabels_` it is handed up to date and returns whether it
    // changed them. `C_SettingsRegistry::refreshEnumLabels` calls it, so a
    // reader refreshes first and then reads `enumLabels_`. The menu asks every
    // frame it is open: leave an unchanged list untouched and allocate
    // nothing. It may not register a setting either.
    std::function<bool(std::vector<std::string> &)> liveEnumLabels_;

    // FLOAT only — slider bounds.
    float min_ = 0.0f;
    float max_ = 1.0f;
};

// Singleton row holding every registered setting. Registration order is
// render order, so an adopter groups related settings by registering them
// together.
struct C_SettingsRegistry {
    std::vector<SettingEntry> settings_;

    void registerSetting(SettingEntry entry) {
        if (callbackDepth_ != 0) {
            throw std::logic_error("settings cannot be registered from a getter or setter");
        }
        if (entry.name_.empty()) {
            throw std::invalid_argument("setting name cannot be empty");
        }
        if (find(entry.name_) != nullptr) {
            throw std::invalid_argument("duplicate setting name: " + entry.name_);
        }
        settings_.push_back(std::move(entry));
    }

    const SettingEntry *find(std::string_view name) const {
        for (const SettingEntry &entry : settings_) {
            if (entry.name_ == name) {
                return &entry;
            }
        }
        return nullptr;
    }

    SettingEntry *find(std::string_view name) {
        for (SettingEntry &entry : settings_) {
            if (entry.name_ == name) {
                return &entry;
            }
        }
        return nullptr;
    }

    float get(std::size_t index) {
        SettingEntry &entry = settings_.at(index);
        if (!entry.get_) {
            return 0.0f;
        }
        CallbackScope scope{*this};
        return entry.get_();
    }

    float get(std::string_view name) {
        const std::size_t index = requireIndex(name);
        return get(index);
    }

    void set(std::size_t index, float value) {
        SettingEntry &entry = settings_.at(index);
        if (!entry.set_) {
            return;
        }
        CallbackScope scope{*this};
        entry.set_(value);
    }

    void set(std::string_view name, float value) {
        const std::size_t index = requireIndex(name);
        set(index, value);
    }

    // Brings a live ENUM setting's `enumLabels_` up to date. True when they
    // changed, which gives every index a new meaning: the caller re-reads the
    // value rather than keep one it held. False for a setting with fixed
    // labels.
    bool refreshEnumLabels(std::size_t index) {
        SettingEntry &entry = settings_.at(index);
        if (!entry.liveEnumLabels_) {
            return false;
        }
        CallbackScope scope{*this};
        return entry.liveEnumLabels_(entry.enumLabels_);
    }

    bool refreshEnumLabels(std::string_view name) {
        return refreshEnumLabels(requireIndex(name));
    }

  private:
    struct CallbackScope {
        explicit CallbackScope(C_SettingsRegistry &registry)
            : registry_{registry} {
            ++registry_.callbackDepth_;
        }

        ~CallbackScope() {
            --registry_.callbackDepth_;
        }

        C_SettingsRegistry &registry_;
    };

    std::size_t requireIndex(std::string_view name) const {
        for (std::size_t i = 0; i < settings_.size(); ++i) {
            if (settings_[i].name_ == name) {
                return i;
            }
        }
        throw std::out_of_range("unknown setting: " + std::string{name});
    }

    int callbackDepth_ = 0;
};

} // namespace IRComponents

namespace IRPrefab::Settings {

// Singleton accessor. `ensureRegistrySingleton()` mirrors
// `widget_theme.hpp::ensureThemeSingleton()`: `singleton<T>()`'s first call is
// a `createEntity`, which must first run on the main thread during wiring
// rather than inside a first-frame `beginTick`.
inline IRComponents::C_SettingsRegistry &registry() {
    return IREntity::singleton<IRComponents::C_SettingsRegistry>();
}

inline void ensureRegistrySingleton() {
    registry();
}

/// Registers a checkbox-backed on/off setting.
inline void registerBool(
    std::string name,
    std::function<bool()> get,
    std::function<void(bool)> set,
    std::string description = {}
) {
    IRComponents::SettingEntry entry;
    entry.name_ = std::move(name);
    entry.description_ = std::move(description);
    entry.kind_ = IRComponents::SettingEntry::Kind::BOOL;
    entry.get_ = [get = std::move(get)] { return get() ? 1.0f : 0.0f; };
    entry.set_ = [set = std::move(set)](float value) { set(value != 0.0f); };
    registry().registerSetting(std::move(entry));
}

namespace detail {

// An ENUM entry with no labels yet: the int-valued pair adapted onto the
// entry's float-valued one.
inline IRComponents::SettingEntry enumEntry(
    std::string name,
    std::function<int()> get,
    std::function<void(int)> set,
    std::string description
) {
    IRComponents::SettingEntry entry;
    entry.name_ = std::move(name);
    entry.description_ = std::move(description);
    entry.kind_ = IRComponents::SettingEntry::Kind::ENUM;
    entry.get_ = [get = std::move(get)] { return static_cast<float>(get()); };
    entry.set_ = [set = std::move(set)](float value) { set(static_cast<int>(value)); };
    return entry;
}

} // namespace detail

/// Registers a dropdown-backed enumerated setting. @p labels is indexed by the
/// value @p get returns, so the labels must cover the full range the setter
/// accepts — an out-of-range value renders as the dropdown's "---" placeholder
/// rather than asserting.
inline void registerEnum(
    std::string name,
    std::vector<std::string> labels,
    std::function<int()> get,
    std::function<void(int)> set,
    std::string description = {}
) {
    IRComponents::SettingEntry entry =
        detail::enumEntry(std::move(name), std::move(get), std::move(set), std::move(description));
    entry.enumLabels_ = std::move(labels);
    registry().registerSetting(std::move(entry));
}

/// Registers a dropdown-backed enumerated setting whose labels change while
/// the program runs. @p labels brings the list it is handed up to date and
/// returns whether it changed it; nothing is read at registration. The
/// settings menu asks every frame it is open and shows a changed list at once,
/// in the row width it was opened with, so @p labels leaves an unchanged list
/// untouched and allocates nothing. @p get returns an index into the list as
/// @p labels leaves it, or a value outside it for the "---" placeholder.
inline void registerLiveEnum(
    std::string name,
    std::function<bool(std::vector<std::string> &)> labels,
    std::function<int()> get,
    std::function<void(int)> set,
    std::string description = {}
) {
    IRComponents::SettingEntry entry =
        detail::enumEntry(std::move(name), std::move(get), std::move(set), std::move(description));
    entry.liveEnumLabels_ = std::move(labels);
    registry().registerSetting(std::move(entry));
}

/// Registers a slider-backed continuous setting over [@p min, @p max].
inline void registerFloat(
    std::string name,
    float min,
    float max,
    std::function<float()> get,
    std::function<void(float)> set,
    std::string description = {}
) {
    IRComponents::SettingEntry entry;
    entry.name_ = std::move(name);
    entry.description_ = std::move(description);
    entry.kind_ = IRComponents::SettingEntry::Kind::FLOAT;
    entry.min_ = min;
    entry.max_ = max;
    entry.get_ = std::move(get);
    entry.set_ = std::move(set);
    registry().registerSetting(std::move(entry));
}

} // namespace IRPrefab::Settings

#endif /* IR_PREFAB_SETTINGS_REGISTRY_H */
