#ifndef IR_PREFAB_DISTANCE_HIZ_H
#define IR_PREFAB_DISTANCE_HIZ_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

namespace IRPrefab::OcclusionCull::detail {

// Matches local_size_{x,y} in c_build_distance_hiz.glsl and the Metal
// threadgroup registry.
inline constexpr int kBuildDistanceHiZGroupSize = 16;

inline void buildDistanceHiZ(
    const IRComponents::C_TriangleCanvasTextures &canvas, IRRender::ShaderProgram &program
) {
    using namespace IRRender;
    program.use();
    const Texture2D *source = canvas.getTextureDistances();
    for (const auto &mip : canvas.hiZMips_) {
        const Texture2D *destination = mip.second;
        source->bindAsImage(0, TextureAccess::READ_ONLY, TextureFormat::R32I);
        destination->bindAsImage(1, TextureAccess::WRITE_ONLY, TextureFormat::R32I);
        const auto size = destination->getSize();
        device()->dispatchCompute(
            IRMath::divCeil(static_cast<int>(size.x), kBuildDistanceHiZGroupSize),
            IRMath::divCeil(static_cast<int>(size.y), kBuildDistanceHiZGroupSize),
            1
        );
        device()->memoryBarrier(BarrierType::SHADER_IMAGE_ACCESS);
        source = destination;
    }
}

} // namespace IRPrefab::OcclusionCull::detail

#endif /* IR_PREFAB_DISTANCE_HIZ_H */
