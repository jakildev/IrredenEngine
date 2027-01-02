#include <irreden/ir_engine.hpp>
#include <irreden/script/lua_audio_bindings.hpp>
#include <irreden/script/lua_bindings_default.hpp>
#include <irreden/script/lua_collision_bindings.hpp>
#include <irreden/script/lua_creation_host.hpp>
#include <irreden/script/lua_debug_overlay_bindings.hpp>
#include <irreden/script/lua_hierarchy_bindings.hpp>
#include <irreden/script/lua_layout_bindings.hpp>
#include <irreden/script/lua_modifier_bindings.hpp>
#include <irreden/script/lua_render_bindings.hpp>
#include <irreden/script/lua_sim_bindings.hpp>
#include <irreden/script/lua_spatial_bindings.hpp>
#include <irreden/script/lua_widget_bindings.hpp>
#include <irreden/script/lua_world_snapshot_bindings.hpp>
#include <irreden/script/prefab_api.hpp>
#include <irreden/utility/path_utils.hpp>

#include <cstdio>

#include <irreden/audio/components/component_midi_note_lua.hpp>
#include <irreden/audio/components/component_midi_sequence_lua.hpp>
#include <irreden/common/components/component_auto_spin_lua.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/common/components/component_modifiers_lua.hpp>
#include <irreden/common/components/component_static_lua.hpp>
#include <irreden/common/components/component_world_transform_lua.hpp>
#include <irreden/input/components/component_hitbox_2d_lua.hpp>
#include <irreden/input/components/component_mouse_scroll_lua.hpp>
#include <irreden/render/components/component_entity_canvas_lua.hpp>
#include <irreden/render/components/component_fog_exempt_lua.hpp>
#include <irreden/render/components/component_fog_field_lua.hpp>
#include <irreden/render/components/component_fog_revealed_lua.hpp>
#include <irreden/render/components/component_gui_position_lua.hpp>
#include <irreden/render/components/component_light_blocker_lua.hpp>
#include <irreden/render/components/component_light_source_lua.hpp>
#include <irreden/render/components/component_lod_tier_override_lua.hpp>
#include <irreden/render/components/component_lod_zoom_profile_lua.hpp>
#include <irreden/render/components/component_sprite_animation_lua.hpp>
#include <irreden/render/components/component_sprite_lua.hpp>
#include <irreden/render/components/component_sprite_sheet_lua.hpp>
#include <irreden/render/components/component_text_segment_lua.hpp>
#include <irreden/render/components/component_text_style_lua.hpp>
#include <irreden/render/components/component_triangle_canvas_background_lua.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior_lua.hpp>
#include <irreden/render/components/component_viewport_subject_lua.hpp>
#include <irreden/render/components/component_zoom_level_lua.hpp>
#include <irreden/render/lua_sprite_namespace.hpp>
#include <irreden/update/components/component_action_animation_lua.hpp>
#include <irreden/update/components/component_anim_clip_color_track_lua.hpp>
#include <irreden/update/components/component_anim_color_state_lua.hpp>
#include <irreden/update/components/component_animation_clip_lua.hpp>
#include <irreden/update/components/component_angular_velocity_lua.hpp>
#include <irreden/update/components/component_body_contact_response_lua.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb_lua.hpp>
#include <irreden/update/components/component_collision_layer_lua.hpp>
#include <irreden/update/components/component_collision_response_lua.hpp>
#include <irreden/update/components/component_contact_event_lua.hpp>
#include <irreden/update/components/component_periodic_idle_lua.hpp>
#include <irreden/update/components/component_rhythmic_launch_lua.hpp>
#include <irreden/update/components/component_rotation_target_lua.hpp>
#include <irreden/update/components/component_spring_platform_lua.hpp>
#include <irreden/update/components/component_velocity_3d_lua.hpp>
#include <irreden/voxel/components/component_bind_points_lua.hpp>
#include <irreden/voxel/components/component_shape_descriptor_lua.hpp>
#include <irreden/voxel/components/component_voxel_set_lua.hpp>
#include <irreden/voxel/components/component_voxel_squash_stretch_lua.hpp>

namespace {

void registerPrefabBindings(IRScript::LuaScript &script) {
    using namespace IRComponents;
    script.registerTypesFromTraits<
        C_MidiNote,
        C_MidiSequence,
        C_AutoSpin,
        Modifier,
        LambdaModifier,
        ResolvedField,
        C_Modifiers,
        C_GlobalModifiers,
        C_NoGlobalModifiers,
        C_LambdaModifiers,
        C_ResolvedFields,
        C_Static,
        C_HitBox2D,
        C_MouseScroll,
        C_EntityCanvas,
        C_FogExempt,
        C_FogField,
        C_FogRevealed,
        C_GuiPosition,
        C_LightBlocker,
        C_LightSource,
        C_LodTierOverride,
        C_LodZoomProfile,
        C_SpriteAnimation,
        C_Sprite,
        C_SpriteSheet,
        C_TextSegment,
        C_TextStyle,
        BackgroundTypes,
        C_TriangleCanvasBackground,
        C_TrixelCanvasRenderBehavior,
        C_ViewportSubject,
        C_ZoomLevel,
        ActionAnimationPhase,
        AnimationBinding,
        C_ActionAnimation,
        AnimPhaseColor,
        AnimPhaseColorMod,
        AnimColorModTimelineSegment,
        C_AnimClipColorTrack,
        C_AnimColorState,
        C_AnimationClip,
        C_AngularVelocity,
        C_BodyContactResponse,
        C_ColliderIso3DAABB,
        C_CollisionLayer,
        C_CollisionResponse,
        C_ContactEvent,
        PeriodStage,
        C_PeriodicIdle,
        C_RhythmicLaunch,
        C_RotationTarget,
        C_SpringPlatform,
        C_BindPoints,
        C_ShapeDescriptor,
        C_VoxelSquashStretch>();
}

void registerEngineBindings(IRScript::LuaScript &script, IRScript::LuaCaptureShots &shots) {
    IRScript::registerStandardBindings(script);
    script.bindLuaDrivenEcs();
    script.bindLuaCommands();
    script.bindLuaFog();
    script.bindLuaScene();
    script.bindLuaSettings();
    script.bindLuaHoverHelp();
    script.bindLuaUndo();
    script.bindLuaViewport();
    script.bindLuaCanvasDraw();
    script.bindLuaFiles();
    script.bindLuaFileDialog();
    script.bindLuaCatalog(std::filesystem::current_path());
    script.bindLuaSave(std::filesystem::temp_directory_path() / "irreden-lua-api-dump");
    script.bindLuaInput();
    IRScript::registerLuaCreationComponentPack(script);
    IRScript::bindLuaPipelineSuites(script);
    IRScript::bindLuaCapture(script, shots);
    IRScript::bindSpriteNamespace(script);
    registerPrefabBindings(script);
}

} // namespace

int main(int argc, char **argv) {
    if (!IRUtility::envValue("IR_LUA_API_DUMP")) {
        std::fputs("IRLuaApiDump: set IR_LUA_API_DUMP to the output file path.\n", stderr);
        return 2;
    }
    IRScript::LuaCaptureShots shots;
    IREngine::registerLuaBindings([&shots](IRScript::LuaScript &script) {
        registerEngineBindings(script, shots);
    });
    IREngine::init(argc, argv, "data/configs/default.irconf");
    IREngine::gameLoop();
    return 0;
}
