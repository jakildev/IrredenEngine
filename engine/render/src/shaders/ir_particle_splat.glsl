#ifndef IR_PARTICLE_SPLAT_INCLUDED
#define IR_PARTICLE_SPLAT_INCLUDED

#include "ir_iso_common.glsl"

// The including kernel declares `triangleCanvasColors` (writeonly rgba8) and
// `triangleCanvasDistances` (r32i) before this include.
//
// Splats one particle as a voxel cube on the trixel canvas: every visible
// face's `subdivisions²` micro-cells, two sub-pixels each. The position is
// scaled by the effective subdivisions before rounding, so the cube sits on
// the same lattice as voxels drawn at that density. Same-depth writers race
// for the colour store; the depth minimum is exact.
void splatParticleCube(
    vec3 position,
    vec4 color,
    vec2 cameraTrixelOffset,
    ivec2 trixelCanvasOffsetZ1,
    ivec2 voxelRenderOptions
) {
    const int subdivisions = effectiveTrixelSubdivisionScale(voxelRenderOptions);
    const ivec3 posScaled = roundHalfUp(position * float(subdivisions));
    const ivec2 frameOffset =
        trixelFrameOffset(trixelCanvasOffsetZ1, cameraTrixelOffset, voxelRenderOptions);
    const ivec2 canvasSize = imageSize(triangleCanvasDistances);

    for (int face = 0; face < 3; face++) {
        for (int u = 0; u < subdivisions; u++) {
            for (int v = 0; v < subdivisions; v++) {
                const ivec3 microPos = faceMicroPositionFixed(face, posScaled, u, v, subdivisions);
                const int faceDepth = encodeDepthWithFace(pos3DtoDistance(microPos), face);
                const ivec2 microIsoBase = frameOffset + pos3DtoPos2DIso(microPos);
                for (int subPixel = 0; subPixel < 2; subPixel++) {
                    const ivec2 canvasPixel = microIsoBase + faceOffset_2x3(face, subPixel);
                    if (!isInsideCanvas(canvasPixel, canvasSize)) continue;
                    const int prevDistance =
                        imageAtomicMin(triangleCanvasDistances, canvasPixel, faceDepth);
                    if (faceDepth <= prevDistance) {
                        imageStore(triangleCanvasColors, canvasPixel, color);
                    }
                }
            }
        }
    }
}

#endif
