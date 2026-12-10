#include "ir_glsl_dialect.metal"

// Route (b): the entry declaration is written by hand, the body is the GLSL body. Reads the
// distance via access::read — no image-atomic scratch, so this kernel is NOT in
// functionUsesImageAtomicScratch.
struct PerAxisCellCompactContext {
    texture2d<int, access::read> perAxisDistances;
    device uint *compactedCells;
    device atomic_uint *drawArgs;
    uint3 gl_GlobalInvocationID;

#include "../c_per_axis_cell_compact_body.glsl"
};

kernel void c_per_axis_cell_compact(
    texture2d<int, access::read> perAxisDistances [[texture(0)]],
    device uint* compactedCells [[buffer(25)]],
    device atomic_uint* drawArgs [[buffer(26)]],
    uint3 globalId [[thread_position_in_grid]]
) {
    PerAxisCellCompactContext context{perAxisDistances, compactedCells, drawArgs, globalId};
    context.main();
}
