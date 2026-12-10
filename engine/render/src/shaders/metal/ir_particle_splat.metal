// Mirrors shaders/ir_particle_splat.glsl. MSL has no image atomics: the depth
// minimum runs on the slot-16 scratch buffer, and a winning writer mirrors its
// depth into `triangleCanvasDistances` itself.
#ifndef IR_PARTICLE_SPLAT_METAL_INCLUDED
#define IR_PARTICLE_SPLAT_METAL_INCLUDED

#include <metal_stdlib>
#include <metal_atomic>
using namespace metal;
#include "ir_iso_common.metal"

// Splats one particle as a voxel cube on the trixel canvas: every visible
// face's `subdivisions²` micro-cells, two sub-pixels each. The position is
// scaled by the effective subdivisions before rounding, so the cube sits on
// the same lattice as voxels drawn at that density. Same-depth writers race
// for the colour store; the depth minimum is exact.
inline void splatParticleCube(
    float3 position,
    float4 color,
    float2 cameraTrixelOffset,
    int2 trixelCanvasOffsetZ1,
    int2 canvasSizePixels,
    int2 voxelRenderOptions,
    device atomic_int *distanceScratch,
    texture2d<float, access::write> triangleCanvasColors,
    texture2d<int, access::write> triangleCanvasDistances
) {
    const int subdivisions = effectiveTrixelSubdivisionScale(voxelRenderOptions);
    const int3 posScaled = roundHalfUp(position * float(subdivisions));
    const int2 frameOffset =
        trixelFrameOffset(trixelCanvasOffsetZ1, cameraTrixelOffset, voxelRenderOptions);

    for (int face = 0; face < 3; face++) {
        for (int u = 0; u < subdivisions; u++) {
            for (int v = 0; v < subdivisions; v++) {
                const int3 microPos = faceMicroPositionFixed(face, posScaled, u, v);
                const int faceDepth = encodeDepthWithFace(pos3DtoDistance(microPos), face);
                const int2 microIsoBase = frameOffset + pos3DtoPos2DIso(microPos);
                for (int subPixel = 0; subPixel < 2; subPixel++) {
                    const int2 canvasPixel = microIsoBase + faceOffset_2x3(face, subPixel);
                    if (!isInsideCanvas(canvasPixel, canvasSizePixels)) continue;
                    const uint linearIndex =
                        uint(canvasPixel.y) * uint(canvasSizePixels.x) + uint(canvasPixel.x);
                    const int prevDistance = atomic_fetch_min_explicit(
                        &distanceScratch[linearIndex],
                        faceDepth,
                        memory_order_relaxed
                    );
                    if (faceDepth <= prevDistance) {
                        const uint2 pixel = uint2(canvasPixel);
                        triangleCanvasColors.write(color, pixel);
                        triangleCanvasDistances.write(int4(faceDepth, 0, 0, 0), pixel);
                    }
                }
            }
        }
    }
}

#endif
