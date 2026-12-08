#ifndef IR_PREFAB_TEXT_H
#define IR_PREFAB_TEXT_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/render/components/component_font_library.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace IRPrefab::Text {

inline IRComponents::C_FontLibrary &library() {
    return IREntity::singleton<IRComponents::C_FontLibrary>();
}

inline IRRender::FontId loadFont(std::string_view path, std::string &error) {
    error.clear();
    auto &fontLibrary = library();
    const std::string pathString(path);
    if (const auto found = fontLibrary.paths_.find(pathString); found != fontLibrary.paths_.end()) {
        return found->second;
    }

    const std::filesystem::path fontPath(pathString);
    IRRender::FontFamily family;
    if (fontPath.extension() == ".bdf") {
        auto strike = IRRender::loadBdf(fontPath);
        if (!strike) {
            error = strike.error();
            return IRRender::kInvalidFontId;
        }
        family.name_ = fontPath.stem().string();
        family.strikes_.push_back(std::move(*strike));
    } else if (fontPath.extension() == ".irfont") {
        auto loaded = IRRender::loadFontFamily(fontPath);
        if (!loaded) {
            error = loaded.error();
            return IRRender::kInvalidFontId;
        }
        family = std::move(*loaded);
    } else {
        error = "unsupported font file extension: " + fontPath.extension().string();
        return IRRender::kInvalidFontId;
    }

    fontLibrary.families_.push_back(std::move(family));
    const IRRender::FontId id = static_cast<IRRender::FontId>(fontLibrary.families_.size());
    fontLibrary.paths_.emplace(pathString, id);
    return id;
}

inline IRRender::FontId loadFont(std::string_view path) {
    std::string error;
    const IRRender::FontId id = loadFont(path, error);
    if (id == IRRender::kInvalidFontId) {
        IRE_LOG_WARN("IRPrefab::Text::loadFont: {}", error);
    }
    return id;
}

inline IRRender::FontId builtinFont() {
    auto &fontLibrary = library();
    if (fontLibrary.builtinFont_ == IRRender::kInvalidFontId) {
        fontLibrary.builtinFont_ = loadFont("data/fonts/irreden_mono/irreden_mono.irfont");
    }
    return fontLibrary.builtinFont_;
}

inline const IRRender::FontStrike *
strike(IRRender::FontId font, int pixelSize, IRRender::FontWeight weight) {
    auto &fontLibrary = library();
    if (font == IRRender::kInvalidFontId || font > fontLibrary.families_.size()) {
        return nullptr;
    }
    for (const IRRender::FontStrike &candidate : fontLibrary.families_[font - 1].strikes_) {
        if (candidate.pixelSize_ == pixelSize && candidate.weight_ == weight) {
            return &candidate;
        }
    }
    return nullptr;
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_H */
