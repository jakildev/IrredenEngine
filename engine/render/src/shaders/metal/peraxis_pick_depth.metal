#include <metal_stdlib>
using namespace metal;

#include "ir_scatter_depth.metal"
#include "ir_pick_record.metal"
#include "ir_peraxis_scatter_interface.metal"

struct PickDepthFrame {
    float4 compositePrefix[16];
    int2 queryTexturePixel;
};

fragment void f_peraxis_pick_depth(
    VertexOut in [[stage_in]],
    constant PickDepthFrame &frame [[buffer(3)]],
    device PickRecord &pick [[buffer(14)]]
) {
    if (any(int2(in.position.xy) != frame.queryTexturePixel) || in.color.a < 0.1f) {
        discard_fragment();
        return;
    }
    const float depth = scatterFragmentDepth(in.depth, in.depthSlope, in.quadParam, in.cellTieOffset);
    atomic_fetch_min_explicit(&pick.scatterDepthBits, as_type<uint>(clamp(depth, 0.0f, 1.0f)), memory_order_relaxed);
    discard_fragment();
}
