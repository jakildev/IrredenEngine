#ifndef LUA_TEXT_BINDINGS_H
#define LUA_TEXT_BINDINGS_H

// IRText Lua bindings — the glyph-set enum, fonts and text measurement.
//
//   IRText.Size.LARGE, IRText.Size.SMALL
//   IRText.VoxelFacing.CAMERA, .X_FACE, .Y_FACE  -- C_TextStyle.voxelFacing
//   local font = IRText.loadFont(path)       -- .bdf, .ttf, .otf or .irfont, run-dir relative
//   local mono = IRText.builtin()            -- Irreden Mono
//   IRText.setDefault(font, sizePx)          -- every widget's text
//   IRText.registerSizeSetting()             -- a TEXT SIZE settings-menu row
//   local scale = IRText.textScale()         -- device pixels per style pixel
//   local sizes = IRText.strikeSizes(font?)  -- sizes a strike draws unscaled
//   local px = IRText.stepSize(sizePx, direction, font?)  -- next such size
//   local w, h = IRText.measure(text, spec?, wrapWidth?)  -- free text, GUI trixels
//   local w, h = IRText.measureCaption(text, spec?)       -- widget text, GUI trixels
//
// A font is an integer handle. A text `spec` is an `IRText.Size` value (absent
// or nil = LARGE) or a font spec `{ font = <font>, size = <px> }`, where an
// absent `font` or `size` takes the default `setDefault` set, at the size the
// default draws (`Text::defaultDrawnSizePx`). Every call that
// takes a spec reads it through textSpecFromLua; in-picture text, which keeps
// the lattice sets, reads an `IRText.Size` alone through textSizeFromLua.
//
// `strikeSizes` and `stepSize` read the text scale `textScale` returns; an
// absent or nil `font` is the default font.
//
// `measure` and `measureCaption` part on an `IRText.Size`: free text draws it in
// that lattice set, a widget draws it in the default font while one draws natively.

#include <sol/sol.hpp>

#include <irreden/ir_math.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

#include <irreden/render/font_data.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/text_size_setting.hpp>
#include <irreden/render/text_size_steps.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/voxel_text.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_theme.hpp>

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <tuple>

