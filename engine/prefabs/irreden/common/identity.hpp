#ifndef CREATION_IDENTITY_H
#define CREATION_IDENTITY_H

#include <irreden/asset/creation_manifest.hpp>
#include <irreden/common/components/component_creation_identity.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/utility/file_utils.hpp>

#include <filesystem>
#include <span>
#include <string_view>

namespace IRPrefab::Identity {

inline IRComponents::C_CreationIdentity &state() {
    return IREntity::singleton<IRComponents::C_CreationIdentity>();
}

inline bool load(const std::filesystem::path &manifestPath, std::string_view executableStem) {
    auto &identity = state();
    identity = {};

    const auto text = IRUtility::readFile(manifestPath);
    if (!text.has_value()) {
        IRE_LOG_INFO("creation identity: no manifest at {}", manifestPath.string());
        return false;
    }
    auto manifest = IRAsset::parseCreationManifest(*text);
    if (!manifest.has_value()) {
        IRE_LOG_WARN(
            "creation identity: could not parse {}: {}",
            manifestPath.string(),
            manifest.error().message_
        );
        return false;
    }
    const IRAsset::CreationTarget *target = IRAsset::findTarget(*manifest, executableStem);
    if (target == nullptr) {
        IRE_LOG_WARN(
            "creation identity: no target '{}' in {}",
            executableStem,
            manifestPath.string()
        );
        return false;
    }

    identity.title_ = target->display_;
    identity.description_ = IRAsset::effectiveDescription(*manifest, *target);
    identity.tier_ = IRAsset::effectiveTier(*manifest, *target);
    identity.sources_ = IRAsset::effectiveSources(*manifest, *target);
    identity.loaded_ = true;
    IRE_LOG_INFO("creation identity: '{}' ({})", identity.title_, executableStem);
    return true;
}

inline std::string_view title() {
    return state().title_;
}

inline std::string_view description() {
    return state().description_;
}

inline IRAsset::CreationTier tier() {
    return state().tier_;
}

inline std::span<const IRAsset::CreationSource> sources() {
    return state().sources_;
}

inline bool loaded() {
    return state().loaded_;
}

} // namespace IRPrefab::Identity

#endif /* CREATION_IDENTITY_H */
