#ifndef LIGHTING_DEMO_SETTINGS_H
#define LIGHTING_DEMO_SETTINGS_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/common/settings_registry.hpp>
#include <irreden/render/components/component_light_source.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace IRLightingDemo {

// A light the running target added, with the settings row that switches it.
struct SwitchableLight {
    const char *rowName_ = "";
    const char *help_ = "";
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    float intensity_ = 0.0f;
    std::uint8_t radius_ = 0;
};

namespace detail {

// Indexed by IRRender::DebugOverlayMode, so the order is the enum's.
inline constexpr std::array kDebugViewLabels{
    "Off",
    "Ambient occlusion",
    "Light level",
    "Sun shadow",
    "Per-axis id",
    "Per-axis origin",
    "Unlit",
    "Per-axis margin",
    "Normals",
    "Receiver position",
    "Surface shadow",
};
static_assert(
    kDebugViewLabels.size() ==
        static_cast<std::size_t>(IRRender::DebugOverlayMode::SURFACE_SHADOW) + 1,
    "every DebugOverlayMode needs a Debug view label"
);

inline constexpr float kMinExposure = 0.1f;
inline constexpr float kMaxExposure = 4.0f;

// The light volume gives each cell to the light with the most reach left there,
// whatever its intensity, so a dark light at full radius would black out the
// lights beside it. A radius of 1 leaves it only its own cell; 0 means maximum.
inline constexpr std::uint8_t kSwitchedOffRadius = 1;

inline void registerLightSetting(const SwitchableLight &light) {
    IRPrefab::Settings::registerBool(
        light.rowName_,
        [entity = light.entity_] {
            return IREntity::getComponent<IRComponents::C_LightSource>(entity).intensity_ > 0.0f;
        },
        [entity = light.entity_, intensity = light.intensity_, radius = light.radius_](bool on) {
            auto &source = IREntity::getComponent<IRComponents::C_LightSource>(entity);
            source.intensity_ = on ? intensity : 0.0f;
            source.radius_ = on ? radius : kSwitchedOffRadius;
        },
        light.help_
    );
}

// Every row reads live state, so a row opens on whatever the command line set.
inline void registerSettings(std::span<const SwitchableLight> lights) {
    IRPrefab::Settings::registerBool(
        "Ambient occlusion",
        [] { return IRRender::getAOEnabled(); },
        [](bool on) { IRRender::setAOEnabled(on); },
        "Darkens creases and the edges where shapes touch."
    );
    IRPrefab::Settings::registerBool(
        "Sun shadows",
        [] { return IRRender::getSunShadowsEnabled(); },
        [](bool on) { IRRender::setSunShadowsEnabled(on); },
        "Shadows the sun casts on the shapes and the floor."
    );
    IRPrefab::Settings::registerEnum(
        "Debug view",
        std::vector<std::string>(kDebugViewLabels.begin(), kDebugViewLabels.end()),
        [] { return static_cast<int>(IRRender::getDebugOverlay()); },
        [](int mode) { IRRender::setDebugOverlay(static_cast<IRRender::DebugOverlayMode>(mode)); },
        "Shows one lighting input on its own. Off shows the finished picture."
    );
    for (const SwitchableLight &light : lights) {
        registerLightSetting(light);
    }
    if (IRRender::getHDREnabled()) {
        IRPrefab::Settings::registerFloat(
            "Exposure",
            kMinExposure,
            kMaxExposure,
            [] { return IRRender::getExposure(); },
            [](float exposure) { IRRender::setExposure(exposure); },
            "Brightness of the scene before highlights are compressed."
        );
    }
}

} // namespace detail
} // namespace IRLightingDemo

#endif /* LIGHTING_DEMO_SETTINGS_H */
