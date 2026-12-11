#ifndef CREATIONS_DEFAULT_LUA_COMPONENT_PACK_H
#define CREATIONS_DEFAULT_LUA_COMPONENT_PACK_H

#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/common/components/component_modifiers_lua.hpp>
#include <irreden/common/components/component_world_transform_lua.hpp>
#include <irreden/update/components/component_velocity_3d_lua.hpp>
#include <irreden/voxel/components/component_voxel_set_lua.hpp>
#include <irreden/update/components/component_periodic_idle_lua.hpp>
#include <irreden/audio/components/component_midi_note_lua.hpp>
#include <irreden/audio/components/component_midi_sequence_lua.hpp>
#include <irreden/render/components/component_text_segment_lua.hpp>
#include <irreden/render/components/component_gui_position_lua.hpp>
#include <irreden/render/components/component_text_style_lua.hpp>
#include <irreden/render/components/component_entity_canvas_lua.hpp>
#include <irreden/render/components/component_fog_exempt_lua.hpp>
#include <irreden/render/components/component_fog_field_lua.hpp>
#include <irreden/render/components/component_fog_revealed_lua.hpp>

namespace IRDefaultCreation {
inline void registerLuaComponentPack(IRScript::LuaScript &luaScript) {
    using namespace IRComponents;
    luaScript.registerTypesFromTraits<
        C_LocalTransform,
        C_Modifiers,
        C_WorldTransform,
        C_Velocity3D,
        C_VoxelSetNew,
        PeriodStage,
        C_PeriodicIdle,
        C_MidiNote,
        C_MidiSequence,
        C_TextSegment,
        C_GuiPosition,
        C_TextStyle,
        C_EntityCanvas,
        C_FogRevealed,
        C_FogField,
        C_FogExempt>();
}
} // namespace IRDefaultCreation

#endif /* CREATIONS_DEFAULT_LUA_COMPONENT_PACK_H */
