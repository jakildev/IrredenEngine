#ifndef COMPONENT_ANIM_CLIP_COLOR_TRACK_LUA_H
#define COMPONENT_ANIM_CLIP_COLOR_TRACK_LUA_H

#include <irreden/update/components/component_anim_clip_color_track.hpp>
#include <irreden/math/easing_functions.hpp>
#include <irreden/script/lua_script.hpp>

namespace IRScript {

template <> inline constexpr bool kHasLuaBinding<IRComponents::AnimPhaseColor> = true;

template <> inline void bindLuaType<IRComponents::AnimPhaseColor>(LuaScript &luaScript) {
    luaScript.registerType<
        IRComponents::AnimPhaseColor,
        IRComponents::AnimPhaseColor(IRMath::Color, IRMath::Color, IRMath::IREasingFunctions),
        IRComponents::AnimPhaseColor()>(
        "AnimPhaseColor",
        "startColor",
        &IRComponents::AnimPhaseColor::startColor_,
        "endColor",
        &IRComponents::AnimPhaseColor::endColor_,
        "easingFunction",
        &IRComponents::AnimPhaseColor::easingFunction_
    );
}

template <> inline constexpr bool kHasLuaBinding<IRComponents::AnimPhaseColorMod> = true;

template <> inline void bindLuaType<IRComponents::AnimPhaseColorMod>(LuaScript &luaScript) {
    luaScript.registerType<
        IRComponents::AnimPhaseColorMod,
        IRComponents::AnimPhaseColorMod(IRMath::ColorHSV, IRMath::ColorHSV, IRMath::IREasingFunctions),
        IRComponents::AnimPhaseColorMod()>(
        "AnimPhaseColorMod",
        "startMod",
        &IRComponents::AnimPhaseColorMod::startMod_,
        "endMod",
        &IRComponents::AnimPhaseColorMod::endMod_,
        "easingFunction",
        &IRComponents::AnimPhaseColorMod::easingFunction_
    );
}

template <>
inline constexpr bool kHasLuaBinding<IRComponents::AnimColorModTimelineSegment> = true;

template <>
inline void bindLuaType<IRComponents::AnimColorModTimelineSegment>(LuaScript &luaScript) {
    luaScript.registerType<
        IRComponents::AnimColorModTimelineSegment,
        IRComponents::AnimColorModTimelineSegment(
            int,
            int,
            IRMath::ColorHSV,
            IRMath::ColorHSV,
            IRMath::IREasingFunctions),
        IRComponents::AnimColorModTimelineSegment()>(
        "AnimColorModTimelineSegment",
        "fromPhase",
        &IRComponents::AnimColorModTimelineSegment::fromPhase_,
        "toPhase",
        &IRComponents::AnimColorModTimelineSegment::toPhase_,
        "startMod",
        &IRComponents::AnimColorModTimelineSegment::startMod_,
        "endMod",
        &IRComponents::AnimColorModTimelineSegment::endMod_,
        "easingFunction",
        &IRComponents::AnimColorModTimelineSegment::easingFunction_
    );
}

template <> inline constexpr bool kHasLuaBinding<IRComponents::C_AnimClipColorTrack> = true;

template <> inline void bindLuaType<IRComponents::C_AnimClipColorTrack>(LuaScript &luaScript) {
    auto type = luaScript.registerType<
        IRComponents::C_AnimClipColorTrack,
        IRComponents::C_AnimClipColorTrack()>(
        "C_AnimClipColorTrack",
        "mode",
        &IRComponents::C_AnimClipColorTrack::mode_,
        "phaseCount",
        &IRComponents::C_AnimClipColorTrack::phaseCount_,
        "idleColor",
        &IRComponents::C_AnimClipColorTrack::idleColor_,
        "idleMod",
        &IRComponents::C_AnimClipColorTrack::idleMod_,
        "startMod",
        &IRComponents::C_AnimClipColorTrack::startMod_,
        "endMod",
        &IRComponents::C_AnimClipColorTrack::endMod_
    );
    type["addPhaseColor"] = &IRComponents::C_AnimClipColorTrack::addPhaseColor;
    type["addPhaseMod"] = &IRComponents::C_AnimClipColorTrack::addPhaseMod;
    type["addTimelineMod"] = &IRComponents::C_AnimClipColorTrack::addTimelineMod;
}

} // namespace IRScript

#endif /* COMPONENT_ANIM_CLIP_COLOR_TRACK_LUA_H */
