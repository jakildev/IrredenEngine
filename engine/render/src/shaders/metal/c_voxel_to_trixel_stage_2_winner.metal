// Stage-2 CARDINAL WINNER-GUARDED dispatch — Metal twin of
// c_voxel_to_trixel_stage_2_winner.glsl. A thin wrapper that specializes the
// shared body at compile time: IR_STORE_WINNER_ELECTION 1 compiles the
// cardinal winner guard, which reads the buffer-28 scratch
// c_voxel_to_trixel_stage_1_winner_resolve writes between the stages.
// Dispatched in place of the default stage 2 ONLY when the ticking pool's
// storeTiesPossible_ flag is set; lattice scenes keep the default kernel. The
// kernel name must equal the file stem (metalFunctionNameForStage keys off it),
// and it MUST be registered in metal_pipeline.cpp's
// threadgroupSizeForFunctionName and functionUsesImageAtomicScratch
// lists alongside the default stage 2.
#include "ir_iso_common.metal"
#include "ir_constants.metal"
#include "ir_voxel_dispatch.metal"

#define IR_STORE_WINNER_ELECTION 1
#define IR_STAGE2_KERNEL_NAME c_voxel_to_trixel_stage_2_winner
#include "ir_voxel_face_select.metal"
#include "ir_glsl_dialect.metal"
#include "../ir_source_face_depth.glsl"
#include "c_voxel_to_trixel_stage_2_body.metal"
