#include <irreden/ir_engine.hpp>
#include <irreden/script/lua_audio_bindings.hpp>
#include <irreden/script/lua_bindings_default.hpp>
#include <irreden/script/lua_collision_bindings.hpp>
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

#include <irreden/audio/components/component_midi_note_lua.hpp>
#include <irreden/audio/components/component_midi_sequence_lua.hpp>
#include <irreden/common/components/component_auto_spin_lua.hpp>
#include <irreden/common/components/component_controllable_unit_lua.hpp>
#include <irreden/common/components/component_local_transform_lua.hpp>
#include <irreden/common/components/component_modifiers_lua.hpp>
#include <irreden/common/components/component_selected_lua.hpp>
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
#include <irreden/update/components/component_action_animation_lua.hpp>
#include <irreden/update/components/component_anim_clip_color_track_lua.hpp>
#include <irreden/update/components/component_anim_color_state_lua.hpp>
#include <irreden/update/components/component_anim_motion_color_shift_lua.hpp>
#include <irreden/update/components/component_animation_clip_lua.hpp>
#include <irreden/update/components/component_angular_velocity_lua.hpp>
#include <irreden/update/components/component_collider_iso3d_aabb_lua.hpp>
#include <irreden/update/components/component_collision_layer_lua.hpp>
#include <irreden/update/components/component_collision_response_lua.hpp>
#include <irreden/update/components/component_contact_event_lua.hpp>
#include <irreden/update/components/component_particle_burst_lua.hpp>
#include <irreden/update/components/component_periodic_idle_lua.hpp>
#include <irreden/update/components/component_reactive_return_3d_lua.hpp>
#include <irreden/update/components/component_rhythmic_launch_lua.hpp>
#include <irreden/update/components/component_rotation_target_lua.hpp>
#include <irreden/update/components/component_spawn_glow_lua.hpp>
#include <irreden/update/components/component_spring_platform_lua.hpp>
#include <irreden/update/components/component_trigger_glow_lua.hpp>
#include <irreden/update/components/component_velocity_3d_lua.hpp>
#include <irreden/voxel/components/component_bind_points_lua.hpp>
#include <irreden/voxel/components/component_shape_descriptor_lua.hpp>
#include <irreden/voxel/components/component_voxel_set_lua.hpp>
#include <irreden/voxel/components/component_voxel_squash_stretch_lua.hpp>

#include <string_view>

namespace {

// The ratchet checks names rather than one-line signatures, so split function
// declarations and public wrappers cannot silently disappear from this tool.
constexpr std::string_view kBinderInventory = R"(
bindActionFunctions bindAudioApi bindButtonStatusesEnum bindCanvasDraw bindCatalog
bindCollisionEvents bindCommandFunctions bindCommandNameEnum bindConcurrencyEnum
bindCreateEntityBatchFunction bindCursorPosition bindDebugOverlay bindEntityEvents
bindEntityHierarchy bindFileDialog bindFileDrops bindFiles bindFog bindIRTimeEvents bindInputEnums
bindKeyMouseButtonEnum bindLayout bindLuaCanvasDraw bindLuaCatalog bindLuaCommands
bindLuaDrivenEcs bindLuaDrivenSystems bindLuaFileDialog bindLuaFiles bindLuaFog bindLuaInput
bindLuaInputEnums bindLuaSave bindLuaScene bindLuaSettings bindLuaText bindLuaType bindLuaUndo
bindLuaViewport bindModifierFramework bindScene bindSettings
bindPersistenceApi bindPrefabApi bindRegisterPipelineAndSystemId bindRenderGlue bindSimApi
bindSpatialApi bindSyntheticInput bindSystemNameEnum bindText bindUndo bindViewport bindWidgets
bindWorldSnapshotApi
)";

void registerPrefabBindings(IRScript::LuaScript &script) {
    using namespace IRComponents;
    script.registerTypesFromTraits<
        C_MidiNote,
        C_MidiSequence,
        C_AutoSpin,
        C_ControllableUnit,
        C_LocalTransform,
        Modifier,
        LambdaModifier,
        ResolvedField,
        C_Modifiers,
        C_GlobalModifiers,
        C_NoGlobalModifiers,
        C_LambdaModifiers,
        C_ResolvedFields,
        C_Selected,
        C_Static,
        C_WorldTransform,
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
        C_AnimMotionColorShift,
        C_AnimationClip,
        C_AngularVelocity,
        C_ColliderIso3DAABB,
        C_CollisionLayer,
        C_CollisionResponse,
        C_ContactEvent,
        C_ParticleBurst,
        PeriodStage,
        C_PeriodicIdle,
        C_ReactiveReturn3D,
        C_RhythmicLaunch,
        C_RotationTarget,
        C_SpawnGlow,
        C_SpringPlatform,
        C_TriggerGlow,
        C_Velocity3D,
        C_BindPoints,
        C_ShapeDescriptor,
        C_VoxelSetNew,
        C_VoxelSquashStretch>();
}

void registerEngineBindings(IRScript::LuaScript &script) {
    IR_ASSERT(!kBinderInventory.empty(), "Lua binder inventory must not be empty");
    IRScript::registerStandardBindings(script);
    script.bindLuaDrivenEcs();
    script.bindLuaCommands();
    script.bindLuaFog();
    script.bindLuaScene();
    script.bindLuaSettings();
    script.bindLuaUndo();
    script.bindLuaViewport();
    script.bindLuaCanvasDraw();
    script.bindLuaFiles();
    script.bindLuaFileDialog();
    script.bindLuaCatalog(std::filesystem::current_path());
    script.bindLuaInput();
    registerPrefabBindings(script);
}

} // namespace

int main(int argc, char **argv) {
    IREngine::registerLuaBindings(registerEngineBindings);
    IREngine::init(argc, argv, "data/configs/default.irconf");
    IREngine::gameLoop();
    return 0;
}
