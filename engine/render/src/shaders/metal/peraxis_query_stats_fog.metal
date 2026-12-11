#include <metal_stdlib>
using namespace metal;

#define IR_SUN_QUERY_STATS 1
#include "ir_sun_query_stats.metal"

#define IR_PER_AXIS_VISIBILITY 1
#define IR_PER_AXIS_FRAGMENT_NAME f_peraxis_query_stats_fog
#define IR_PER_AXIS_SURFACE_FOG 1
#define IR_PER_AXIS_SURFACE_LIGHTING 1
#include "ir_scatter_depth.metal"
#include "ir_glsl_dialect.metal"
#include "../ir_scatter_visibility.glsl"
#include "ir_per_axis_surface.metal"
#include "ir_sun_face_query_layout.metal"
#include "ir_sun_shadow_sample.metal"
#include "ir_world_surface_lighting.metal"
#include "ir_fog_common.metal"
#include "ir_peraxis_scatter_interface.metal"
#include "ir_peraxis_scatter_fragment_body.metal"
