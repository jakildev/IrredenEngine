#ifndef IR_RENDER_TYPES_H
#define IR_RENDER_TYPES_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/math/sdf.hpp>
#include <irreden/render/lod_level.hpp>
#include "resource_id.hpp"
#include "render_modes.hpp"
#include "composite_depth.hpp"
#include "entity_id_carrier.hpp"
#include "gpu_binding_slots.hpp"
#include "gpu_frame_data.hpp"
#include "gpu_shapes.hpp"
#include "gpu_light_volume.hpp"
#include <irreden/render/gpu_particle_types.hpp>
#include "gpu_indirect_dispatch.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

using namespace IRMath;

namespace IRRender {

/// Single trixel (triangle-pixel) value written by the voxel→trixel compute shaders.
struct TrixelData {
    vec4 color_;
    int distance_;
};

// TODO: Future culling optimization constants
// Chunk-level frustum culling: voxel pool is partitioned into chunks of
// this size. A CPU-side visibility pass writes a per-chunk mask that the
// voxel-to-trixel shaders check for early-out.
constexpr int kVoxelChunkSize = 256;

} // namespace IRRender

#endif /* IR_RENDER_TYPES_H */