namespace IRScript {

namespace detail {

// Absent or nil reads LARGE; false for anything but an `IRText.Size` value.
inline bool readTextSize(const sol::object &value, IRRender::TextSize &size) {
    if (!value.valid() || value.get_type() == sol::type::lua_nil) {
        size = IRRender::TextSize::LARGE;
        return true;
    }
    const auto read = enumFromLua(value, IRRender::TextSize::LARGE, IRRender::TextSize::SMALL);
    if (!read) {
        return false;
    }
    size = *read;
    return true;
}

// A whole Lua number in [lo, hi].
inline std::optional<lua_Integer>
wholeNumberInRange(const sol::object &value, lua_Integer lo, lua_Integer hi) {
    const std::optional<lua_Integer> whole = wholeNumberFromLua(value);
    if (!whole || *whole < lo || *whole > hi) {
        return std::nullopt;
    }
    return whole;
}

} // namespace detail

// Absent or nil reads LARGE; anything else but an `IRText.Size` value raises
// `<caller>: size must be ...`.
inline IRRender::TextSize textSizeFromLua(const sol::object &value, const char *caller) {
    IRRender::TextSize size = IRRender::TextSize::LARGE;
    if (detail::readTextSize(value, size)) {
        return size;
    }
    throw sol::error{std::string(caller) + ": size must be IRText.Size.LARGE or IRText.Size.SMALL"};
}

// A font handle from `IRText.loadFont` or `IRText.builtin`; anything else
// raises `<caller>: font must be ...`.
inline IRRender::FontId fontFromLua(const sol::object &value, const char *caller) {
    const std::optional<lua_Integer> font = detail::wholeNumberInRange(
        value,
        1,
        static_cast<lua_Integer>(IRPrefab::Text::library().families_.size())
    );
    if (font) {
        return static_cast<IRRender::FontId>(*font);
    }
    throw sol::error{
        std::string(caller) + ": font must be a font from IRText.loadFont or IRText.builtin"
    };
}

// A whole number of device pixels above zero; anything else raises
// `<caller>: <what> must be ...`.
inline int pixelSizeFromLua(const sol::object &value, const char *caller, const char *what) {
    const std::optional<lua_Integer> pixels =
        detail::wholeNumberInRange(value, 1, std::numeric_limits<int>::max());
    if (pixels) {
        return static_cast<int>(*pixels);
    }
    throw sol::error{
        std::string(caller) + ": " + what + " must be a whole number of pixels above zero"
    };
}

// A font handle, or the default font (kInvalidFontId while widgets draw the
// lattice sets) for an absent or nil @p value.
inline IRRender::FontId fontOrDefaultFromLua(const sol::object &value, const char *caller) {
    if (!value.valid() || value.get_type() == sol::type::lua_nil) {
        return IRPrefab::Text::defaultFont();
    }
    return fontFromLua(value, caller);
}

// An `IRText.Size` value (absent or nil = LARGE) or a font spec
// `{ font = <font>, size = <px> }` whose absent keys take the default font
// and size. The spec is unresolved, at fontSize 1 and no wrap.
inline IRPrefab::Text::TextSpec textSpecFromLua(const sol::object &value, const char *caller) {
    if (value.get_type() != sol::type::table) {
        IRRender::TextSize size = IRRender::TextSize::LARGE;
        if (!detail::readTextSize(value, size)) {
            throw sol::error{
                std::string(caller) +
                ": size must be IRText.Size.LARGE or IRText.Size.SMALL, or a font spec "
                "{ font = <font>, size = <px> }"
            };
        }
        return {size, 1, 0};
    }
    const sol::table table = value.as<sol::table>();
    const sol::object font = table["font"];
    const sol::object size = table["size"];
    std::size_t entries = 0;
    for (const auto &entry : table) {
        static_cast<void>(entry);
        ++entries;
    }
    const std::size_t known = (font.get_type() != sol::type::lua_nil ? 1u : 0u) +
                              (size.get_type() != sol::type::lua_nil ? 1u : 0u);
    if (entries != known) {
        throw sol::error{std::string(caller) + ": a font spec takes only the keys font and size"};
    }
    IRPrefab::Text::TextSpec spec{IRRender::TextSize::LARGE, 1, 0};
    spec.font_ = fontOrDefaultFromLua(font, caller);
    spec.sizePx_ = size.get_type() == sol::type::lua_nil
                       ? IRPrefab::Text::defaultDrawnSizePx()
                       : pixelSizeFromLua(size, caller, "a font spec's size");
    return spec;
}

// An `IRText.VoxelFacing` value; anything else raises
// `<caller>: facing must be ...`.
inline IRRender::VoxelTextFacing voxelFacingFromLua(const sol::object &value, const char *caller) {
    if (value.get_type() == sol::type::number) {
        const double number = value.as<double>();
        for (const IRRender::VoxelTextFacing facing :
             {IRRender::VoxelTextFacing::CAMERA,
              IRRender::VoxelTextFacing::X_FACE,
              IRRender::VoxelTextFacing::Y_FACE}) {
            if (number == static_cast<double>(facing)) {
                return facing;
            }
        }
    }
    throw sol::error{
        std::string(caller) + ": facing must be IRText.VoxelFacing.CAMERA, .X_FACE or .Y_FACE"
    };
}

namespace detail {

// A widget's text spec: the lattice set it names (a font spec's is LARGE) and
// the font a font spec names (none for an `IRText.Size`, so the theme's).
struct LuaWidgetText {
    IRRender::TextSize size_ = IRRender::TextSize::LARGE;
    IRComponents::WidgetFont font_{};
};

inline LuaWidgetText widgetTextFromLua(const sol::object &value, const char *caller) {
    const IRPrefab::Text::TextSpec spec = textSpecFromLua(value, caller);
    return {spec.size_, {spec.font_, spec.sizePx_}};
}

inline void bindText(LuaScript &script) {
    sol::state &lua = script.lua();
    // Extend (never replace) IRText so a creation's own entries survive.
    const sol::object existing = lua["IRText"];
    if (!existing.valid()) {
        lua["IRText"] = lua.create_table();
    } else if (existing.get_type() != sol::type::table) {
        throw sol::error{"bindLuaText: global IRText exists and is not a table"};
    }
    sol::table text = lua["IRText"];

    sol::table sizes = lua.create_table();
#define IR_BIND_TEXT_SIZE(name) sizes[#name] = static_cast<lua_Integer>(IRRender::TextSize::name)
    IR_BIND_TEXT_SIZE(LARGE);
    IR_BIND_TEXT_SIZE(SMALL);
#undef IR_BIND_TEXT_SIZE
    text["Size"] = sizes;

    sol::table facings = lua.create_table();
#define IR_BIND_VOXEL_FACING(name)                                                                 \
    facings[#name] = static_cast<lua_Integer>(IRRender::VoxelTextFacing::name)
    IR_BIND_VOXEL_FACING(CAMERA);
    IR_BIND_VOXEL_FACING(X_FACE);
    IR_BIND_VOXEL_FACING(Y_FACE);
#undef IR_BIND_VOXEL_FACING
    text["VoxelFacing"] = facings;

    text["loadFont"] = [](const std::string &path) -> lua_Integer {
        std::string error;
        const IRRender::FontId font = IRPrefab::Text::loadFont(path, error);
        if (font == IRRender::kInvalidFontId) {
            throw sol::error{"IRText.loadFont: " + error};
        }
        return static_cast<lua_Integer>(font);
    };

    text["builtin"] = []() -> lua_Integer {
        const IRRender::FontId font = IRPrefab::Text::builtinFont();
        if (font == IRRender::kInvalidFontId) {
            throw sol::error{"IRText.builtin: the built-in font is missing from the run directory"};
        }
        return static_cast<lua_Integer>(font);
    };

    text["setDefault"] = [](sol::object font, sol::object sizePx) {
        IRPrefab::Text::setDefault(
            fontFromLua(font, "IRText.setDefault"),
            pixelSizeFromLua(sizePx, "IRText.setDefault", "sizePx")
        );
    };

    text["registerSizeSetting"] = []() { IRPrefab::Text::registerTextSizeSetting(); };

    text["textScale"] = []() -> lua_Integer {
        return static_cast<lua_Integer>(IRPrefab::Text::textScale());
    };

    text["strikeSizes"] = [](sol::object font) {
        return sol::as_table(
            IRPrefab::Text::strikeSizes(
                IRPrefab::Text::library(),
                fontOrDefaultFromLua(font, "IRText.strikeSizes"),
                IRPrefab::Text::textScale()
            )
        );
    };

    text["stepSize"] =
        [](sol::object sizePx, sol::object direction, sol::object font) -> lua_Integer {
        const int size = pixelSizeFromLua(sizePx, "IRText.stepSize", "sizePx");
        const std::optional<lua_Integer> step = wholeNumberFromLua(direction);
        if (!step) {
            throw sol::error{
                "IRText.stepSize: direction must be a whole number, above zero for larger and "
                "below zero for smaller"
            };
        }
        return static_cast<lua_Integer>(IRPrefab::Text::stepSize(
            IRPrefab::Text::library(),
            fontOrDefaultFromLua(font, "IRText.stepSize"),
            IRPrefab::Text::textScale(),
            size,
            *step > 0   ? 1
            : *step < 0 ? -1
                        : 0
        ));
    };

    // Measures the spec as it draws this frame (`Text::resolve`): a font with
    // no live screen text route, or no strike at its size, measures as the
    // lattice LARGE set.
    text["measure"] = [](const std::string &str, sol::object spec, sol::optional<int> wrapWidth) {
        IRPrefab::Text::TextSpec textSpec = textSpecFromLua(spec, "IRText.measure");
        textSpec.wrapWidth_ = wrapWidth.value_or(0);
        const IRMath::ivec2 extent =
            IRPrefab::Text::measure(str, IRPrefab::Text::resolve(textSpec)).size_;
        return std::make_tuple(extent.x, extent.y);
    };

    // Measures the spec a widget built with `spec` draws in. Preparing a font
    // spec's face here, as the widget builders do, is what lets
    // `widgetTextSpec` select it before any such widget exists.
    text["measureCaption"] = [](const std::string &str, sol::object spec) {
        namespace WidgetDetail = IRPrefab::Widget::detail;
        const LuaWidgetText caption = widgetTextFromLua(spec, "IRText.measureCaption");
        WidgetDetail::prepareWidgetFont(caption.font_);
        const IRPrefab::Text::TextSpec themeText =
            WidgetDetail::resolveThemeText(IRPrefab::Widget::defaultTheme());
        const IRMath::ivec2 extent =
            IRPrefab::Text::measure(
                str,
                WidgetDetail::widgetTextSpec(themeText, caption.size_, caption.font_)
            )
                .size_;
        return std::make_tuple(extent.x, extent.y);
    };
}

} // namespace detail

} // namespace IRScript

#endif /* LUA_TEXT_BINDINGS_H */
